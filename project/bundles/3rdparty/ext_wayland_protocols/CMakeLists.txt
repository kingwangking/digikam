# Script to build Wayland protocols specifications for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
# SPDX-FileCopyrightText: 2026      by Madhur Dhillon <madhurdhillon7 at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

if(UNIX AND NOT APPLE)

    set(EXTPREFIX_wayland_protocols "${EXTPREFIX}")

    ExternalProject_Add(ext_wayland_protocols
        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
        DEPENDS ext_wayland

        GIT_REPOSITORY https://gitlab.freedesktop.org/wayland/wayland-protocols.git
        GIT_TAG 1.47

        INSTALL_DIR ${EXTPREFIX_wayland_protocols}

        # The wayland-scanner tool and the wayland pkg-config files are used
        # from the physical staged installation when a DESTDIR staging root is used.

        CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env
                            "PATH=${STAGED_PREFIX}/bin:$ENV{PATH}"
                            "PKG_CONFIG_PATH=${STAGED_PREFIX}/lib/x86_64-linux-gnu/pkgconfig:${STAGED_PREFIX}/lib64/pkgconfig:${STAGED_PREFIX}/lib/pkgconfig:${STAGED_PREFIX}/share/pkgconfig:$ENV{PKG_CONFIG_PATH}"
                            meson setup <BINARY_DIR> <SOURCE_DIR>
                            --prefix=${EXTPREFIX_wayland_protocols}
                            -Dtests=false

        BUILD_COMMAND     meson compile -C <BINARY_DIR>

        # NOTE: consumers query the wayland-protocols pkg-config file for the
        # protocols data directory: the prefix recorded by meson points to the
        # real /usr of the host, while the protocol files are installed below
        # the physical staged location with the DESTDIR staging root, so the
        # protocol XML files would not be found (for example the staging
        # protocols used by kwindowsystem). Rewrite the prefix to the staged
        # location, with the same reasons as the wayland-scanner pkg-config
        # file rewrite in ext_wayland.cmake. Keep the sed expressions
        # unquoted: see the note in ext_wayland.cmake. The find command
        # covers the possible pkg-config install locations.

        INSTALL_COMMAND   meson install -C <BINARY_DIR> &&
                          find ${STAGED_PREFIX} -name wayland-protocols.pc -exec sed -i -e s|^prefix=.*|prefix=${STAGED_PREFIX}| {} +

        UPDATE_COMMAND ""
        ALWAYS 0
    )

endif()
