# Script to build AVIF library for digiKam bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

set(PREFIX_libavif "${EXTPREFIX}")

# NOTE: libavif 1.x expects the AVIF_CODEC_* options to be set to one of
# OFF / LOCAL / SYSTEM (see the set_codec_option() function in its CMakeLists.txt).
# The legacy boolean AVIF_CODEC_AOM=ON silently enables no codec at all, which
# is how the aom AV1 decoder ended up missing from the AppImage bundle in the
# past (see bug 530388). Use the aom library previously staged by ext_libaom.

set(AVIF_Conf -DBUILD_SHARED_LIBS=ON
              -DAVIF_ENABLE_WERROR=OFF
              -DAVIF_CODEC_AOM=SYSTEM
              -DAVIF_CODEC_AOM_DECODE=ON
              -DAVIF_CODEC_AOM_ENCODE=ON
              -DAVIF_LIBYUV=LOCAL
              -DAVIF_CODEC_DAV1D=OFF
              -DAVIF_CODEC_LIBGAV1=OFF
              -DAVIF_CODEC_RAV1E=OFF
              -DAVIF_CODEC_SVT=OFF
              -DAVIF_ENABLE_COVERAGE=OFF
              -DAVIF_BUILD_APPS=OFF
              -DAVIF_BUILD_EXAMPLES=OFF
              -DAVIF_BUILD_TESTS=OFF
)

JoinListAsString("${AVIF_Conf}" " " BASH_OPTIONS_AVIF)

if(APPLE)

    ExternalProject_Add(ext_libavif

        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}

        GIT_REPOSITORY https://github.com/AOMediaCodec/libavif.git
        GIT_TAG v1.4.2

        CONFIGURE_COMMAND cp -f ${CMAKE_CURRENT_SOURCE_DIR}/../../../../bootstrap.${DK_APPLE_PACKAGE_MANAGER} <SOURCE_DIR>/. &&
                          <SOURCE_DIR>/bootstrap.${DK_APPLE_PACKAGE_MANAGER} ${PREFIX_libavif} RelWithDebInfo ${ARCH_TARGET} ${BASH_OPTIONS_AVIF}

        BUILD_COMMAND cd <SOURCE_DIR>/build && ${BUNDLE_CMAKE_BUILD_COMMAND}

        INSTALL_COMMAND cd <SOURCE_DIR>/build && ${BUNDLE_CMAKE_INSTALL_COMMAND}

        BUILD_IN_SOURCE 1

        UPDATE_COMMAND ""
        ALWAYS 0
    )

else() # Linux and Windows

    ExternalProject_Add(ext_libavif

        DOWNLOAD_DIR ${EXTERNALS_DOWNLOAD_DIR}

        GIT_REPOSITORY https://github.com/AOMediaCodec/libavif.git
        GIT_TAG v1.4.2

        # The AV1 codecs are silently disabled by libavif when they are not
        # found at configure time, and the bundle carried a codec-less library
        # for years because of that (bug #530388): give the inner build access
        # to the previously built ext_libaom in the shared prefix.

        CMAKE_ARGS -DCMAKE_INSTALL_PREFIX=${PREFIX_libavif}
                   -DCMAKE_PREFIX_PATH=${EXTPREFIX}
                   -DPKG_CONFIG_USE_CMAKE_PREFIX_PATH=ON
                   -DCMAKE_BUILD_TYPE=${GLOBAL_BUILD_TYPE}
                   ${AVIF_Conf}
                   ${GLOBAL_PROFILE}

        BUILD_IN_SOURCE 1

        UPDATE_COMMAND ""
        ALWAYS 0
    )

    # Fail the bundle build instead of shipping a library that cannot decode
    # any AV1 image: the shared aom decoder must be a dependency of libavif.
    #
    # NOTE: the shared library lives below the physical staged install root
    # (see STAGED_PREFIX in the top-level CMakeLists.txt) and inside the
    # multi-arch library sub-directory on Linux, not below the plain /usr/lib
    # install prefix: the previous hardcoded path never matched any file, and
    # the check always failed once reached.

    if(CMAKE_LIBRARY_ARCHITECTURE)
        set(LIBAVIF_LIBDIR "lib/${CMAKE_LIBRARY_ARCHITECTURE}")
    else()
        set(LIBAVIF_LIBDIR "lib")
    endif()

    if(UNIX)

        ExternalProject_Add_Step(ext_libavif codeccheck

            COMMAND sh -c "ldd ${STAGED_PREFIX}/${LIBAVIF_LIBDIR}/libavif.so.* | grep -q libaom || (echo 'ERROR: libavif was built without the aom AV1 decoder, see bug #530388' && exit 1)"

            DEPENDEES install
            ALWAYS 1
        )

    endif()

endif()
