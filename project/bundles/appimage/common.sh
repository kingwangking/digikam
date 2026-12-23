#!/bin/bash

# Common methods for script to build AppImage bundle.
#
# SPDX-FileCopyrightText: 2013-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

########################################################################
# Check if run as root
ChecksRunAsRoot()
{

if [[ $EUID -ne 0 ]]; then
    echo "This script should be run as root using sudo command."
    exit 1
else
    echo "Check run as root passed..."
fi

}

########################################################################
# Check CPU core available (Linux or MacOS)
ChecksCPUCores()
{

CPU_CORES=$(grep -c ^processor /proc/cpuinfo 2>/dev/null || sysctl -n hw.ncpu)

if [[ $CPU_CORES -gt 1 ]]; then
    CPU_CORES=$((CPU_CORES-1))
fi

echo "CPU Cores to use : $CPU_CORES"

}

########################################################################
# Check RAM available in Gb (Linux or MacOS)
ChecksPhyMemory()
{

PHY_MEM=$(LANG=C free|awk '/^Mem:/{print $2}' || sysctl -n hw.memsize)
PHY_MEM=$((PHY_MEM / 1024 / 1024))

echo "Physical Memory (Gb): $PHY_MEM"

}

########################################################################
# Check OS name and version.
CheckSystemReleaseID()
{

OS_NAME=$(awk '/DISTRIB_ID=/' /etc/*-release | sed 's/DISTRIB_ID=//' | sed 's/\"//' | sed 's/\"//' | tr '[:upper:]' '[:lower:]')

if [[ $OS_NAME == "" ]] ; then
    OS_NAME=$(lsb_release -a | grep 'Distributor ID:' | sed 's/Distributor ID://' | xargs | tr '[:upper:]' '[:lower:]')
fi

OS_ARCH=$(uname -m | sed 's/x86_//;s/i[3-6]86/32/')

OS_VERSION=$(awk '/DISTRIB_RELEASE=/' /etc/*-release | sed 's/DISTRIB_RELEASE=//' | sed 's/[.]0/./')

if [[ $OS_VERSION == "" ]] ; then
    OS_VERSION=$(lsb_release -a | grep 'Release:' | sed 's/Release://' | xargs | tr '[:upper:]' '[:lower:]')
fi

echo "Linux: $OS_NAME - $OS_ARCH - $OS_VERSION"

}

########################################################################
# For time execution measurement ; startup
StartScript()
{

BEGIN_SCRIPT=$(date +"%s")

}

########################################################################
# For time execution measurement : shutdown
TerminateScript()
{

TERMIN_SCRIPT=$(date +"%s")
difftimelps=$(($TERMIN_SCRIPT-$BEGIN_SCRIPT))
echo "Elaspsed time for script execution : $(($difftimelps / 3600 )) hours $((($difftimelps % 3600) / 60)) minutes $(($difftimelps % 60)) seconds"

}

########################################################################
# Adjust devel env.for for Linux Host
HostAdjustments()
{

# That's not always set correctly in Mageia 6 at least?
export LC_ALL=en_US.UTF-8
export LANG=en_us.UTF-8

# Determine which architecture should be built
if [[ "$(arch)" = "i686" || "$(arch)" = "x86_64" ]] ; then
    ARCH=$(arch)
    echo "Architecture is $ARCH"
else
    echo "Architecture could not be determined"
    exit 1
fi

# if the library path doesn't point to our usr/lib, linking will be broken and we won't find all deps either.
# The bundle image directory must not stay in the global library path: after a first
# packaging, it holds the libraries of the previous build, and a rebuild resolves
# the libraries of the previous release instead of the ones being built. The Qt build
# runs its own freshly built tools, which then load their Qt libraries through this
# path and die on the missing version of the previous release. The staged libraries
# are prepended to the path by the staging environment instead.

export LD_LIBRARY_PATH=/usr/lib64/:/usr/lib
export PKG_CONFIG_PATH=/usr/lib/x86_64-linux-gnu/pkgconfig:/usr/lib64/pkgconfig:/usr/lib/pkgconfig:/usr/share/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}

}

########################################################################
# Setup the staging installation environment for the bundle build.
# See DK_STAGING in config.sh for details. Must be called after config.sh has
# been sourced and after HostAdjustments().

SetupStagingEnvironment()
{

if [[ -z "$DK_STAGING" ]] ; then

    # Legacy behavior: install directly to /usr.

    unset DESTDIR
    DK_STAGED_USR="/usr"

    echo "Staging installation disabled : components will be installed to /usr"

else

    # Standard DESTDIR staging: files are installed below $DK_STAGING/usr
    # while they still record /usr paths internally.

    export DESTDIR="$DK_STAGING"
    DK_STAGED_USR="$DK_STAGING/usr"

    echo "Staging installation enabled  : components will be installed to $DK_STAGED_USR"

    # Make the previously staged components discoverable while building the next ones.

    export CMAKE_PREFIX_PATH="$DK_STAGED_USR${CMAKE_PREFIX_PATH:+:$CMAKE_PREFIX_PATH}"
    export PKG_CONFIG_PATH="$DK_STAGED_USR/lib/x86_64-linux-gnu/pkgconfig:$DK_STAGED_USR/lib64/pkgconfig:$DK_STAGED_USR/lib/pkgconfig:$DK_STAGED_USR/share/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"

    # The .pc files installed below the staging root still record /usr paths
    # internally: ask pkg-config to redefine their prefix to the physical
    # location of each .pc file, so the -I/-L/-l flags point to the staged
    # headers and libraries. Host .pc files are unaffected (their location
    # matches their recorded prefix).

    export PKG_CONFIG_DEFINE_PREFIX=1
    export PATH="$DK_STAGED_USR/bin:$PATH"
    export LD_LIBRARY_PATH="$DK_STAGED_USR/lib/x86_64-linux-gnu:$DK_STAGED_USR/lib64:$DK_STAGED_USR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

    mkdir -p "$DK_STAGED_USR"

fi

}

########################################################################
# Copy dependencies with ldd analysis
# arg1 : original file path to parse.
# arg2 : target path to copy dependencies
CopyReccursiveDependencies()
{

echo "Scan dependencies for $1"

FILES=$(ldd $1 | grep "=>" | awk '{print $3}')

for FILE in $FILES ; do
    if [ -f "$FILE" ] ; then
        cp -u $FILE $2 2> /dev/null || true
#        echo "   ==> $FILE"
    fi
done

}

########################################################################
# Automatically register the remote servers has know hosts
RegisterRemoteServers()
{

SERVER_LIST="\
invent.kde.org \
tinami.kde.org \
"

if [[ ! -f $HOME/.ssh/known_hosts ]] ; then
    touch $HOME/.ssh/known_hosts
fi

for server in $SERVER_LIST; do

    echo "Register $server"

    ssh-keygen -R $server
    ssh-keyscan -H $server >> $HOME/.ssh/known_hosts

done

}

