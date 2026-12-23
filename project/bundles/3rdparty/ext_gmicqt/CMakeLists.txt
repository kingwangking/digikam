# Script to build GMic-Qt plugin for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

# The digiKam plugin components consume the relocatable DigikamPluginConfig.cmake
# installed by digiKam itself. Under a DESTDIR staging root, that config lives at
# the physical staged location and derives the absolute plugin install paths from
# its own position, so these components must be configured against the staged
# prefix and installed WITHOUT the DESTDIR environment, or the staging root is
# applied twice to the plugin destinations.

set(PREFIX_ext_gmicqt "${STAGED_PREFIX}")

set(GmicQt_Conf -DGMIC_QT_HOST=digikam
                -DENABLE_ASAN=OFF
                -DENABLE_FFTW3=ON
                -DENABLE_SYSTEM_GMIC=OFF
                -DENABLE_CURL=OFF
                -DBUILD_TESTING=OFF
                # The previously staged components are searched at their
                # physical staged location when a DESTDIR staging root is used.

                -DZLIB_ROOT=${STAGED_PREFIX}
                -DPNG_ROOT=${STAGED_PREFIX}
                -DFFTW3_ROOT=${STAGED_PREFIX}
                ${GLOBAL_PROFILE}
)

if(${ENABLE_QTVERSION} MATCHES "6")

    set(GmicQt_Conf ${GmicQt_Conf} -DBUILD_WITH_QT6=ON)

else()

    set(GmicQt_Conf ${GmicQt_Conf} -DBUILD_WITH_QT6=OFF)

endif()

JoinListAsString("${GmicQt_Conf}" " " BASH_OPTIONS)

# The gmic.cpp translation unit of the embedded gmic library is large enough
# to exceed the section count of the MSVC object file format, and the compiler
# rejects the compilation with the C1128 error unless the /bigobj option is
# used. The option is harmless for the other translation units.

if(MSVC)

    set(GmicQt_Conf ${GmicQt_Conf} -DCMAKE_CXX_FLAGS=/bigobj)

endif()

# Download and build gmic-qt

ExternalProject_Add(ext_gmic_qt

    DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
    GIT_REPOSITORY https://github.com/cgilles/digikam-gmic-qt.git

    SOURCE_DIR gmic-qt
    INSTALL_DIR ${PREFIX_ext_gmicqt}

    CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${PREFIX_ext_gmicqt}
               -DCMAKE_BUILD_TYPE=RelWithDebInfo
               ${GmicQt_Conf}

    BUILD_COMMAND ${BUNDLE_CMAKE_BUILD_COMMAND}
    INSTALL_COMMAND ${CMAKE_COMMAND} -E env --unset=DESTDIR ${BUNDLE_CMAKE_INSTALL_COMMAND}

    UPDATE_COMMAND ""
)

