/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Solid based backend of the common hardware facade
 *
 * SPDX-FileCopyrightText: 2002-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "solidvolumemanager.h"

// Qt includes

#include <QDir>
#include <QEventLoop>
#include <QStringList>
#include <QVariant>

// KDE includes

#include <klocalizedstring.h>

// Solid includes

#if defined(Q_CC_CLANG)
#   pragma clang diagnostic push
#   pragma clang diagnostic ignored "-Wnonportable-include-path"
#endif

#include <solid/solidnamespace.h>
#include <solid/camera.h>
#include <solid/device.h>
#include <solid/deviceinterface.h>
#include <solid/devicenotifier.h>
#include <solid/storageaccess.h>
#include <solid/storagedrive.h>
#include <solid/storagevolume.h>
#include <solid/opticaldisc.h>

#if defined(Q_CC_CLANG)
#   pragma clang diagnostic pop
#endif

// Local includes

#include "digikam_debug.h"

namespace Digikam
{

// NOTE: static methods to not expose whole digiKam to Solid API.

bool s_checkSolidCamera(const Solid::Device& cameraDevice)
{
    const Solid::Camera* const camera = cameraDevice.as<Solid::Camera>();

    if (!camera)
    {
        qCDebug(DIGIKAM_GENERAL_LOG) << "Solid device" << cameraDevice.description() << "is not a camera";
        return false;
    }

    qCDebug(DIGIKAM_GENERAL_LOG) << "checkSolidCamera: Found Camera "
                                 << QString::fromUtf8("%1 %2").arg(cameraDevice.vendor()).arg(cameraDevice.product())
                                 << " protocols " << camera->supportedProtocols()
                                 << " drivers " << camera->supportedDrivers(QLatin1String("ptp"));

    // We handle gphoto2 cameras in this loop

    if (
        !(camera->supportedDrivers().contains(QLatin1String("gphoto")) ||
        camera->supportedProtocols().contains(QLatin1String("ptp")))
       )
    {
        return false;
    }

    QVariant driverHandle = camera->driverHandle(QLatin1String("gphoto"));

    if (!driverHandle.canConvert(QMetaType(QMetaType::QVariantList)))
    {
        qCWarning(DIGIKAM_GENERAL_LOG) << "Solid returns unsupported driver handle for gphoto2";
        return false;
    }

    QList<QVariant> driverHandleList = driverHandle.toList();

    if (
        (driverHandleList.size() < 3)                                  ||
        (driverHandleList.at(0).toString() != QLatin1String("usb"))    ||
        !driverHandleList.at(1).canConvert(QMetaType(QMetaType::Int))  ||
        !driverHandleList.at(2).canConvert(QMetaType(QMetaType::Int))
       )
    {
        qCWarning(DIGIKAM_GENERAL_LOG) << "Solid returns unsupported driver handle for gphoto2";
        return false;
    }

    return true;
}

QString s_labelForSolidCamera(const Solid::Device& cameraDevice)
{
    QString vendor  = cameraDevice.vendor();
    QString product = cameraDevice.product();

    if (
        product == QLatin1String("USB Imaging Interface") ||
        product == QLatin1String("USB Vendor Specific Interface")
       )
    {
        Solid::Device parentUsbDevice = cameraDevice.parent();

        if (parentUsbDevice.isValid())
        {
            vendor  = parentUsbDevice.vendor();
            product = parentUsbDevice.product();

            if (!vendor.isEmpty() && !product.isEmpty())
            {
                if      (vendor == QLatin1String("Canon, Inc."))
                {
                    vendor = QLatin1String("Canon");

                    if (product.startsWith(QLatin1String("Canon ")))
                    {
                        product = product.mid(6);    // cut off another "Canon " from product
                    }

                    if (product.endsWith(QLatin1String(" (ptp)")))
                    {
                        product.chop(6);             // cut off " (ptp)"
                    }
                }
                else if (vendor == QLatin1String("Fuji Photo Film Co., Ltd"))
                {
                    vendor = QLatin1String("Fuji");
                }
                else if (vendor == QLatin1String("Nikon Corp."))
                {
                    vendor = QLatin1String("Nikon");

                    if (product.startsWith(QLatin1String("NIKON ")))
                    {
                        product = product.mid(6);
                    }
                }
            }
        }
    }

    return (vendor + QLatin1Char(' ') + product);
}

SolidVolumeManager* SolidVolumeManager::m_instance = nullptr;

SolidVolumeManager* SolidVolumeManager::instance()
{
    if (!m_instance)
    {
        m_instance = new SolidVolumeManager;
    }

    return m_instance;
}

SolidVolumeManager::SolidVolumeManager(QObject* const parent)
    : QObject(parent)
{
    // NOTE: The queued connections keep the hardware notifications away
    // from the Solid internals, like the application did before.

    connect(Solid::DeviceNotifier::instance(), SIGNAL(deviceAdded(QString)),
            this, SLOT(slotDeviceAdded(QString)),
            Qt::QueuedConnection);

    connect(Solid::DeviceNotifier::instance(), SIGNAL(deviceRemoved(QString)),
            this, SLOT(slotDeviceRemoved(QString)),
            Qt::QueuedConnection);
}

HardwareManager::VolumeList SolidVolumeManager::volumes()
{
    HardwareManager::VolumeList volumes;

    QList<Solid::Device> devices = Solid::Device::listFromType(Solid::DeviceInterface::StorageAccess);

    m_watchedUdis.clear();

    for (const Solid::Device& accessDevice : std::as_const(devices))
    {
        // check for StorageAccess

        if (!accessDevice.is<Solid::StorageAccess>())
        {
            continue;
        }

        // mark as a device of principal interest, before the accessible check

        m_watchedUdis << accessDevice.udi();

        const Solid::StorageAccess* const access = accessDevice.as<Solid::StorageAccess>();

        // watch mount status (remove previous connections)

        QObject::disconnect(access, SIGNAL(accessibilityChanged(bool,QString)),
                            this, SLOT(slotAccessibilityChanged(bool,QString)));

        QObject::connect(access, SIGNAL(accessibilityChanged(bool,QString)),
                         this, SLOT(slotAccessibilityChanged(bool,QString)));

        // check for StorageDrive

        Solid::Device driveDevice;

        for (Solid::Device currentDevice = accessDevice ;
             currentDevice.isValid() ;
             currentDevice = currentDevice.parent())
        {
            if (currentDevice.is<Solid::StorageDrive>())
            {
                driveDevice = currentDevice;
                break;
            }
        }

/*
        We cannot require a drive, some logical volumes may not have "one" drive as parent
        See bug 273369
*/

        Solid::StorageDrive* drive = driveDevice.as<Solid::StorageDrive>();

        // check for StorageVolume

        Solid::Device volumeDevice;

        for (Solid::Device currentDevice = accessDevice ;
             currentDevice.isValid() ;
             currentDevice = currentDevice.parent())
        {
            if (currentDevice.is<Solid::StorageVolume>())
            {
                volumeDevice = currentDevice;
                break;
            }
        }

        if (!volumeDevice.isValid())
        {
            continue;
        }

        Solid::StorageVolume* const volume = volumeDevice.as<Solid::StorageVolume>();

        HardwareManager::Volume info;

        info.udi            = accessDevice.udi();
        info.mountPath      = QDir::fromNativeSeparators(access->filePath());
        info.isMounted      = access->isAccessible();
        info.uuid           = volume->uuid();
        info.label          = volume->label();
        info.size           = volume->size();
        info.isIgnored      = volume->isIgnored();
        info.isOpticalDisc  = volumeDevice.is<Solid::OpticalDisc>();
        info.isCameraVolume = accessDevice.is<Solid::Camera>();

        if (drive)
        {
            info.isRemovable    = (drive->isHotpluggable() || drive->isRemovable());
            info.isHotpluggable = drive->isHotpluggable();
            info.isUsb          = (drive->bus() == Solid::StorageDrive::Usb);
        }
        else
        {
            // impossible to know, but probably not hotpluggable (see comment above)

            info.isRemovable = false;
        }

        // The import menus only list the removable hard disks and the
        // card readers. The other volumes, like the internal partitions,
        // the optical discs, and the volumes ignored by the desktop,
        // are reported with an unknown kind: the menus skip them, while
        // the collection manager keeps listing them as collection
        // candidates (bug 273369).

        if (driveDevice.isValid() && !info.isIgnored)
        {
            switch (drive->driveType())
            {
                // accept card readers

                case Solid::StorageDrive::CompactFlash:
                {
                    info.kind     = HardwareManager::Volume::CardReaderKind;
                    info.cardKind = HardwareManager::Volume::CompactFlash;
                    break;
                }

                case Solid::StorageDrive::MemoryStick:
                {
                    info.kind     = HardwareManager::Volume::CardReaderKind;
                    info.cardKind = HardwareManager::Volume::MemoryStick;
                    break;
                }

                case Solid::StorageDrive::SmartMedia:
                {
                    info.kind     = HardwareManager::Volume::CardReaderKind;
                    info.cardKind = HardwareManager::Volume::SmartMedia;
                    break;
                }

                case Solid::StorageDrive::SdMmc:
                {
                    info.kind     = HardwareManager::Volume::CardReaderKind;
                    info.cardKind = HardwareManager::Volume::SdMmc;
                    break;
                }

                case Solid::StorageDrive::Xd:
                {
                    info.kind     = HardwareManager::Volume::CardReaderKind;
                    info.cardKind = HardwareManager::Volume::Xd;
                    break;
                }

                case Solid::StorageDrive::HardDisk:
                {
                    // We don't want to list HardDisk partitions, but USB Mass Storage devices.
                    // Don't know what is the exact difference between removable and hotpluggable.

                    if (drive->isRemovable() || drive->isHotpluggable())
                    {
                        info.kind = HardwareManager::Volume::UsbDiskKind;
                    }

                    break;
                }

                // skip these: the Cdrom, Floppy, and Tape drives, and the
                // other drive types, keep an unknown kind

                default:
                {
                    break;
                }
            }
        }

        // The user visible device name or label, as shown in the import
        // menus.

        if (info.isCameraVolume)
        {
            info.displayLabel = accessDevice.vendor() + QLatin1Char(' ') + accessDevice.product();
        }
        else
        {
            if      (!volume->label().isEmpty())
            {
                info.displayLabel = volume->label();
            }
            else if (!volumeDevice.product().isEmpty())
            {
                info.displayLabel = volumeDevice.product();
            }
            else if (!volumeDevice.vendor().isEmpty())
            {
                info.displayLabel = volumeDevice.vendor();
            }
            else if (!driveDevice.product().isEmpty())
            {
                info.displayLabel = driveDevice.product();
            }
        }

        // The icon name, possibly empty.

        if      (!driveDevice.icon().isEmpty())
        {
            info.iconName = driveDevice.icon();
        }
        else if (!accessDevice.icon().isEmpty())
        {
            info.iconName = accessDevice.icon();
        }
        else if (!volumeDevice.icon().isEmpty())
        {
            info.iconName = volumeDevice.icon();
        }

        volumes << info;
    }

    return volumes;
}

QString SolidVolumeManager::volumeUUID(const QString& path) const
{
    QString uuid;

    QList<Solid::Device> devices = Solid::Device::listFromType(Solid::DeviceInterface::StorageAccess);

    for (const Solid::Device& accessDevice : std::as_const(devices))
    {
        // check for StorageAccess

        if (!accessDevice.is<Solid::StorageAccess>())
        {
            continue;
        }

        const Solid::StorageAccess* const access = accessDevice.as<Solid::StorageAccess>();

        if (!access->isAccessible())
        {
            continue;
        }

        // check for StorageDrive

        Solid::Device driveDevice;

        for (Solid::Device currentDevice = accessDevice ;
             currentDevice.isValid() ;
             currentDevice = currentDevice.parent())
        {
            if (currentDevice.is<Solid::StorageDrive>())
            {
                driveDevice = currentDevice;
                break;
            }
        }

        if (!driveDevice.isValid())
        {
            continue;
        }

        // check for StorageVolume

        Solid::Device volumeDevice;

        for (Solid::Device currentDevice = accessDevice ;
             currentDevice.isValid() ;
             currentDevice = currentDevice.parent())
        {
            if (currentDevice.is<Solid::StorageVolume>())
            {
                volumeDevice = currentDevice;
                break;
            }
        }

        if (!volumeDevice.isValid())
        {
            continue;
        }

        Solid::StorageVolume* const volume = volumeDevice.as<Solid::StorageVolume>();

        if (path.startsWith(QDir::fromNativeSeparators(access->filePath())) &&
            (QDir::fromNativeSeparators(access->filePath()) != QLatin1String("/")))
        {
            uuid = volume->uuid();
        }
    }

    return uuid;
}

HardwareManager::CameraList SolidVolumeManager::cameras() const
{
    HardwareManager::CameraList cameras;

    QList<Solid::Device> cameraDevices = Solid::Device::listFromType(Solid::DeviceInterface::Camera);

    for (const Solid::Device& cameraDevice : std::as_const(cameraDevices))
    {
        // USM camera: will be handled with the storage volumes

        if (cameraDevice.is<Solid::StorageAccess>())
        {
            continue;
        }

        if (!s_checkSolidCamera(cameraDevice))
        {
            continue;
        }

        HardwareManager::Camera camera;
        camera.udi         = cameraDevice.udi();
        camera.displayName = s_labelForSolidCamera(cameraDevice);
        camera.iconName    = cameraDevice.icon();

        // NOTE: See bug #262296: since KDE 4.6, Solid API return device vendor id
        // and product id in hexadecimal strings.

        QList<QVariant> driverHandleList = cameraDevice.as<Solid::Camera>()->driverHandle(QLatin1String("gphoto")).toList();

        // all sanity checks have already been done in s_checkSolidCamera

        if (driverHandleList.size() >= 3)
        {
            bool ok;
            camera.vendorId  = driverHandleList.at(1).toString().toInt(&ok, 16);
            camera.productId = driverHandleList.at(2).toString().toInt(&ok, 16);
        }

        cameras << camera;
    }

    return cameras;
}

bool SolidVolumeManager::cameraInfo(const QString& udi, HardwareManager::Camera& camera) const
{
    // recreate device from unambiguous UDI

    Solid::Device device(udi);

    if (!device.isValid() || !s_checkSolidCamera(device))
    {
        return false;
    }

    QList<QVariant> driverHandleList = device.as<Solid::Camera>()->driverHandle(QLatin1String("gphoto")).toList();

    if (driverHandleList.size() < 3)
    {
        return false;
    }

    // all sanity checks have already been done in s_checkSolidCamera

    camera.udi         = udi;
    camera.displayName = s_labelForSolidCamera(device);
    camera.iconName    = device.icon();

    // NOTE: See bug #262296: since KDE 4.6, Solid API return device vendor id
    // and product id in hexadecimal strings.

    bool ok;
    camera.vendorId  = driverHandleList.at(1).toString().toInt(&ok, 16);
    camera.productId = driverHandleList.at(2).toString().toInt(&ok, 16);

    return true;
}

bool SolidVolumeManager::requestAccess(const QString& udi, QString& filePath, QString& errorMessage)
{
    // recreate device from unambiguous UDI

    Solid::Device device(udi);

    if (!device.isValid())
    {
        errorMessage = i18n("The specified device (\"%1\") is not valid.", udi);

        return false;
    }

    Solid::StorageAccess* const access = device.as<Solid::StorageAccess>();

    if (!access)
    {
        return false;
    }

    if (!access->isAccessible())
    {
        if (!access->setup())
        {
            return false;
        }

        m_setupEventLoop = new QEventLoop(this);

        // NOTE: Lambda function to not expose whole digiKam to Solid API.

        connect(access, &Solid::StorageAccess::setupDone,
                this, [this](Solid::ErrorType errorType, QVariant errorData, const QString& /*udi*/)  // clazy:exclude=function-args-by-ref
            {
                if (!m_setupEventLoop)
                {
                    return;
                }

                if (errorType == Solid::NoError)
                {
                    m_setupEventLoop->exit(0);
                }
                else
                {
                    m_setupError  = errorData.toString();
                    m_setupEventLoop->exit(1);
                }
            }
        );

        int returnCode = m_setupEventLoop->exec(QEventLoop::ExcludeUserInputEvents);

        delete m_setupEventLoop;
        m_setupEventLoop = nullptr;

        if (returnCode == 1)
        {
            errorMessage = m_setupError;
            m_setupError.clear();

            return false;
        }
    }

    filePath = access->filePath();

    return true;
}

void SolidVolumeManager::slotDeviceAdded(const QString& udi)
{
    Q_UNUSED(udi);

    // The menus are rebuilt when any device appears, like a camera
    // handled outside the storage volumes, and the collection manager
    // rescans the volumes: the scan is idempotent when the added device
    // is not a storage volume.

    Q_EMIT signalVolumesChanged();
}

void SolidVolumeManager::slotDeviceRemoved(const QString& udi)
{
    // Only the storage volumes seen in the last enumeration are of
    // interest: the other device removals are ignored.

    if (!m_watchedUdis.contains(udi))
    {
        return;
    }

    Q_EMIT signalVolumesChanged();
}

void SolidVolumeManager::slotAccessibilityChanged(bool accessible, const QString& udi)
{
    Q_UNUSED(accessible);
    Q_UNUSED(udi);

    Q_EMIT signalVolumesChanged();
}

} // namespace Digikam
