/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Solid based backend of the common hardware facade
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QEventLoop>
#include <QObject>
#include <QString>
#include <QStringList>

// Local includes

#include "hardwaremanager.h"

namespace Digikam
{

/**
 * Solid based backend of the common hardware facade. The backend
 * enumerates the storage volumes and the cameras with the Solid
 * library, on the platforms where the native hardware frameworks
 * are not used.
 *
 * The backend is internal to the hardware object library: the
 * applications access the hardware through the HardwareManager
 * facade only.
 *
 * The class lives on the application main thread.
 */
class Q_DECL_HIDDEN SolidVolumeManager : public QObject
{
    Q_OBJECT

public:

    /**
     * Return the unique manager instance. The instance is created on the
     * first call and lives for the whole application session.
     */
    static SolidVolumeManager* instance();

    /**
     * Return the storage volumes enumerated with Solid.
     */
    HardwareManager::VolumeList volumes();

    /**
     * Return the UUID of the storage volume hosting the given path, or
     * a null string when the volume has no UUID.
     */
    QString volumeUUID(const QString& path) const;

    /**
     * Return the cameras enumerated with Solid.
     */
    HardwareManager::CameraList cameras() const;

    /**
     * Fill the camera description for the given device identity.
     * Return false when the identity does not describe a supported
     * camera.
     */
    bool cameraInfo(const QString& udi, HardwareManager::Camera& camera) const;

    /**
     * Ensure the volume described by the device identity is accessible,
     * mounting it when needed. Return false with an error message when
     * the volume cannot be accessed.
     */
    bool requestAccess(const QString& udi, QString& filePath, QString& errorMessage);

Q_SIGNALS:

    /**
     * Emitted when a storage volume has been mounted or unmounted, or
     * when a device has been connected to or disconnected from the
     * computer.
     */
    void signalVolumesChanged();

private:

    explicit SolidVolumeManager(QObject* const parent = nullptr);

private Q_SLOTS:

    void slotDeviceAdded(const QString& udi);
    void slotDeviceRemoved(const QString& udi);
    void slotAccessibilityChanged(bool accessible, const QString& udi);

private:

    static SolidVolumeManager* m_instance;

    /// The Solid device identities seen in the last volume enumeration.
    QStringList m_watchedUdis;

    /// The event loop of the volume setup flow.
    QEventLoop* m_setupEventLoop = nullptr;

    /// The error message of the last volume setup flow.
    QString m_setupError;
};

} // namespace Digikam
