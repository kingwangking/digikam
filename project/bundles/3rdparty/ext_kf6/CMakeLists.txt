# Script to build KF5 Frameworks.
#
# Copyright (c) 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# Redistribution and use is allowed according to the terms of the BSD license.
# For details see the accompanying COPYING-CMAKE-SCRIPTS file.
#

set(EXTPREFIX_frameworks "${EXTPREFIX}")

function(InstallKF6Component
         name
         version
         argoptions
         patch)

        if((${name} STREQUAL "libksane") OR (${name} STREQUAL "ksanecore"))

            # The scanner core interface and its widgets library are built from
            # the forks of the maintainer, while their merge requests are
            # pending: the scanner core interface carries the native scanner
            # backends of the platforms, and its widgets library is free of the
            # TWAIN experiment of the Windows platforms.

            set(giturl "https://invent.kde.org/cgilles/${name}.git")
        elseif(${name} STREQUAL "qca")
            set(giturl "https://invent.kde.org/libraries/${name}.git")
        elseif(${name} STREQUAL "phonon")
            set(giturl "https://invent.kde.org/libraries/${name}.git")
        elseif(${name} STREQUAL "plasma-wayland-protocols")
            set(giturl "https://invent.kde.org/libraries/${name}.git")
        elseif(${name} STREQUAL "breeze")
            set(giturl "https://invent.kde.org/plasma/${name}.git")
        else()
            set(giturl "https://invent.kde.org/frameworks/${name}.git")
        endif()

        message(STATUS "--------------------------------")
        message(STATUS "KDE component    : ${name}")
        message(STATUS "Component version: ${version}")
        message(STATUS "Component Git Url: ${giturl}")
        message(STATUS "Configure options: ${argoptions}")
        message(STATUS "Patch to apply   : ${patch}")

        if(APPLE)

            if(NOT "${patch}" STREQUAL "")
                set(patch "${PATCH_COMMAND};-p1;-i;${CMAKE_CURRENT_SOURCE_DIR}/${patch};&&")
            endif()

            ExternalProject_Add(ext_${name}
                                DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
                                GIT_REPOSITORY ${giturl}
                                GIT_TAG ${version}

                                PATCH_COMMAND ${patch}
                                            cp ${CMAKE_CURRENT_SOURCE_DIR}/../../${DK_APPLE_PACKAGE_MANAGER}/fixbundledatapath.sh <SOURCE_DIR>/. &&
                                            <SOURCE_DIR>/fixbundledatapath.sh

                                INSTALL_DIR ${EXTPREFIX_frameworks}
                                CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${EXTPREFIX_frameworks}
                                        -DCMAKE_BUILD_TYPE=${GLOBAL_BUILD_TYPE}
                                        -DCMAKE_CXX_STANDARD=20
                                        -DCMAKE_CXX_STANDARD_REQUIRED=ON
                                        ${GLOBAL_PROFILE}
                                        -DCMAKE_SYSTEM_PREFIX_PATH=${EXTPREFIX}
                                        -DBUILD_TESTING=OFF
                                        "${argoptions}"
                                        -Wno-dev
                                UPDATE_COMMAND ""
                                ALWAYS 0
            )

        else()

            if(NOT "${patch}" STREQUAL "")
                set(patch "${PATCH_COMMAND};-p1;-i;${CMAKE_CURRENT_SOURCE_DIR}/${patch}")
            endif()

            ExternalProject_Add(ext_${name}
                                DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
                                GIT_REPOSITORY ${giturl}
                                GIT_TAG ${version}

                                PATCH_COMMAND ${patch}

                                INSTALL_DIR ${EXTPREFIX_frameworks}

                                # The Clang release of the build host predates the
                                # C++20 constructs that the Qt release used by the
                                # framework components relies on, and the components
                                # inherit the Clang compiler from the environment of
                                # the superbuild. Build the framework components with
                                # the newer GCC series installed on the build host,
                                # like the recipes of the input method components do.

                                CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${EXTPREFIX_frameworks}
                                        -DCMAKE_C_COMPILER=gcc-14
                                        -DCMAKE_CXX_COMPILER=g++-14
                                        -DCMAKE_BUILD_TYPE=${GLOBAL_BUILD_TYPE}
                                        -DCMAKE_CXX_STANDARD=20
                                        -DCMAKE_CXX_STANDARD_REQUIRED=ON
                                        ${GLOBAL_PROFILE}
                                        -DCMAKE_SYSTEM_PREFIX_PATH=${EXTPREFIX}
                                        -DBUILD_TESTING=OFF
                                        "${argoptions}"
                                        -Wno-dev
                                UPDATE_COMMAND ""
                                ALWAYS 0
            )

        endif()

endfunction()

if(MSVC)        # Windows

    # The breeze icon generation needs a Python3 interpreter with the lxml
    # module, like under macOS (see below). The interpreter detected by the
    # breeze-icons configure is the vcpkg python3, which does not provide
    # lxml. A host interpreter providing lxml can be enforced with
    # -DBREEZE_ICONS_PYTHON3_EXECUTABLE=<path> at the 3rdparty superbuild
    # configure (set DK_BREEZE_PYTHON3 in project/bundles/vcpkg/config.sh):
    # the versioned Python3 and the unversioned Python modules are both
    # pinned, and the generation is enabled only when the lxml import check
    # passes. See bug 529850: an incomplete breeze-icons.rcc gives missing
    # icon names at run-time, and the legacy colored PNG icons from the
    # hicolor fallback theme are rendered instead of the monochrome Breeze
    # ones. Without the interpreter, the bundle falls back to the
    # pre-compiled breeze-icons.rcc committed in project/bundles/common/
    # (built under Linux), which must be refreshed manually at each KF bump.

    set(BREEZE_ICONS_PYTHON3_EXECUTABLE "" CACHE FILEPATH "Python3 interpreter with the lxml module for the breeze icon generation")

    if(BREEZE_ICONS_PYTHON3_EXECUTABLE AND EXISTS ${BREEZE_ICONS_PYTHON3_EXECUTABLE})

        execute_process(COMMAND ${BREEZE_ICONS_PYTHON3_EXECUTABLE} -c "import lxml"
                        RESULT_VARIABLE BREEZE_ICONS_LXML_RESULT
                        OUTPUT_QUIET
                        ERROR_QUIET)

        if(BREEZE_ICONS_LXML_RESULT EQUAL 0)
            message(STATUS "Breeze icon generation enabled with ${BREEZE_ICONS_PYTHON3_EXECUTABLE}")
            set(BreezeIconsOptions -DBINARY_ICONS_RESOURCE=ON
                                   -DWITH_ICON_GENERATION=ON
                                   -DPython3_EXECUTABLE=${BREEZE_ICONS_PYTHON3_EXECUTABLE}
                                   -DPython_EXECUTABLE=${BREEZE_ICONS_PYTHON3_EXECUTABLE})
        else()
            message(WARNING "The interpreter ${BREEZE_ICONS_PYTHON3_EXECUTABLE} cannot import the lxml module: run 'python -m pip install lxml' on the build host. The breeze icon generation is disabled.")
            set(BreezeIconsOptions -DBINARY_ICONS_RESOURCE=OFF -DSKIP_INSTALL_ICONS=OFF -DWITH_ICON_GENERATION=OFF)
        endif()

    else()

        if(BREEZE_ICONS_PYTHON3_EXECUTABLE AND NOT EXISTS ${BREEZE_ICONS_PYTHON3_EXECUTABLE})
            message(WARNING "The BREEZE_ICONS_PYTHON3_EXECUTABLE interpreter does not exist: the breeze icon generation is disabled.")
        endif()

        set(BreezeIconsOptions -DBINARY_ICONS_RESOURCE=OFF -DSKIP_INSTALL_ICONS=OFF -DWITH_ICON_GENERATION=OFF)

    endif()

elseif(APPLE)   # macOS

    # The breeze icon generation needs a Python3 interpreter with the lxml
    # module, which the macOS system python3 does not provide. The bundle
    # Macports prefix installs python313 + py313-lxml (see 01-build-macports.sh),
    # and the interpreter is enforced explicitly in the breeze-icons configure:
    # an ExternalProject configure does not inherit the interpreter detected
    # by this superbuild. breeze-icons checks the lxml module with the
    # versioned Python3 module but runs the icon generation scripts with the
    # interpreter of the UNVERSIONED Python module: pin both interpreters,
    # else the scripts run with the Xcode system python3, which has no lxml.
    # See bug 529850: an incomplete breeze-icons.rcc gives
    # missing icon names at run-time, and the legacy colored PNG icons from the
    # hicolor fallback theme are rendered instead of the monochrome Breeze ones.

    set(BREEZE_ICONS_PYTHON3_EXECUTABLE ${EXTPREFIX}/bin/python3.13)

    if(EXISTS ${BREEZE_ICONS_PYTHON3_EXECUTABLE})

        execute_process(COMMAND ${BREEZE_ICONS_PYTHON3_EXECUTABLE} -c "import lxml"
                        RESULT_VARIABLE BREEZE_ICONS_LXML_RESULT
                        OUTPUT_QUIET
                        ERROR_QUIET)

        if(BREEZE_ICONS_LXML_RESULT EQUAL 0)
            message(STATUS "Breeze icon generation enabled with ${BREEZE_ICONS_PYTHON3_EXECUTABLE}")
            set(BreezeIconsOptions -DBINARY_ICONS_RESOURCE=ON
                                   -DWITH_ICON_GENERATION=ON
                                   -DPython3_EXECUTABLE=${BREEZE_ICONS_PYTHON3_EXECUTABLE}
                                   -DPython_EXECUTABLE=${BREEZE_ICONS_PYTHON3_EXECUTABLE})
        else()
            message(WARNING "The python313 interpreter from the bundle prefix cannot import the lxml module: check the py313-lxml port installation. The breeze icon generation is disabled.")
            set(BreezeIconsOptions -DBINARY_ICONS_RESOURCE=ON -DWITH_ICON_GENERATION=OFF)
        endif()

    else()

        message(WARNING "No python3.13 interpreter in the bundle prefix: install the python313 + py313-lxml Macports ports. The breeze icon generation is disabled.")
        set(BreezeIconsOptions -DBINARY_ICONS_RESOURCE=ON -DWITH_ICON_GENERATION=OFF)

    endif()

else()          # Linux

    # All is suitable here.

    set(BreezeIconsOptions -DBINARY_ICONS_RESOURCE=ON)

endif()

if(UNIX AND NOT APPLE)
    set(KWindowSystemWaylandOptions "-DKWINDOWSYSTEM_WAYLAND=ON")
    set(KGuiAddonsWaylandOptions    "-DWITH_WAYLAND=ON")
else()
    set(KWindowSystemWaylandOptions "-DKWINDOWSYSTEM_WAYLAND=OFF")
    set(KGuiAddonsWaylandOptions    "-DWITH_WAYLAND=OFF")
endif()

set(MarbleQtOnlyOptions -DWITH_DESIGNER_PLUGIN=OFF -DBUILD_MARBLE_TESTS=OFF -DBUILD_MARBLE_TOOLS=OFF -DBUILD_MARBLE_EXAMPLES=OFF -DBUILD_MARBLE_APPS=OFF -DBUILD_WITH_DBUS=OFF -DQTONLY=ON -DBUILD_TESTING=OFF)
set(BreezeOptions -DBUILD_QT6=ON -DBUILD_QT5=OFF -DWITH_DECORATIONS=OFF -DWITH_WALLPAPERS=OFF -DBUILD_TESTING=OFF -DBUILD_WITH_QTQUICK=OFF)

set(Qt6CommonOptions -DQT_MAJOR_VERSION=6 -DBUILD_WITH_QT6=ON -DBUILD_PYTHON_BINDINGS=OFF)

InstallKF6Component(extra-cmake-modules      ${KDE_VERSION}     "${Qt6CommonOptions};-DBUILD_DOC=OFF"                                                       "")

if(UNIX AND NOT APPLE)
    InstallKF6Component(plasma-wayland-protocols v1.20.0            "${Qt6CommonOptions}"                                                                       "wayland-proto-ecm-version.patch")
endif()

InstallKF6Component(kconfig                  ${KDE_VERSION}     "${Qt6CommonOptions};-DKCONFIG_USE_QML=OFF"                                                 "")
InstallKF6Component(breeze-icons             ${KDE_VERSION}     "${Qt6CommonOptions};${BreezeIconsOptions}"                                                 "breeze-icons-dropsvg.patch")
InstallKF6Component(solid                    ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "solid-iokit-fixes.patch")
InstallKF6Component(kcoreaddons              ${KDE_VERSION}     "${Qt6CommonOptions};-DKCOREADDONS_USE_QML=OFF"                                             "kcoreaddons-add-span-include.patch")
InstallKF6Component(threadweaver             ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kwindowsystem            ${KDE_VERSION}     "${Qt6CommonOptions};${KWindowSystemWaylandOptions}"                                        "")
InstallKF6Component(karchive                 ${KDE_VERSION}     "${Qt6CommonOptions};-DWITH_LIBZSTD=OFF;-DWITH_BZIP2=OFF"                                   "")
InstallKF6Component(kdbusaddons              ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(ki18n                    ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "ki18n-disable-isocodes.patch")
InstallKF6Component(kcrash                   ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kcodecs                  ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "kcodecs-format-compat.patch")
InstallKF6Component(kauth                    ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kguiaddons               ${KDE_VERSION}     "${Qt6CommonOptions};${KGuiAddonsWaylandOptions}"                                           "")
InstallKF6Component(kwidgetsaddons           ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kitemviews               ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kcompletion              ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kcolorscheme             ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kconfigwidgets           ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "kconfigwidgets-fix-pmr.patch")
InstallKF6Component(kiconthemes              ${KDE_VERSION}     "${Qt6CommonOptions};-DKICONTHEMES_USE_QTQUICK=OFF"                                         "")
InstallKF6Component(kservice                 ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "kservice-nocontext.patch")
InstallKF6Component(kglobalaccel             ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kcalendarcore            ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kxmlgui                  ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kbookmarks               ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kimageformats            ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(knotifyconfig            ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(knotifications           ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kjobwidgets              ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(sonnet                   ${KDE_VERSION}     "${Qt6CommonOptions};-DSONNET_USE_QML=OFF"                                                  "sonnet-hunspell-version.patch")
InstallKF6Component(ktextwidgets             ${KDE_VERSION}     "${Qt6CommonOptions};-DWITH_TEXT_TO_SPEECH=OFF"                                             "")
InstallKF6Component(kio                      ${KDE_VERSION}     "${Qt6CommonOptions};-DWITH_WAYLAND=OFF;KIOCORE_ONLY=ON"                                    "kio-bundle2.patch")
InstallKF6Component(kinit                    ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kdoctools                ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(phonon                   ${KDE_VERSION}     "${Qt6CommonOptions};-DPHONON_BUILD_QT5=OFF"                                                "")
InstallKF6Component(ksanecore                native-wia-backend          "${Qt6CommonOptions};-DQT_MAJOR_VERSION=6"                                                  "")
InstallKF6Component(libksane                 remove-twain-scanner-widget "${Qt6CommonOptions};-DQT_MAJOR_VERSION=6"                                                  "")
InstallKF6Component(kfilemetadata            ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(qca                      v2.3.10            "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kwallet                  ${KDE_VERSION}     "${Qt6CommonOptions};-DBUILD_KSECRETD=OFF;-DBUILD_KWALLETD=OFF;-DBUILD_KWALLET_QUERY=OFF"   "")
InstallKF6Component(kpackage                 ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(attica                   ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(knewstuff                ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(kitemmodels              ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "kitemmodels-drop-qml.patch")
InstallKF6Component(kparts                   ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(krunner                  ${KDE_VERSION}     "${Qt6CommonOptions}"                                                                       "")
InstallKF6Component(breeze                   ${KP_VERSION}      "${Qt6CommonOptions};${BreezeOptions}"                                                      "breeze-common-rules3.patch")
