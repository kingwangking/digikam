#
# SPDX-FileCopyrightText: 2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

APPLY_COMMON_POLICIES()

include(MacroDPlugins)

include_directories($<TARGET_PROPERTY:Qt6::Widgets,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::Xml,INTERFACE_INCLUDE_DIRECTORIES>

                    $<TARGET_PROPERTY:KF6::I18n,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:KF6::ConfigCore,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:KF6::XmlGui,INTERFACE_INCLUDE_DIRECTORIES>
)

set(libodpexport_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/odpzipwriter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/odpwriter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/odpexportsettings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/odpexportdialog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/odpexportdialog_settings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/odpexportdialog_views.cpp
)

# For Unit-tests and plugin

add_library(odpexportbackend STATIC ${libodpexport_SRCS})

target_link_libraries(odpexportbackend
                      PRIVATE
                      digikamcore
)

# ----------------------------------------------------------------------

set(odpexportplugin_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/odpexportplugin.cpp
)

DIGIKAM_ADD_GENERIC_PLUGIN(NAME    OdpExport
                           SOURCES ${odpexportplugin_SRCS}
                           DEPENDS odpexportbackend
)
