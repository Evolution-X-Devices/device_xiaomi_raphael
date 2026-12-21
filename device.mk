#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# ART / Dexpreopt
PRODUCT_USES_DEFAULT_ART_CONFIG := true

# Enable dexpreopt
WITH_DEXPREOPT := true
WITH_DEXPREOPT_DEBUG_INFO := false
DEX_PREOPT_DEFAULT := speed-profile
PRODUCT_SYSTEM_SERVER_COMPILER_FILTER := speed-profile

TARGET_HAS_FM := true
TARGET_HAS_UDFPS := true
TARGET_IS_LEGACY := true

# Inherit from sm8150-common
$(call inherit-product, device/xiaomi/sm8150-common/msmnile.mk)

# AAPT
PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := xxhdpi

# Audio
PRODUCT_PACKAGES += \
    audio.primary.msmnile \
    audio_amplifier.msmnile

# Audio configs
PRODUCT_COPY_FILES += \
    $(call find-copy-subdir-files,*,$(LOCAL_PATH)/audio/,$(TARGET_COPY_OUT_VENDOR)/etc)

# Bluetooth
$(call soong_config_set,bluetooth,a2dp_sbc_encoder_sample_rates,44100$(comma)48000)
$(call soong_config_set,bluetooth,a2dp_sbc_encoder_channel_modes,MONO$(comma)JOINT_STEREO$(comma)DUAL)

# Boot animation
TARGET_SCREEN_HEIGHT := 2340
TARGET_SCREEN_WIDTH := 1080

# Camera
$(call inherit-product-if-exists, device/xiaomi/miuicamera/device.mk)

PRODUCT_PACKAGES += \
    libMegviiFacepp-0.5.2 \
    libmegface \
    libmpbase_shim \
    libpiex_shim

# Camera motor
PRODUCT_PACKAGES += \
    vendor.xiaomi.hardware.motor@1.0-service.xml

PRODUCT_PACKAGES += \
    vendor.xiaomi.hardware.motor@1.0.vendor

# Display
PRODUCT_COPY_FILES += \
    $(call find-copy-subdir-files,*,$(LOCAL_PATH)/qdcm/,$(TARGET_COPY_OUT_VENDOR)/etc)

# Dolby
TARGET_USES_DOLBY := true
$(call inherit-product, vendor/xiaomi/dolby/config.mk)

PRODUCT_PACKAGES += \
    DSPVolumeSynchronizer

# Control groups
PRODUCT_COPY_FILES += \
    system/core/libprocessgroup/profiles/cgroups_30.json:$(TARGET_COPY_OUT_VENDOR)/etc/cgroups.json

# Init
$(call soong_config_set,xiaomi_msmnile,variant_lib,//$(LOCAL_PATH):libvariant_xiaomi_raphael)

# NFC configs
PRODUCT_PACKAGES += \
    libnfc-nci.conf \
    libnfc-nxp_RF.conf \
    libnfc-nxp.conf

# Overlays
PRODUCT_PACKAGES += \
    FrameworkResOverlayDevice \
    LineageSDKOverlayDevice \
    LineageSystemUIOverlayDevice \
    SettingsOverlayDevice \
    SystemUIOverlayDevice

# Power
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/etc/powerhint.json:$(TARGET_COPY_OUT_VENDOR)/etc/powerhint.json

# Sensors
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/sensors/hals.conf:$(TARGET_COPY_OUT_VENDOR)/etc/sensors/hals.conf

# Shipping API level
PRODUCT_SHIPPING_API_LEVEL := 28

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH)

# Inherit from vendor blobs
$(call inherit-product, vendor/xiaomi/raphael/raphael-vendor.mk)
