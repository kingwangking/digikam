#!/bin/bash

# Configuration for script to build AppImage bundle.
#
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

########################################################################

# NOTE: include common.sh header first.
CheckSystemReleaseID

# digiKam tag version from git. Official tarball do not include extra shared libraries.
# The list of tags can be listed with this url: https://invent.kde.org/graphics/digikam/-/tags
# If you want to package current implementation from git, use "master" as tag.
#DK_VERSION=v7.0.0
DK_VERSION=master
#DK_VERSION=work/michmill/8_7_0-bqm-autorotate

# Absolute path where are installed all software components
INSTALL_DIR="/usr"

# Optional absolute path of a staging root directory to install all software
# components below <path>/usr instead of the real /usr host location, using the
# standard DESTDIR install mechanism.
# - Set to "" to install directly to /usr as before (legacy behavior).
# - Set to a path like "/mnt/target" (no trailing slash) to keep the host system
#   clean: everything is installed below <path>/usr, while the files still
#   record /usr paths internally, so the AppImage bundle contents and the
#   run-time relocation rules are unchanged. To rebuild all components from
#   scratch, just remove this directory and run the scripts again: no need to
#   reinstall the host.
DK_STAGING="/mnt/target"

# Absolute path where are bundled all software components
APP_IMG_DIR="/digikam.appdir"

########################################################################

# URL to git repository to checkout digiKam source code
# git protocol version which require a developer account with ssh keys.
DK_GITURL="git@invent.kde.org:graphics/digikam.git"
# https protocol version which give annonyous access.
#DK_GITURL="https://invent.kde.org/graphics/digikam.git"

# Location to build source code.
DK_BUILDTEMP=$BUILDING_DIR/dktemp

# Qt version to use in bundle. Possible values:
# - 5:    stable Qt5 release.
# - 6:    stable Qt6 release.

DK_QTVERSION="6"

# Qt6 release series to use in AppImage bundle. Possible values:
# - 6.11: Qt 6.11.3 single source archive (default).
# - 6.12: Qt 6.12.1 core archive + standalone QtWebEngine 6.140.0 archive.

DK_QT6_VERSION="6.12"

# Installer will include or not digiKam debug symbols
DK_DEBUG=0

# Installer sub version to differentiates newer updates of the installer itself, even if the underlying application hasn’t changed.
#DK_SUBVER="-01"

# Sign bundles with GPG. Passphrase must be hosted in ~/.gnupg/dkorg-gpg-pwd.txt
DK_SIGN=0

# Upload automatically bundle to files.kde.org (pre-release only).
DK_UPLOAD=1
DK_UPLOADURL="digikam@tinami.kde.org"

# KDE frameworks version + Upload URL.
# See official release here: https://download.kde.org/stable/frameworks/

# KDE KF6 frameworks version.
# See official release here: https://download.kde.org/stable/frameworks/
DK_KDE_VERSION="v6.33.0"

# KDE Plasma version.
# See official release here: https://download.kde.org/stable/plasma/
DK_KP_VERSION="v6.8.4"

# KDE Application version.
# See official release here: https://download.kde.org/stable/release-service/
DK_KA_VERSION="v26.12.0"

# Absolute path where are downloaded all tarballs to compile.
DOWNLOAD_DIR="/mnt/data/d"

# Absolute path where are compiled all tarballs
BUILDING_DIR="/mnt/data/b/$DK_VERSION"

DK_UPLOADDIR="/srv/archives/files/digikam/"

