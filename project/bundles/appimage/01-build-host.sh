#!/bin/bash

# Script to build a Linux Host installation to compile an AppImage bundle of digiKam.
# This script must be run as sudo
#
# Select the stages to run instead of commenting out lines below: pass one or
# more stage names on the command line. Without argument, all the stages run,
# as before:
#
#   ./01-build-host.sh               # all the stages (default)
#   ./01-build-host.sh update        # install the host system dependencies
#   ./01-build-host.sh level1        # cmake, jasper, libde265, libjxl, libaom, libavif, ffmpeg
#   ./01-build-host.sh level2        # wayland, wayland-protocols
#   ./01-build-host.sh qt            # openssl, Qt6 (and QtWebEngine with the Qt 6.12 series)
#   ./01-build-host.sh level3        # imagemagick, opencv, heif
#
# Example: rebuild Qt only:
#
#   ./01-build-host.sh qt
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
exec > >(tee ./logs/build-host.full.log) 2>&1

#################################################################################################

echo "01-build-host.sh : build a Linux host installation to compile an AppImage bundle."
echo "---------------------------------------------------------------------------------"

#################################################################################################
# Pre-processing checks

. ./common.sh
. ./config.sh

STAGES="$*"

if [[ -z "$STAGES" ]] ; then
    STAGES="all"
fi

has_stage()
{
    if [[ "$STAGES" == "all" || "$STAGES" == *"$1"* ]] ; then
        return 0
    fi

    return 1
}

ChecksRunAsRoot
StartScript
ChecksCPUCores
ChecksPhyMemory
HostAdjustments
SetupStagingEnvironment
RegisterRemoteServers
ORIG_WD="`pwd`"

#################################################################################################

if has_stage update ; then

    . ./host_ubuntu.inc

fi

# Clean up previous openssl and libicu install.
# NOTE: the openssl-cmake wrapper built by ext_openssl bypasses the standard
# DESTDIR staging mechanism: its perl install scripts always write below the
# real /usr/local location of the host (lib64 on x86_64 Linux), so the clean
# up must target the host location, not the staging root.

rm -fr /usr/local/lib/libssl.a       || true
rm -fr /usr/local/lib/libcrypto.a    || true
rm -fr /usr/local/lib64/libssl.a     || true
rm -fr /usr/local/lib64/libcrypto.a  || true
rm -fr /usr/local/include/openssl    || true

rm -fr /usr/local/lib/libicu*.a      || true
rm -fr /usr/local/lib/icu            || true
rm -fr /usr/local/lib/pkgconfig/icu* || true
rm -fr /usr/local/include/unicode    || true

#################################################################################################

echo -e "---------- Prepare Linux host to Compile Extra Dependencies\n"

# Make sure we build from the /, parts of this script depends on that. We also need to run as root...
cd /

# Create the build dir for the 3rdparty deps
if [ ! -d $BUILDING_DIR ] ; then
    mkdir -p $BUILDING_DIR
fi

if [ ! -d $DOWNLOAD_DIR ] ; then
    mkdir -p $DOWNLOAD_DIR
fi

#################################################################################################

cd $BUILDING_DIR

if has_stage level1 ; then

    rm -rf $BUILDING_DIR/* || true

    # NOTE: QtWebEngine requires 4Gb of RAM by CPU core to compile in
    # parallel. Export the Qt job count before configuring the 3rdparty
    # project: the Qt recipes read it at configure time to limit the internal
    # Ninja parallelism (Ninja does not join the Make jobserver, and the -j
    # option passed to the external Make does not reach the internal Ninja
    # invocations).

    # The parallelism of the Qt and QtWebEngine builds follows the memory
    # first: a WebEngine translation unit takes about four gigabytes of
    # memory to compile. The memory bound is then capped by the number of
    # cores of the machine, so that a large memory does not oversubscribe
    # a small host. The previous extra half factor was sized for a smaller
    # machine and kept the builds on a fraction of the available cores.

    export QT_CORES=$((PHY_MEM / 4))

    if [ "$QT_CORES" -gt "$CPU_CORES" ] ; then
        export QT_CORES=$CPU_CORES
    fi

    echo "Qt ($DK_QT6_VERSION) will be compiled with $QT_CORES CPU cores."

    cmake $ORIG_WD/../3rdparty \
          -DCMAKE_INSTALL_PREFIX:PATH=/usr \
          -DINSTALL_ROOT=/usr \
          -DENABLE_QTVERSION=$DK_QTVERSION \
          -DQT6_SERIES=$DK_QT6_VERSION \
          -DEXTERNALS_DOWNLOAD_DIR=$DOWNLOAD_DIR \
          -DKA_VERSION=$DK_KA_VERSION \
          -DKP_VERSION=$DK_KP_VERSION \
          -DKDE_VERSION=$DK_KDE_VERSION \
          -DENABLE_QTVERSION=$DK_QTVERSION

    # Install new cmake recent version and shared lib

    cmake --build . --config RelWithDebInfo --target ext_cmake           -- -j$CPU_CORES

    # The superbuild was configured with the cmake of the environment, which
    # can be an old system release when the staging root is empty: the
    # remaining projects inherit that cmake for their configuration steps,
    # and a recipe with a recent requirement dies on the old release. The
    # cmake project built above just installed a recent release below the
    # staging root. Configure the superbuild again with it, so that every
    # remaining project configures with the recent release, whatever the
    # state of the staging root was when this stage started. The staging
    # root of the environment stays required below, as the derivation of the
    # staged prefix in the project reads it at configuration time.

    DESTDIR=$DK_STAGING $DK_STAGED_USR/bin/cmake . > /dev/null

    cmake --build . --config RelWithDebInfo --target ext_jasper          -- -j$CPU_CORES
    cmake --build . --config RelWithDebInfo --target ext_libde265        -- -j$CPU_CORES
    cmake --build . --config RelWithDebInfo --target ext_libjxl          -- -j$CPU_CORES
    cmake --build . --config RelWithDebInfo --target ext_libaom          -- -j$CPU_CORES
    cmake --build . --config RelWithDebInfo --target ext_libavif         -- -j$CPU_CORES
    cmake --build . --config RelWithDebInfo --target ext_ffmpeg          -- -j$CPU_CORES

fi

# Always export the Qt job count, also when the level1 stage is not run: the
# level2 configure below reads it too.

# Same bound as above: memory first, capped by the number of cores.

export QT_CORES=$((PHY_MEM / 4))

if [ "$QT_CORES" -gt "$CPU_CORES" ] ; then
    export QT_CORES=$CPU_CORES
fi

echo "Qt ($DK_QT6_VERSION) will be compiled with $QT_CORES CPU cores."

#################################################################################################

cd $BUILDING_DIR

if has_stage level2 ; then

    # Low level libraries and Qt dependencies

    # NOTE: The order to compile each component here is very important.

    # TODO: more recent libicu do not link yet with Qt6

    #cmake --build . --config RelWithDebInfo --target ext_libicu        -- -j$CPU_CORES

    cmake --build . --config RelWithDebInfo --target ext_wayland           -- -j$CPU_CORES
    cmake --build . --config RelWithDebInfo --target ext_wayland_protocols -- -j$CPU_CORES

    /sbin/ldconfig || true

    pkg-config --exists --print-errors wayland-client wayland-cursor wayland-egl wayland-scanner "wayland-protocols >= 1.41"
    echo "Wayland pkg-config versions before ext_qt6: $(pkg-config --modversion wayland-client wayland-cursor wayland-egl wayland-scanner wayland-protocols | tr '
' ' ')"

fi

if has_stage qt ; then

    # NOTE: when this stage runs alone on a fresh build directory, the
    # 3rdparty project must be configured first: run the level1 and level2
    # stages, or all the stages, in that case.

    if [ ! -f $BUILDING_DIR/Makefile ] ; then
        echo "ERROR: the 3rdparty project is not configured in $BUILDING_DIR."
        echo "       Run './01-build-host.sh level1 level2' first."
        exit 1
    fi

    # OpenSSL is only consumed by Qt (linked statically at configure time):
    # build it here, just before Qt, instead of the level2 stage. NOTE: the
    # openssl-cmake wrapper bypasses the DESTDIR staging mechanism and always
    # installs below the real /usr/local of the host, see the clean up at the
    # top of this script.

    cmake --build . --config RelWithDebInfo --target ext_openssl           -- -j$CPU_CORES

    # Also limit the visible CPU count for the whole Qt build tree: the internal
    # Ninja invocations done by QtWebEngine (WebEngineCore, Pdf, gn) compute
    # their own default parallelism from the visible CPU count, and would
    # otherwise use all the host cores and exhaust the machine memory.

    QT_VISIBLE=$QT_CORES

    if [[ $QT_VISIBLE -gt $CPU_CORES ]] ; then
        QT_VISIBLE=$CPU_CORES
    fi

    if [[ $QT_VISIBLE -lt 1 ]] ; then
        QT_VISIBLE=1
    fi

    QT_TASKSET=""

    if command -v taskset > /dev/null 2>&1 ; then
        QT_TASKSET="taskset -c 0-$((QT_VISIBLE - 1))"
    fi

    $QT_TASKSET cmake --build . --config RelWithDebInfo --target ext_qt6 -- -j$QT_CORES    # depend of tiff, png, jpeg

    if [[ "$DK_QT6_VERSION" == "6.12" ]] ; then

        /sbin/ldconfig || true

        # See the note above about the visible CPU count.

        $QT_TASKSET cmake --build . --config RelWithDebInfo --target ext_qt6webengine -- -j$QT_CORES

    fi

fi

# Clean up previous openssl install (see the note above: the openssl-cmake
# wrapper installs below the real /usr/local of the host)

rm -fr /usr/local/lib/libssl.a     || true
rm -fr /usr/local/lib/libcrypto.a  || true
rm -fr /usr/local/lib64/libssl.a   || true
rm -fr /usr/local/lib64/libcrypto.a || true
rm -fr /usr/local/include/openssl  || true

if has_stage level3 ; then

    cmake --build . --config RelWithDebInfo --target ext_imagemagick     -- -j$CPU_CORES

    cmake --build . --config RelWithDebInfo --target ext_opencv          -- -j$CPU_CORES

    cmake --build . --config RelWithDebInfo --target ext_heif            -- -j$CPU_CORES

fi

#################################################################################################

TerminateScript
