# Script to build ffmpeg libraries for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

# NOTE: see build rules and tips at:
#       https://github.com/pyke369/sffmpeg/blob/master/CMakeLists.txt
#       https://www.linuxfromscratch.org/blfs/view/svn/multimedia/ffmpeg.html
#       https://trac.ffmpeg.org/wiki/CompilationGuide/Ubuntu
#

set(PREFIX_ext_ffmpeg "${EXTPREFIX}")

# NOTE: the staged .pc files record the /usr install prefix, and pkg-config
# strips the -I/-L flags pointing to the compiler and linker default
# directories from its output, so the dependencies previously installed
# below the DESTDIR staging root (see STAGED_PREFIX in the top-level
# CMakeLists.txt) are invisible to the ffmpeg configure checks: aom is found
# as a module, but the headers and libraries it points to cannot be compiled
# or linked. Pass the staged include and library directories explicitly: in
# legacy mode these are the compiler default paths and change nothing.

if(CMAKE_LIBRARY_ARCHITECTURE)
    set(FFMPEG_LIBDIR "lib/${CMAKE_LIBRARY_ARCHITECTURE}")
else()
    set(FFMPEG_LIBDIR "lib")
endif()

set(FFmpeg_Conf --prefix=${PREFIX_ext_ffmpeg}
                --extra-libs=-lstdc++
                --extra-cflags=-I${STAGED_PREFIX}/include
                --extra-ldflags=-L${STAGED_PREFIX}/${FFMPEG_LIBDIR}
                --disable-doc
                --disable-debug
                --disable-programs
                --disable-outdevs
                --enable-shared
                --enable-gpl
                --enable-version3
                --enable-nonfree
                --enable-runtime-cpudetect
                --enable-libopencore-amrnb
                --enable-libopencore-amrwb
                --enable-libfdk-aac
                --enable-libmp3lame
                --enable-libspeex
                --enable-libtheora
                --enable-libvorbis
                --enable-libx264
                --enable-libx265
                --enable-libaom
                --enable-libxvid
                --enable-libvpx
                --enable-libopus
                --enable-librtmp
                --enable-libfreetype
                --enable-libass
)

ExternalProject_Add(ext_ffmpeg
    DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}
    URL https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz
    URL_MD5 2fcd80b8786b144de3952e57209a3a0d

    CONFIGURE_COMMAND <SOURCE_DIR>/configure ${FFmpeg_Conf}
    UPDATE_COMMAND ""
    ALWAYS 0
)
