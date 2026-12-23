/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-09
 * Description : Apple ImageCaptureCore camera interface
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
// Q_OBJECT below is skipped; CMakeLists.txt only builds this inside if(APPLE).
#if defined(Q_OS_MACOS) || defined(Q_MOC_RUN)

namespace Digikam
{

/**
 * Apple ImageCaptureCore camera implementation of abstract type DKCamera.
 *
 * The class gives access to cameras connected to the computer under MacOS
 * through the native ImageCaptureCore framework, as the GPhoto2 based class
 * do for instance. All the virtual methods re-implemented here are called
 * synchronously from the CameraController worker thread: the asynchronous
 * delegate based ImageCaptureCore API is bridged behind the scenes in the
 * platform private implementation.
 */
class CaptureCoreCamera : public DKCamera
{
    Q_OBJECT

public:

    /**
     * Create the camera instance with the given title, model, port, and path.
     */
    explicit CaptureCoreCamera(const QString& title, const QString& model,
                               const QString& port, const QString& path);

    /**
     * Return true if the port value is an ImageCaptureCore camera device UUID.
     * This is the identity used by the MacOS native camera driver, as the
     * usb: port scheme is for the GPhoto2 driver.
     */
    static bool isDeviceUuidPort(const QString& port);

    /**
     * Destructor. Release the ImageCaptureCore device handles and the bridge.
     */
    ~CaptureCoreCamera()                                                                                               override;

    /**
     * Return the MD5 sum identity of the camera device.
     */
    QByteArray                 cameraMD5ID()                                                                           override;

    /**
     * Return the camera driver type used in backend.
     */
    DKCamera::CameraDriverType cameraDriverType()                                                                      override;

    /**
     * Connect to the camera device and initialize the ImageCaptureCore bridge.
     */
    bool doConnect()                                                                                                   override;

    /**
     * Cancel the ImageCaptureCore operation in progress on the camera device.
     */
    void cancel()                                                                                                      override;

    /**
     * Fetch the list of folders hosted in the given camera folder path.
     */
    bool getFolders(const QString& folder)                                                                             override;

    /**
     * Fetch the list of item information hosted in the given camera folder.
     */
    bool getItemsInfoList(const QString& folder, bool useMetadata, CamItemInfoList& infoList)                           override;

    /**
     * Fetch the item information from camera through the ImageCaptureCore bridge.
     */
    void getItemInfo(const QString& folder, const QString& itemName, CamItemInfo& info, bool useMetadata)               override;

    /**
     * Fetch the item thumbnail image from camera.
     */
    bool getThumbnail(const QString& folder, const QString& itemName, QImage& thumbnail)                               override;

    /**
     * Fetch the item metadata from camera.
     */
    bool getMetadata(const QString& folder, const QString& itemName, DMetadata& meta)                                   override;

    /**
     * Fetch the free space available on the camera device storage.
     */
    bool getFreeSpace(qint64& bytesSize, qint64& bytesAvail)                                                           override;

    /**
     * Fetch the preview image from the camera device.
     */
    bool getPreview(QImage& preview)                                                                                   override;

    /**
     * Take a picture with the camera device if the capture is supported.
     */
    bool capture(CamItemInfo& itemInfo)                                                                                override;

    /**
     * Download the item from camera to the local file path.
     */
    bool downloadItem(const QString& folder, const QString& itemName, const QString& saveFile)                          override;

    /**
     * Delete the item hosted in the camera device.
     */
    bool deleteItem(const QString& folder, const QString& itemName)                                                     override;

    /**
     * Upload the local file to the camera device if the upload is supported.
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
     * Lock or unlock the item hosted in the camera device.
     */
    bool setLockItem(const QString& folder, const QString& itemName, bool lock)                                         override;

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace Digikam

#endif // Q_OS_MACOS
