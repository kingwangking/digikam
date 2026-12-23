# SPDX-FileCopyrightText: 2026 by Andreas Winther <git.tumble747@simplelogin.com>
#
# SPDX-License-Identifier: BSD-3-Clause

# Recursive Make preserves the jobserver when the outer generator uses Makefiles.
if(CMAKE_GENERATOR MATCHES "Makefiles")
    set(BUNDLE_CMAKE_BUILD_COMMAND "$(MAKE)")
    set(BUNDLE_CMAKE_INSTALL_COMMAND "$(MAKE)" install)
else()
    # The generators used by the Windows bundle are multi-config: the build
    # configuration is selected at build time, and the projects wrapped by
    # the external recipes fall back to the Debug configuration when none
    # is passed, while the digiKam application itself is built as
    # RelWithDebInfo: the plugins then link against the debug Qt libraries
    # and digiKam rejects them at load time. Pass the configuration used by
    # the bundle explicitly.
    set(BUNDLE_CMAKE_BUILD_COMMAND ${CMAKE_COMMAND} --build . --config RelWithDebInfo)
    set(BUNDLE_CMAKE_INSTALL_COMMAND ${CMAKE_COMMAND} --build . --config RelWithDebInfo --target install)
endif()
