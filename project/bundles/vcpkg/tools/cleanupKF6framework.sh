#!/bin/bash

# Script to cleanup installation of KF6 framework from the VCPKG install.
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
# Pre-processing checks

cd ..
. ./common.sh
. ./config.sh

echo $VCPKG_INSTALL_PREFIX

rm -vfr $VCPKG_INSTALL_PREFIX/lib/libKF6*

# On the MSVC triplets, the binaries do not carry a lib prefix: the KF6
# DLLs land in bin/, the import libraries in lib/, and the debug tree
# mirrors everything below debug/. Purge these locations too, or a
# version bump keeps the whole previous installation behind.

for DIR in "$VCPKG_INSTALL_PREFIX" "$VCPKG_INSTALL_PREFIX/debug" ; do

    rm -vfr $DIR/bin/KF6*
    rm -vfr $DIR/lib/KF6*
    rm -vfr $DIR/lib/cmake/KF6*
    rm -vfr $DIR/lib/pkgconfig/KF6*.pc
    rm -vfr $DIR/include/KF6
    rm -vfr $DIR/plugins/kf6
    rm -vfr $DIR/plugins/kauth
    rm -vfr $DIR/plugins/designer/k*
    rm -vfr $DIR/plugins/styles/breeze*
    rm -vfr $DIR/plugins/iconengines/KIcon*
    rm -vfr $DIR/tools/KF6*
    rm -vfr $DIR/share/kf6
    rm -vfr $DIR/share/qlogging-categories6

done

rm -vfr $VCPKG_INSTALL_PREFIX/share/ECM
rm -vfr $VCPKG_INSTALL_PREFIX/include/KF6
rm -vfr $VCPKG_INSTALL_PREFIX/lib/cmake/KF6*
rm -vfr $VCPKG_INSTALL_PREFIX/include/astro
rm -vfr $VCPKG_INSTALL_PREFIX/include/marble
rm -vfr $VCPKG_INSTALL_PREFIX/data
rm -vfr $VCPKG_INSTALL_PREFIX/lib/marble
rm -vfr $VCPKG_INSTALL_PREFIX/lib/libastro*
rm -vfr $VCPKG_INSTALL_PREFIX/lib/libmarble*
#rm -vfr $VCPKG_PREFIX/lib/cmake/Marble
#rm -vfr $VCPKG_INSTALL_PREFIX/lib/cmake/Astro
