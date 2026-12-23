#
# SPDX-FileCopyrightText: 2010-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# Redistribution and use is allowed according to the terms of the BSD license.
# For details see the accompanying COPYING-CMAKE-SCRIPTS file.

APPLY_COMMON_POLICIES()

include(MacroDPlugins)

include_directories($<TARGET_PROPERTY:Qt6::NetworkAuth,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::Widgets,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::Core,INTERFACE_INCLUDE_DIRECTORIES>

                    $<TARGET_PROPERTY:KF6::ConfigCore,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:KF6::I18n,INTERFACE_INCLUDE_DIRECTORIES>
)

set(facebookplugin_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/fbmpform.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/fbnewalbumdlg.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/fbplugin.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/fbtalker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/fbwidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/fbwindow.cpp
)

DIGIKAM_ADD_GENERIC_PLUGIN(NAME    FaceBook
                           SOURCES ${facebookplugin_SRCS}
)
