/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-10
 * Description : Apple ImageCaptureCore camera device detection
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
 * Apple ImageCaptureCore camera device detection.
 *
 * The singleton browses the camera devices connected to the computer through
 * the native ImageCaptureCore framework, as the Solid camera devices are not
 * reliably reported on MacOS. The camera devices are identified by their
 * ImageCaptureCore UUID, which is the port value used by the CaptureCoreCamera
 * driver instances. The hotplug events are reported with Qt signals, and the
 * auto-detection used by the setup pages and the cameras menus is provided as
 * a synchronous device listing.
 *
 * The class lives on the application main thread, where the ImageCaptureCore
 * delegate callbacks are delivered. The device listing can be called from any
 * thread: the local device enumeration is waited for on the calling thread
 * when it has just been started.
 */
class DIGIKAM_EXPORT CaptureCoreDetection : public QObject
{
    Q_OBJECT

public:

    /**
     * A camera device enumerated by the ImageCaptureCore framework.
     */
    struct Device
    {
        /// The ImageCaptureCore device UUID used as the camera port.
        QString uuid;

        /// The device name used as the camera model.
        QString name;

        /// The device transport, like usb or network.
        QString transport;
    };

    /// The list of the camera devices connected to the computer.
    using DeviceList = QList<Device>;

public:

    /**
     * Return the unique detection instance. The instance is created on the
     * first call and lives for the whole application session.
     */
    static CaptureCoreDetection* instance();

    /**
     * Destructor. Release the ImageCaptureCore device browser handles.
     */
    ~CaptureCoreDetection() override;

    /**
     * Return the camera devices enumerated by ImageCaptureCore. The local
     * device enumeration is waited for up to the timeout in milliseconds when
     * the device browser has just been started and the calling thread is not
     * the application main thread.
     */
    DeviceList devices(int timeoutMs = 3000);

    /**
     * Fill the first camera device enumerated by ImageCaptureCore, as the
     * GPhoto2 auto-detection does. Return true when a device has been found.
     */
    static bool autoDetect(Device& device, int timeoutMs = 3000);

Q_SIGNALS:

    /**
     * Emitted when a camera device has been connected.
     */
    void signalCameraAdded(const QString& deviceUuid, const QString& deviceName);

    /**
     * Emitted when a camera device has been disconnected.
     */
    void signalCameraRemoved(const QString& deviceUuid, const QString& deviceName);

private:

    explicit CaptureCoreDetection(QObject* const parent = nullptr);

    /**
     * Called by the platform bridge on the main thread when a camera device
     * has been added to or removed from the browser listing.
     */
    void deviceAdded(const QString& deviceUuid, const QString& deviceName);
    void deviceRemoved(const QString& deviceUuid, const QString& deviceName);

private:

    class Private;
    Private* const d = nullptr;

    friend struct CaptureCoreDetectionBridgeAccess;
};

} // namespace Digikam

#endif // Q_OS_MACOS
