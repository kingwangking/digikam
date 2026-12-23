#
# SPDX-FileCopyrightText: 2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

APPLY_COMMON_POLICIES()

include(MacroDPlugins)

include_directories($<TARGET_PROPERTY:Qt6::Widgets,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::Core,INTERFACE_INCLUDE_DIRECTORIES>

                    $<TARGET_PROPERTY:Qt6::Multimedia,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::MultimediaWidgets,INTERFACE_INCLUDE_DIRECTORIES>

                    $<TARGET_PROPERTY:KF6::I18n,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:KF6::ConfigCore,INTERFACE_INCLUDE_DIRECTORIES>
)

set(videoeditorplugin_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/videoeditorplugin.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/videoeditordlg.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/videoeditorplayer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/videoeditortimeline.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/videoeditortask.cpp
)

DIGIKAM_ADD_GENERIC_PLUGIN(NAME    VideoEditor
                           SOURCES ${videoeditorplugin_SRCS}
                           DEPENDS Qt6::Multimedia
                                   Qt6::MultimediaWidgets
                                   ${MEDIAPLAYER_LIBRARIES}
)
