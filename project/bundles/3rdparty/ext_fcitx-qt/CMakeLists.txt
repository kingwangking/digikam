# Script to build Fcitx-qt for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

set(EXTPREFIX_fcitx-qt "${EXTPREFIX}" )

ExternalProject_Add(ext_fcitx-core
    DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}

    GIT_REPOSITORY https://github.com/fcitx/fcitx5.git
    GIT_TAG 5.1.25

    # The logging layer of the fcitx5 core library relies on
    # std::source_location, which the C++ standard library only
    # provides when the compiler offers the source location builtin:
    # the Clang release used by the AppImage host predates it, while
    # the stock GCC of the host implements it, so the fcitx projects
    # are built with the GCC compilers instead.

    # The projects are configured and built inside their own source
    # directory: the artifacts of a failed build linger in the clone
    # and the generated configuration headers become stale, which
    # breaks the compilation of the sources that use the newer
    # options. Wipe the untracked build artifacts from the clone
    # before configuring, so every pass regenerates everything from
    # the pristine checkout.

    CONFIGURE_COMMAND git -C <SOURCE_DIR> clean -xfdq &&
                      cd <SOURCE_DIR> &&
                      ${CMAKE_COMMAND} .
                         -DCMAKE_C_COMPILER=gcc-14
                         -DCMAKE_CXX_COMPILER=g++-14
                         -DCMAKE_INSTALL_PREFIX=${STAGED_PREFIX}
                         -DCMAKE_BUILD_TYPE=${GLOBAL_BUILD_TYPE}
                         -DCMAKE_POLICY_VERSION_MINIMUM=3.5
                         -DCMAKE_CXX_STANDARD=20
                         -DCMAKE_CXX_STANDARD_REQUIRED=ON
                         -DENABLE_TESTING_ADDONS=OFF
                         -DENABLE_TEST=OFF
                         -DENABLE_ENCHANT=OFF
                         -DENABLE_DBUS=ON
                         -DENABLE_SERVER=OFF
                         -DENABLE_KEYBOARD=ON
                         # Use the self-contained libuv event loop instead of the systemd one:
                         # linking libsystemd would drag a host-specific library into the
                         # bundle, while libuv is small and portable, and the bundled fcitx
                         # client talks to the daemon of the host session over D-Bus anyway.

                         -DUSE_SYSTEMD=OFF
                         -DENABLE_XDGAUTOSTART=OFF
                         -DENABLE_EMOJI=OFF
                         -DENABLE_X11=ON
                         -DENABLE_WAYLAND=OFF
                         -DENABLE_LIBUUID=OFF
                         -DBUILD_SPELL_DICT=OFF
                         ${GLOBAL_PROFILE}

    # The installed configuration files record absolute paths derived
    # from the installation prefix: install below the physical staged
    # prefix without the staging root, or the paths baked into the
    # configuration point below the plain prefix of the platform and
    # the consumers fail to include the installed macros.

    INSTALL_COMMAND ${CMAKE_COMMAND} -E env --unset=DESTDIR ${BUNDLE_CMAKE_INSTALL_COMMAND}

    UPDATE_COMMAND ""
    BUILD_IN_SOURCE 0
    ALWAYS 0
)

    message(STATUS "Compiling fcitx-qt for Qt6")

    ExternalProject_Add(ext_fcitx-qt
        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
        DEPENDS ext_fcitx-core

        GIT_REPOSITORY https://github.com/fcitx/fcitx5-qt.git
        GIT_TAG 5.1.17

        CONFIGURE_COMMAND git -C <SOURCE_DIR> clean -xfdq &&
                          cd <SOURCE_DIR> &&
                          ${CMAKE_COMMAND} .
                             -DCMAKE_C_COMPILER=gcc-14
                             -DCMAKE_CXX_COMPILER=g++-14
                             # The fcitx utilities are physically installed below the
                             # staged prefix under a staging root, while the plain prefix
                             # points at the system root on this platform: search the
                             # physical location, or the configuration falls back to the
                             # older fcitx utilities installed on the build host.

                             -DCMAKE_PREFIX_PATH=${STAGED_PREFIX}
                             -DCMAKE_INSTALL_PREFIX=${STAGED_PREFIX}
                             -DCMAKE_BUILD_TYPE=${GLOBAL_BUILD_TYPE}
                             -DCMAKE_POLICY_VERSION_MINIMUM=3.5
                             -DENABLE_LIBRARY=OFF
                             -DENABLE_QT4=OFF
                             -DENABLE_QT5=OFF
                             -DENABLE_QT6=ON
                             ${GLOBAL_PROFILE}

        # The Qt input context plugin must be installed below the
        # physical staged prefix without the staging root, like the
        # core library: the configuration and the macros of the fcitx
        # utilities record absolute paths from their install prefix.

        INSTALL_COMMAND ${CMAKE_COMMAND} -E env --unset=DESTDIR ${BUNDLE_CMAKE_INSTALL_COMMAND}

        UPDATE_COMMAND ""
        BUILD_IN_SOURCE 0
        ALWAYS 0
    )


