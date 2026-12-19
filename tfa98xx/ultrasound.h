/*
 * SPDX-FileCopyrightText: Evolution X
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

struct audio_device;

/* Starts serving the ultrasound requests of the sensors HAL. */
int ultrasound_init(struct audio_device* adev);
