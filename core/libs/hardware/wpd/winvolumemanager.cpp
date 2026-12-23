/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Native Windows storage volumes detection implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "winvolumemanager_p.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QCoreApplication>
#include <QMutex>
#include <QThread>

// KDE includes

#include <klocalizedstring.h>

namespace Digikam
{

WinVolumeManager* WinVolumeManager::instance()
{
    static QMutex mutex;
    static WinVolumeManager* s_instance = nullptr;

    QMutexLocker locker(&mutex);

    if (!s_instance)
    {
        s_instance = new WinVolumeManager();

        // The manager singleton can be created from a worker thread: the
        // singleton always lives on the application main thread, where
        // the Windows messages are delivered.

        if (QThread::currentThread() != QCoreApplication::instance()->thread())
        {
            s_instance->moveToThread(QCoreApplication::instance()->thread());
        }
    }

    return s_instance;
}

WinVolumeManager::WinVolumeManager(QObject* const parent)
    : QObject(parent),
      d        (new Private(this))
{
    // The WM_DEVICECHANGE notifications are broadcast to the windows of
    // the application: the native event filter installed on the
    // application object reports the storage volume arrivals and
    // removals on the main thread.

    QCoreApplication::instance()->installNativeEventFilter(d);
}

WinVolumeManager::~WinVolumeManager()
{
    QCoreApplication::instance()->removeNativeEventFilter(d);

    delete d;
}

HardwareManager::VolumeList WinVolumeManager::volumes()
{
    HardwareManager::VolumeList volumes;

    Private::enumerateVolumes(volumes);

    return volumes;
}

bool WinVolumeManager::requestAccess(const QString& udi, QString& mountPath, QString& errorMessage)
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WinVolumeManager: resolving the mount point of the volume" << udi;

    if (!Private::mountPointForVolumeGUID(udi, mountPath))
    {
        errorMessage = i18n("The volume is not mounted with a drive letter.");

        return false;
    }

    return true;
}

} // namespace Digikam

#endif // Q_OS_WIN
