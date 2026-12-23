# Script to build Wayland client libraries and scanner for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
# SPDX-FileCopyrightText: 2026      by Madhur Dhillon <madhurdhillon7 at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

if(UNIX AND NOT APPLE)

    set(EXTPREFIX_wayland "${EXTPREFIX}")

    ExternalProject_Add(ext_wayland
        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}

        GIT_REPOSITORY https://gitlab.freedesktop.org/wayland/wayland.git
        GIT_TAG 1.24.0

        INSTALL_DIR ${EXTPREFIX_wayland}

        CONFIGURE_COMMAND meson setup <BINARY_DIR> <SOURCE_DIR>
                            --prefix=${EXTPREFIX_wayland}
                            --buildtype=debugoptimized
                            -Dlibraries=true
                            -Dscanner=true
                            -Dtests=false
                            -Ddocumentation=false
                            -Ddtd_validation=false

        BUILD_COMMAND     meson compile -C <BINARY_DIR>

        # The staged .pc files record absolute /usr paths, and the wayland-scanner
        # program is resolved through the wayland_scanner variable of the
        # wayland-scanner.pc file by the consumers (wayland-protocols, Qt6):
        # rewrite the path variables to the physical staged location, so the
        # staged wayland-scanner binary is found. In legacy mode the paths are
        # rewritten to the same /usr values. The multi-arch library directory
        # matches the meson install layout.

        INSTALL_COMMAND   meson install -C <BINARY_DIR> &&
                          sed -i -e s|^prefix=.*|prefix=${STAGED_PREFIX}| -e s|^exec_prefix=.*|exec_prefix=${STAGED_PREFIX}| -e s|^bindir=.*|bindir=${STAGED_PREFIX}/bin| -e s|^wayland_scanner=.*|wayland_scanner=${STAGED_PREFIX}/bin/wayland-scanner| ${STAGED_PREFIX}/lib/${CMAKE_LIBRARY_ARCHITECTURE}/pkgconfig/wayland-scanner.pc


        UPDATE_COMMAND ""
        ALWAYS 0
    )

endif()
