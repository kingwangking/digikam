/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Native MacOS storage volumes detection implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "nativevolumemanager_p.h"

#ifdef Q_OS_MACOS

// Qt includes

#include <QCoreApplication>
#include <QMutex>
#include <QThread>

namespace Digikam
{

NativeVolumeManager* NativeVolumeManager::instance()
{
    static QMutex mutex;
    static NativeVolumeManager* s_instance = nullptr;

    QMutexLocker locker(&mutex);

    if (!s_instance)
    {
        s_instance = new NativeVolumeManager();

        // The manager singleton can be created from a worker thread: the
        // singleton always lives on the application main thread, where
        // the DiskArbitration notifications are delivered.

        if (QThread::currentThread() != QCoreApplication::instance()->thread())
        {
            s_instance->moveToThread(QCoreApplication::instance()->thread());
        }
    }

    return s_instance;
}

NativeVolumeManager::NativeVolumeManager(QObject* const parent)
    : QObject(parent),
      d        (new Private)
{
    d->bridge = NativeVolumeManagerBridge::create(this);
}

NativeVolumeManager::~NativeVolumeManager()
{
    NativeVolumeManagerBridge::destroy(d->bridge);
    delete d;
}

NativeVolumeManager::VolumeList NativeVolumeManager::volumes()
{
    VolumeList volumes;

    NativeVolumeManagerBridge::enumerateVolumes(d->bridge, volumes);

    return volumes;
}

void NativeVolumeManager::volumesChanged()
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "NativeVolumeManager: volumes changed";

    Q_EMIT signalVolumesChanged();
}

} // namespace Digikam

#endif // Q_OS_MACOS
