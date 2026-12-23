/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera detection private include
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Local includes

#include "wpddetection.h"

// Local includes

#include "digikam_debug.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QAbstractNativeEventFilter>
#include <QList>
#include <QMutex>
#include <QString>

class QTimer;

namespace Digikam
{

/**
 * The private data of the Windows Portable Devices detection. The class
 * is the native event filter which reports the device node changes
 * delivered with the WM_DEVICECHANGE messages on the application main
 * thread.
 */
class Q_DECL_HIDDEN WpdDetection::Private : public QAbstractNativeEventFilter
{
public:

    explicit Private(WpdDetection* const q);
    ~Private() override;

    /**
     * The native event filter callback: the device node change
     * broadcasts are reported to the owner singleton. The filter does
     * not consume the messages.
     */
    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

    /**
     * Fill the list with the portable devices enumerated through the
     * native Windows Portable Devices API. Return true when at least
     * one device is enumerated.
     */
    static bool enumerateDevices(WpdDetection::DeviceList& devices);

public:

    /// The known device list, refreshed by the main thread.
    WpdDetection::DeviceList devices;

    /// True when the device list has been enumerated at least once.
    bool enumerated = false;

    /// The mutex guarding the device list shared with the callers.
    QMutex mutex;

    /// The single shot timer which collapses the bursts of the device
    /// change broadcasts: the device list is enumerated again when the
    /// broadcasts settle.

    QTimer* hotplugDebounce = nullptr;

private:

    WpdDetection* const q = nullptr;
};

} // namespace Digikam

#endif // Q_OS_WIN
