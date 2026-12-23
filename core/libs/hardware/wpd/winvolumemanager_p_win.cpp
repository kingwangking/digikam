/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Native Windows storage volumes detection implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "winvolumemanager_p.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QDir>
#include <QMetaObject>
#include <QStringList>
#include <QVector>

// Windows includes

#include <windows.h>
#include <dbt.h>
#include <winioctl.h>

namespace Digikam
{

namespace
{

/**
 * @brief The storage device descriptor flags of a drive, read with the
 * storage property query of the volume device.
 */
class Q_DECL_HIDDEN DriveDeviceInfo
{
public:

    bool isValid         = false;
    bool removableMedia  = false;
    bool busUsb          = false;
    bool busFireWire     = false;
    bool busCard         = false;

    /// The device inquiry strings, like "Generic Compact Flash".
    QString inquiry;
};

/**
 * @return The native volume GUID of the drive mounted at the given root
 * path, like {XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}, or a null string
 * when the drive has no volume name.
 */
QString s_volumeGUIDForRootPath(const QString& nativeRootPath)
{
    wchar_t buffer[MAX_PATH + 1] = {};

    if (!GetVolumeNameForVolumeMountPointW((LPCWSTR)nativeRootPath.utf16(), buffer, MAX_PATH + 1))
    {
        return QString();
    }

    const QString name  = QString::fromWCharArray(buffer);
    const int     open  = name.indexOf(QLatin1Char('{'));
    const int     close = name.indexOf(QLatin1Char('}'), open);

    if ((open < 0) || (close < open))
    {
        return QString();
    }

    return name.mid(open, close - open + 1);
}

/**
 * @brief Fill the storage device descriptor flags of the drive: the bus type
 * and the removable media flag are not reported by the drive type
 * alone. The external hard disks, which the desktop mounts like the
 * fixed disks, are recognized from the bus types, and the multi-slot
 * card readers name their slots in the device inquiry strings.
 */
void s_fillDriveDeviceInfo(const QString& devicePath, DriveDeviceInfo& info)
{
    HANDLE const device = CreateFileW((LPCWSTR)devicePath.utf16(),
                                      FILE_READ_ATTRIBUTES,
                                      (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE),
                                      nullptr,
                                      OPEN_EXISTING,
                                      0,
                                      nullptr);

    if (device == INVALID_HANDLE_VALUE)
    {
        return;
    }

    STORAGE_PROPERTY_QUERY query = {};

    query.PropertyId = StorageDeviceProperty;
    query.QueryType  = PropertyStandardQuery;

    STORAGE_DESCRIPTOR_HEADER header = {};

    DWORD returnedBytes = 0;

    DeviceIoControl(device,
                    IOCTL_STORAGE_QUERY_PROPERTY,
                    &query,
                    sizeof(query),
                    &header,
                    sizeof(header),
                    &returnedBytes,
                    nullptr);

    if (header.Size < sizeof(STORAGE_DEVICE_DESCRIPTOR))
    {
        CloseHandle(device);

        return;
    }

    QVector<BYTE> buffer((int)header.Size);

    if (!DeviceIoControl(device,
                         IOCTL_STORAGE_QUERY_PROPERTY,
                         &query,
                         sizeof(query),
                         buffer.data(),
                         (DWORD)buffer.size(),
                         &returnedBytes,
                         nullptr))
    {
        CloseHandle(device);

        return;
    }

    const STORAGE_DEVICE_DESCRIPTOR* const descriptor
        = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buffer.constData());

    info.isValid        = true;
    info.removableMedia = descriptor->RemovableMedia;

    switch ((int)descriptor->BusType)
    {
        case BusTypeUsb:
        {
            info.busUsb = true;

            break;
        }

        case BusType1394:
        {
            info.busFireWire = true;

            break;
        }

        case BusTypeSd:                                        // krazy:exclude=inline
        case BusTypeMmc:
        {
            info.busCard = true;

            break;
        }

        default:
        {
            break;
        }
    }

    // The device inquiry strings name the card reader slots, like
    // "Generic Compact Flash USB Device": the strings are read for the
    // card reader kinds.

    QStringList strings;

    if (descriptor->VendorIdOffset && ((int)descriptor->VendorIdOffset < buffer.size()))
    {
        strings << QString::fromLatin1((const char*)buffer.constData() + descriptor->VendorIdOffset);
    }

    if (descriptor->ProductIdOffset && ((int)descriptor->ProductIdOffset < buffer.size()))
    {
        strings << QString::fromLatin1((const char*)buffer.constData() + descriptor->ProductIdOffset);
    }

    info.inquiry = strings.join(QLatin1Char(' '));

    CloseHandle(device);
}

/**
 * @brief Fill the card kind when the device inquiry strings name a card
 * reader slot.
 *
 * The multi-slot card readers report one logical unit per slot, with
 * the slot name in the inquiry strings: the separators are normalized
 * to spaces, and the slot names are matched as whole words.
 *
 * @return True when the device inquiry strings name a card reader slot.
 */
bool s_cardKindForInquiry(const QString& inquiry, HardwareManager::Volume::CardKind& cardKind)
{
    QString tokens = inquiry.toLower();

    tokens.replace(QLatin1Char('/'),  QLatin1Char(' '));
    tokens.replace(QLatin1Char('\\'), QLatin1Char(' '));
    tokens.replace(QLatin1Char('_'),  QLatin1Char(' '));
    tokens.replace(QLatin1Char('-'),  QLatin1Char(' '));
    tokens.replace(QLatin1Char('&'),  QLatin1Char(' '));

    tokens = tokens.simplified();

    tokens.prepend(QLatin1Char(' '));
    tokens.append(QLatin1Char(' '));

    if (tokens.contains(QLatin1String(" compact flash")) ||
        tokens.contains(QLatin1String(" compactflash")) ||
        tokens.contains(QLatin1String(" cf ")))
    {
        cardKind = HardwareManager::Volume::CompactFlash;

        return true;
    }

    if (tokens.contains(QLatin1String(" memory stick")) ||
        tokens.contains(QLatin1String(" memorystick")) ||
        tokens.contains(QLatin1String(" ms ")))
    {
        cardKind = HardwareManager::Volume::MemoryStick;

        return true;
    }

    if (tokens.contains(QLatin1String(" smart media")) ||
        tokens.contains(QLatin1String(" smartmedia")) ||
        tokens.contains(QLatin1String(" sm ")))
    {
        cardKind = HardwareManager::Volume::SmartMedia;

        return true;
    }

    if (tokens.contains(QLatin1String(" xd ")))
    {
        cardKind = HardwareManager::Volume::Xd;

        return true;
    }

    if (tokens.contains(QLatin1String(" secure digital")) ||
        tokens.contains(QLatin1String(" sd "))             ||
        tokens.contains(QLatin1String(" sdhc "))           ||
        tokens.contains(QLatin1String(" mmc ")))
    {
        cardKind = HardwareManager::Volume::SdMmc;

        return true;
    }

    return false;
}

} // namespace

WinVolumeManager::Private::Private(WinVolumeManager* const q)
    : q(q)
{
}

WinVolumeManager::Private::~Private()
{
}

bool WinVolumeManager::Private::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
    Q_UNUSED(result);

    // The Windows messages are dispatched to the windows of the
    // application: the WM_DEVICECHANGE broadcasts report the media
    // and the device events.

    if (eventType != QByteArrayLiteral("windows_generic_MSG"))
    {
        return false;
    }

    const MSG* const msg = static_cast<const MSG*>(message);

    if (msg->message != WM_DEVICECHANGE)
    {
        return false;
    }

    switch (msg->wParam)
    {
        case DBT_DEVICEARRIVAL:
        case DBT_DEVICEREMOVECOMPLETE:
        {
            const DEV_BROADCAST_HDR* const header = (const DEV_BROADCAST_HDR*)msg->lParam;

            // Only the storage volume events are reported: the device
            // node changes of the other devices, like the input
            // devices, are not watched by the storage backend. The
            // camera devices are reported by the Solid notifications
            // until the native WPD camera driver lands (bug 388137).

            if (header && (header->dbch_devicetype == DBT_DEVTYP_VOLUME))
            {
                qCDebug(DIGIKAM_IMPORTUI_LOG) << "WinVolumeManager: storage volume arrived or removed";

                // The menus and the collection watches are rebuilt
                // outside the window procedure, which must return
                // quickly.

                QMetaObject::invokeMethod(q,
                                          &WinVolumeManager::signalVolumesChanged,
                                          Qt::QueuedConnection);
            }

            break;
        }

        default:
        {
            break;
        }
    }

    return false;
}

bool WinVolumeManager::Private::enumerateVolumes(QList<HardwareManager::Volume>& volumes)
{
    const DWORD driveMask = GetLogicalDrives();

    if (driveMask == 0)
    {
        return false;
    }

    for (int i = 0 ; i < 26 ; ++i)
    {
        if (!(driveMask & (1u << i)))
        {
            continue;
        }

        const QString letter     = QString(QLatin1Char(char('A' + i)));
        const QString rootPath  = letter + QLatin1String(":/");
        const QString nativeRoot = letter + QLatin1String(":\\");
        const QString devicePath = QLatin1String("\\\\.\\") + letter + QLatin1Char(':');

        const UINT driveType = GetDriveTypeW((LPCWSTR)nativeRoot.utf16());

        // The network drives are not import sources, and the volumes
        // without a root directory, like the removed cards, are not
        // mounted (bug 398166).

        if ((driveType == DRIVE_REMOTE) || (driveType == DRIVE_NO_ROOT_DIR))
        {
            continue;
        }

        // The volume label and the file system: the call fails when the
        // drive hosts no media, like an empty card reader, which is not
        // reported (bug 431107).

        wchar_t labelBuffer[MAX_PATH + 1]      = {};
        wchar_t fileSystemBuffer[MAX_PATH + 1] = {};
        DWORD serialNumber                      = 0;
        DWORD maxComponent                       = 0;
        DWORD flags                              = 0;

        if (!GetVolumeInformationW((LPCWSTR)nativeRoot.utf16(),
                                   labelBuffer, (MAX_PATH + 1),
                                   &serialNumber, &maxComponent, &flags,
                                   fileSystemBuffer, (MAX_PATH + 1)))
        {
            continue;
        }

        // The native volume GUID is the device identity and the volume
        // UUID reported through the facade: the GUID is stable across
        // the replug events and the drive letter changes (bug 398166).

        const QString volumeGUID = s_volumeGUIDForRootPath(nativeRoot);

        // The media size.

        ULARGE_INTEGER totalBytes = {};

        GetDiskFreeSpaceExW((LPCWSTR)nativeRoot.utf16(), nullptr, &totalBytes, nullptr);

        // The device descriptor flags: the bus type and the removable
        // media flag.

        DriveDeviceInfo deviceInfo;

        s_fillDriveDeviceInfo(devicePath, deviceInfo);

        HardwareManager::Volume volume;

        volume.udi            = volumeGUID;
        volume.mountPath      = rootPath;
        volume.label         = QString::fromWCharArray(labelBuffer);
        volume.displayLabel  = volume.label;
        volume.uuid          = volumeGUID;
        volume.size          = totalBytes.QuadPart;
        volume.isMounted    = true;
        volume.isIgnored    = false;
        volume.isOpticalDisc = (driveType == DRIVE_CDROM);
        volume.isCameraVolume = false;

        volume.isRemovable    = ((driveType == DRIVE_REMOVABLE) || deviceInfo.removableMedia);
        volume.isHotpluggable = (deviceInfo.busUsb || deviceInfo.busFireWire || deviceInfo.busCard);
        volume.isUsb          = deviceInfo.busUsb;
        volume.isEjectable    = (driveType == DRIVE_REMOVABLE);
        volume.isInternal     = (!volume.isRemovable && !volume.isHotpluggable && !volume.isOpticalDisc);

        // The card reader kinds are read from the device inquiry
        // strings, and from the card bus types of the built-in card
        // readers. The volumes which are not import sources, like the
        // internal partitions and the optical discs, keep an unknown
        // kind: the storage menus skip them, while the collection
        // manager keeps listing them as collection candidates (bug
        // 273369).

        HardwareManager::Volume::CardKind cardKind = HardwareManager::Volume::GenericCard;
        bool isCardReader = s_cardKindForInquiry(deviceInfo.inquiry, cardKind);

        if (deviceInfo.busCard)
        {
            isCardReader = true;
            cardKind     = HardwareManager::Volume::SdMmc;
        }

        if (volume.isOpticalDisc)
        {
            volume.iconName = QLatin1String("media-optical");
        }
        else if (isCardReader)
        {
            volume.kind     = HardwareManager::Volume::CardReaderKind;
            volume.cardKind = cardKind;
            volume.iconName = QLatin1String("media-flash-sd-mmc");
        }
        else if (volume.isRemovable || volume.isHotpluggable)
        {
            // The removable disks and the external hard disks, which
            // the desktop mounts like the fixed disks, are USB mass
            // storage import sources.

            volume.kind     = HardwareManager::Volume::UsbDiskKind;
            volume.iconName = QLatin1String("drive-removable-media");
        }
        else
        {
            volume.iconName = QLatin1String("drive-harddisk");
        }

        // The user visible device name or label, as shown in the import
        // menus: the volume label first, like the desktop.

        if (volume.displayLabel.isEmpty() && !deviceInfo.inquiry.isEmpty())
        {
            volume.displayLabel = deviceInfo.inquiry;
        }

        if (volume.displayLabel.isEmpty())
        {
            volume.displayLabel = letter;
        }

        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WinVolumeManager:" << rootPath
                                      << "uuid:" << volume.uuid
                                      << "label:" << volume.label
                                      << "usb:" << volume.isUsb;

        volumes << volume;
    }

    return !volumes.isEmpty();
}

bool WinVolumeManager::Private::mountPointForVolumeGUID(const QString& guid, QString& mountPath)
{
    if (guid.isEmpty())
    {
        return false;
    }

    // The native volume name is built from the GUID identity reported
    // by the enumeration, like \\?\Volume{GUID}\.

    const QString volumeName = QLatin1String("\\\\?\\Volume") + guid + QLatin1Char('\\');

    wchar_t dummy[1] = {};
    DWORD neededLength = 0;

    GetVolumePathNamesForVolumeNameW((LPCWSTR)volumeName.utf16(), dummy, 1, &neededLength);

    if (neededLength < 2)
    {
        return false;
    }

    QVector<wchar_t> buffer((int)neededLength);

    DWORD returnedLength = 0;

    if (!GetVolumePathNamesForVolumeNameW((LPCWSTR)volumeName.utf16(),
                                          buffer.data(),
                                          neededLength,
                                          &returnedLength))
    {
        return false;
    }

    // The first mount point of the volume is the drive letter root
    // path, like E:\. The volumes mounted in the directories only, and
    // the devices without a drive letter, are not listed by the drive
    // enumeration (bug 463578).

    if (buffer.at(0) == 0)
    {
        return false;
    }

    mountPath = QDir::fromNativeSeparators(QString::fromWCharArray(buffer.constData()));

    return !mountPath.isEmpty();
}

} // namespace Digikam

#endif // Q_OS_WIN
