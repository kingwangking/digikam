#
# SPDX-FileCopyrightText: 2010-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

if(ENABLE_MEDIAPLAYER)

    # NOTE: For Qt6, QtMultimedia based on FFMpeg is only supported with Qt version >= 6.5.

    find_package(Qt6
                 OPTIONAL_COMPONENTS
                 Multimedia
                 MultimediaWidgets
                 Qml
                 Quick
                 QuickWidgets
    )

    include_directories($<TARGET_PROPERTY:Qt6::Multimedia,INTERFACE_INCLUDE_DIRECTORIES>
                        $<TARGET_PROPERTY:Qt6::MultimediaWidgets,INTERFACE_INCLUDE_DIRECTORIES>)


    if (Qt6Multimedia_VERSION VERSION_GREATER_EQUAL 6.5.0)

        message(STATUS "MediaPlayer type:     Qt6::Multimedia")

        # The player shows the video with a QML VideoOutput in a QQuickWidget,
        # rendered on the GPU. Without Qt Quick it falls back to the slower
        # QGraphicsVideoItem.

        if (Qt6Qml_FOUND AND Qt6Quick_FOUND AND Qt6QuickWidgets_FOUND)

            set(MEDIAPLAYER_QML_FOUND ON)

            include_directories($<TARGET_PROPERTY:Qt6::Qml,INTERFACE_INCLUDE_DIRECTORIES>
                                $<TARGET_PROPERTY:Qt6::Quick,INTERFACE_INCLUDE_DIRECTORIES>
                                $<TARGET_PROPERTY:Qt6::QuickWidgets,INTERFACE_INCLUDE_DIRECTORIES>)

            message(STATUS "MediaPlayer video:    QML VideoOutput")

        else()

            set(MEDIAPLAYER_QML_FOUND OFF)
            message(STATUS "MediaPlayer video:    QGraphicsVideoItem (Qt6::Qml, Qt6::Quick or Qt6::QuickWidgets not found)")

        endif()

    else()

        set(ENABLE_MEDIAPLAYER OFF)
        message(STATUS "MediaPlayer type:     None")

    endif()

endif()
