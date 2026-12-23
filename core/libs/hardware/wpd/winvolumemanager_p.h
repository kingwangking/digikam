/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Native Windows storage volumes detection private include
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Local includes

#include "winvolumemanager.h"

// Local includes

#include "digikam_debug.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QAbstractNativeEventFilter>
#include <QList>
#include <QString>

namespace Digikam
{

/**
 * The private data of the native Windows volume manager. The class is
 * the native event filter which reports the volume arrivals and the
 * removals delivered with the WM_DEVICECHANGE messages on the
 * application main thread.
 */
class Q_DECL_HIDDEN WinVolumeManager::Private : public QAbstractNativeEventFilter
{
public:

    explicit Private(WinVolumeManager* const q);
    ~Private() override;

    /**
     * The native event filter callback: the storage volume arrival and
     * removal events are reported with the manager change signal. The
     * filter does not consume the messages.
     */
    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

    /**
     * Fill the list with the storage volumes enumerated through the
     * native drive enumeration. Return true when at least one volume
     * is enumerated.
     */
    static bool enumerateVolumes(QList<HardwareManager::Volume>& volumes);

    /**
     * Fill the mount point of the volume with the given native volume
     * GUID identity. Return false when the volume has no mount point.
     */
    static bool mountPointForVolumeGUID(const QString& guid, QString& mountPath);

private:

    WinVolumeManager* const q = nullptr;
};

} // namespace Digikam

#endif // Q_OS_WIN
