/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera interface private include
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Local includes

#include "wpdcamera.h"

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

#ifdef Q_OS_WIN

namespace Digikam
{

/**
 * @brief Identity and capability snapshot of the portable device connected
 * through the WPD bridge.
 *
 * The class is filled by the bridge at connection time, and is used to
 * configure the DKCamera feature switches and to build the device
 * summary shown to the user.
 */
class Q_DECL_HIDDEN WpdDeviceInfo
{
public:

    QString deviceName;
    QString manufacturer;
    QString model;
    QString serialNumber;
    QString firmwareVersion;
    QString deviceType;

    bool canDeleteOneFile = false;
    bool canReceiveFile  = false;
    bool storagesFound   = false;
};

/**
 * @brief Bridge API between the C++ WpdCamera implementation and the Windows
 * Portable Devices session living in the Windows private implementation.
 * The bridge owns the WPD device session and the object id maps, and
 * resolves the virtual camera folder paths to the native WPD object ids.
 * The camera device is identified by its native WPD device path, which is
 * the port value used by the WpdCamera instances.
 */
namespace WpdCameraBridge
{

    /**
     * @brief Open a WPD session on the portable device with the given
     * device path, and fill the device information and capability
     * snapshot.
     *
     * The caller owns the returned handle and must release it with
     * close().
     *
     * @return Nullptr when the device cannot be opened.
     */
    void* open(const QString& devicePath, WpdDeviceInfo& info);

    /**
     * @brief Release the WPD session and the bridge handle.
     */
    void close(void* session);

    /**
     * @brief Cancel the operation in progress on the device.
     */
    void cancel(void* session);

    /**
     * @brief Fill the list with the names of the folders hosted in the
     * given camera folder path.
     *
     * The storage roots of the device are reported as the folders of
     * the root path.
     *
     * @return False when the folder cannot be listed.
     */
    bool listFolders(void* session, const QString& folder, QStringList& subFolders);

    /**
     * @brief Fill the list with the item information hosted in the given
     * camera folder path.
     *
     * @return False when the folder cannot be listed.
     */
    bool listItemsInfo(void* session, const QString& folder, CamItemInfoList& infoList);

    /**
     * @brief Fill the item information of the named item hosted in the
     * given camera folder path.
     *
     * @return False when the item cannot be found.
     */
    bool findItemInfo(void* session, const QString& folder, const QString& itemName, CamItemInfo& info);

    /**
     * @brief Fill the thumbnail image of the item.
     *
     * The embedded thumbnail resource is read first, and the still
     * images without a thumbnail resource fall back to a full download
     * scaled while it is read.
     *
     * @return False when the item does not provide a decodable image.
     */
    bool itemThumbnail(void* session, const QString& folder, const QString& itemName, QImage& thumbnail);

    /**
     * @brief Download the item hosted in the given camera folder path to
     * the local file path through the WPD resource stream.
     *
     * The transfer can be cancelled.
     *
     * @return False when the item cannot be transferred.
     */
    bool downloadItem(void* session, const QString& folder, const QString& itemName, const QString& saveFile);

    /**
     * @brief Upload the local file to the given camera folder path with
     * the given item name, and fill the item information of the created
     * object.
     *
     * @return False when the file cannot be uploaded.
     */
    bool uploadItem(void* session, const QString& folder, const QString& itemName,
                    const QString& localFile, CamItemInfo& itemInfo);

    /**
     * @brief Delete the item hosted in the given camera folder path.
     *
     * @return False when the item cannot be deleted.
     */
    bool deleteItem(void* session, const QString& folder, const QString& itemName);

    /**
     * @brief Fill the total size and the free space of the portable
     * device storages.
     *
     * @return False when the storages cannot be listed.
     */
    bool freeSpace(void* session, qint64& bytesSize, qint64& bytesAvail);

    /**
     * @brief Register the camera instance as the receiver of the device
     * object events reported by the WPD session, as the groundwork of
     * the tethered capture (bug 499726).
     *
     * The registration is released with close().
     *
     * @return False when the device does not report the events: the
     * import does not need them.
     */
    bool adviseEvents(void* session, WpdCamera* camera);

}

class Q_DECL_HIDDEN WpdCamera::Private
{
public:

    Private()  = default;
    ~Private() = default;

public:

    /// Opaque handle to the WPD session living in the Windows private
    /// implementation. No WPD type can appear in this C++ header.
    void* bridge = nullptr;

    /// The device information snapshot filled at connection time.
    WpdDeviceInfo device;
};

} // namespace Digikam

#endif // Q_OS_WIN
