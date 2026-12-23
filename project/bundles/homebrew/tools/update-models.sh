#! /bin/bash

# Run the staged digiKam bundle with the source tree's DNN model configuration.
#
# SPDX-FileCopyrightText: 2015      by Shanti, <listaccount at revenant dot org>
# SPDX-FileCopyrightText: 2015-2026 by Gilles Caulier  <caulier dot gilles at gmail dot com>
# SPDX-FileCopyrightText: 2024      by Michael Miller, <michael underscore miller at msn dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#
set -e

cd "$(dirname "${BASH_SOURCE[0]}")/.."
. ./config.sh

export DIGIKAM_DNN_MODEL_CONF="$PWD/../../../core/data/dnnmodels/dnnmodels.conf"
exec "$PWD/$RELOCATE_PREFIX/digikam.app/Contents/MacOS/digikam" "$@"
