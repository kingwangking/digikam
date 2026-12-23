#
# SPDX-FileCopyrightText: 2010-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

APPLY_COMMON_POLICIES()

set(libhardware_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/hardwaremanager.cpp
)

if(APPLE)

    # MacOS native hardware backend: Apple ImageCaptureCore camera device
    # detection and DiskArbitration volume enumeration and UUID lookup.

    set(libhardware_SRCS
        ${libhardware_SRCS}
        ${CMAKE_CURRENT_SOURCE_DIR}/macos/capturecoredetection.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/macos/capturecoredetection_p_macos.mm
        ${CMAKE_CURRENT_SOURCE_DIR}/macos/nativevolumemanager.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/macos/nativevolumemanager_p_macos.mm
        ${CMAKE_CURRENT_SOURCE_DIR}/macos/nativevolumeuuid.cpp
    )

elseif(WIN32)

    # Windows native hardware backend: the native drive enumeration,
    # the volume GUID identities, and the WM_DEVICECHANGE media
    # notifications (bugs 431107, 447861, and 398166), and the Windows
    # Portable Devices camera device detection (bug 388137), including
    # the MTP phones without a drive letter (bug 463578). The Solid
    # hardware backend is not used under Windows.

    set(libhardware_SRCS
        ${libhardware_SRCS}
        ${CMAKE_CURRENT_SOURCE_DIR}/wpd/winvolumemanager.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/wpd/winvolumemanager_p_win.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/wpd/winvolumeuuid.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/wpd/wpddetection.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/wpd/wpddetection_p_win.cpp
    )

else()

    # Solid based hardware backend, used on the other platforms.

    set(libhardware_SRCS
        ${libhardware_SRCS}
        ${CMAKE_CURRENT_SOURCE_DIR}/solid/solidvolumemanager.cpp
    )

    include_directories($<TARGET_PROPERTY:KF6::Solid,INTERFACE_INCLUDE_DIRECTORIES>)

endif()

include_directories($<TARGET_PROPERTY:Qt6::Core,INTERFACE_INCLUDE_DIRECTORIES>

                    $<TARGET_PROPERTY:KF6::I18n,INTERFACE_INCLUDE_DIRECTORIES>

                    # For digikam_debug.h and digikam_export.h

                    ${CMAKE_SOURCE_DIR}/core/app/utils
)

# Used by digikamcore
add_library(core_hardware_obj OBJECT ${libhardware_SRCS})

target_compile_definitions(core_hardware_obj
                           PRIVATE
                           digikamcore_EXPORTS
)
