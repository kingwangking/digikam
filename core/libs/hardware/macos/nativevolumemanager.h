/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Native MacOS storage volumes detection with DiskArbitration
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QObject>
#include <QString>

// Q_MOC_RUN: moc does not know Qt's platform macros, so without it the
// Q_OBJECT below is skipped; CMakeLists.txt only builds this inside if(APPLE).
#if defined(Q_OS_MACOS) || defined(Q_MOC_RUN)

// Qt includes

#include <QList>

// Local includes

#include "digikam_export.h"

namespace Digikam
{

/**
 * Native MacOS storage volumes detection through the DiskArbitration
 * framework, as the Solid MacOS backend does not report the removable
 * and hotpluggable flags of the external storage devices (bugs 396115
 * and 441170).
 *
 * The singleton enumerates the volumes mounted on the computer, and
 * reports the disk hotplug, mount, and unmount events with a Qt signal.
 * The storage menus use the volume mount path as the device identity,
 * and the volume UUID is resolved with the nativeVolumeUUID() lookup,
 * which reads the same IOKit UUID property as the Solid MacOS backend:
 * the volume identity stays compatible with the Solid based collection
 * identifiers and download history fingerprints in the database.
 *
 * The class lives on the application main thread, where the
 * DiskArbitration notifications are delivered. The volume listing is a
 * synchronous enumeration of the mounted file systems, which is called
 * on the main thread by the storage menus.
 */
class DIGIKAM_EXPORT NativeVolumeManager : public QObject
{
    Q_OBJECT

public:

    /**
     * A storage volume enumerated by the DiskArbitration framework.
     */
    struct Volume
    {
        /// The volume mount path, like /Volumes/UNTITLED.
        QString mountPath;

        /// The volume name, like UNTITLED.
        QString name;

        /// The volume UUID read from the IOKit media, as the Solid backend.
        QString uuid;

        /// The volume file system type, like exfat.
        QString fileSystem;

        /// The media size in bytes.
        quint64 size = 0;

        /// The media is removable, like a plugged card.
        bool isRemovable = false;

        /// The media can be ejected.
        bool isEjectable = false;

        /// The device is internal to the computer.
        bool isInternal = false;

        /// The volume is mounted from the network.
        bool isNetwork = false;

        /// The media type, like SDXC for a plugged SD card.
        QString mediaType;

        /// The device protocol, like USB or FireWire.
        QString deviceProtocol;
    };

    /// The list of the storage volumes mounted on the computer.
    using VolumeList = QList<Volume>;

public:

    /**
     * Return the unique manager instance. The instance is created on the
     * first call and lives for the whole application session.
     */
    static NativeVolumeManager* instance();

    /**
     * Destructor. Release the DiskArbitration session handles.
     */
    ~NativeVolumeManager() override;

    /**
     * Return the storage volumes mounted on the computer, including the
     * boot volume, which the collection manager needs to resolve the
     * paths through the firmlink. The listing is a synchronous
     * enumeration, which is called on the application main thread.
     */
    VolumeList volumes();

Q_SIGNALS:

    /**
     * Emitted when a volume has been mounted or unmounted, or when a
     * disk has been connected to or disconnected from the computer.
     */
    void signalVolumesChanged();

private:

    explicit NativeVolumeManager(QObject* const parent = nullptr);

    /**
     * Called by the platform bridge on the main thread when a disk has
     * appeared or disappeared, or when a disk description has changed.
     */
    void volumesChanged();

private:

    class Private;
    Private* const d = nullptr;

    friend struct NativeVolumeManagerBridgeAccess;
};

} // namespace Digikam

#endif // Q_OS_MACOS
