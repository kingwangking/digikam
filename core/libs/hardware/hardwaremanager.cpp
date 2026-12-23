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

#include "hardwaremanager.h"

#ifdef Q_OS_MACOS

// Local includes

#   include "digikam_debug.h"
#   include "nativevolumemanager.h"
#   include "nativevolumeuuid.h"

#elif defined(Q_OS_WIN)

// Local includes

#   include "digikam_debug.h"
#   include "winvolumemanager.h"
#   include "winvolumeuuid.h"

#else

// Local includes

#   include "solidvolumemanager.h"

#endif

namespace Digikam
{

HardwareManager* HardwareManager::m_instance = nullptr;

HardwareManager* HardwareManager::instance()
{
    if (!m_instance)
    {
        m_instance = new HardwareManager;
    }

    return m_instance;
}

HardwareManager::HardwareManager(QObject* const parent)
    : QObject(parent)
{
#ifdef Q_OS_MACOS

    connect(NativeVolumeManager::instance(), &NativeVolumeManager::signalVolumesChanged,
            this, &HardwareManager::signalHardwareChanged);

#elif defined(Q_OS_WIN)

    // The storage volume notifications under Windows are delivered
    // with the Windows messages by the native volume backend (bug
    // 398166), and the camera devices are enumerated through the
    // Windows Portable Devices detection (bug 388137): the Solid
    // device notifications are not used under Windows.

    connect(WinVolumeManager::instance(), &WinVolumeManager::signalVolumesChanged,
            this, &HardwareManager::signalHardwareChanged);

#else

    connect(SolidVolumeManager::instance(), &SolidVolumeManager::signalVolumesChanged,
            this, &HardwareManager::signalHardwareChanged);

#endif
}

HardwareManager::~HardwareManager()
{
    m_instance = nullptr;
}

HardwareManager::VolumeList HardwareManager::volumes()
{
    VolumeList volumes;

#ifdef Q_OS_MACOS

    // The storage volumes are enumerated through the native
    // DiskArbitration framework under MacOS, as the Solid MacOS backend
    // does not report the removable and hotpluggable flags of the
    // external storage devices (bugs 396115 and 441170). The volume UUID
    // is read from the same IOKit media property as the Solid MacOS
    // backend: the volume identities stay compatible with the collection
    // identifiers and the download history fingerprints in the database.

    qCDebug(DIGIKAM_DATABASE_LOG) << "Listing the storage volumes through the native MacOS hardware facade";

    const NativeVolumeManager::VolumeList nativeVolumes = NativeVolumeManager::instance()->volumes();

    for (const NativeVolumeManager::Volume& nativeVolume : std::as_const(nativeVolumes))
    {
        if (nativeVolume.isNetwork)
        {
            continue;
        }

        Volume volume;
        volume.udi          = nativeVolume.mountPath;
        volume.mountPath   = nativeVolume.mountPath;
        volume.label       = nativeVolume.name;
        volume.displayLabel = nativeVolume.name;
        volume.uuid        = nativeVolume.uuid;
        volume.size        = nativeVolume.size;
        volume.isMounted   = true;
        volume.isRemovable = nativeVolume.isRemovable;
        volume.isEjectable = nativeVolume.isEjectable;
        volume.isInternal  = nativeVolume.isInternal;

        // NOTE: The native enumeration does not classify the optical
        // discs: a volume without UUID keeps its label based identifier,
        // without the root directory hash of the optical discs.

        volume.isOpticalDisc = false;

        // The user-visible volumes are mounted under /Volumes on MacOS:
        // the hidden system volumes, like the boot volume which the
        // collection manager needs to resolve the paths through the
        // firmlink, are reported with an unknown kind: the storage menus
        // skip them, while the collection manager keeps enumerating
        // them.

        const bool isUserVolume = nativeVolume.mountPath.startsWith(QLatin1String("/Volumes/"));

        // The removable, ejectable, or external volumes are import
        // sources, but not the internal hard disk partitions.

        const bool isImportSource = (nativeVolume.isRemovable ||
                                     nativeVolume.isEjectable ||
                                     !nativeVolume.isInternal);

        if (isUserVolume && isImportSource)
        {
            // SD, MMC, CompactFlash, Memory Stick, SmartMedia, and xD
            // cards are listed in the card readers menu, and the other
            // volumes in the USB storage devices menu. The built-in
            // MacOS SD card readers report the Secure Digital device
            // protocol.

            const QString mediaTokens = (nativeVolume.mediaType + QLatin1Char(' ')
                                        + nativeVolume.deviceProtocol).toLower();
            const bool isCardReader   = mediaTokens.contains(QLatin1String("sd"))
                                     || mediaTokens.contains(QLatin1String("secure digital"))
                                     || mediaTokens.contains(QLatin1String("mmc"))
                                     || mediaTokens.contains(QLatin1String("compactflash"))
                                     || mediaTokens.contains(QLatin1String("memory stick"))
                                     || mediaTokens.contains(QLatin1String("smartmedia"))
                                     || mediaTokens.contains(QLatin1String("xd"));

            if (isCardReader)
            {
                volume.kind     = Volume::CardReaderKind;
                volume.cardKind = Volume::GenericCard;
                volume.iconName = QLatin1String("media-flash-sd-mmc");
            }
            else
            {
                volume.kind     = Volume::UsbDiskKind;
                volume.isUsb    = mediaTokens.contains(QLatin1String("usb"));
                volume.iconName = QLatin1String("drive-removable-media");
            }
        }

        volumes << volume;
    }

#elif defined(Q_OS_WIN)

    // The storage volumes are enumerated through the native Windows
    // drive enumeration, as the Solid Windows backend does not report
    // the removable and the hotpluggable flags of the external storage
    // devices (bugs 431107 and 447861), and misses the drives when the
    // enumeration races with the device notifications at the
    // application start. The volume identity and the volume UUID are
    // the native volume GUIDs, which are stable across the replug
    // events and the drive letter changes (bug 398166).

    qCDebug(DIGIKAM_DATABASE_LOG) << "Listing the storage volumes through the native Windows hardware facade";

    volumes = WinVolumeManager::instance()->volumes();

#else

    volumes = SolidVolumeManager::instance()->volumes();

#endif

    return volumes;
}

QString HardwareManager::volumeUUID(const QString& path)
{
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)

    return nativeVolumeUUID(path);

#else

    return SolidVolumeManager::instance()->volumeUUID(path);

#endif
}

HardwareManager::CameraList HardwareManager::cameras()
{
#ifdef Q_OS_MACOS

    // The cameras are enumerated through ImageCaptureCore under MacOS,
    // not through the hardware facade: see digikamapp_camera.cpp.

    return CameraList();

#elif defined(Q_OS_WIN)

    // The portable devices are enumerated through the Windows Portable
    // Devices detection under Windows, not through the hardware facade,
    // as the Solid camera devices are not reported there (bug 388137):
    // see digikamapp_camera.cpp.

    return CameraList();

#else

    return SolidVolumeManager::instance()->cameras();

#endif
}

bool HardwareManager::cameraInfo(const QString& udi, Camera& camera)
{
#ifdef Q_OS_MACOS

    Q_UNUSED(udi);
    Q_UNUSED(camera);

    return false;

#elif defined(Q_OS_WIN)

    // The portable device information is served by the Windows Portable
    // Devices detection under Windows, not through the hardware facade
    // (bug 388137).

    Q_UNUSED(udi);
    Q_UNUSED(camera);

    return false;

#else

    return SolidVolumeManager::instance()->cameraInfo(udi, camera);

#endif
}

bool HardwareManager::requestVolumeAccess(const QString& udi, QString& mountPath, QString& errorMessage)
{
#ifdef Q_OS_MACOS

    // The native volumes are enumerated by DiskArbitration while they
    // are mounted: the volume identity is the mount path, and no setup
    // flow is needed to access the volume.

    Q_UNUSED(errorMessage);

    mountPath = udi;

    return !udi.isEmpty();

#elif defined(Q_OS_WIN)

    return WinVolumeManager::instance()->requestAccess(udi, mountPath, errorMessage);

#else

    return SolidVolumeManager::instance()->requestAccess(udi, mountPath, errorMessage);

#endif
}

} // namespace Digikam
