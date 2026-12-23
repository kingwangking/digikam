#
# SPDX-FileCopyrightText: 2010-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
# SPDX-FileCopyrightText: 2015      by Veaceslav Munteanu, <veaceslav dot munteanu90 at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

APPLY_COMMON_POLICIES()

include_directories($<TARGET_PROPERTY:Qt6::Gui,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::Sql,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::Widgets,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:Qt6::Core,INTERFACE_INCLUDE_DIRECTORIES>

                    $<TARGET_PROPERTY:KF6::I18n,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:KF6::XmlGui,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:KF6::ConfigCore,INTERFACE_INCLUDE_DIRECTORIES>
                    $<TARGET_PROPERTY:KF6::Service,INTERFACE_INCLUDE_DIRECTORIES>
)

if(KF6KIO_FOUND)

    include_directories($<TARGET_PROPERTY:KF6::KIOWidgets,INTERFACE_INCLUDE_DIRECTORIES>)

endif()

if(Gphoto2_FOUND)

    include_directories(${GPHOTO2_INCLUDE_DIRS})

endif()

set(libimportuibackend_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/cameracontroller.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/cameracontroller_device.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/cameracontroller_execute.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/cameracontroller_failed.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/cameracontroller_commands.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/camerathumbsctrl.cpp
#   ${CMAKE_CURRENT_SOURCE_DIR}/backend/camerahistoryupdater.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/dkcamera.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/gphoto2/gpcamera.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/gphoto2/gpcamera_transfert.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/gphoto2/gpcamera_connect.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/gphoto2/gpcamera_setup.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/gphoto2/gpcamera_capture.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/gphoto2/gpcamera_listing.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/camiteminfo.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/backend/ums/umscamera.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/main/importsettings.cpp
)

if(APPLE)

    # MacOS native camera devices support with Apple ImageCaptureCore.
    # The framework is always available on MacOS, no detection is required.
    # The camera device detection and the native volume UUID lookup live
    # in core/libs/hardware.

    set(libimportuibackend_SRCS
        ${libimportuibackend_SRCS}
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/macos/capturecorecamera.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/macos/capturecorecamera_p_macos.mm
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/macos/capturecorecamera_p_macos_content.mm
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/macos/capturecorecamera_p_macos_requests.mm
    )

endif()

if(WIN32)

    # Windows native camera devices support with the Windows Portable
    # Devices API: the WPD interfaces are always available on Windows,
    # no detection is required. The camera device detection lives in
    # core/libs/hardware.

    set(libimportuibackend_SRCS
        ${libimportuibackend_SRCS}
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/windows/wpdcamera.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/windows/wpdcamera_p_win.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/windows/wpdcamera_p_win_listing.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/backend/windows/wpdcamera_p_win_transfer.cpp
    )

endif()

set(libimportui_SRCS
    ${CMAKE_CURRENT_SOURCE_DIR}/dialogs/camerafolderdialog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/dialogs/camerainfodialog.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/dialogs/capturedlg.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/dialogs/cameramessagebox.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/capturewidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/freespacewidget.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/renamecustomizer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/albumcustomizer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/advancedsettings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/scriptingsettings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/importfilter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/importfiltercombobox.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/importcontextmenu.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/models/importimagemodel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/models/importthumbnailmodel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/models/importfiltermodel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/models/camitemsortsettings.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/items/camerafolderitem.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/items/itemviewimportdelegate.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/items/importcategorydrawer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/items/importdelegate.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/items/importtooltipfiller.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/items/importoverlays.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/views/camerafolderview.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/cameranamehelper.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/freespacetooltip.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/importcategorizedview.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/importthumbnailbar.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/importpreviewview.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/importiconview.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/importiconview_p.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/importstackedview.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/views/importview.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_actions.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_controller.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_delete.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_download.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_log.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_postprocessing.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_selection.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_setup.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_upload.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/main/importui_view.cpp
)

if(JXL_FOUND)

    set(libimportui_SRCS
        ${libimportui_SRCS}
        ${CMAKE_CURRENT_SOURCE_DIR}/widgets/dngconvertsettings.cpp
    )

endif()

# Used by digikamgui
add_library(gui_importuibackend_obj OBJECT ${libimportuibackend_SRCS})

target_compile_definitions(gui_importuibackend_obj
                           PRIVATE
                           digikamgui_EXPORTS
)

# Used by digikamgui
add_library(gui_importui_obj OBJECT ${libimportui_SRCS})

target_compile_definitions(gui_importui_obj
                           PRIVATE
                           digikamgui_EXPORTS
)

install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/main/importui5.rc DESTINATION ${KDE_INSTALL_FULL_KXMLGUIDIR}/digikam)
