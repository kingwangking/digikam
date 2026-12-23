/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera detection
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

namespace Digikam
{

/**
 * @brief Windows Portable Devices camera detection.
 *
 * The singleton browses the portable devices connected to the computer
 * through the native Windows Portable Devices API, as the Solid camera
 * devices are not reported under Windows (bug 388137). The devices are
 * identified by their native WPD device path, which is the port value
 * used by the WpdCamera driver instances, and the MTP phones without a
 * drive letter, which the file explorer lists under "This PC" only, are
 * enumerated as well (bug 463578). The hotplug events are reported with
 * Qt signals, once the device change broadcasts of a single plug
 * event have collapsed, and the auto-detection used by the setup
 * pages and the cameras menus is provided as a synchronous device
 * listing (bug 398061).
 *
 * The class lives on the application main thread, where the Windows
 * messages are delivered. The device listing can be called from any
 * thread: the native enumeration is synchronous.
 */
class DIGIKAM_EXPORT WpdDetection : public QObject
{
    Q_OBJECT

public:

    /**
     * A portable device enumerated by the Windows Portable Devices API.
     */
    struct Device
    {
        /// The native WPD device path used as the camera port.
        QString uuid;

        /// The device name used as the camera model.
        QString name;

        /// The device type name, like camera, phone, or media player.
        QString type;
    };

    /// The list of the portable devices connected to the computer.
    using DeviceList = QList<Device>;

public:

    /**
     * Return the unique detection instance. The instance is created on the
     * first call and lives for the whole application session.
     */
    static WpdDetection* instance();

    /**
     * Destructor. Release the Windows message notifications.
     */
    ~WpdDetection() override;

    /**
     * Return the portable devices enumerated by the Windows Portable
     * Devices API, including the devices without a drive letter. The
     * listing is a synchronous native enumeration.
     */
    DeviceList devices();

    /**
     * Fill the first portable device enumerated by the Windows Portable
     * Devices API, as the GPhoto2 auto-detection does. Return true when
     * a device has been found.
     */
    static bool autoDetect(Device& device);

Q_SIGNALS:

    /**
     * Emitted when a portable device has been connected.
     */
    void signalCameraAdded(const QString& deviceUuid, const QString& deviceName);

    /**
     * Emitted when a portable device has been disconnected.
     */
    void signalCameraRemoved(const QString& deviceUuid, const QString& deviceName);

private:

    explicit WpdDetection(QObject* const parent = nullptr);

    /**
     * Called by the private implementation on the application main thread
     * when a device node has changed: the device list is enumerated
     * again, and the added and the removed devices are reported with the
     * signals above.
     */
    void devicesChanged();

private:

    class Private;
    Private* const d = nullptr;

    friend class WpdDetectionPrivate;
};

} // namespace Digikam

#endif // Q_OS_WIN
