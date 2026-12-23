/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-09
 * Description : Apple ImageCaptureCore camera interface private include
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Local includes

#include "capturecorecamera.h"

// Qt includes

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QImage>
#include <QString>
#include <QStringList>

// Local includes

#include "digikam_debug.h"
#include "dmetadata.h"

namespace Digikam
{

/**
 * Identity and capability snapshot of the camera device connected through the
 * ImageCaptureCore bridge. The structure is filled by the bridge at connection
 * time, and is used to configure the DKCamera feature switches and to build
 * the device summary shown to the user.
 */
struct CaptureCoreDeviceInfo
{
    QString     deviceName;
    QString     deviceUuid;
    QString     deviceKind;
    QString     deviceTransport;
    QStringList capabilities;

    int  batteryLevel          = -1;
    bool batteryLevelAvailable = false;
    bool canDeleteOneFile      = false;
    bool canReceiveFile        = false;
    bool canTakePicture        = false;
};

/**
 * Bridge API between the C++ CaptureCoreCamera implementation and the
 * Objective-C ImageCaptureCore bridge living in the MacOS private
 * implementation. The bridge owns the device browser and the camera device
 * delegates, and marshals the synchronous DKCamera requests to the main run
 * loop where the ImageCaptureCore delegate callbacks are delivered. The
 * camera device is identified by its ImageCaptureCore UUID, which is the
 * port value used by the CaptureCoreCamera instances.
 */
namespace CaptureCoreBridge
{

    /**
     * Create the bridge targeting the camera device with the given UUID.
     * The caller owns the returned handle and must release it with destroy().
     */
    void* create(const QString& deviceUuid);

    /**
     * Browse the camera devices, connect to the device matching the bridge
     * UUID, and open a session on it. The call blocks the DKCamera worker
     * thread until the device is connected or the timeout is reached in
     * milliseconds. Return true if the session is opened on the device.
     */
    bool connectCamera(void* bridge, int timeoutMs);

    /**
     * Close the session on the connected camera device.
     */
    void disconnectCamera(void* bridge);

    /**
     * Cancel the bridge operation in progress and unblock the worker thread.
     */
    void cancelOperations(void* bridge);

    /**
     * Release the ImageCaptureCore device handles and destroy the bridge.
     */
    void destroy(void* bridge);

    /**
     * Fill the structure with the identity, the battery level, and the
     * capability flags of the connected camera device.
     */
    bool deviceInfo(void* bridge, CaptureCoreDeviceInfo& info);

    /**
     * Wait until the camera device content catalog enumeration is complete,
     * or the timeout is reached in milliseconds. The contents of a device
     * are only addressable when the catalog enumeration is complete.
     */
    bool waitForContent(void* bridge, int timeoutMs);

    /**
     * Collect the names of the sub-folders hosted in the given virtual
     * folder path, where "/" is the root of the device contents. The ok flag
     * is set to false when the folder cannot be found or the session is not
     * opened.
     */
    QStringList subFolderNames(void* bridge, const QString& folder, bool& ok);

    /**
     * Fill the list with the information of the files directly hosted in the
     * given virtual folder path, as provided by the ImageCaptureCore item
     * properties.
     */
    bool listItemsInfo(void* bridge, const QString& folder, CamItemInfoList& infos);

    /**
     * Find the item hosted in the given virtual folder path and fill its
     * information.
     */
    bool findItemInfo(void* bridge, const QString& folder, const QString& itemName, CamItemInfo& info);

    /**
     * Request the embedded JPEG thumbnail data of the item hosted in the
     * given virtual folder path, and convert it to an image.
     */
    bool itemThumbnail(void* bridge, const QString& folder, const QString& itemName,
                       int timeoutMs, QImage& thumbnail);

    /**
     * Download the item hosted in the given virtual folder path to the local
     * file path.
     */
    bool downloadFile(void* bridge, const QString& folder, const QString& itemName,
                      const QString& saveFile, int timeoutMs);

    /**
     * Delete the item hosted in the given virtual folder path.
     */
    bool deleteFile(void* bridge, const QString& folder, const QString& itemName, int timeoutMs);

    /**
     * Upload the local file to the camera device. ImageCaptureCore does not
     * take a target folder in parameter: the device decides where the file
     * is stored, and the landed virtual folder path is returned to fill the
     * item information.
     */
    bool uploadFile(void* bridge, const QString& localFile, const QString& itemName,
                    int timeoutMs, QString& landedFolder);

    /**
     * Take a picture with the camera device while it is tethered, and fill
     * the information of the new item.
     */
    bool takePicture(void* bridge, int timeoutMs, CamItemInfo& info);

} // namespace CaptureCoreBridge

class Q_DECL_HIDDEN CaptureCoreCamera::Private
{
public:

    Private()  = default;
    ~Private() = default;

public:

    /**
     * Opaque handle to the Objective-C bridge living in the MacOS private
     * implementation. The bridge owns the ImageCaptureCore device browser,
     * the camera device delegates, and the run-loop thread. No Objective-C
     * type can appear in this C++ header.
     */
    void* bridge = nullptr;

    /// Set when cancel() has been invoked by the worker thread.
    bool  cancelled = false;

    /**
     * Device identity and capability snapshot filled by the bridge when the
     * camera device is connected.
     */
    CaptureCoreDeviceInfo device;
};

} // namespace Digikam
