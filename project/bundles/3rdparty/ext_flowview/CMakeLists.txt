# Script to build FlowView plugin for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

set(FlowView_Conf ${GLOBAL_PROFILE})

if(${ENABLE_QTVERSION} MATCHES "6")

    set(FlowView_Conf ${FlowView_Conf} -DBUILD_WITH_QT6=ON)

else()

    set(FlowView_Conf ${FlowView_Conf} -DBUILD_WITH_QT6=OFF)

endif()

JoinListAsString("${FlowView_Conf}" " " BASH_OPTIONS)

# The digiKam plugin components consume the relocatable DigikamPluginConfig.cmake
# installed by digiKam itself. Under a DESTDIR staging root, that config lives at
# the physical staged location and derives the absolute plugin install paths from
# its own position, so these components must be configured against the staged
# prefix (their MacroInstall module includes the config through an absolute path
# anchored at the install prefix) and installed WITHOUT the DESTDIR environment,
# or the staging root is applied twice to the plugin destinations.

set(PREFIX_ext_flowview "${STAGED_PREFIX}")

# The multiarch cmake directory of the digiKam plugin config only mismatches
# the path hard-coded in the upstream MacroInstall module on Linux: on the
# other platforms both paths agree, and the BSD sed of macOS rejects the
# substitution expression anyway. Run it on Linux only, and keep the patch
# step a no-op elsewhere.

if(UNIX AND NOT APPLE)

    set(FLOWVIEW_PATCH_SED sed -i s@/cmake/DigikamPlugin/DigikamPluginConfig.cmake@/x86_64-linux-gnu/cmake/DigikamPlugin/DigikamPluginConfig.cmake@ cmake/modules/MacroInstall.cmake)

else()

    # Reference the running CMake executable through its absolute path:
    # the patch step runs under the MSBuild custom command shell on
    # Windows, where a bare cmake command is not on the search path.

    set(FLOWVIEW_PATCH_SED ${CMAKE_COMMAND} -E true)

endif()

ExternalProject_Add(ext_flowview

    DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
    GIT_REPOSITORY https://github.com/cathaysia/digikamflowplugin.git

    # The upstream MacroInstall module includes the digiKam plugin config through
    # ${CMAKE_INSTALL_FULL_LIBDIR}/cmake/DigikamPlugin, which does not match the
    # multiarch libdir where the relocatable config is installed on this host.
    # Rewrite the fixed part of the path to the multiarch cmake directory.
    # NOTE: keep this sed expression free of quotes, spaces, and dollar signs:
    # the command travels through the CMake, Makefile, and shell layers, and
    # any of these characters gets re-quoted on the way. The git reset above
    # always runs first, so the single non-idempotent substitution is safe.
    PATCH_COMMAND git reset --hard &&
                  git submodule update --init &&
                  ${FLOWVIEW_PATCH_SED} &&
                  cd extern/QtFlowLayout &&
                  git checkout master

    CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${PREFIX_ext_flowview}
               -DCMAKE_POLICY_VERSION_MINIMUM=3.5
               -DCMAKE_BUILD_TYPE=RelWithDebInfo
               ${FlowView_Conf}

    BUILD_COMMAND ${BUNDLE_CMAKE_BUILD_COMMAND}
    INSTALL_COMMAND ${CMAKE_COMMAND} -E env --unset=DESTDIR ${BUNDLE_CMAKE_INSTALL_COMMAND}

    BUILD_IN_SOURCE 1

    UPDATE_COMMAND ""
)
