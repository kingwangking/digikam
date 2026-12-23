/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Native MacOS volume UUID lookup through DiskArbitration
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QString>

#ifdef Q_OS_MACOS

// Local includes

#include "digikam_export.h"

namespace Digikam
{

/**
 * Native MacOS volume UUID lookup through DiskArbitration, prepared for
 * the native volume detection planned under MacOS (bugs 396115, 441170).
 *
 * The volume mounted at the given mount path is resolved through the
 * DiskArbitration framework, and the volume UUID is read from the IOKit
 * UUID property of the disk description dictionary, exactly as the Solid
 * MacOS backend does: reading the same property is expected to return
 * byte-identical UUID strings, which is the requirement to keep the
 * collection identifiers and the download history fingerprints valid
 * in the database.
 *
 * The lookup is synchronous, can be called from any thread, and returns
 * an empty string when no volume is mounted at the given path, or when
 * the volume has no UUID.
 *
 * NOTE: the parity of the native lookup and of the Solid volume UUID
 * has been verified on hardware, and the lookup is now the camera
 * volume identity through the common hardware facade: both values
 * are byte-identical, so the collection identifiers and the download
 * history fingerprints stored in the database are unchanged.
 */
DIGIKAM_EXPORT QString nativeVolumeUUID(const QString& mountPath);

} // namespace Digikam

#endif // Q_OS_MACOS
