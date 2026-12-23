/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera interface
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Local includes

#include "dkcamera.h"

// Q_MOC_RUN: moc does not know Qt's platform macros, so without it the
// Q_OBJECT below is skipped; CMakeLists.txt only builds this inside if(WIN32).
#if defined(Q_OS_WIN) || defined(Q_MOC_RUN)

namespace Digikam
{

/**
 * @brief Windows Portable Devices camera implementation of abstract type DKCamera.
 *
 * The class gives access to the camera and phone devices connected to the
 * computer under Windows through the native Windows Portable Devices API,
 * as the GPhoto2 based class do for instance. The portable devices host
 * their contents through the WPD object model, not through a file system
 * path: the devices without a drive letter, like the MTP phones, are
 * handled like the cameras here (bug 463578). All the virtual methods
 * re-implemented here are called synchronously from the CameraController
 * worker thread: the WPD session lives in the platform private
 * implementation.
 */
class WpdCamera : public DKCamera
{
    Q_OBJECT

public:

    /**
     * Create the camera instance with the given title, model, port, and path.
     */
    explicit WpdCamera(const QString& title, const QString& model,
                       const QString& port, const QString& path);

    /**
     * Return true if the port value is a native WPD device path. This is
     * the identity used by the Windows native camera driver, as the usb:
     * port scheme is for the GPhoto2 driver.
     */
    static bool isWpdPort(const QString& port);

    /**
     * Destructor. Release the WPD device session and the bridge.
     */
    ~WpdCamera()                                                                                                       override;

    /**
     * Return the MD5 sum identity of the camera device.
     */
    QByteArray                 cameraMD5ID()                                                                           override;

    /**
     * Return the camera driver type used in backend.
     */
    DKCamera::CameraDriverType cameraDriverType()                                                                      override;

    /**
     * Connect to the portable device and initialize the WPD bridge.
     */
    bool doConnect()                                                                                                   override;

    /**
     * Cancel the operation in progress on the portable device.
     */
    void cancel()                                                                                                      override;

    /**
     * Fetch the list of folders hosted in the given camera folder path.
     */
    bool getFolders(const QString& folder)                                                                             override;

    /**
     * Fetch the list of item information hosted in the given camera folder.
     */
    bool getItemsInfoList(const QString& folder, bool useMetadata, CamItemInfoList& infoList)                          override;

    /**
     * Fetch the item information from camera through the WPD bridge.
     */
    void getItemInfo(const QString& folder, const QString& itemName, CamItemInfo& info, bool useMetadata)             override;

    /**
     * Fetch the item thumbnail image from camera.
     */
    bool getThumbnail(const QString& folder, const QString& itemName, QImage& thumbnail)                              override;

    /**
     * Fetch the item metadata from camera.
     */
    bool getMetadata(const QString& folder, const QString& itemName, DMetadata& meta)                                 override;

    /**
     * Fetch the free space available on the portable device storages.
     */
    bool getFreeSpace(qint64& bytesSize, qint64& bytesAvail)                                                           override;

    /**
     * Fetch the preview image from the camera device.
     */
    bool getPreview(QImage& preview)                                                                                  override;

    /**
     * Take a picture with the camera device if the capture is supported.
     */
    bool capture(CamItemInfo& itemInfo)                                                                                override;

    /**
     * Download the item from camera to the local file path.
     */
    bool downloadItem(const QString& folder, const QString& itemName, const QString& saveFile)                         override;

    /**
     * Delete the item hosted in the portable device.
     */
    bool deleteItem(const QString& folder, const QString& itemName)                                                    override;

    /**
     * Upload the local file to the portable device if the upload is supported.
     */
    bool uploadItem(const QString& folder, const QString& itemName,
                    const QString& localFile, CamItemInfo& itemInfo)                                                  override;

    /**
     * Return the camera device summary information.
     */
    bool cameraSummary(QString& summary)                                                                               override;

    /**
     * Return the camera device manual information.
     */
    bool cameraManual(QString& manual)                                                                                override;

    /**
     * Return the camera device about information.
     */
    bool cameraAbout(QString& about)                                                                                  override;

    /**
     * Lock or unlock the item hosted in the portable device.
     */
    bool setLockItem(const QString& folder, const QString& itemName, bool lock)                                        override;

Q_SIGNALS:

    /**
     * Emitted when the portable device has reported a new object, like
     * a picture taken while the device stays connected. The parameter
     * is the persistent unique identifier of the parent object
     * reported by the device. The import does not use the events yet:
     * this is the groundwork of the tethered capture (bug 499726).
     */
    void signalObjectAdded(const QString& parentPersistentId);

    /**
     * Emitted when the portable device has reported a removed object,
     * with the persistent unique identifier of the parent object.
     */
    void signalObjectRemoved(const QString& parentPersistentId);

    /**
     * Emitted when the portable device has reported an updated
     * object, with the persistent unique identifier of the parent
     * object.
     */
    void signalObjectUpdated(const QString& parentPersistentId);

    /**
     * Emitted when the portable device has asked for a reset: the
     * session is likely unusable, and the camera should be
     * reconnected.
     */
    void signalDeviceReset();

    /**
     * Emitted when the portable device has reported new capabilities,
     * like the storages plugged after the connection.
     */
    void signalCapabilitiesUpdated();

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace Digikam

#endif // Q_OS_WIN
