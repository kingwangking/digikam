/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2004-09-17
 * Description : digital camera controller
 *
 * SPDX-FileCopyrightText: 2004-2005 by Renchi Raju <renchi dot raju at gmail dot com>
 * SPDX-FileCopyrightText: 2006-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 * SPDX-FileCopyrightText: 2006-2012 by Marcel Wiesweg <marcel dot wiesweg at gmx dot de>
 * SPDX-FileCopyrightText: 2006      by Stephan Kulow <coolo at kde dot org>
 * SPDX-FileCopyrightText: 2015      by Mohamed_Anwer <m_dot_anwer at gmx dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "cameracontroller_p.h"

namespace Digikam
{

CameraController::CameraController(QWidget* const parent,
                                   const QString& title,
                                   const QString& model,
                                   const QString& port,
                                   const QString& path)
    : QThread(parent),
      d      (new Private)
{
    d->parent = parent;

    // URL parsing

    if (path.startsWith(QLatin1String("camera:/")))
    {
        QUrl url(path);
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "path " << path << " " << url <<  " " << url.host();
        QString xport = url.host();

        if (xport.startsWith(QLatin1String("usb:")))
        {
            qCDebug(DIGIKAM_IMPORTUI_LOG) << "xport " << xport;
            static QRegularExpression usbRegEx(QLatin1String("(usb:[0-9,]*)"));
            QRegularExpressionMatch match = usbRegEx.match(xport);

            if (match.hasMatch())
            {
                QString usbport = match.captured(1);
                qCDebug(DIGIKAM_IMPORTUI_LOG) << "USB " << xport << " " << usbport;

                //if ((xport == usbport) || ((count == 1) && (xport == "usb:")))
                //{
                //   model = xmodel;
                d->camera = new GPCamera(title, url.userName(), QLatin1String("usb:"), QLatin1String("/"));
                //}
            }
        }
    }

#ifdef Q_OS_MACOS

    if (!d->camera && CaptureCoreCamera::isDeviceUuidPort(port))
    {
        // MacOS native camera devices are identified by their ImageCaptureCore
        // UUID used as the camera port value. The GPhoto2 and the mass storage
        // devices fall through the branches below.

        d->camera = new CaptureCoreCamera(title, model, port, path);
    }

#endif

#ifdef Q_OS_WIN

    if (!d->camera && WpdCamera::isWpdPort(port))
    {
        // Windows native portable devices are identified by their native
        // WPD device path used as the camera port value, including the MTP
        // phones without a drive letter (bug 463578). The GPhoto2 and the
        // mass storage devices fall through the branches below.

        d->camera = new WpdCamera(title, model, port, path);
    }

#endif

    if (!d->camera)
    {
        if (model.toLower() == QLatin1String("directory browse"))
        {
            d->camera = new UMSCamera(title, model, port, path);
        }
        else
        {
            d->camera = new GPCamera(title, model, port, path);
        }
    }

    connect(d->camera, SIGNAL(signalFolderList(QStringList)),
            this, SIGNAL(signalFolderList(QStringList)));

    // setup inter-thread signals

    qRegisterMetaType<CamItemInfo>("CamItemInfo");
    qRegisterMetaType<CamItemInfoList>("CamItemInfoList");

    connect(this, SIGNAL(signalInternalDownloadFailed(QString,QString)),
            this, SLOT(slotDownloadFailed(QString,QString)),
            Qt::BlockingQueuedConnection);

    connect(this, SIGNAL(signalInternalUploadFailed(QString,QString,QString)),
            this, SLOT(slotUploadFailed(QString,QString,QString)),
            Qt::BlockingQueuedConnection);

    connect(this, SIGNAL(signalInternalDeleteFailed(QString,QString)),
            this, SLOT(slotDeleteFailed(QString,QString)),
            Qt::BlockingQueuedConnection);

    connect(this, SIGNAL(signalInternalLockFailed(QString,QString)),
            this, SLOT(slotLockFailed(QString,QString)),
            Qt::BlockingQueuedConnection);

    d->running = true;
}

CameraController::~CameraController()
{
    // clear commands, stop camera

    slotCancel();

    // stop thread
    {
        QMutexLocker lock(&d->mutex);
        d->running = false;
        d->condVar.wakeAll();
    }
    wait();

    delete d->camera;
    delete d;
}

void CameraController::slotCancel()
{
    d->canceled = true;
    d->camera->cancel();

    QMutexLocker lock(&d->mutex);

    qDeleteAll(d->cmdThumbs);
    qDeleteAll(d->commands);
    d->cmdThumbs.clear();
    d->commands.clear();
}

void CameraController::run()
{
    ActionThreadBase::setCurrentThreadName(QLatin1String("CameraController"));       // To customize thread name

    // The queues drain transiently while the results of the last
    // commands still spawn the next commands from the user
    // interface, like the next listings of the device scan: the
    // camera is reported available when the queues stay empty for
    // this delay, so the busy state holds through the drains.

    static const std::chrono::milliseconds IdleGracePeriod(500);

    while (d->running)
    {
        CameraCommand* command = nullptr;

        {
            QMutexLocker lock(&d->mutex);

            if (!d->commands.isEmpty())
            {
                CameraCommand* const next = d->commands.first();

                // The pending thumbnail jobs are served between the
                // listings of the device scan, so the previews of the
                // items already listed are populated while the scan
                // runs: the other commands keep the absolute priority,
                // and only one thumbnail job is served before the next
                // listing.

                const bool listing = (next->action == CameraCommand::cam_listfolders)
                                     || (next->action == CameraCommand::cam_listfiles);

                if (!d->cmdThumbs.isEmpty() && listing)
                {
                    command = d->cmdThumbs.takeFirst();
                }
                else
                {
                    command = d->commands.takeFirst();
                }

                d->idleReported = false;

                Q_EMIT signalBusy(true);
            }

            if (!command && !d->cmdThumbs.isEmpty())
            {
                command = d->cmdThumbs.takeFirst();
            }

            if (!command)
            {
                if (d->idleReported)
                {
                    d->condVar.wait(&d->mutex);
                }
                else if (!d->condVar.wait(&d->mutex, IdleGracePeriod))
                {
                    // The queues stayed empty through the delay: the
                    // camera is available for the actions again.

                    d->idleReported = true;

                    Q_EMIT signalBusy(false);
                }

                continue;
            }
        }

        // cppcheck-suppress knownConditionTrueFalse
        if (command)
        {
            executeCommand(command);
            delete command;
        }
    }

    Q_EMIT signalBusy(false);
}

void CameraController::sendLogMsg(const QString& msg, DHistoryView::EntryType type,
                                  const QString& folder, const QString& file)
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "Log (" << file << " " << folder << ": " << msg;

    if (!d->canceled)
    {
        Q_EMIT signalLogMsg(msg, type, folder, file);
    }
}

void CameraController::addCommand(CameraCommand* const cmd)
{
    QMutexLocker lock(&d->mutex);

    if (cmd->action == CameraCommand::cam_thumbsinfo)
    {
        d->cmdThumbs << cmd;
    }
    else
    {
        // The commands of the user are inserted before the pending
        // listings of the device scan, so the downloads and the
        // metadata requests start while the scan runs: the listings
        // are independent of the other commands, and their relative
        // order is preserved.

        int index = d->commands.count();

        for (int i = 0 ; i < d->commands.count() ; ++i)
        {
            const CameraCommand* const pending = d->commands.at(i);

            if ((pending->action == CameraCommand::cam_listfolders)
                || (pending->action == CameraCommand::cam_listfiles))
            {
                index = i;
                break;
            }
        }

        d->commands.insert(index, cmd);
    }

    d->condVar.wakeAll();
}

void CameraController::moveThumbsInfo(const CameraCommand* const cmd)
{
    QMutexLocker lock(&d->mutex);

    int index = d->cmdThumbs.indexOf(cmd);

    if (index > 0)
    {
        d->cmdThumbs.move(index, 0);
    }
}

bool CameraController::queueIsEmpty() const
{
    QMutexLocker lock(&d->mutex);

    return (d->commands.isEmpty() && d->cmdThumbs.isEmpty());
}

} // namespace Digikam

#include "moc_cameracontroller.cpp"
