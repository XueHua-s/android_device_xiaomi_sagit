Copyright (C) 2017 The LineageOS Project

Device configuration for Xiaomi Mi 6
=========================================

The Xiaomi Mi 6 (codenamed _"Sagit"_) is a high-end smartphone from Xiaomi.

It was announced in April 2017. Release date was April 2017.

## PixelOS 17 bring-up

The `seventeen` branch builds `lineage_sagit` against the matching
`msm8998-common` device tree and Linux 4.4 kernel. Use the sagit manifest
and its platform patches together. The PixelOS mini phone product inherits
the Lineage phone configuration and includes Pixel Launcher and Play
services. With the optional GMS apps deferred, the base phone product
provides Camera2 and Gallery2.

The device keeps the non-A/B layout. The system image must fit in 5 GiB
and the vendor image in the 832 MiB `cust` partition. Check expanded image
sizes before installation. Boot and recovery each have 64 MiB.

**Back up all user data before migration.** Moving from the original
ext4/ICE layout requires an explicit format of `/data` in a compatible
recovery. Formatting erases internal storage. The device fstab requests
F2FS with fscrypt v1, AES-256-XTS contents and AES-256-CTS filenames.
It never requests automatic formatting of userdata. Recovery uses the
actual partition size and the regular 4 KiB `make_f2fs` profile with
project quotas. Leave casefold, compression and packed SSA disabled.

### First-boot checks

After the WSL2 build, verify the installed FCM 5 matrix and run the
target-files VINTF and partition checks. On a test device, inspect the
mounts, encryption state and actual RenderEngine backend.

```sh
adb shell getenforce
adb shell getprop ro.crypto.type
adb shell cat /proc/mounts | grep ' /data '
adb shell dumpsys SurfaceFlinger | grep -iE 'RenderEngine|GLES|Adreno|Skia'
adb shell lshal | grep -E 'camera.provider|audio|radio|fingerprint|graphics'
```

Expect enforcing SELinux, file encryption, F2FS and threaded SkiaGL.
Verify unlock after a reboot, Wi-Fi, touch, sound, both cameras, calls,
mobile data and fingerprint enrollment on hardware. The legacy mapper
and ION settings keep the existing Adreno stack. Vulkan remains available
to apps independently of the SurfaceFlinger backend.

## Device specifications

Basic   | Spec Sheet
-------:|:-------------------------
CPU     | Quad-core 2.45 GHz Kryo 280 & Quad-core 1.9 GHz Kryo 280
Chipset | Qualcomm MSM8998 Snapdragon 835
GPU     | Adreno 540
Memory  | 6 GB RAM
Shipped Android Version | 7.1.1
Storage | 64/128 GB (UFS Flash)
Battery | Non-removable Li-Po 3350 mAh (QC 3.0)
Display | 1080 x 1920 pixels, 5.15 inches (~428 ppi pixel density)
Camera  | Dual 12 MP, f/1.8, phase detection autofocus, dual-LED (dual tone) flash

## Device picture

![Xiaomi Mi 6](http://i8.mifile.cn/a1/pms_1492571518.47778002!560x560.jpg "Xiaomi Mi 6 in black")
