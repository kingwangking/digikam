/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Native MacOS storage volumes detection private include
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Local includes

#include "nativevolumemanager.h"

// Local includes

#include "digikam_debug.h"

#ifdef Q_OS_MACOS

namespace Digikam
{

/**
 * Bridge API between the C++ NativeVolumeManager implementation and the
 * DiskArbitration session living in the MacOS private implementation.
 * The bridge owns the notification session, which reports the disk
 * hotplug, mount, and unmount events to the manager singleton.
 */
namespace NativeVolumeManagerBridge
{

    /**
     * Create the bridge and schedule the DiskArbitration notifications on
     * the application main run loop. The bridge reports the volume events
     * to the owner manager singleton. The caller owns the returned handle
     * and must release it with destroy().
     */
    void* create(NativeVolumeManager* owner);

    /**
     * Unschedule the notifications and release the DiskArbitration
     * session.
     */
    void destroy(void* bridge);

    /**
     * Fill the list with the storage volumes mounted on the computer,
     * excluding the boot volume. Return true when at least one volume is
     * enumerated.
     */
    bool enumerateVolumes(void* bridge, QList<NativeVolumeManager::Volume>& volumes);

} // namespace NativeVolumeManagerBridge

class Q_DECL_HIDDEN NativeVolumeManager::Private
{
public:

    Private()  = default;
    ~Private() = default;

public:

    /**
     * Opaque handle to the DiskArbitration session living in the MacOS
     * private implementation. No DiskArbitration type can appear in this
     * C++ header.
     */
    void* bridge = nullptr;
};

} // namespace Digikam

#endif // Q_OS_MACOS
