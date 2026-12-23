# Script to build Qt6.
#
# Copyright (c) 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# Redistribution and use is allowed according to the terms of the BSD license.
# For details see the accompanying COPYING-CMAKE-SCRIPTS file.
#

SET(EXTPREFIX_qt ${EXTPREFIX})

# Limit the internal Ninja parallelism: Ninja does not join the Make
# jobserver, so the -j option passed to the external Make does not reach the
# internal Ninja invocation below, which then uses all the host cores by
# default and can exhaust the machine memory while building QtWebEngine.
# The 01-build-host.sh script exports QT_CORES before configuring this
# project.

if(DEFINED ENV{QT_CORES} AND NOT "$ENV{QT_CORES}" STREQUAL "")
    set(QT_NINJA_JOBS "-j$ENV{QT_CORES}")
else()
    set(QT_NINJA_JOBS "")
endif()

IF(NOT DEFINED QT6_SERIES OR "${QT6_SERIES}" STREQUAL "")

    SET(QT6_SERIES "6.11")

ENDIF()

IF("${QT6_SERIES}" STREQUAL "6.12")

    # Qt 6.12 decouples QtWebEngine into a standalone extension release (ext_qt6webengine).
    set(QT_URL  https://download.qt.io/official_releases/qt/6.12/6.12.1/single/qt-everywhere-src-6.12.1.tar.xz)
    set(QT_HASH c15b83ce17cb804cc71ec054afc5c87e)

ELSEIF("${QT6_SERIES}" STREQUAL "6.11")

    set(QT_URL  https://download.qt.io/official_releases/qt/6.11/6.11.3/single/qt-everywhere-src-6.11.3.tar.xz)
    set(QT_HASH f5bc717bd4ec3e5058391a96f6418c98)

ELSE()

    message(FATAL_ERROR "Unsupported QT6_SERIES='${QT6_SERIES}'. Expected '6.11' or '6.12'.")

ENDIF()

message(STATUS "ext_qt6 series: ${QT6_SERIES} (${QT_URL})")

IF(MSVC)

    # Windows with M$ Visual C++ compiler

    INCLUDE("config-qt6-windows.cmake")

    ExternalProject_Add(ext_qt6
        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}

        URL ${QT_URL}
        URL_MD5 ${QT_HASH}

        CONFIGURE_COMMAND <SOURCE_DIR>/configure ${QT_CONFIG}

        BUILD_COMMAND ${BUILD_CLI}

        UPDATE_COMMAND ""
        BUILD_IN_SOURCE 1
        ALWAYS 0
    )

ELSEIF(APPLE)

    INCLUDE("config-qt6-macos.cmake")

    ExternalProject_Add(ext_qt6
        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}

        URL ${QT_URL}
        URL_MD5 ${QT_HASH}

        CONFIGURE_COMMAND <SOURCE_DIR>/configure ${QT_CONFIG}

        BUILD_COMMAND ${BUILD_CLI}

        UPDATE_COMMAND ""
        BUILD_IN_SOURCE 1
        ALWAYS 0
    )

ELSE()

    # Linux with G++ compiler

    INCLUDE("config-qt6-linux.cmake")

    IF("${QT6_SERIES}" STREQUAL "6.12")

        SET(QT_LINUX_PATCH_CMD ${PATCH_COMMAND} -p1 -i ${CMAKE_CURRENT_SOURCE_DIR}/qt612-appimage-support.patch
                            && ${PATCH_COMMAND} -p1 -i ${CMAKE_CURRENT_SOURCE_DIR}/qt6-openssl-linked.patch)

    ELSE()

        SET(QT_LINUX_PATCH_CMD ${PATCH_COMMAND} -p1 -i ${CMAKE_CURRENT_SOURCE_DIR}/qt6-appimage-support.patch
                            && ${PATCH_COMMAND} -p1 -i ${CMAKE_CURRENT_SOURCE_DIR}/qt6-openssl-linked.patch
                            && ${PATCH_COMMAND} -p1 -i ${CMAKE_CURRENT_SOURCE_DIR}/qt611-fix-compile.patch)

    ENDIF()

    ExternalProject_Add(ext_qt6
        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}

        URL ${QT_URL}
        URL_MD5 ${QT_HASH}

        PATCH_COMMAND ${QT_LINUX_PATCH_CMD}

        # NOTE: the openssl-cmake wrapper built by ext_openssl bypasses the
        # standard DESTDIR staging mechanism: its perl install scripts always
        # write the static archives and the headers below the real
        # ${EXTPREFIX}/local location of the host (lib64 on x86_64 Linux), in
        # staging mode as well as in legacy mode. Point the linker and the
        # compiler to the physical location of the archives, and to the lib64
        # directory where the wrapper installs them.

        CMAKE_ARGS -DOPENSSL_LIBS='-l${EXTPREFIX}/local/lib64/libssl.a -l${EXTPREFIX}/local/lib64/libcrypto.a -lpthread -ldl'
                   -DOPENSSL_INCDIR='${EXTPREFIX}/local/include/openssl/'
                   -DOPENSSL_LIBDIR='${EXTPREFIX}/local/lib64'

        CONFIGURE_COMMAND <SOURCE_DIR>/configure ${QT_CONFIG}

        # Compile with Ninja build framework.
        # NOTE: QtWebEngine builds its internal gn tool during the build step
        # and installs it below an absolute location in the build tree, outside
        # the /usr prefix: with DESTDIR set, the CMake install rules prepend the
        # staging root to every absolute destination, the gn binary ends up
        # below the staging root instead of the build tree, and the QtWebEngine
        # gn generation step fails with "Could not find suitable gn to run".
        # Unset DESTDIR for the build step: only the final install step of Qt
        # itself needs the staging root.

        BUILD_COMMAND env -u DESTDIR ninja ${QT_NINJA_JOBS}

        INSTALL_COMMAND ninja install

        UPDATE_COMMAND ""
        BUILD_IN_SOURCE 1
        ALWAYS 0
    )

ENDIF()
