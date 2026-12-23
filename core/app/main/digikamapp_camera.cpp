/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2002-16-10
 * Description : main digiKam interface implementation - Camera management
 *
 * SPDX-FileCopyrightText: 2002-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "digikamapp_p.h"

#ifdef Q_OS_MACOS

#   include "capturecoredetection.h"

#endif

#ifdef Q_OS_WIN

#   include "wpddetection.h"

#endif

namespace Digikam
{

void DigikamApp::autoDetect()
{
    // Called from main if command line option is set, or via DBus

    if (d->splashScreen)
    {
        d->splashScreen->setMessage(i18n("Auto-Detecting Camera..."));
    }

    QTimer::singleShot(0, this, SLOT(slotCameraAutoDetect()));
}

void DigikamApp::downloadFrom(const QString& cameraGuiPath)
{
    // Called from main if command line option is set, or via DBus

    if (!cameraGuiPath.isEmpty())
    {
        if (d->splashScreen)
        {
            d->splashScreen->setMessage(i18n("Opening Download Dialog..."));
        }

        Q_EMIT signalQueuedOpenCameraUiFromPath(cameraGuiPath);
    }
}

void DigikamApp::downloadFromUdi(const QString& udi)
{
    // Called from main if command line option is set, or via DBus

    if (!udi.isEmpty())
    {
        if (d->splashScreen)
        {
            d->splashScreen->setMessage(i18n("Opening Download Dialog..."));
        }

        Q_EMIT signalQueuedOpenHardwareDevice(udi);
    }
}

void DigikamApp::loadCameras()
{
    KActionCollection* const ac = actionCollection();

    d->cameraMenu->setTitle(i18n("Cameras"));
    d->cameraMenu->setIcon(QIcon::fromTheme(QLatin1String("camera-photo")));
    d->usbMediaMenu->setTitle(i18n("USB Storage Devices"));
    d->usbMediaMenu->setIcon(QIcon::fromTheme(QLatin1String("drive-removable-media")));
    d->cardReaderMenu->setTitle(i18n("Card Readers"));
    d->cardReaderMenu->setIcon(QIcon::fromTheme(QLatin1String("media-flash-sd-mmc")));

    ac->addAction(QLatin1String("cameras"),     d->cameraMenu->menuAction());
    ac->addAction(QLatin1String("usb_media"),   d->usbMediaMenu->menuAction());
    ac->addAction(QLatin1String("card_reader"), d->cardReaderMenu->menuAction());

    // -----------------------------------------------------------------

    d->addImagesAction = new QAction(QIcon::fromTheme(QLatin1String("document-import")), i18n("Add Images..."), this);
    d->addImagesAction->setWhatsThis(i18n("Adds new items to an Album."));
    connect(d->addImagesAction, SIGNAL(triggered()), this, SLOT(slotImportAddImages()));
    ac->addAction(QLatin1String("import_addImages"), d->addImagesAction);
    ac->setDefaultShortcut(d->addImagesAction, Qt::ALT | Qt::SHIFT | Qt::Key_I);

    // -----------------------------------------------------------------

    d->addFoldersAction = new QAction(QIcon::fromTheme(QLatin1String("folder-new")), i18n("Add Folders..."), this);
    d->addFoldersAction->setWhatsThis(i18n("Adds new folders to Album library."));
    connect(d->addFoldersAction, SIGNAL(triggered()), this, SLOT(slotImportAddFolders()));
    ac->addAction(QLatin1String("import_addFolders"), d->addFoldersAction);

#ifdef Q_OS_MACOS

    // -- MacOS native camera devices through ImageCaptureCore ------------

    // The Solid camera devices are not reliably reported on MacOS: the
    // native camera devices are enumerated through the ImageCaptureCore
    // detection singleton, which also reports the hotplug events. The
    // action group is created first, as the camera menu rebuilds below
    // iterate the group.

    d->captureCoreCameraActionGroup = new QActionGroup(this);

    connect(d->captureCoreCameraActionGroup, SIGNAL(triggered(QAction*)),
            this, SLOT(slotOpenCaptureCoreCamera(QAction*)));

    connect(CaptureCoreDetection::instance(), SIGNAL(signalCameraAdded(QString,QString)),
            this, SLOT(slotCaptureCoreCameraChanged(QString,QString)));

    connect(CaptureCoreDetection::instance(), SIGNAL(signalCameraRemoved(QString,QString)),
            this, SLOT(slotCaptureCoreCameraChanged(QString,QString)));

#endif

#ifdef Q_OS_WIN

    // -- Windows native portable devices through the Windows Portable
    //    Devices API ----------------------------------------------

    // The Solid camera devices are not reported under Windows (bug
    // 388137): the portable devices, including the MTP phones without a
    // drive letter (bug 463578), are enumerated through the WPD
    // detection singleton, which also reports the hotplug events. The
    // action group is created first, as the camera menu rebuilds below
    // iterate the group.

    d->wpdCameraActionGroup = new QActionGroup(this);

    connect(d->wpdCameraActionGroup, SIGNAL(triggered(QAction*)),
            this, SLOT(slotOpenWpdCamera(QAction*)));

    connect(WpdDetection::instance(), SIGNAL(signalCameraAdded(QString,QString)),
            this, SLOT(slotWpdCameraChanged(QString,QString)));

    connect(WpdDetection::instance(), SIGNAL(signalCameraRemoved(QString,QString)),
            this, SLOT(slotWpdCameraChanged(QString,QString)));

#endif

    // -- fill manually added cameras ----------------------------------

    d->cameraList->load();

    // -- scan Solid devices -------------------------------------------

    fillHardwareMenus();

    connectToHardwareNotifiers();

#ifdef Q_OS_MACOS

    // Fill the camera menu with the camera devices enumerated by
    // ImageCaptureCore.

    fillCaptureCoreCameraMenus();

#endif

#ifdef Q_OS_WIN

    // Fill the camera menu with the portable devices enumerated by the
    // Windows Portable Devices API.

    fillWpdCameraMenus();

#endif
}

void DigikamApp::updateCameraMenu()
{
    d->cameraMenu->clear();
    const auto acs = d->hardwareCameraActionGroup->actions();

    for (QAction* const action : acs)
    {
        d->cameraMenu->addAction(action);
    }

    d->cameraMenu->addSeparator();

#ifdef Q_OS_MACOS

    // ImageCaptureCore camera devices. The duplicate Solid entries are
    // removed, as the native driver is preferred on MacOS.

    {
        const auto iccs = d->captureCoreCameraActionGroup->actions();

        for (QAction* const action : iccs)
        {
            const auto sacs = d->hardwareCameraActionGroup->actions();

            for (QAction* const actionSolid : sacs)
            {
                if (CameraNameHelper::sameDevices(actionSolid->iconText(), action->iconText()))
                {
                    d->cameraMenu->removeAction(actionSolid);
                    d->hardwareCameraActionGroup->removeAction(actionSolid);
                }
            }

            d->cameraMenu->addAction(action);
        }

        if (!iccs.isEmpty())
        {
            d->cameraMenu->addSeparator();
        }
    }

#endif

#ifdef Q_OS_WIN

    // Windows Portable Devices camera entries. The Solid camera devices
    // are not reported under Windows, so the native entries have no
    // duplicates to remove (bug 388137).

    {
        const auto wpds = d->wpdCameraActionGroup->actions();

        for (QAction* const action : wpds)
        {
            d->cameraMenu->addAction(action);
        }

        if (!wpds.isEmpty())
        {
            d->cameraMenu->addSeparator();
        }
    }

#endif

    const auto macs = d->manualCameraActionGroup->actions();

    for (QAction* const action : macs)
    {
        // remove duplicate entries, prefer manually added cameras

        const auto sacs = d->hardwareCameraActionGroup->actions();

        for (QAction* const actionSolid : sacs)
        {
            if (CameraNameHelper::sameDevices(actionSolid->iconText(), action->iconText()))
            {
                d->cameraMenu->removeAction(actionSolid);
                d->hardwareCameraActionGroup->removeAction(actionSolid);
            }
        }

#ifdef Q_OS_MACOS

        // remove duplicate ImageCaptureCore entries as well, prefer
        // manually added cameras

        const auto iccs = d->captureCoreCameraActionGroup->actions();

        for (QAction* const actionIcc : iccs)
        {
            if (CameraNameHelper::sameDevices(actionIcc->iconText(), action->iconText()))
            {
                d->cameraMenu->removeAction(actionIcc);
                d->captureCoreCameraActionGroup->removeAction(actionIcc);
            }
        }

#endif

#ifdef Q_OS_WIN

        // remove duplicate Windows Portable Devices entries as well,
        // prefer manually added cameras

        const auto wpds = d->wpdCameraActionGroup->actions();

        for (QAction* const actionWpd : wpds)
        {
            if (CameraNameHelper::sameDevices(actionWpd->iconText(), action->iconText()))
            {
                d->cameraMenu->removeAction(actionWpd);
                d->wpdCameraActionGroup->removeAction(actionWpd);
            }
        }

#endif

        d->cameraMenu->addAction(action);
    }

    d->cameraMenu->addSeparator();
    d->cameraMenu->addAction(actionCollection()->action(QLatin1String("camera_add")));
}

void DigikamApp::slotSetupCamera()
{
    Setup::execSinglePage(this, Setup::CameraPage);
}

void DigikamApp::slotOpenManualCamera(QAction* action)
{
    CameraType* const ctype = d->cameraList->find(action->data().toString());

    if (ctype)
    {
        // check not to open two dialogs for the same camera

        if (ctype->currentImportUI() && !ctype->currentImportUI()->isClosed())
        {
            // show and raise dialog

            ctype->currentImportUI()->unminimizeAndActivateWindow();
        }
        else
        {
            // the ImportUI will delete itself when it has finished

            ImportUI* const cgui = new ImportUI(ctype->title(), ctype->model(),
                                                ctype->port(), ctype->path(), ctype->startingNumber());

            ctype->setCurrentImportUI(cgui);

            cgui->show();

            connect(cgui, SIGNAL(signalLastDestination(QUrl)),
                    d->view, SLOT(slotSelectAlbum(QUrl)));
        }
    }
}

void DigikamApp::slotCameraAdded(CameraType* ctype)
{
    if (!ctype)
    {
        return;
    }

    QAction* const cAction = new QAction(QIcon::fromTheme(QLatin1String("camera-photo")),
                                         ctype->title(), d->manualCameraActionGroup);
    cAction->setData(ctype->title());
    actionCollection()->addAction(ctype->title(), cAction);

    ctype->setAction(cAction);
    updateCameraMenu();
    updateQuickImportAction();
}

void DigikamApp::slotCameraRemoved(QAction* cAction)
{
    if (cAction)
    {
        d->manualCameraActionGroup->removeAction(cAction);
    }

    updateCameraMenu();
    updateQuickImportAction();
}

void DigikamApp::slotCameraAutoDetect()
{
    bool retry                    = false;
    const CameraType* const ctype = d->cameraList->autoDetect(retry);

    if (!ctype && retry)
    {
        QTimer::singleShot(0, this, SLOT(slotCameraAutoDetect()));
        return;
    }

    if (ctype && ctype->action())
    {
        ctype->action()->activate(QAction::Trigger);
    }
}

void DigikamApp::slotOpenCameraUiFromPath(const QString& path)
{
    if (path.isEmpty())
    {
        return;
    }

    // the ImportUI will delete itself when it has finished

    ImportUI* const cgui = new ImportUI(i18n("Images found in %1", path),
                                        QLatin1String("directory browse"),
                                        QLatin1String("Fixed"), path, 1);
    cgui->show();

    connect(cgui, SIGNAL(signalLastDestination(QUrl)),
            d->view, SLOT(slotSelectAlbum(QUrl)));
}

void DigikamApp::slotDownloadImages(const QString& folder)
{
    if (!folder.isNull())
    {
        // activate window when called by media menu and DCOP

        unminimizeAndActivateWindow();

        Q_EMIT signalQueuedOpenCameraUiFromPath(folder);
    }
}

void DigikamApp::slotAutoDetectCameraFromDBus()
{
    // activate window when called by media menu and DCOP

    unminimizeAndActivateWindow();

    slotCameraAutoDetect();
}

#ifdef Q_OS_MACOS

void DigikamApp::fillCaptureCoreCameraMenus()
{
    // Clear the action group to avoid duplicate menu entries.

    const auto iccs = d->captureCoreCameraActionGroup->actions();

    for (QAction* const action : iccs)
    {
        d->captureCoreCameraActionGroup->removeAction(action);

        delete action;
    }

    // Fill the group with the camera devices enumerated by ImageCaptureCore.

    const CaptureCoreDetection::DeviceList devices = CaptureCoreDetection::instance()->devices();

    for (const CaptureCoreDetection::Device& device : devices)
    {
        const QString label = CameraNameHelper::cameraNameAutoDetected(device.name);

        QAction* const action = new QAction(QIcon::fromTheme(QLatin1String("camera-photo")),
                                             label, d->captureCoreCameraActionGroup);

        // set data to identify the device in the action slot

        action->setData(device.uuid);

        // The appearance time drives the quick import selection of the
        // most recently connected camera, as for the Solid devices.

        if (!d->cameraAppearanceTimes.contains(device.uuid))
        {
            d->cameraAppearanceTimes[device.uuid] = QDateTime::currentDateTime();
        }
    }

    updateCameraMenu();
    updateQuickImportAction();
}

void DigikamApp::openCaptureCoreCamera(const QString& deviceUuid, const QString& cameraLabel, const QString& cameraModel)
{
    // if there is already an open ImportUI for the device, show and raise it, and be done

    if (d->cameraUIMap.contains(deviceUuid))
    {
        ImportUI* const ui = d->cameraUIMap.value(deviceUuid);

        if (ui && !ui->isClosed())
        {
            ui->unminimizeAndActivateWindow();

            return;
        }
    }

    // the ImportUI will delete itself when it has finished

    ImportUI* const cgui = new ImportUI(cameraLabel, cameraModel, deviceUuid, QLatin1String("/"), 1);
    d->cameraUIMap[deviceUuid]  = cgui;

    cgui->show();

    connect(cgui, SIGNAL(signalLastDestination(QUrl)),
            d->view, SLOT(slotSelectAlbum(QUrl)));
}

#else

void DigikamApp::fillCaptureCoreCameraMenus()
{
    // The ImageCaptureCore camera devices are only supported on MacOS.
}

void DigikamApp::openCaptureCoreCamera(const QString& deviceUuid, const QString& cameraLabel, const QString& cameraModel)
{
    // The ImageCaptureCore camera devices are only supported on MacOS.

    Q_UNUSED(deviceUuid);
    Q_UNUSED(cameraLabel);
    Q_UNUSED(cameraModel);
}

#endif

void DigikamApp::slotOpenCaptureCoreCamera(QAction* action)
{
#ifdef Q_OS_MACOS

    const QString deviceUuid = action->data().toString();

    // The action text carries the auto-detected marker for the menu: the
    // clean device name is used as the camera model.

    QString deviceName;

    const CaptureCoreDetection::DeviceList devices = CaptureCoreDetection::instance()->devices();

    for (const CaptureCoreDetection::Device& device : devices)
    {
        if (device.uuid == deviceUuid)
        {
            deviceName = device.name;

            break;
        }
    }

    openCaptureCoreCamera(deviceUuid, action->iconText(), deviceName);

#else

    // The ImageCaptureCore camera devices are only supported on MacOS.

    Q_UNUSED(action);

#endif
}

#ifdef Q_OS_WIN

void DigikamApp::fillWpdCameraMenus()
{
    // Clear the action group to avoid duplicate menu entries.

    const auto wpds = d->wpdCameraActionGroup->actions();

    for (QAction* const action : wpds)
    {
        d->wpdCameraActionGroup->removeAction(action);

        delete action;
    }

    // Fill the group with the portable devices enumerated by the Windows
    // Portable Devices API.

    const WpdDetection::DeviceList devices = WpdDetection::instance()->devices();

    for (const WpdDetection::Device& device : devices)
    {
        const QString label = CameraNameHelper::cameraNameAutoDetected(device.name);

        QAction* const action = new QAction(QIcon::fromTheme(QLatin1String("camera-photo")),
                                             label, d->wpdCameraActionGroup);

        // set data to identify the device in the action slot

        action->setData(device.uuid);

        // The appearance time drives the quick import selection of the
        // most recently connected camera, as for the Solid devices.

        if (!d->cameraAppearanceTimes.contains(device.uuid))
        {
            d->cameraAppearanceTimes[device.uuid] = QDateTime::currentDateTime();
        }
    }

    updateCameraMenu();
    updateQuickImportAction();
}

void DigikamApp::openWpdCamera(const QString& deviceUuid, const QString& cameraLabel, const QString& cameraModel)
{
    // if there is already an open ImportUI for the device, show and raise it, and be done

    if (d->cameraUIMap.contains(deviceUuid))
    {
        ImportUI* const ui = d->cameraUIMap.value(deviceUuid);

        if (ui && !ui->isClosed())
        {
            ui->unminimizeAndActivateWindow();

            return;
        }
    }

    // the ImportUI will delete itself when it has finished

    ImportUI* const cgui = new ImportUI(cameraLabel, cameraModel, deviceUuid, QLatin1String("/"), 1);
    d->cameraUIMap[deviceUuid]  = cgui;

    cgui->show();

    connect(cgui, SIGNAL(signalLastDestination(QUrl)),
            d->view, SLOT(slotSelectAlbum(QUrl)));
}

#else

void DigikamApp::fillWpdCameraMenus()
{
    // The Windows Portable Devices are only supported on Windows.
}

void DigikamApp::openWpdCamera(const QString& deviceUuid, const QString& cameraLabel, const QString& cameraModel)
{
    // The Windows Portable Devices are only supported on Windows.

    Q_UNUSED(deviceUuid);
    Q_UNUSED(cameraLabel);
    Q_UNUSED(cameraModel);
}

#endif

void DigikamApp::slotOpenWpdCamera(QAction* action)
{
#ifdef Q_OS_WIN

    const QString deviceUuid = action->data().toString();

    // The action text carries the auto-detected marker for the menu: the
    // clean device name is used as the camera model.

    QString deviceName;

    const WpdDetection::DeviceList devices = WpdDetection::instance()->devices();

    for (const WpdDetection::Device& device : devices)
    {
        if (device.uuid == deviceUuid)
        {
            deviceName = device.name;

            break;
        }
    }

    openWpdCamera(deviceUuid, action->iconText(), deviceName);

#else

    // The Windows Portable Devices are only supported on Windows.

    Q_UNUSED(action);

#endif
}

void DigikamApp::slotWpdCameraChanged(const QString& deviceUuid, const QString& deviceName)
{
    // A portable device has been connected or disconnected: the menus are
    // rebuilt from the devices enumerated by the WPD detection.

    Q_UNUSED(deviceName);

#ifdef Q_OS_WIN

    Q_UNUSED(deviceUuid);

    fillWpdCameraMenus();

#else

    // The Windows Portable Devices are only supported on Windows.

    Q_UNUSED(deviceUuid);

#endif
}

void DigikamApp::slotCaptureCoreCameraChanged(const QString& deviceUuid, const QString& deviceName)
{
    // A camera device has been connected or disconnected: the menus are
    // rebuilt from the devices enumerated by ImageCaptureCore.

    Q_UNUSED(deviceName);

#ifdef Q_OS_MACOS

    Q_UNUSED(deviceUuid);

    fillCaptureCoreCameraMenus();

#else

    // The ImageCaptureCore camera devices are only supported on MacOS.

    Q_UNUSED(deviceUuid);

#endif
}

} // namespace Digikam
