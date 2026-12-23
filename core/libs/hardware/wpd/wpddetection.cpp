/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera detection implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "wpddetection_p.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QCoreApplication>
#include <QMutex>
#include <QThread>

namespace Digikam
{

WpdDetection* WpdDetection::instance()
{
    static QMutex mutex;
    static WpdDetection* s_instance = nullptr;

    QMutexLocker locker(&mutex);

    if (!s_instance)
    {
        s_instance = new WpdDetection();

        // The detection singleton can be created from a worker thread, as
        // the auto-detection of the setup pages runs in a busy thread: the
        // singleton always lives on the application main thread, where
        // the Windows messages are delivered.

        if (QThread::currentThread() != QCoreApplication::instance()->thread())
        {
            s_instance->moveToThread(QCoreApplication::instance()->thread());
        }
    }

    return s_instance;
}

WpdDetection::WpdDetection(QObject* const parent)
    : QObject(parent),
      d      (new Private(this))
{
    // The device node change broadcasts are delivered to the windows of
    // the application: the native event filter installed on the
    // application object reports the portable device hotplug events on
    // the main thread.

    QCoreApplication::instance()->installNativeEventFilter(d);
}

WpdDetection::~WpdDetection()
{
    QCoreApplication::instance()->removeNativeEventFilter(d);

    delete d;
}

WpdDetection::DeviceList WpdDetection::devices()
{
    QMutexLocker locker(&d->mutex);

    // The device list is enumerated when the first caller asks for it:
    // the native enumeration is a synchronous call, and the hotplug
    // events keep the list current afterwards.

    if (!d->enumerated)
    {
        Private::enumerateDevices(d->devices);
        d->enumerated = true;
    }

    return d->devices;
}

bool WpdDetection::autoDetect(Device& device)
{
    const DeviceList devices = instance()->devices();

    if (devices.isEmpty())
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdDetection::autoDetect: no portable device enumerated with WPD";

        return false;
    }

    device = devices.first();

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdDetection::autoDetect: device found with WPD:"
                                  << device.name << "at port" << device.uuid;

    return true;
}

void WpdDetection::devicesChanged()
{
    // The device list is enumerated again on the main thread, and the
    // added and the removed devices are reported with the signals. The
    // signals are emitted outside the mutex: the receivers enumerate
    // the devices again while the menus are rebuilt.

    DeviceList enumerated;

    Private::enumerateDevices(enumerated);

    DeviceList added;
    DeviceList removed;

    {
        QMutexLocker locker(&d->mutex);

        for (const Device& device : enumerated)
        {
            bool known = false;

            for (const Device& current : d->devices)
            {
                if (current.uuid == device.uuid)
                {
                    known = true;

                    break;
                }
            }

            if (!known)
            {
                added << device;
            }
        }

        for (const Device& device : d->devices)
        {
            bool present = false;

            for (const Device& current : enumerated)
            {
                if (current.uuid == device.uuid)
                {
                    present = true;

                    break;
                }
            }

            if (!present)
            {
                removed << device;
            }
        }

        d->devices    = enumerated;
        d->enumerated = true;
    }

    for (const Device& device : added)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdDetection: device added:"
                                      << device.name << "uuid" << device.uuid;

        Q_EMIT signalCameraAdded(device.uuid, device.name);
    }

    for (const Device& device : removed)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdDetection: device removed:"
                                      << device.name << "uuid" << device.uuid;

        Q_EMIT signalCameraRemoved(device.uuid, device.name);
    }
}

} // namespace Digikam

#endif // Q_OS_WIN
