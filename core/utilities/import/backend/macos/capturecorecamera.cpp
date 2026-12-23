/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-09
 * Description : Apple ImageCaptureCore camera interface implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "capturecorecamera_p.h"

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

    /// Timeout in milliseconds to connect a camera device through the
    /// ImageCaptureCore bridge, covering the device enumeration and the
    /// session opening. A locked or sleeping Apple device can be delivered
    /// by ImageCaptureCore tens of seconds after the browsing started, so
    /// the timeout is kept long enough to cover that delay.

    const int s_connectTimeoutMs = 60000;

    /// Timeout in milliseconds to wait for the device content catalog
    /// enumeration. The contents of an Apple device are only enumerated once
    /// its media is unlocked, which can happen long after the session is
    /// opened.

    const int s_contentTimeoutMs = 120000;

    /// Timeout in milliseconds for the item thumbnail requests.

    const int s_thumbnailTimeoutMs = 60000;

    /// Timeout in milliseconds for the item deletion and the tethered capture.

    const int s_deleteTimeoutMs = 60000;
    const int s_captureTimeoutMs = 60000;

    /// Timeout in milliseconds for the file transfers. The downloads and the
    /// uploads of large video files over the camera transport can take a
    /// long time.

    const int s_downloadTimeoutMs = 600000;
    const int s_uploadTimeoutMs = 600000;

    /**
     * Normalize a virtual folder path of the ImageCaptureCore device content
     * tree: the empty path and "/" both address the root of the contents,
     * and the trailing slash is dropped, as the folder paths are passed back
     * and forth between the camera controller and the import user interface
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

CaptureCoreCamera::CaptureCoreCamera(const QString& title, const QString& model,
                                     const QString& port, const QString& path)
    : DKCamera(title, model, port, path),
      d       (new Private)
{
    // The ImageCaptureCore device UUID used as the camera port is the stable
    // identity of the device across the sessions.

    m_uuid = port;
}

CaptureCoreCamera::~CaptureCoreCamera()
{
    if (d->bridge)
    {
        CaptureCoreBridge::destroy(d->bridge);
        d->bridge = nullptr;
    }

    delete d;
}

DKCamera::CameraDriverType CaptureCoreCamera::cameraDriverType()
{
    return DKCamera::ImageCaptureCoreDriver;
}

QByteArray CaptureCoreCamera::cameraMD5ID()
{
    QByteArray md5data;

    // We don't use camera title from digiKam settings panel to compute MD5 fingerprint,
    // because it can be changed by users between session.

    QCryptographicHash md5(QCryptographicHash::Md5);

    // The ImageCaptureCore device UUID is the stable identity of the camera
    // device across the sessions, as the Solid volume UUID is for the UMS
    // driver: the download history stays valid whatever the USB port used.
    // The UUID is only known once the device is connected: the model and the
    // path are used as the fallback before the connection.

    if (!d->device.deviceUuid.isEmpty())
    {
        md5.addData(d->device.deviceUuid.toUtf8());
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

bool CaptureCoreCamera::isDeviceUuidPort(const QString& port)
{
    return !QUuid::fromString(port).isNull();
}

bool CaptureCoreCamera::doConnect()
{
    if (!d->bridge)
    {
        d->bridge = CaptureCoreBridge::create(port());
    }

    if (!CaptureCoreBridge::connectCamera(d->bridge, s_connectTimeoutMs))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::doConnect: failed to connect to the camera device"
                                       << port() << "through the ImageCaptureCore bridge";

        return false;
    }

    if (!CaptureCoreBridge::deviceInfo(d->bridge, d->device))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::doConnect: failed to fetch the information of the camera device"
                                       << port();

        return false;
    }

    // Configure the DKCamera feature switches with the capabilities reported
    // by the device. The thumbnails are always supported: the
    // ImageCaptureCore devices deliver an embedded thumbnail for each item.

    m_thumbnailSupport     = true;
    m_deleteSupport       = d->device.canDeleteOneFile;
    m_uploadSupport       = d->device.canReceiveFile;
    m_captureImageSupport = d->device.canTakePicture;

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::doConnect: camera device connected through the ImageCaptureCore bridge"
                                  << "capabilities" << d->device.capabilities;

    return true;
}

void CaptureCoreCamera::cancel()
{
    d->cancelled = true;

    // Unblock the worker thread waiting on a bridge operation and cancel
    // the operation in progress on the camera device.

    if (d->bridge)
    {
        CaptureCoreBridge::cancelOperations(d->bridge);
    }
}

bool CaptureCoreCamera::getFolders(const QString& folder)
{
    const QString path = normalizedFolderPath(folder);

    if (!CaptureCoreBridge::waitForContent(d->bridge, s_contentTimeoutMs))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getFolders: the camera device content catalog is not ready for"
                                      << path;

        return false;
    }

    bool ok                  = false;
    const QStringList subFolders = CaptureCoreBridge::subFolderNames(d->bridge, path, ok);

    if (!ok)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getFolders: failed to list the folders hosted in"
                                      << path;

        return false;
    }

    if (subFolders.isEmpty())
    {
        return true;
    }

    // The sub-folder paths are reported with a trailing slash, as the GPhoto2
    // driver does, so the camera controller keeps the same folder path
    // scheme for every driver.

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

bool CaptureCoreCamera::getItemsInfoList(const QString& folder, bool useMetadata, CamItemInfoList& infoList)
{
    // The ImageCaptureCore item properties already carry the values computed
    // from the file metadata on the device, like the dimensions and the
    // creation dates: the useMetadata hint is not needed for the listing.

    Q_UNUSED(useMetadata);

    const QString path = normalizedFolderPath(folder);

    if (!CaptureCoreBridge::waitForContent(d->bridge, s_contentTimeoutMs))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getItemsInfoList: the camera device content catalog is not ready for"
                                      << path;

        return false;
    }

    if (!CaptureCoreBridge::listItemsInfo(d->bridge, path, infoList))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getItemsInfoList: failed to list the items hosted in"
                                      << path;

        return false;
    }

    for (CamItemInfo& info : infoList)
    {
        info.mime = mimeType(info.name.section(QLatin1Char('.'), -1).toLower());
    }

    return true;
}

void CaptureCoreCamera::getItemInfo(const QString& folder, const QString& itemName, CamItemInfo& info, bool useMetadata)
{
    Q_UNUSED(useMetadata);

    const QString path = normalizedFolderPath(folder);

    if (!CaptureCoreBridge::findItemInfo(d->bridge, path, itemName, info))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getItemInfo: failed to find the item"
                                      << itemName << "hosted in" << path;

        return;
    }

    info.mime = mimeType(info.name.section(QLatin1Char('.'), -1).toLower());
}

bool CaptureCoreCamera::getThumbnail(const QString& folder, const QString& itemName, QImage& thumbnail)
{
    const QString path = normalizedFolderPath(folder);

    if (!CaptureCoreBridge::itemThumbnail(d->bridge, path, itemName, s_thumbnailTimeoutMs, thumbnail))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getThumbnail: failed to fetch the thumbnail of the item"
                                      << itemName << "hosted in" << path;

        return false;
    }

    return !thumbnail.isNull();
}

bool CaptureCoreCamera::getMetadata(const QString& folder, const QString& itemName, DMetadata& meta)
{
    const QString path = normalizedFolderPath(folder);

    // The ImageCaptureCore framework delivers a decoded metadata dictionary
    // for each item, not the raw Exif blob expected by the DMetadata
    // container: the item is transferred to a temporary file through the
    // download request, like the GPhoto2 driver does with the camera files,
    // and the metadata are read from the downloaded file. The transfer covers
    // the whole item, so the download timeout covers the large files.

    const QString tempTemplate(QLatin1String("%1Camera-XXXXXX.digikamtempfile.%2"));

    QTemporaryFile tempFile(tempTemplate.arg(QDir::tempPath(), itemName));

    if (!tempFile.open())
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getMetadata: failed to create a temporary file for the item"
                                      << itemName;

        return false;
    }

    const QString tempPath = tempFile.fileName();

    tempFile.close();

    if (!CaptureCoreBridge::downloadFile(d->bridge, path, itemName, tempPath, s_downloadTimeoutMs))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getMetadata: failed to download the item"
                                      << itemName << "hosted in" << path;

        QFile::remove(tempPath);

        return false;
    }

    const bool loaded = meta.load(tempPath);

    QFile::remove(tempPath);

    if (!loaded)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getMetadata: failed to read the metadata of the item"
                                      << itemName;

        return false;
    }

    return true;
}

bool CaptureCoreCamera::getFreeSpace(qint64& bytesSize, qint64& bytesAvail)
{
    Q_UNUSED(bytesSize);
    Q_UNUSED(bytesAvail);

    // The ImageCaptureCore framework does not report the storage capacity of
    // the camera devices: the free space is not available through this
    // driver.

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::getFreeSpace: not available with ImageCaptureCore";

    return false;
}

bool CaptureCoreCamera::getPreview(QImage& preview)
{
    // The live preview from the camera device is not supported by this driver.

    Q_UNUSED(preview);

    return false;
}

bool CaptureCoreCamera::capture(CamItemInfo& itemInfo)
{
    if (!m_captureImageSupport)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::capture: the camera device does not support the tethered capture";

        return false;
    }

    if (!CaptureCoreBridge::takePicture(d->bridge, s_captureTimeoutMs, itemInfo))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::capture: failed to take a picture with the camera device";

        return false;
    }

    itemInfo.mime = mimeType(itemInfo.name.section(QLatin1Char('.'), -1).toLower());

    return true;
}

bool CaptureCoreCamera::downloadItem(const QString& folder, const QString& itemName, const QString& saveFile)
{
    const QString path = normalizedFolderPath(folder);

    if (!CaptureCoreBridge::downloadFile(d->bridge, path, itemName, saveFile, s_downloadTimeoutMs))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::downloadItem: failed to download the item"
                                      << itemName << "hosted in" << path;

        return false;
    }

    // Restore the item modification time on the downloaded file, as the
    // GPhoto2 driver does.

    CamItemInfo info;

    if (CaptureCoreBridge::findItemInfo(d->bridge, path, itemName, info) && info.ctime.isValid())
    {
        DFileOperations::setModificationTime(saveFile, info.ctime);
        DFileOperations::setCreationTime(saveFile, info.ctime);
    }

    return true;
}

bool CaptureCoreCamera::deleteItem(const QString& folder, const QString& itemName)
{
    if (!m_deleteSupport)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::deleteItem: the camera device does not support the file deletion";

        return false;
    }

    const QString path = normalizedFolderPath(folder);

    if (!CaptureCoreBridge::deleteFile(d->bridge, path, itemName, s_deleteTimeoutMs))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::deleteItem: failed to delete the item"
                                      << itemName << "hosted in" << path;

        return false;
    }

    return true;
}

bool CaptureCoreCamera::uploadItem(const QString& folder, const QString& itemName,
                                   const QString& localFile, CamItemInfo& itemInfo)
{
    // ImageCaptureCore uploads the files at the location decided by the
    // device: the target folder argument cannot be honored.

    Q_UNUSED(folder);

    if (!m_uploadSupport)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::uploadItem: the camera device does not support the file upload";

        return false;
    }

    QString landedFolder;

    if (!CaptureCoreBridge::uploadFile(d->bridge, localFile, itemName, s_uploadTimeoutMs, landedFolder))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::uploadItem: failed to upload the local file"
                                      << localFile << "to the camera device";

        return false;
    }

    const QString path = normalizedFolderPath(landedFolder);

    if (!CaptureCoreBridge::findItemInfo(d->bridge, path, itemName, itemInfo))
    {
        // The uploaded file is not visible in the device contents yet: report
        // the minimum item information.

        itemInfo.folder = path;
        itemInfo.name   = itemName;
    }

    itemInfo.mime = mimeType(itemInfo.name.section(QLatin1Char('.'), -1).toLower());

    return true;
}

bool CaptureCoreCamera::cameraSummary(QString& summary)
{
    if (d->device.deviceUuid.isEmpty())
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::cameraSummary: the camera device is not connected";

        return false;
    }

    QStringList lines;

    lines << QLatin1String("Device name: ")     + d->device.deviceName;
    lines << QLatin1String("Device UUID: ")     + d->device.deviceUuid;

    if (!d->device.deviceKind.isEmpty())
    {
        lines << QLatin1String("Device kind: ") + d->device.deviceKind;
    }

    if (!d->device.deviceTransport.isEmpty())
    {
        lines << QLatin1String("Device transport: ") + d->device.deviceTransport;
    }

    if (d->device.batteryLevelAvailable)
    {
        lines << QLatin1String("Battery level: ") + QString::number(d->device.batteryLevel) + QLatin1String("%");
    }

    if (!d->device.capabilities.isEmpty())
    {
        lines << QLatin1String("Device capabilities: ") + d->device.capabilities.join(QLatin1String(", "));
    }

    lines << QLatin1String("Driver: Apple ImageCaptureCore");

    summary = lines.join(QLatin1Char('\n'));

    return true;
}

bool CaptureCoreCamera::cameraManual(QString& manual)
{
    // The ImageCaptureCore framework does not report a device manual: the
    // manual is not available through this driver.

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::cameraManual: not available with ImageCaptureCore";

    Q_UNUSED(manual);

    return false;
}

bool CaptureCoreCamera::cameraAbout(QString& about)
{
    about = QLatin1String("digiKam Apple ImageCaptureCore camera driver");

    return true;
}

bool CaptureCoreCamera::setLockItem(const QString& folder, const QString& itemName, bool lock)
{
    // The object protection is not supported by this driver.

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera::setLockItem: not supported";

    Q_UNUSED(folder);
    Q_UNUSED(itemName);
    Q_UNUSED(lock);

    return false;
}

} // namespace Digikam
