/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-10
 * Description : Apple ImageCaptureCore camera device detection implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "capturecoredetection_p.h"

#ifdef Q_OS_MACOS

// Qt includes

#include <QCoreApplication>
#include <QMutex>
#include <QThread>

namespace Digikam
{

namespace
{

    /**
     * Timeout in milliseconds to wait for the completion of the local device
     * enumeration of the ImageCaptureCore device browser. The connected
     * devices are reported within a few hundreds of milliseconds after the
     * browsing has been started.
     */
    const int s_enumerationTimeoutMs = 3000;

} // namespace

CaptureCoreDetection* CaptureCoreDetection::instance()
{
    static QMutex mutex;
    static CaptureCoreDetection* s_instance = nullptr;

    QMutexLocker locker(&mutex);

    if (!s_instance)
    {
        s_instance = new CaptureCoreDetection();

        // The detection singleton can be created from a worker thread, as
        // the auto-detection of the setup pages runs in a busy thread: the
        // singleton always lives on the application main thread, where the
        // ImageCaptureCore delegate callbacks are delivered.

        if (QThread::currentThread() != QCoreApplication::instance()->thread())
        {
            s_instance->moveToThread(QCoreApplication::instance()->thread());
        }
    }

    return s_instance;
}

CaptureCoreDetection::CaptureCoreDetection(QObject* const parent)
    : QObject(parent),
      d        (new Private)
{
    d->bridge = CaptureCoreDetectionBridge::create(this);
}

CaptureCoreDetection::~CaptureCoreDetection()
{
    CaptureCoreDetectionBridge::destroy(d->bridge);
    delete d;
}

CaptureCoreDetection::DeviceList CaptureCoreDetection::devices(int timeoutMs)
{
    if (timeoutMs < 0)
    {
        timeoutMs = s_enumerationTimeoutMs;
    }

    DeviceList devices;

    CaptureCoreDetectionBridge::enumerateDevices(d->bridge, timeoutMs, devices);

    return devices;
}

bool CaptureCoreDetection::autoDetect(Device& device, int timeoutMs)
{
    if (timeoutMs < 0)
    {
        timeoutMs = s_enumerationTimeoutMs;
    }

    const DeviceList devices = instance()->devices(timeoutMs);

    if (devices.isEmpty())
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection::autoDetect: no camera device enumerated with ImageCaptureCore";

        return false;
    }

    device = devices.first();

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection::autoDetect: camera device found with ImageCaptureCore:"
                                  << device.name << "at port" << device.uuid;

    return true;
}

void CaptureCoreDetection::deviceAdded(const QString& deviceUuid, const QString& deviceName)
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection: camera device added:"
                                  << deviceName << "uuid" << deviceUuid;

    Q_EMIT signalCameraAdded(deviceUuid, deviceName);
}

void CaptureCoreDetection::deviceRemoved(const QString& deviceUuid, const QString& deviceName)
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection: camera device removed:"
                                  << deviceName << "uuid" << deviceUuid;

    Q_EMIT signalCameraRemoved(deviceUuid, deviceName);
}

} // namespace Digikam

#endif // Q_OS_MACOS
