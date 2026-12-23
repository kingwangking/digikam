#! /bin/bash

# Script to build a bundle VCPKG installation with all digiKam low level dependencies in a dedicated directory.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

# Halt and catch errors
set -eE
trap 'PREVIOUS_COMMAND=$THIS_COMMAND; THIS_COMMAND=$BASH_COMMAND' DEBUG
trap 'echo "FAILED COMMAND: $PREVIOUS_COMMAND"' ERR

#################################################################################################
# Manage script traces to log file

mkdir -p ./logs
exec > >(tee ./logs/build-vcpkg.full.log) 2>&1

#################################################################################################

echo "01-build-vcpkg.sh : build a bundle VCPKG install with digiKam dependencies."
echo "---------------------------------------------------------------------------"

#################################################################################################
# Pre-processing checks

. ./config.sh
. ./common.sh
StartScript
ChecksCPUCores
RegisterRemoteServers

#################################################################################################

# Paths rules
ORIG_PATH="$PATH"
ORIG_WD="`pwd`"

###############################################################################################
# Check if a previous bundle already exist

CONTINUE_INSTALL=0

if [ -d "$VCPKG_DIR" ] ; then

    read -p "$VCPKG_DIR already exist. Do you want to remove it or to continue an aborted previous installation ? [(r)emove/(c)ontinue/(s)top] " answer

    if echo "$answer" | grep -iq "^r" ;then

        echo "---------- Removing existing $VCPKG_BUILDROOT"
        rm -rf "$VCPKG_DIR"

    elif echo "$answer" | grep -iq "^c" ;then

        echo "---------- Continue aborted previous installation in $VCPKG_DIR"
        CONTINUE_INSTALL=1

    else

        echo "---------- Aborting..."
        exit;

    fi

fi

if [[ $CONTINUE_INSTALL == 0 ]]; then

    #################################################################################################
    # Checkout latest VCPKG from github

    git clone https://github.com/Microsoft/vcpkg.git $VCPKG_DIR

    $VCPKG_DIR/bootstrap-vcpkg.bat

fi

#################################################################################################
# Update VCPKG port files

cd $VCPKG_DIR

git pull
$VCPKG_DIR/vcpkg update

#################################################################################################
# Dependencies build and installation

# Group the VCPKG ports in three installable sets, and let the user select
# which ones to install. Rebuilding all the groups takes hours, and a session
# typically only needs to refresh one of them, typically the upstream or the
# downstream libraries while the Qt tool-kit stays installed.

PKGS_UPSTREAM=(
    "libjpeg-turbo[jpeg8]"
    "angle"
    "mesa"
    "openssl"
    "pthreads"
    "gettext"
    "icu"
    "libpng"
    "tiff"
    "libmysql"
    "jasper"
    "libde265"
    "libjxl"
    "aom"
    "libavif[aom]"
    "libheif"
    "freeglut"
    "brotli"
    "liblzma"
    "zlib"
    "zstd"
    "bzip2"
    "ffmpeg[ffmpeg,all-nonfree]"
)

PKGS_QT=(
    "qtbase[sql-mysql]"
    # qml: QtMultimedia QML module (VideoOutput), not a default feature.
    "qtmultimedia[ffmpeg,qml]"
    "qtnetworkauth"
    "qttranslations"
    "qtimageformats"
    "qttools"
    "qtsvg"
    "qtscxml"
    "qtspeech"
    "qtwebchannel"
    "qtpositioning"
    "qtwebengine"
    "qt5compat"
)

PKGS_DOWNSTREAM=(
    "opencv4[opencl,dnn,openmp,thread]"
    "boost-graph"
    "boost-uuid"
    "lcms"
    "eigen3"
    "expat"
    "libxml2"
    "libxslt"
    "libical"
    "fftw3"
    "openexr"
    "gperf"
    "libsnoretoast"
    "hunspell"
    "openal-soft"
    "curl"
    "glib --recurse"
)

echo -e "---------- VCPKG packages groups available:"
echo -e "  1 : upstream low-level libraries (${#PKGS_UPSTREAM[@]} ports)"
echo -e "  2 : Qt tool-kit (${#PKGS_QT[@]} ports)"
echo -e "  3 : downstream digiKam dependencies (${#PKGS_DOWNSTREAM[@]} ports)"

read -p "Which groups do you want to install ? [(a)ll/1/2/3 or a list like '1,3'] " answer

if echo "$answer" | grep -iq "^a" || [ -z "$answer" ] ; then

    GROUPS="1 2 3"

else

    GROUPS=$(echo "$answer" | tr ',' ' ')

fi

for GROUP in $GROUPS ; do

    case $GROUP in

        1)  echo -e "\n---------- Installing upstream low-level libraries"
            PORT_LIST=("${PKGS_UPSTREAM[@]}")
            ;;

        2)  echo -e "\n---------- Installing Qt tool-kit"
            PORT_LIST=("${PKGS_QT[@]}")
            ;;

        3)  echo -e "\n---------- Installing downstream digiKam dependencies"
            PORT_LIST=("${PKGS_DOWNSTREAM[@]}")
            ;;

        *)  echo "Unknown group '$GROUP', skipping."
            continue
            ;;

    esac

    for PORT in "${PORT_LIST[@]}" ; do

        $VCPKG_DIR/vcpkg "${VCPKG_COMMON_OPTIONS[@]}" install $PORT

    done

done

echo -e "\n"

cd $ORIG_WD
cp -f ../../scripts/create_manifest.sh $VCPKG_DIR
cd $VCPKG_DIR
$VCPKG_DIR/create_manifest.sh $VCPKG_DIR vcpkg
cp $VCPKG_DIR/vcpkg_manifest.txt $ORIG_WD/data/

export PATH=$ORIG_PATH

TerminateScript
