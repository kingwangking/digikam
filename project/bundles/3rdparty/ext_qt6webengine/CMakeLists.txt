# Script to build standalone Qt6WebEngine for digiKam AppImage bundle (Qt 6.12+).
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
# SPDX-FileCopyrightText: 2026      by Madhur Dhillon <madhurdhillon7 at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

if(UNIX AND NOT APPLE AND "${QT6_SERIES}" STREQUAL "6.12")

    set(EXTPREFIX_qtwebengine "${EXTPREFIX}")

    # Limit the internal Ninja parallelism: Ninja does not join the Make
    # jobserver, so the -j option passed to the external Make does not reach
    # the internal Ninja invocation below, which then uses all the host cores
    # by default and can exhaust the machine memory while building
    # QtWebEngine. The 01-build-host.sh script exports QT_CORES before
    # configuring this project.

    if(DEFINED ENV{QT_CORES} AND NOT "$ENV{QT_CORES}" STREQUAL "")
        set(QT_NINJA_JOBS "-j$ENV{QT_CORES}")
    else()
        set(QT_NINJA_JOBS "")
    endif()

    ExternalProject_Add(ext_qt6webengine
        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
        DEPENDS ext_qt6

        URL https://download.qt.io/official_releases/qtwebengine/6.140/6.140.0/src/qtwebengine-everywhere-src-6.140.0.tar.xz
        URL_MD5 297be1af46debde1703d9c8151516d68

        # The qt-configure-module tool is run from the physical staged Qt
        # installation when a DESTDIR staging root is used.

        CONFIGURE_COMMAND ${STAGED_PREFIX}/bin/qt-configure-module <SOURCE_DIR>

        # Compile with Ninja build framework.
        # NOTE: same reason as in ext_qt6.cmake: the QtWebEngine build installs
        # its internal gn tool below an absolute location in the build tree,
        # which the DESTDIR staging root must not prepend.

        BUILD_COMMAND     env -u DESTDIR ninja ${QT_NINJA_JOBS}

        # The installation step needs the same treatment: the module is
        # configured with the physical staged prefix, and the staging root
        # of the environment would relocate the installation below the
        # staged prefix a second time, where no consumer finds the files.

        INSTALL_COMMAND   env -u DESTDIR ninja install

        UPDATE_COMMAND ""
        BUILD_IN_SOURCE 0
        ALWAYS 0
    )

endif()
