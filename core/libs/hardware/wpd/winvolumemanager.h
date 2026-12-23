/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Native Windows storage volumes detection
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
// Q_OBJECT below is skipped; CMakeLists.txt only builds this inside if(WIN32).
#if defined(Q_OS_WIN) || defined(Q_MOC_RUN)

// Qt includes

#include <QList>

// Local includes

#include "digikam_export.h"
#include "hardwaremanager.h"

namespace Digikam
{

/**
 * @brief Native Windows storage volume detection through the Windows drive
 * enumeration, as the Solid Windows backend does not report the
 * removable and the hotpluggable flags of the external storage devices
 * (bugs 431107 and 447861), and misses the drives when the enumeration
 * races with the device notifications at the application start.
 *
 * The singleton enumerates the storage volumes mounted on the computer
 * with the native drive enumeration, and reports the volume arrivals
 * and removals with the WM_DEVICECHANGE messages. The volume identity
 * and the volume UUID reported through the common hardware facade are
 * the native volume GUIDs, which are stable across the replug events
 * and the drive letter changes (bug 398166).
 *
 * The backend is internal to the hardware object library: the
 * applications access the hardware through the HardwareManager facade
 * only.
 *
 * The class lives on the application main thread, where the Windows
 * messages are delivered. The volume listing is a synchronous
 * enumeration of the mounted file systems, which is called on the main
 * thread by the storage menus.
 */
class Q_DECL_HIDDEN WinVolumeManager : public QObject
{
    Q_OBJECT

public:

    /**
     * Return the unique manager instance. The instance is created on the
     * first call and lives for the whole application session.
     */
    static WinVolumeManager* instance();

    /**
     * Destructor. Release the Windows message notifications.
     */
    ~WinVolumeManager() override;

    /**
     * Return the storage volumes enumerated through the native drive
     * enumeration, including the internal volumes, which the collection
     * manager lists as collection candidates. The import sources keep
     * the USB disk and the card reader kinds, and the other volumes
     * keep an unknown kind. The listing is a synchronous enumeration,
     * which is called on the application main thread.
     */
    HardwareManager::VolumeList volumes();

    /**
     * Ensure the volume described by the native volume GUID identity is
     * accessible, resolving the mounted drive letter root path. Return
     * false with an error message when the volume has no mount point.
     */
    bool requestAccess(const QString& udi, QString& mountPath, QString& errorMessage);

Q_SIGNALS:

    /**
     * Emitted when a volume has arrived or has been removed, when a
     * media has been inserted in or ejected from a drive, or when a
     * disk has been connected to or disconnected from the computer.
     */
    void signalVolumesChanged();

private:

    explicit WinVolumeManager(QObject* const parent = nullptr);

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace Digikam

#endif // Q_OS_WIN
