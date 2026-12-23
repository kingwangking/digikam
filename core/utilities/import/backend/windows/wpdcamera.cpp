/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera interface implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "wpdcamera_p.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QDir>
#include <QFile>
#include <QTemporaryFile>
#include <QUuid>

// Local includes

#include "dfileoperations.h"

namespace Digikam
{

namespace
{

/**
 * @brief Normalize a virtual folder path of the portable device content tree:
 * the empty path and "/" both address the root of the contents, and the
 * trailing slash is dropped, as the folder paths are passed back and
 * forth between the camera controller and the import user interface
 * with or without it.
 */
QString normalizedFolderPath(const QString& folder)
{
    QString path = folder;

    while (path.endsWith(QLatin1Char('/')))
    {
        path.chop(1);
    }

    if (path.isEmpty())
    {
        path = QLatin1Char('/');
    }

    return path;
}

} // namespace

WpdCamera::WpdCamera(const QString& title, const QString& model,
                     const QString& port, const QString& path)
    : DKCamera(title, model, port, path),
      d      (new Private)
{
    // The native WPD device path used as the camera port is the stable
    // identity of the device across the sessions.

    m_uuid = port;
}

WpdCamera::~WpdCamera()
{
    if (d->bridge)
    {
        WpdCameraBridge::close(d->bridge);
        d->bridge = nullptr;
    }

    delete d;
}

DKCamera::CameraDriverType WpdCamera::cameraDriverType()
{
    return DKCamera::WindowsPortableDeviceDriver;
}

QByteArray WpdCamera::cameraMD5ID()
{
    QByteArray md5data;

    // We don't use camera title from digiKam settings panel to compute MD5 fingerprint,
    // because it can be changed by users between session.

    QCryptographicHash md5(QCryptographicHash::Md5);

    // The native WPD device path is the stable identity of the portable
    // device across the sessions, as the Solid volume UUID is for the UMS
    // driver: the download history stays valid whatever the USB port used.
    // The device path is only known once the device is connected: the
    // model and the path are used as the fallback before the connection.

    if (!m_uuid.isEmpty())
    {
        md5.addData(m_uuid.toUtf8());
    }
    else
    {
        QString camData;
        camData.append(model());
        camData.append(path());
        md5.addData(camData.toUtf8());
    }

    md5data = md5.result().toHex();

    return md5data;
}

bool WpdCamera::isWpdPort(const QString& port)
{
    // The native WPD device paths are the Windows device interface paths,
    // like \\?\usb#vid_04a9&pid_323c#serial#{6ac27878-...}: the other
    // camera port schemes, like usb:, serial:, or the mount paths, are
    // never prefixed with the Windows device path root.

    return port.startsWith(QLatin1String("\\\\?\\"));
}

bool WpdCamera::doConnect()
{
    if (d->bridge)
    {
        WpdCameraBridge::close(d->bridge);
        d->bridge = nullptr;
    }

    d->bridge = WpdCameraBridge::open(port(), d->device);

    if (!d->bridge)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::doConnect: failed to connect to the portable device"
                                     << port() << "through the WPD bridge";

        return false;
    }

    // Configure the DKCamera feature switches with the capabilities
    // reported by the device. The thumbnails are read through the
    // embedded thumbnail resources first, with a scaled full download
    // as the fallback: the thumbnail support follows the item support.

    m_thumbnailSupport     = true;
    m_deleteSupport       = d->device.canDeleteOneFile;
    m_uploadSupport       = d->device.canReceiveFile;

    // The device object events are the groundwork of the tethered
    // capture (bug 499726): the events are marshalled to the
    // application main thread and reported with the signals above. A
    // device which does not report the events keeps the import fully
    // functional, as the registration failure is not fatal for the
    // connection.

    if (!WpdCameraBridge::adviseEvents(d->bridge, this))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::doConnect: the portable device does not report the object events";
    }

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::doConnect: portable device connected through the WPD bridge"
                                  << "model" << d->device.model
                                  << "type" << d->device.deviceType;

    return true;
}

void WpdCamera::cancel()
{
    // Unblock the transfer loops of the bridge, which check the cancel
    // flag between the stream chunks.

    if (d->bridge)
    {
        WpdCameraBridge::cancel(d->bridge);
    }
}

bool WpdCamera::getFolders(const QString& folder)
{
    const QString path = normalizedFolderPath(folder);

    QStringList subFolders;

    if (!WpdCameraBridge::listFolders(d->bridge, path, subFolders))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getFolders: failed to list the folders hosted in"
                                      << path;

        return false;
    }

    if (subFolders.isEmpty())
    {
        return true;
    }

    // The sub-folder paths are reported with a trailing slash, as the
    // GPhoto2 driver does, so the camera controller keeps the same
    // folder path scheme for every driver.

    const QString prefix = (path == QLatin1String("/")) ? QString(QLatin1Char('/'))
                                                        : (path + QLatin1Char('/'));

    QStringList folderList;

    for (const QString& subFolder : subFolders)
    {
        folderList << prefix + subFolder + QLatin1Char('/');
    }

    Q_EMIT signalFolderList(folderList);

    return true;
}

bool WpdCamera::getItemsInfoList(const QString& folder, bool useMetadata, CamItemInfoList& infoList)
{
    // The WPD object properties already carry the file names, the sizes,
    // and the dates of the items: the useMetadata hint is not needed for
    // the listing, and the image dimensions are not reported by the WPD
    // driver, like the metadata container below.

    Q_UNUSED(useMetadata);

    const QString path = normalizedFolderPath(folder);

    if (!WpdCameraBridge::listItemsInfo(d->bridge, path, infoList))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getItemsInfoList: failed to list the items hosted in"
                                      << path;

        return false;
    }

    for (CamItemInfo& info : infoList)
    {
        info.mime = mimeType(info.name.section(QLatin1Char('.'), -1).toLower());
    }

    return true;
}

void WpdCamera::getItemInfo(const QString& folder, const QString& itemName, CamItemInfo& info, bool useMetadata)
{
    Q_UNUSED(useMetadata);

    const QString path = normalizedFolderPath(folder);

    if (!WpdCameraBridge::findItemInfo(d->bridge, path, itemName, info))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getItemInfo: failed to find the item"
                                      << itemName << "hosted in" << path;

        return;
    }

    info.mime = mimeType(info.name.section(QLatin1Char('.'), -1).toLower());
}

bool WpdCamera::getThumbnail(const QString& folder, const QString& itemName, QImage& thumbnail)
{
    const QString path = normalizedFolderPath(folder);

    // The embedded thumbnail resource of the item is read first, which
    // covers the still images and the movies on the devices which
    // expose the thumbnails: the still images without a thumbnail
    // resource fall back to a scaled full download, and the other item
    // kinds keep the generic item icons.

    if (!WpdCameraBridge::itemThumbnail(d->bridge, path, itemName, thumbnail))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getThumbnail: failed to fetch the thumbnail of the item"
                                      << itemName << "hosted in" << path;

        return false;
    }

    return !thumbnail.isNull();
}

bool WpdCamera::getMetadata(const QString& folder, const QString& itemName, DMetadata& meta)
{
    const QString path = normalizedFolderPath(folder);

    // The WPD driver does not expose the item metadata as a device
    // property: the item is transferred to a temporary file through the
    // WPD resource stream, like the GPhoto2 driver does with the camera
    // files, and the metadata are read from the downloaded file.

    const QString tempTemplate(QLatin1String("%1Camera-XXXXXX.digikamtempfile.%2"));

    QTemporaryFile tempFile(tempTemplate.arg(QDir::tempPath(), itemName));

    if (!tempFile.open())
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getMetadata: failed to create a temporary file for the item"
                                      << itemName;

        return false;
    }

    const QString tempPath = tempFile.fileName();

    tempFile.close();

    if (!WpdCameraBridge::downloadItem(d->bridge, path, itemName, tempPath))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getMetadata: failed to download the item"
                                      << itemName << "hosted in" << path;

        QFile::remove(tempPath);

        return false;
    }

    const bool loaded = meta.load(tempPath);

    QFile::remove(tempPath);

    if (!loaded)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getMetadata: failed to read the metadata of the item"
                                      << itemName;

        return false;
    }

    return true;
}

bool WpdCamera::getFreeSpace(qint64& bytesSize, qint64& bytesAvail)
{
    if (!WpdCameraBridge::freeSpace(d->bridge, bytesSize, bytesAvail))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::getFreeSpace: failed to fetch the storage free space";

        return false;
    }

    return true;
}

bool WpdCamera::getPreview(QImage& preview)
{
    // The live preview from the camera device is not supported by this
    // driver, like the tethered capture (bug 499726).

    Q_UNUSED(preview);

    return false;
}

bool WpdCamera::capture(CamItemInfo& itemInfo)
{
    Q_UNUSED(itemInfo);

    // The tethered capture is a separate feature, which is not
    // implemented through the WPD driver yet (bug 499726).

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::capture: the tethered capture is not supported";

    return false;
}

bool WpdCamera::downloadItem(const QString& folder, const QString& itemName, const QString& saveFile)
{
    const QString path = normalizedFolderPath(folder);

    if (!WpdCameraBridge::downloadItem(d->bridge, path, itemName, saveFile))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::downloadItem: failed to download the item"
                                      << itemName << "hosted in" << path;

        return false;
    }

    // Restore the item modification time on the downloaded file, as the
    // GPhoto2 driver does.

    CamItemInfo info;

    if (WpdCameraBridge::findItemInfo(d->bridge, path, itemName, info) && info.ctime.isValid())
    {
        DFileOperations::setModificationTime(saveFile, info.ctime);
        DFileOperations::setCreationTime(saveFile, info.ctime);
    }

    return true;
}

bool WpdCamera::deleteItem(const QString& folder, const QString& itemName)
{
    if (!m_deleteSupport)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::deleteItem: the device does not support the file deletion";

        return false;
    }

    const QString path = normalizedFolderPath(folder);

    if (!WpdCameraBridge::deleteItem(d->bridge, path, itemName))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::deleteItem: failed to delete the item"
                                      << itemName << "hosted in" << path;

        return false;
    }

    return true;
}

bool WpdCamera::uploadItem(const QString& folder, const QString& itemName,
                           const QString& localFile, CamItemInfo& itemInfo)
{
    if (!m_uploadSupport)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::uploadItem: the device does not support the file upload";

        return false;
    }

    const QString path = normalizedFolderPath(folder);

    if (!WpdCameraBridge::uploadItem(d->bridge, path, itemName, localFile, itemInfo))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::uploadItem: failed to upload the local file"
                                      << localFile << "to the portable device";

        return false;
    }

    itemInfo.mime = mimeType(itemInfo.name.section(QLatin1Char('.'), -1).toLower());

    return true;
}

bool WpdCamera::cameraSummary(QString& summary)
{
    if (d->device.deviceName.isEmpty())
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::cameraSummary: the portable device is not connected";

        return false;
    }

    QStringList lines;

    lines << QLatin1String("Device name: ")       + d->device.deviceName;

    if (!d->device.manufacturer.isEmpty())
    {
        lines << QLatin1String("Manufacturer: ")   + d->device.manufacturer;
    }

    if (!d->device.model.isEmpty())
    {
        lines << QLatin1String("Model: ")          + d->device.model;
    }

    if (!d->device.serialNumber.isEmpty())
    {
        lines << QLatin1String("Serial number: ") + d->device.serialNumber;
    }

    if (!d->device.firmwareVersion.isEmpty())
    {
        lines << QLatin1String("Firmware: ")      + d->device.firmwareVersion;
    }

    if (!d->device.deviceType.isEmpty())
    {
        lines << QLatin1String("Device type: ")   + d->device.deviceType;
    }

    lines << QLatin1String("Driver: Windows Portable Devices");

    summary = lines.join(QLatin1Char('\n'));

    return true;
}

bool WpdCamera::cameraManual(QString& manual)
{
    // The portable devices do not report a device manual: the manual is
    // not available through this driver.

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::cameraManual: not available with WPD";

    Q_UNUSED(manual);

    return false;
}

bool WpdCamera::cameraAbout(QString& about)
{
    about = QLatin1String("digiKam Windows Portable Devices camera driver");

    return true;
}

bool WpdCamera::setLockItem(const QString& folder, const QString& itemName, bool lock)
{
    // The object protection is not supported by this driver.

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCamera::setLockItem: not supported";

    Q_UNUSED(folder);
    Q_UNUSED(itemName);
    Q_UNUSED(lock);

    return false;
}

} // namespace Digikam

#endif // Q_OS_WIN
