#
# SPDX-FileCopyrightText: 2010-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

if(APPLE)

    # The GPhoto2 camera driver is disabled under MacOS: the camera devices
    # are supported natively through the Apple ImageCaptureCore framework,
    # see bug 393416. The library is not detected at all, even if it is
    # already installed in the build prefix, so that the driver cannot be
    # linked back by mistake.

    message(STATUS "libgphoto2 detection disabled under MacOS: the camera devices are supported through the Apple ImageCaptureCore framework")

else()

    find_package(Gphoto2)

endif()

if(Gphoto2_FOUND)

    if("${GPHOTO2_VERSION_STRING}" VERSION_GREATER "2.4.0")

        set(VERSION_GPHOTO2 true)

    else()

        set(VERSION_GPHOTO2 false)

    endif()

    if("${GPHOTO2_VERSION_STRING}" VERSION_GREATER "2.5.0")

        set(VERSION_GPHOTO25 true)
        message(STATUS "libgphoto2 API version >= 2.5")

    else()

        set(VERSION_GPHOTO25 false)
        message(STATUS "libgphoto2 API version < 2.5")

    endif()

    if(VERSION_GPHOTO25)

        set(HAVE_GPHOTO25 1)

    else()

        set(HAVE_GPHOTO25 0)

    endif()

endif()
