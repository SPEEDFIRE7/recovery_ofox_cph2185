#!/usr/bin/env bash
#
# Oppo A15 (CPH2185) - OrangeFox fox_12.1 build environment variables.
#

FDEVICE="CPH2185"

fox_get_target_device() {
    local chkdev
    chkdev="$(echo "$BASH_SOURCE" | grep -w "$FDEVICE")"
    if [ -n "$chkdev" ]; then
        FOX_BUILD_DEVICE="$FDEVICE"
    else
        chkdev="$(set | grep BASH_ARGV | grep -w "$FDEVICE")"
        [ -n "$chkdev" ] && FOX_BUILD_DEVICE="$FDEVICE"
    fi
}

if [ -z "$1" ] && [ -z "$FOX_BUILD_DEVICE" ]; then
    fox_get_target_device
fi

if [ "$1" = "$FDEVICE" ] || [ "$FOX_BUILD_DEVICE" = "$FDEVICE" ]; then
    export TW_DEFAULT_LANGUAGE="en"
    export LC_ALL="C"
    export ALLOW_MISSING_DEPENDENCIES=true

    # Device identifiers
    export FOX_TARGET_DEVICES="CPH2185,cph2185,OP4E5D"
    export TARGET_DEVICE_ALT="CPH2185,cph2185,OP4E5D"
    export OF_TARGET_DEVICES="CPH2185,cph2185,OP4E5D"

    # Recovery / dynamic partition paths (confirm logical names via lpdump)
    export FOX_RECOVERY_INSTALL_PARTITION="/dev/block/platform/bootdevice/by-name/recovery"
    export FOX_RECOVERY_SYSTEM_PARTITION="/dev/block/mapper/system"
    export FOX_RECOVERY_VENDOR_PARTITION="/dev/block/mapper/vendor"
    export FOX_RECOVERY_BOOT_PARTITION="/dev/block/platform/bootdevice/by-name/boot"

    # Display (720x1600 waterdrop notch)
    export OF_SCREEN_H=1600
    export OF_STATUS_H=80
    export OF_STATUS_INDENT_LEFT=48
    export OF_STATUS_INDENT_RIGHT=48
    export OF_HIDE_NOTCH=1
    export OF_CLOCK_POS=1
    export OF_ALLOW_DISABLE_NAVBAR=0

    # Flashlight integration (bridged to /dev/flashlight ioctls by flashlightd)
    export OF_FLASHLIGHT_ENABLE=1
    export OF_FL_PATH1="/tmp/of_flashlight"
    export OF_FL_PATH2=""
    export OF_USE_GREEN_LED=0

    # OrangeFox features & tools
    export FOX_USE_BASH_SHELL=1
    export FOX_ASH_IS_BASH=1
    export FOX_USE_NANO_EDITOR=1
    export FOX_USE_TAR_BINARY=1
    export FOX_USE_UNZIP_BINARY=1
    export FOX_USE_XZ_UTILS=1
    export FOX_USE_SED_BINARY=1
    export FOX_USE_LZ4_RECOVERY=1
    export FOX_ENABLE_APP_MANAGER=1
    export FOX_DELETE_AROMAFM=1
    export FOX_BUGGED_AOSP_ARB_WORKAROUND="1546300800"

    # Magisk / OTA / Misc
    export OF_USE_MAGISKBOOT=1
    export OF_USE_MAGISKBOOT_FOR_ALL_PATCHES=1
    export OF_NO_TREBLE_COMPATIBILITY_CHECK=1
    export OF_DONT_PATCH_ENCRYPTED_DEVICE=1
    export OF_SKIP_MULTIUSER_FOLDERS_BACKUP=1
    export OF_CHECK_OVERWRITE_ATTEMPTS=1
    export OF_SUPPORT_ALL_BLOCK_OTA_UPDATES=1
    export OF_FIX_OTA_UPDATE_MANUAL_FLASH_ERROR=1
    export OF_RUN_POST_FORMAT_PROCESS=1
    export OF_QUICK_BACKUP_LIST="/boot;/data;/super;"

    # Maintainer / build branding
    export OF_MAINTAINER="SPEEDFIRE"
    export FOX_BUILD_TYPE="Unofficial"
    export FOX_VARIANT="dynamic-fl"

    # Log build vars if requested
    if [ -n "$FOX_BUILD_LOG_FILE" ] && [ -f "$FOX_BUILD_LOG_FILE" ]; then
        export | grep "FOX" >> "$FOX_BUILD_LOG_FILE"
        export | grep "OF_" >> "$FOX_BUILD_LOG_FILE"
        export | grep "TARGET_" >> "$FOX_BUILD_LOG_FILE"
        export | grep "TW_" >> "$FOX_BUILD_LOG_FILE"
    fi
fi
