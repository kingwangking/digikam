# Rules to build 3rd-party libraries for digiKam bundles.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

# Lower minimal version of cmake required by the host. Ubuntu 22.04 ships
# CMake 3.22, and a recent CMake is built and installed by ext_cmake:
# asking for less than 3.10 is deprecated by the newer CMake releases.
cmake_minimum_required(VERSION 3.16)

project(digikam-bundles)

if(POLICY CMP0135)

    cmake_policy(SET CMP0135 OLD)

endif()

function(JoinListAsString VALUES GLUE OUTPUT)
    string(REPLACE ";" "${GLUE}" _TMP_STR "${VALUES}")
    set(${OUTPUT} "${_TMP_STR}" PARENT_SCOPE)
endfunction()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "Compiling in the source directory is not supported. Use for example 'mkdir build; cd build; cmake ..'.")
endif()

# Tools must be obtained to work with:
include (ExternalProject)
include(cmake/RecipeBuildCommands.cmake)

# allow specification of a directory with pre-downloaded
# requirements
if(NOT IS_DIRECTORY ${EXTERNALS_DOWNLOAD_DIR})
    message(FATAL_ERROR "No externals download dir set. Use -DEXTERNALS_DOWNLOAD_DIR")
endif()

if(NOT IS_DIRECTORY ${INSTALL_ROOT})
    message(FATAL_ERROR "No install dir set. Use -DINSTALL_ROOT")
endif()

set(TOP_INST_DIR ${INSTALL_ROOT})
set(EXTPREFIX "${TOP_INST_DIR}")
set(CMAKE_PREFIX_PATH "${EXTPREFIX}")

# Optional DESTDIR staging root: when the bundle scripts install all the
# components below a staging root with the standard DESTDIR mechanism
# (see DK_STAGING in project/bundles/appimage/config.sh), the files are
# physically installed below ${STAGED_PREFIX} while they still record
# ${TOP_INST_DIR} paths internally. Absolute paths passed to compilers,
# linkers, tools, and find_package() roots must point to the physical staged
# location, hence this variable to use in the recipes below.

if(DEFINED ENV{DESTDIR} AND NOT "$ENV{DESTDIR}" STREQUAL "")
    set(STAGED_PREFIX "$ENV{DESTDIR}${TOP_INST_DIR}")
else()
    set(STAGED_PREFIX "${TOP_INST_DIR}")
endif()

message(STATUS "Install prefix        : ${TOP_INST_DIR}")
message(STATUS "Physical install root : ${STAGED_PREFIX}")

message(STATUS "CMAKE_GENERATOR: ${CMAKE_GENERATOR}")
message(STATUS "CMAKE_CL_64:     ${CMAKE_CL_64}")

set(GLOBAL_BUILD_TYPE RelWithDebInfo)
set(GLOBAL_PROFILE ${GLOBAL_PROFILE} -DBUILD_TESTING=false)
set(PATCH_COMMAND patch)

if(NOT DEFINED QT6_SERIES OR "${QT6_SERIES}" STREQUAL "")
    set(QT6_SERIES "6.11")
endif()


# this list must be dependency-ordered

add_subdirectory(ext_cmake)
add_subdirectory(ext_jpeg)
add_subdirectory(ext_jasper)
add_subdirectory(ext_png)
add_subdirectory(ext_tiff)
add_subdirectory(ext_heif)
add_subdirectory(ext_libgphoto2)
add_subdirectory(ext_libde265)
add_subdirectory(ext_libaom)
add_subdirectory(ext_libavif)
add_subdirectory(ext_libicu)
add_subdirectory(ext_libjxl)
add_subdirectory(ext_sane)
add_subdirectory(ext_exiv2)
add_subdirectory(ext_boost)
add_subdirectory(ext_opencv)
add_subdirectory(ext_openssl)
add_subdirectory(ext_lensfun)
add_subdirectory(ext_llamacpp)
add_subdirectory(ext_fcitx-qt)
add_subdirectory(ext_ffmpeg)
add_subdirectory(ext_imagemagick)
add_subdirectory(ext_wayland)
add_subdirectory(ext_wayland_protocols)
add_subdirectory(ext_qt6)
add_subdirectory(ext_qt6webengine)
add_subdirectory(ext_kf6)
add_subdirectory(ext_mosaicwall)
add_subdirectory(ext_flowview)
add_subdirectory(ext_gmicqt)
