/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2002-16-10
 * Description : main digiKam interface implementation - hardware facade based methods
 *
 * SPDX-FileCopyrightText: 2002-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "digikamapp_p.h"

// Local includes

#include "hardwaremanager.h"

namespace Digikam
{

// --------------------------------------------------------------------------------------------------

void DigikamApp::fillHardwareMenus()
{
    QHash<QString, QDateTime> newAppearanceTimes;
    d->usbMediaMenu->clear();
    d->cardReaderMenu->clear();

    // delete the actionGroups to avoid duplicate menu entries

    delete d->hardwareUsmActionGroup;
    delete d->hardwareCameraActionGroup;

    d->hardwareCameraActionGroup = new QActionGroup(this);

    connect(d->hardwareCameraActionGroup, SIGNAL(triggered(QAction*)),
            this, SLOT(slotOpenHardwareCamera(QAction*)));

    d->hardwareUsmActionGroup = new QActionGroup(this);

    connect(d->hardwareUsmActionGroup, SIGNAL(triggered(QAction*)),
            this, SLOT(slotOpenHardwareUsmDevice(QAction*)));

    // --------------------------------------------------------

    HardwareManager* const hardware = HardwareManager::instance();

    const HardwareManager::CameraList cameras = hardware->cameras();

    for (const HardwareManager::Camera& camera : std::as_const(cameras))
    {
        QString label = CameraNameHelper::cameraNameAutoDetected(camera.displayName.trimmed());

        // --------------------------------------------------------

        QString iconName = camera.iconName;

        if (iconName.isEmpty())
        {
            iconName = QLatin1String("camera-photo");
        }

        QAction* const action = new QAction(label, d->hardwareCameraActionGroup);

        action->setIcon(QIcon::fromTheme(iconName));

        // set data to identify device in action slot slotSolidSetupDevice

        action->setData(camera.udi);
        newAppearanceTimes[camera.udi] = d->cameraAppearanceTimes.contains(camera.udi) ?
                                        d->cameraAppearanceTimes.value(camera.udi)    :
                                        QDateTime::currentDateTime();

        d->cameraMenu->addAction(action);
    }


    // The storage volumes are enumerated through the common hardware
    // facade, and the import menus list the removable volumes and the
    // card readers. The volumes with an unknown kind, like the internal
    // hard disk partitions and the optical discs, are skipped here, but
    // the facade reports them for the collection manager, which lists
    // the internal volumes as collection candidates too (bug 273369).

    const HardwareManager::VolumeList volumes = hardware->volumes();

    for (const HardwareManager::Volume& volume : std::as_const(volumes))
    {
        if (volume.kind == HardwareManager::Volume::UnknownKind)
        {
            continue;
        }

        QString driveType;

        if (volume.kind == HardwareManager::Volume::CardReaderKind)
        {
            switch (volume.cardKind)
            {
                case HardwareManager::Volume::CompactFlash:
                {
                    driveType = i18n("CompactFlash Card Reader");
                    break;
                }

                case HardwareManager::Volume::MemoryStick:
                {
                    driveType = i18n("Memory Stick Reader");
                    break;
                }

                case HardwareManager::Volume::SmartMedia:
                {
                    driveType = i18n("SmartMedia Card Reader");
                    break;
                }

                case HardwareManager::Volume::SdMmc:
                {
                    driveType = i18n("SD / MMC Card Reader");
                    break;
                }

                case HardwareManager::Volume::Xd:
                {
                    driveType = i18n("xD Card Reader");
                    break;
                }

                default:
                {
                    driveType = i18n("Card Reader");
                    break;
                }
            }
        }
        else if (volume.isUsb)
        {
            driveType = i18n("USB Disk");
        }
        else
        {
            driveType = i18nc("non-USB removable storage device", "Disk");
        }

        QString label;

        if (volume.isCameraVolume)
        {
            label = volume.displayLabel;
        }
        else
        {
            if (!volume.displayLabel.isNull())
            {
                if (!volume.mountPath.isEmpty())
                {
                    label += i18nc("<drive type> \"<device name or label>\" at <mount path>",
                                   "%1 \"%2\" at %3", driveType, volume.displayLabel,
                                   QDir::toNativeSeparators(volume.mountPath));
                }
                else
                {
                    label += i18nc("<drive type> \"<device name or label>\"",
                                   "%1 \"%2\"", driveType, volume.displayLabel);
                }
            }
            else
            {
                if (!volume.mountPath.isEmpty())
                {
                    label += i18nc("<drive type> at <mount path>",
                                   "%1 at %2", driveType,
                                   QDir::toNativeSeparators(volume.mountPath));
                }
                else
                {
                    label += driveType;
                }
            }

            if (volume.size)
            {
                label += i18nc("device label etc... (<formatted byte size>)",
                               " (%1)", ItemPropertiesTab::humanReadableBytesCount(volume.size));
            }
        }

        QAction* const action = new QAction(label, d->hardwareUsmActionGroup);

        if (!volume.iconName.isEmpty())
        {
            action->setIcon(QIcon::fromTheme(volume.iconName));
        }

        // set data to identify device in action slot slotSolidSetupDevice

        action->setData(volume.udi);
        newAppearanceTimes[volume.udi] = d->cameraAppearanceTimes.contains(volume.udi) ?
                                           d->cameraAppearanceTimes.value(volume.udi)    :
                                           QDateTime::currentDateTime();

        if (volume.isCameraVolume)
        {
            d->cameraMenu->addAction(action);
        }

        if (volume.kind == HardwareManager::Volume::UsbDiskKind)
        {
            d->usbMediaMenu->addAction(action);
        }
        else
        {
            d->cardReaderMenu->addAction(action);
        }
    }

/*
    //TODO: Find best usable solution when no devices are connected: One entry, hide, or disable?

    // Add one entry telling that no device is available

    if (d->cameraSolidMenu->isEmpty())
    {
        QAction* const action = d->cameraSolidMenu->addAction(i18n("No Camera Connected"));
        action->setEnabled(false);
    }

    if (d->usbMediaMenu->isEmpty())
    {
        QAction* const action = d->usbMediaMenu->addAction(i18n("No Storage Devices Found"));
        action->setEnabled(false);
    }

    if (d->cardReaderMenu->isEmpty())
    {
        QAction* const action = d->cardReaderMenu->addAction(i18n("No Card Readers Available"));
        action->setEnabled(false);
    }

    // hide empty menus

    d->cameraSolidMenu->menuAction()->setVisible(!d->cameraSolidMenu->isEmpty());
    d->usbMediaMenu->menuAction()->setVisible(!d->usbMediaMenu->isEmpty());
    d->cardReaderMenu->menuAction()->setVisible(!d->cardReaderMenu->isEmpty());
*/

    d->cameraAppearanceTimes = newAppearanceTimes;

    // disable empty menus

    d->usbMediaMenu->setEnabled(!d->usbMediaMenu->isEmpty());
    d->cardReaderMenu->setEnabled(!d->cardReaderMenu->isEmpty());

    updateCameraMenu();
    updateQuickImportAction();
}

void DigikamApp::connectToHardwareNotifiers()
{
    // The hardware notifications are dispatched by the common hardware
    // facade: the Solid device notifications on the other platforms,
    // and the native volume notifications under MacOS. The menus are
    // rebuilt, and the collection manager rescans the volumes, on any
    // hardware change.

    connect(HardwareManager::instance(), &HardwareManager::signalHardwareChanged,
            this, &DigikamApp::slotHardwareChanged,
            Qt::QueuedConnection);

    // -- queued connections -------------------------------------------

    connect(this, SIGNAL(signalQueuedOpenCameraUiFromPath(QString)),
            this, SLOT(slotOpenCameraUiFromPath(QString)),
            Qt::QueuedConnection);

    connect(this, SIGNAL(signalQueuedOpenHardwareDevice(QString)),
            this, SLOT(slotOpenHardwareDevice(QString)),
            Qt::QueuedConnection);
}

void DigikamApp::openHardwareCamera(const QString& udi, const QString& cameraLabel)
{
    // if there is already an open ImportUI for the device, show and raise it, and be done

    if (d->cameraUIMap.contains(udi))
    {
        ImportUI* const ui = d->cameraUIMap.value(udi);

        if (ui && !ui->isClosed())
        {
            ui->unminimizeAndActivateWindow();

            return;
        }
    }

    // recreate the camera from the unambiguous device identity

    HardwareManager::Camera camera;

    if (!HardwareManager::instance()->cameraInfo(udi, camera))
    {
        return;
    }

    // all sanity checks have already been done when creating the action

    QString model, port;

    if (CameraList::findConnectedCamera(camera.vendorId, camera.productId, model, port))
    {
        qCDebug(DIGIKAM_GENERAL_LOG) << "Found camera from ids " << camera.vendorId << " " << camera.productId
                                     << " camera is: " << model << " at " << port;

        // the ImportUI will delete itself when it has finished

        ImportUI* const cgui = new ImportUI(cameraLabel, model, port, QLatin1String("/"), 1);
        d->cameraUIMap[udi]  = cgui;

        cgui->show();

        connect(cgui, SIGNAL(signalLastDestination(QUrl)),
                d->view, SLOT(slotSelectAlbum(QUrl)));
    }
    else
    {
        qCDebug(DIGIKAM_GENERAL_LOG) << "Failed to detect camera with GPhoto2 from the hardware information";
    }
}

void DigikamApp::openHardwareUsmDevice(const QString& udi, const QString& givenLabel)
{
    QString mediaLabel = givenLabel;

    // if there is already an open ImportUI for the device, show and raise it

    if (d->cameraUIMap.contains(udi))
    {
        ImportUI* const ui = d->cameraUIMap.value(udi);

        if (ui && !ui->isClosed())
        {
            ui->unminimizeAndActivateWindow();

            return;
        }
    }

    // access the volume, mounting it when needed through the hardware facade

    QString mountPath, errorMessage;

    QApplication::setOverrideCursor(Qt::WaitCursor);

    const bool accessible = HardwareManager::instance()->requestVolumeAccess(udi, mountPath, errorMessage);

    QApplication::restoreOverrideCursor();

    if (!accessible)
    {
        QString message = i18n("Cannot access the storage device.\n");

        if (!errorMessage.isEmpty())
        {
            message += errorMessage;
        }

        QMessageBox::critical(this, qApp->applicationName(), message);

        return;
    }

    // Create Camera UI

    QString path = QDir::fromNativeSeparators(mountPath);

    if (mediaLabel.isNull())
    {
        mediaLabel = path;
    }

    // the ImportUI will delete itself when it has finished

    ImportUI* const cgui = new ImportUI(i18n("Images on %1", mediaLabel),
                                        QLatin1String("directory browse"),
                                        QLatin1String("Fixed"), path, 1);
    d->cameraUIMap[udi]  = cgui;

    cgui->show();

    connect(cgui, SIGNAL(signalLastDestination(QUrl)),
            d->view, SLOT(slotSelectAlbum(QUrl)));
}

#ifdef Q_OS_MACOS

void DigikamApp::openNativeVolume(const QString& mountPath, const QString& givenLabel)
{
    QString mediaLabel = givenLabel;

    // if there is already an open ImportUI for the volume, show and raise it

    if (d->cameraUIMap.contains(mountPath))
    {
        ImportUI* const ui = d->cameraUIMap.value(mountPath);

        if (ui && !ui->isClosed())
        {
            ui->unminimizeAndActivateWindow();

            return;
        }
    }

    QString path = QDir::fromNativeSeparators(mountPath);

    if (mediaLabel.isNull())
    {
        mediaLabel = path;
    }

    // the ImportUI will delete itself when it has finished

    ImportUI* const cgui = new ImportUI(i18n("Images on %1", mediaLabel),
                                        QLatin1String("directory browse"),
                                        QLatin1String("Fixed"), path, 1);
    d->cameraUIMap[mountPath] = cgui;

    cgui->show();

    connect(cgui, SIGNAL(signalLastDestination(QUrl)),
            d->view, SLOT(slotSelectAlbum(QUrl)));
}

#else

void DigikamApp::openNativeVolume(const QString& mountPath, const QString& givenLabel)
{
    // The native storage volumes are only supported on MacOS.

    Q_UNUSED(mountPath);
    Q_UNUSED(givenLabel);
}

#endif

void DigikamApp::slotOpenHardwareCamera(QAction* action)
{
    QString udi = action->data().toString();
    openHardwareCamera(udi, action->iconText());
}

void DigikamApp::slotOpenHardwareUsmDevice(QAction* action)
{
#ifdef Q_OS_MACOS

    // The storage volume actions hold the native volume mount path
    // under MacOS, instead of the Solid device UDI.

    openNativeVolume(action->data().toString(), action->iconText());

#else

    QString udi = action->data().toString();
    openHardwareUsmDevice(udi, action->iconText());

#endif
}

void DigikamApp::slotOpenHardwareDevice(const QString& udi)
{
    // Identifies device as either Camera or StorageAccess and calls methods accordingly

    HardwareManager::Camera camera;

    if (HardwareManager::instance()->cameraInfo(udi, camera))
    {
        openHardwareCamera(udi);

        return;
    }

    openHardwareUsmDevice(udi);
}

void DigikamApp::slotHardwareChanged()
{
#ifdef Q_OS_MACOS

    qCDebug(DIGIKAM_GENERAL_LOG) << "slotHardwareChanged";

    // The DiskArbitration notifications arrive in bursts, when several
    // disks appear or change at once: the menus are rebuilt a single
    // time, after a short delay, when the volume set is stable.

    if (!d->nativeVolumesTimer)
    {
        d->nativeVolumesTimer = new QTimer(this);
        d->nativeVolumesTimer->setSingleShot(true);
        d->nativeVolumesTimer->setInterval(500);

        // NOTE: Lambda function to not expose whole digiKam to the timer.

        connect(d->nativeVolumesTimer, &QTimer::timeout,
                this, [this]()
            {
                fillHardwareMenus();
            }
        );
    }

    d->nativeVolumesTimer->start();

#else

    qCDebug(DIGIKAM_GENERAL_LOG) << "slotHardwareChanged";

    fillHardwareMenus();

#endif
}

} // namespace Digikam
