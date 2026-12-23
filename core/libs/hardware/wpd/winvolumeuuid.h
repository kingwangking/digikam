/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Native Windows volume UUID lookup
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QString>

#ifdef Q_OS_WIN

// Local includes

#include "digikam_export.h"

namespace Digikam
{

/**
 * @brief Native Windows volume UUID lookup, prepared for the native volume
 * detection under Windows (bugs 431107, 447861, and 398166).
 *
 * The volume hosting the given path is resolved through the native
 * volume GUID names, and the returned UUID is the native volume GUID,
 * which is the volume identity reported by the native volume manager
 * through the common hardware facade: the GUID is stable across the
 * replug events and the drive letter changes, and reading the same
 * value as the enumeration keeps the collection identifiers and the
 * download history fingerprints valid in the database.
 *
 * NOTE: the parity with the former Solid volume UUIDs under Windows is
 * not preserved, as the Solid Windows backend does not enumerate the
 * removable volumes reliably (bugs 431107 and 447861): the native
 * volume GUID becomes the volume identity under Windows, like the
 * IOKit UUID under MacOS.
 *
 * The lookup is synchronous, can be called from any thread, and returns
 * an empty string when no drive is mounted on the path, like the
 * network paths.
 */
DIGIKAM_EXPORT QString nativeVolumeUUID(const QString& path);

} // namespace Digikam

#endif // Q_OS_WIN
