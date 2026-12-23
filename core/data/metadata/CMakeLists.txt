#
# SPDX-FileCopyrightText: 2010-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

file(GLOB dkampfiles *.dkamp)

install(FILES  ${dkampfiles}
        DESTINATION ${KDE_INSTALL_DATADIR}/digikam/metadata
)
