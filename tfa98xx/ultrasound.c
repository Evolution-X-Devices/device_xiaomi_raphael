/*
 * SPDX-FileCopyrightText: Evolution X
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Raphael finds out whether something is close by playing ultrasound on the
 * earpiece. The DSP evaluates it and the kernel hands the result to the sensors
 * HAL, but the audio HAL has to route and keep open the two streams.
 *
 * The sensors HAL (libultrasound.so) asks for that on a socket that init makes
 * for the audio HAL. It sends a message when the proximity sensor is turned on
 * or off, waits for the answer and keeps the connection.
 */

#define LOG_TAG "audio_ultrasound"

#include <audio_route/audio_route.h>
#include <cutils/sockets.h>
#include <errno.h>
#include <log/log.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <tinyalsa/asoundlib.h>
#include <unistd.h>

#include "audio_hw.h"
#include "ultrasound.h"

#define ULTRASOUND_SOCKET "audio_hw_socket"
#define ULTRASOUND_MAX_CLIENTS 2
#define ULTRASOUND_REQUEST_ENABLE 0x11
#define ULTRASOUND_RAMP_DOWN_US (10 * 1000)

#define ULTRASOUND_RX_STREAM "SLIMBUS_2 Hostless Playback"
#define ULTRASOUND_TX_STREAM "SLIMBUS_2 Hostless Capture"

struct ultrasound_request {
    uint32_t type;
    uint32_t length;
    uint8_t data[256];
};

struct ultrasound_response {
    uint8_t success;
    uint8_t reserved;
};

static struct pcm_config pcm_config_ultrasound = {
        .channels = 1,
        .rate = 96000,
        .period_size = 1024,
        .period_count = 4,
        .format = PCM_FORMAT_S16_LE,
};

/* Only the server thread uses these. */
static struct audio_device* us_adev;
static struct pcm* us_rx;
static struct pcm* us_tx;
static bool us_enabled;

static int get_pcm_device(int card, const char* stream) {
    char line[256];
    int device = -ENODEV;
    FILE* file = fopen("/proc/asound/pcm", "re");

    if (!file) {
        ALOGE("%s: Couldn't open the PCM list: %s", __func__, strerror(errno));
        return -ENOENT;
    }

    while (fgets(line, sizeof(line), file)) {
        int line_card, line_device;

        if (strstr(line, stream) && sscanf(line, "%d-%d:", &line_card, &line_device) == 2 &&
            line_card == card) {
            device = line_device;
            break;
        }
    }
    fclose(file);

    if (device < 0) ALOGE("%s: No PCM for %s", __func__, stream);
    return device;
}

static struct pcm* open_stream(const char* stream, unsigned int flags) {
    int device = get_pcm_device(us_adev->snd_card, stream);
    struct pcm* pcm;

    if (device < 0) return NULL;

    pcm = pcm_open(us_adev->snd_card, device, flags, &pcm_config_ultrasound);
    if (!pcm) return NULL;

    if (!pcm_is_ready(pcm) || pcm_start(pcm) < 0) {
        ALOGE("%s: Couldn't start %s: %s", __func__, stream, pcm_get_error(pcm));
        pcm_close(pcm);
        return NULL;
    }
    return pcm;
}

static void close_stream(struct pcm** pcm) {
    if (*pcm) pcm_close(*pcm);
    *pcm = NULL;
}

static void ultrasound_stop_locked(void) {
    struct audio_route* route = us_adev->audio_route;

    audio_route_apply_and_update_path(route, "mi_ultrasound-rampdown");
    audio_route_reset_and_update_path(route, "mi_ultrasound-rampdown");
    usleep(ULTRASOUND_RAMP_DOWN_US);

    audio_route_reset_and_update_path(route, "mi_ultrasound-on");
    close_stream(&us_tx);
    audio_route_reset_and_update_path(route, "mi_ultrasound-input");
    audio_route_reset_and_update_path(route, "mi_ultrasound-proximity");
    close_stream(&us_rx);
    audio_route_reset_and_update_path(route, "mi_ultrasound-output");
}

static bool ultrasound_start_locked(void) {
    struct audio_route* route = us_adev->audio_route;

    audio_route_apply_and_update_path(route, "mi_ultrasound-proximity");
    audio_route_apply_and_update_path(route, "mi_ultrasound-on");

    audio_route_apply_and_update_path(route, "mi_ultrasound-input");
    us_tx = open_stream(ULTRASOUND_TX_STREAM, PCM_IN);

    audio_route_apply_and_update_path(route, "mi_ultrasound-output");
    us_rx = open_stream(ULTRASOUND_RX_STREAM, PCM_OUT);

    if (us_tx && us_rx) return true;

    ultrasound_stop_locked();
    return false;
}

static bool ultrasound_set(bool enable) {
    if (enable == us_enabled) return true;

    /* The HAL changes its routes with this lock held. */
    pthread_mutex_lock(&us_adev->lock);
    if (enable) {
        us_enabled = ultrasound_start_locked();
    } else {
        ultrasound_stop_locked();
        us_enabled = false;
    }
    pthread_mutex_unlock(&us_adev->lock);

    ALOGD("%s: Ultrasound is %s", __func__, us_enabled ? "on" : "off");
    return us_enabled == enable;
}

/* Returns false when the client is gone. */
static bool handle_client(int fd) {
    struct ultrasound_request request = {};
    struct ultrasound_response response = {};
    ssize_t size = TEMP_FAILURE_RETRY(recv(fd, &request, sizeof(request), MSG_DONTWAIT));

    if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return true;
    if (size <= 0) return false;

    if (size > (ssize_t)offsetof(struct ultrasound_request, data) &&
        request.type == ULTRASOUND_REQUEST_ENABLE) {
        response.success = ultrasound_set(request.data[0]);
    } else {
        ALOGW("%s: Unknown request %u of %zd bytes", __func__, request.type, size);
    }

    return TEMP_FAILURE_RETRY(send(fd, &response, sizeof(response), MSG_NOSIGNAL)) ==
           sizeof(response);
}

static void* ultrasound_server(void* arg) {
    struct pollfd fds[1 + ULTRASOUND_MAX_CLIENTS];
    const int count = 1 + ULTRASOUND_MAX_CLIENTS;

    fds[0].fd = (int)(intptr_t)arg;
    fds[0].events = POLLIN;
    for (int i = 1; i < count; i++) {
        fds[i].fd = -1;
        fds[i].events = POLLIN;
    }

    while (true) {
        if (TEMP_FAILURE_RETRY(poll(fds, count, -1)) < 0) {
            ALOGE("%s: poll failed: %s", __func__, strerror(errno));
            break;
        }

        for (int i = 1; i < count; i++) {
            if (fds[i].fd < 0 || !fds[i].revents || handle_client(fds[i].fd)) continue;

            close(fds[i].fd);
            fds[i].fd = -1;
            /* Don't keep playing for a sensors HAL that went away. */
            ultrasound_set(false);
        }

        if (fds[0].revents & POLLIN) {
            int fd = TEMP_FAILURE_RETRY(accept4(fds[0].fd, NULL, NULL, SOCK_CLOEXEC));

            for (int i = 1; i < count && fd >= 0; i++) {
                if (fds[i].fd >= 0) continue;
                fds[i].fd = fd;
                fds[i].revents = 0;
                fd = -1;
            }
            if (fd >= 0) close(fd);
        } else if (fds[0].revents) {
            ALOGE("%s: The socket failed", __func__);
            break;
        }
    }

    ultrasound_set(false);
    return NULL;
}

int ultrasound_init(struct audio_device* adev) {
    pthread_t thread;
    int fd, ret;

    if (us_adev) return 0;

    fd = android_get_control_socket(ULTRASOUND_SOCKET);
    if (fd < 0) {
        ALOGE("%s: init didn't make %s", __func__, ULTRASOUND_SOCKET);
        return -ENOENT;
    }

    if (listen(fd, ULTRASOUND_MAX_CLIENTS) < 0) {
        ALOGE("%s: Couldn't listen: %s", __func__, strerror(errno));
        return -EIO;
    }

    us_adev = adev;
    ret = pthread_create(&thread, NULL, ultrasound_server, (void*)(intptr_t)fd);
    if (ret) {
        ALOGE("%s: Couldn't create the thread: %s", __func__, strerror(ret));
        us_adev = NULL;
        return -ret;
    }
    pthread_setname_np(thread, "ultrasound");
    pthread_detach(thread);
    return 0;
}
