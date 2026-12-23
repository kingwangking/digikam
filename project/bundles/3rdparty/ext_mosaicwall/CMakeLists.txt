# Script to build MosaicWall plugin for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

set(MosaicWall_Conf -DENABLE_DPLUGIN=ON
                    ${GLOBAL_PROFILE}
)

if(${ENABLE_QTVERSION} MATCHES "6")

    set(MosaicWall_Conf ${MosaicWall_Conf} -DBUILD_WITH_QT6=ON)

else()

    set(MosaicWall_Conf ${MosaicWall_Conf} -DBUILD_WITH_QT6=OFF)

endif()

JoinListAsString("${MosaicWall_Conf}" " " BASH_OPTIONS)

# The digiKam plugin components consume the relocatable DigikamPluginConfig.cmake
# installed by digiKam itself. Under a DESTDIR staging root, that config lives at
# the physical staged location and derives the absolute plugin install paths from
# its own position, so these components must be configured against the staged
# prefix and installed WITHOUT the DESTDIR environment, or the staging root is
# applied twice to the plugin destinations.

SET(PREFIX_ext_mosaicwall "${STAGED_PREFIX}")

ExternalProject_Add(ext_mosaicwall

    DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
    GIT_REPOSITORY https://github.com/MightyMirko/ImageMosaicWall

    INSTALL_DIR ${PREFIX_ext_mosaicwall}

    CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${PREFIX_ext_mosaicwall} -DCMAKE_BUILD_TYPE=RelWithDebInfo ${MosaicWall_Conf}

    BUILD_COMMAND ${BUNDLE_CMAKE_BUILD_COMMAND}
    INSTALL_COMMAND ${CMAKE_COMMAND} -E env --unset=DESTDIR ${BUNDLE_CMAKE_INSTALL_COMMAND}

    BUILD_IN_SOURCE 1

    UPDATE_COMMAND ""
)
