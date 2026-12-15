#
# Copyright (C) 2017-2018 The LineageOS Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#

# Keep Pixel core apps and Play services on the fixed 5 GiB system partition.
# The sagit GMS patch makes the separately installable apps optional.
SAGIT_MINIMAL_GMS := true
WITH_GMS_AICORE := false
TARGET_FACE_UNLOCK_SUPPORTED := false
TARGET_SUPPORTS_QUICK_TAP := false
PRODUCT_COMPRESSED_APEX := true
PRODUCT_DEFAULT_APEX_PAYLOAD_TYPE := ext4

# Keep the Lineage SystemUI speed override out of this profile-guided build.
SAGIT_PROFILE_GUIDED_DEXPREOPT := true
PRODUCT_DEX_PREOPT_DEFAULT_COMPILER_FILTER := speed-profile
PRODUCT_SYSTEM_SERVER_COMPILER_FILTER := speed-profile

# Align on-device ART recompilation with the build-time defaults. ART falls
# back to verify when an app has no usable profile, then learns from usage.
PRODUCT_PRODUCT_PROPERTIES += \
    dalvik.vm.systemuicompilerfilter=speed-profile \
    dalvik.vm.systemservercompilerfilter=speed-profile
PRODUCT_SYSTEM_PROPERTIES += \
    pm.dexopt.first-boot=speed-profile \
    pm.dexopt.boot-after-ota=speed-profile \
    pm.dexopt.boot-after-mainline-update=speed-profile

# The matching logd patch limits verbose/debug MAIN messages per app UID.
PRODUCT_SYSTEM_PROPERTIES += ro.logd.debug_rate=120

# Enable the sagit policy in GameManagerService.
PRODUCT_SYSTEM_PROPERTIES += ro.sagit.game.enabled=true

# Inherit from those products. Most specific first.
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base_telephony.mk)

# Inherit from sagit device
$(call inherit-product, device/xiaomi/sagit/device.mk)

# PixelOS includes Lineage's mini phone product, Pixel Launcher and GMS.
$(call inherit-product, vendor/custom/config/common_mini_phone.mk)

PRODUCT_NAME := lineage_sagit
PRODUCT_DEVICE := sagit
PRODUCT_BRAND := Xiaomi
PRODUCT_MODEL := MI 6
PRODUCT_MANUFACTURER := Xiaomi

PRODUCT_GMS_CLIENTID_BASE := android-xiaomi

PRODUCT_BUILD_PROP_OVERRIDES += \
    BuildDesc="sagit-user 8.0.0 OPR1.170623.027 V9.2.3.0.OCAMIEK release-keys" \
    BuildFingerprint=Xiaomi/sagit/sagit:8.0.0/OPR1.170623.027/V9.2.3.0.OCAMIEK:user/release-keys
