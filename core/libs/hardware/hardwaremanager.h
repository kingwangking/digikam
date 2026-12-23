/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : common hardware facade for the storage volumes and cameras
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QList>
#include <QObject>
#include <QString>

// Local includes

#include "digikam_export.h"

namespace Digikam
{

/**
 * Common hardware facade for the storage volumes and the cameras.
 *
 * The storage menus, the collection manager, and the import backend
 * enumerate the hardware through this facade only. Under MacOS, the
 * volumes are enumerated through the DiskArbitration framework (bugs
 * 396115 and 441170), and the cameras through ImageCaptureCore: see
 * bug 393416 for details. Under Windows, the volumes are enumerated
 * through the native drive enumeration (bugs 431107 and 447861), the
 * volume identities are the native volume GUIDs, and the cameras are
 * enumerated through the Windows Portable Devices detection (bug
 * 388137). On the other platforms, the Solid library is used.
 *
 * The class lives on the application main thread.
 */
class DIGIKAM_EXPORT HardwareManager : public QObject
{
    Q_OBJECT

public:

    /**
     * A storage volume enumerated by the hardware facade.
     */
    struct Volume
    {
        /// The volume kind, as listed by the import menus.
        enum Kind
        {
            UnknownKind,       ///< Not an import source for the menus: internal partition, optical disc, ...
            UsbDiskKind,       ///< A removable mass storage disk.
            CardReaderKind     ///< A memory card mounted through a card reader.
        };

        /// The memory card kind, when the volume is a card.
        enum CardKind
        {
            GenericCard,       ///< The card type is not known precisely.
            CompactFlash,      ///< A CompactFlash card.
            MemoryStick,       ///< A Memory Stick card.
            SmartMedia,        ///< A SmartMedia card.
            SdMmc,             ///< A SD or MMC card.
            Xd                 ///< A xD card.
        };

        /// The device identity: the Solid device UDI, the MacOS mount
        /// path, or the Windows volume GUID.
        QString udi;

        /// The volume mount path.
        QString mountPath;

        /// The volume label (think of CDs).
        QString label;

        /// The user visible device name or label, as shown in the import menus.
        QString displayLabel;

        /// The volume UUID.
        QString uuid;

        /// The icon name for the volume, possibly empty.
        QString iconName;

        /// The volume size in bytes.
        quint64 size = 0;

        bool isMounted       = false;    ///< The volume is mounted.
        bool isRemovable     = false;    ///< The media can be removed.
        bool isHotpluggable  = false;    ///< The device can be unplugged at run time.
        bool isEjectable     = false;    ///< The media can be ejected.
        bool isInternal      = false;    ///< The device is internal to the computer.
        bool isOpticalDisc   = false;    ///< The media is an optical disc.
        bool isIgnored       = false;    ///< The device is ignored by the desktop.
        bool isCameraVolume  = false;    ///< The volume is hosted by a camera.
        bool isUsb           = false;    ///< The device is connected through USB.

        Kind     kind     = UnknownKind;
        CardKind cardKind = GenericCard;
    };

    /// The list of the storage volumes enumerated by the hardware facade.
    using VolumeList = QList<Volume>;

    /**
     * A camera enumerated by the hardware facade.
     */
    struct Camera
    {
        /// The device identity: the Solid device UDI.
        QString udi;

        /// The user visible camera name.
        QString displayName;

        /// The icon name for the camera, possibly empty.
        QString iconName;

        /// The USB vendor id, as used by libgphoto2.
        int vendorId = 0;

        /// The USB product id, as used by libgphoto2.
        int productId = 0;
    };

    /// The list of the cameras enumerated by the hardware facade.
    using CameraList = QList<Camera>;

public:

    /**
     * Return the unique manager instance. The instance is created on the
     * first call and lives for the whole application session.
     */
    static HardwareManager* instance();

    /**
     * Destructor.
     */
    ~HardwareManager() override;

    /**
     * Return the storage volumes mounted on the computer, including the
     * volumes which are not import sources for the menus, like the
     * internal partitions: the callers filter the volumes on the kind.
     */
    VolumeList volumes();

    /**
     * Return the UUID of the storage volume hosting the given path, or
     * a null string when the volume has no UUID.
     */
    QString volumeUUID(const QString& path);

    /**
     * Return the cameras connected to the computer. The cameras
     * enumerated with ImageCaptureCore under MacOS are not reported
     * here: see digikamapp_camera.cpp.
     */
    CameraList cameras();

    /**
     * Fill the camera description for the given device identity.
     * Return false when the identity does not describe a supported
     * camera.
     */
    bool cameraInfo(const QString& udi, Camera& camera);

    /**
     * Ensure the volume described by the device identity is accessible,
     * mounting it when needed. Return false with an error message when
     * the volume cannot be accessed.
     */
    bool requestVolumeAccess(const QString& udi, QString& mountPath, QString& errorMessage);

Q_SIGNALS:

    /**
     * Emitted when a storage volume has been mounted or unmounted, or
     * when a device has been connected to or disconnected from the
     * computer.
     */
    void signalHardwareChanged();

private:

    explicit HardwareManager(QObject* const parent = nullptr);

private:

    static HardwareManager* m_instance;
};

} // namespace Digikam
