/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Native MacOS storage volumes detection MacOS private implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "nativevolumemanager_p.h"

// Local includes

#include "nativevolumeuuid.h"

// Qt includes

#include <QStringList>

// MacOS headers

#import <CoreFoundation/CoreFoundation.h>
#import <DiskArbitration/DiskArbitration.h>

#include <sys/mount.h>

/**
 * The DiskArbitration bridge owns the notification session of the
 * NativeVolumeManager singleton.
 *
 * Design notes:
 *
 * - The session is scheduled on the application main run loop: the
 *   notification callbacks are delivered on the main thread, like the
 *   ImageCaptureCore delegate callbacks. Every callback reports a change
 *   through the NativeVolumeManagerBridgeAccess helper, which is the only
 *   C++ code allowed to call the private notification method of the
 *   singleton.
 *
 * - The disk appeared and disappeared callbacks report the hotplug
 *   events. The disk description changed callback reports the mount and
 *   unmount events, as the volume path is part of the disk description.
 *   A full re-enumeration on every event keeps the listing consistent,
 *   as the volume listing is enumerated on demand from the mounted file
 *   systems table.
 */

namespace Digikam
{

/**
 * The helper struct gives the DiskArbitration bridge access to the
 * private notification method of the manager singleton, which is not
 * part of the public class API.
 */
struct NativeVolumeManagerBridgeAccess
{
    static void volumesChanged(NativeVolumeManager* const manager)
    {
        manager->volumesChanged();
    }
};

namespace
{

void s_diskAppeared(DADiskRef disk, void* context)
{
    Q_UNUSED(disk);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "NativeVolumeManager: disk appeared";

    NativeVolumeManager* const manager = static_cast<NativeVolumeManager*>(context);

    NativeVolumeManagerBridgeAccess::volumesChanged(manager);
}

void s_diskDisappeared(DADiskRef disk, void* context)
{
    Q_UNUSED(disk);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "NativeVolumeManager: disk disappeared";

    NativeVolumeManager* const manager = static_cast<NativeVolumeManager*>(context);

    NativeVolumeManagerBridgeAccess::volumesChanged(manager);
}

void s_diskDescriptionChanged(DADiskRef disk, CFArrayRef keys, void* context)
{
    Q_UNUSED(disk);
    Q_UNUSED(keys);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "NativeVolumeManager: disk description changed";

    NativeVolumeManager* const manager = static_cast<NativeVolumeManager*>(context);

    NativeVolumeManagerBridgeAccess::volumesChanged(manager);
}

QString s_cfString(CFTypeRef value)
{
    QString string;

    if (CFGetTypeID(value) == CFUUIDGetTypeID())
    {
        CFStringRef const text = CFUUIDCreateString(kCFAllocatorDefault, static_cast<CFUUIDRef>(value));

        if (text != nullptr)
        {
            string = QString::fromCFString(text);
            CFRelease(text);
        }
    }
    else if (CFGetTypeID(value) == CFURLGetTypeID())
    {
        CFStringRef const text = CFURLCopyFileSystemPath(static_cast<CFURLRef>(value), kCFURLPOSIXPathStyle);

        if (text != nullptr)
        {
            string = QString::fromCFString(text);
            CFRelease(text);
        }
    }
    else
    {
        string = QString::fromCFString(static_cast<CFStringRef>(value));
    }

    return string;
}

QString s_valueToText(CFTypeRef value)
{
    if (CFGetTypeID(value) == CFBooleanGetTypeID())
    {
        return CFBooleanGetValue(static_cast<CFBooleanRef>(value)) ? QLatin1String("true")
                                                                   : QLatin1String("false");
    }

    if (CFGetTypeID(value) == CFNumberGetTypeID())
    {
        long long number = 0;

        if (CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &number))
        {
            return QString::number(number);
        }

        return QString();
    }

    if (    (CFGetTypeID(value) == CFStringGetTypeID())
         || (CFGetTypeID(value) == CFUUIDGetTypeID())
         || (CFGetTypeID(value) == CFURLGetTypeID()))
    {
        return s_cfString(value);
    }

    return QString::fromCFString(CFCopyTypeIDDescription(CFGetTypeID(value)));
}

void s_dumpDescriptionKey(const void* key, const void* value, void* context)
{
    QStringList* const lines = static_cast<QStringList*>(context);

    lines->append(QString::fromCFString(static_cast<CFStringRef>(key))
                  + QLatin1String(" = ")
                  + s_valueToText(static_cast<CFTypeRef>(value)));
}

QString s_descriptionString(CFDictionaryRef description, CFStringRef key)
{
    CFTypeRef const value = CFDictionaryGetValue(description, key);

    if ((value == nullptr) || (CFGetTypeID(value) != CFStringGetTypeID()))
    {
        return QString();
    }

    return QString::fromCFString(static_cast<CFStringRef>(value));
}

bool s_descriptionBoolean(CFDictionaryRef description, CFStringRef key)
{
    CFTypeRef const value = CFDictionaryGetValue(description, key);

    if ((value == nullptr) || (CFGetTypeID(value) != CFBooleanGetTypeID()))
    {
        return false;
    }

    return CFBooleanGetValue(static_cast<CFBooleanRef>(value));
}

quint64 s_descriptionNumber(CFDictionaryRef description, CFStringRef key)
{
    CFTypeRef const value = CFDictionaryGetValue(description, key);

    if ((value == nullptr) || (CFGetTypeID(value) != CFNumberGetTypeID()))
    {
        return 0;
    }

    long long number = 0;

    if (CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &number) && (number > 0))
    {
        return static_cast<quint64>(number);
    }

    return 0;
}

void s_fillVolume(DASessionRef session, NativeVolumeManager::Volume& volume)
{
    // The DiskArbitration description is dumped for every volume, to
    // validate the volume classification on the real hardware.

    CFStringRef const mountPathCF = CFStringCreateWithCString(kCFAllocatorDefault,
                                                              volume.mountPath.toUtf8().constData(),
                                                              kCFStringEncodingUTF8);

    if (mountPathCF == nullptr)
    {
        return;
    }

    CFURLRef const mountPathURL = CFURLCreateWithFileSystemPath(kCFAllocatorDefault,
                                                                mountPathCF,
                                                                kCFURLPOSIXPathStyle,
                                                                true);

    CFRelease(mountPathCF);

    if (mountPathURL == nullptr)
    {
        return;
    }

    DADiskRef const disk = DADiskCreateFromVolumePath(kCFAllocatorDefault, session, mountPathURL);

    CFRelease(mountPathURL);

    if (disk == nullptr)
    {
        return;
    }

    CFDictionaryRef const description = DADiskCopyDescription(disk);

    CFRelease(disk);

    if (description == nullptr)
    {
        return;
    }

    // The full description is dumped for the user-visible volumes
    // only: the hidden system volumes never show up in the storage
    // menus, and their descriptions only flood the debug log at the
    // DiskArbitration notification bursts.

    if (volume.mountPath.startsWith(QLatin1String("/Volumes/")))
    {
        QStringList lines;

        CFDictionaryApplyFunction(description, s_dumpDescriptionKey, &lines);

        qCDebug(DIGIKAM_IMPORTUI_LOG) << "NativeVolumeManager:" << volume.mountPath << "description:" << lines;
    }

    const QString name = s_descriptionString(description, kDADiskDescriptionVolumeNameKey);

    if (!name.isEmpty())
    {
        volume.name = name;
    }

    const QString fileSystem = s_descriptionString(description, kDADiskDescriptionVolumeKindKey);

    if (!fileSystem.isEmpty())
    {
        volume.fileSystem = fileSystem;
    }

    volume.isRemovable    = s_descriptionBoolean(description, kDADiskDescriptionMediaRemovableKey);
    volume.isEjectable    = s_descriptionBoolean(description, kDADiskDescriptionMediaEjectableKey);
    volume.isInternal     = s_descriptionBoolean(description, kDADiskDescriptionDeviceInternalKey);
    volume.mediaType      = s_descriptionString(description, kDADiskDescriptionMediaTypeKey);
    volume.deviceProtocol = s_descriptionString(description, kDADiskDescriptionDeviceProtocolKey);
    volume.isNetwork      = volume.isNetwork
                         || s_descriptionBoolean(description, kDADiskDescriptionVolumeNetworkKey);

    const quint64 size = s_descriptionNumber(description, kDADiskDescriptionMediaSizeKey);

    if (size != 0)
    {
        volume.size = size;
    }

    volume.uuid = nativeVolumeUUID(volume.mountPath);

    CFRelease(description);
}

} // namespace

namespace NativeVolumeManagerBridge
{

void* create(NativeVolumeManager* owner)
{
    DASessionRef const session = DASessionCreate(kCFAllocatorDefault);

    if (session == nullptr)
    {
        return nullptr;
    }

    DASessionScheduleWithRunLoop(session, CFRunLoopGetMain(), kCFRunLoopDefaultMode);

    DARegisterDiskAppearedCallback(session, nullptr, s_diskAppeared, owner);
    DARegisterDiskDisappearedCallback(session, nullptr, s_diskDisappeared, owner);
    DARegisterDiskDescriptionChangedCallback(session, nullptr, nullptr, s_diskDescriptionChanged, owner);

    return session;
}

void destroy(void* bridge)
{
    DASessionRef const session = static_cast<DASessionRef>(bridge);

    if (session == nullptr)
    {
        return;
    }

    DASessionUnscheduleFromRunLoop(session, CFRunLoopGetMain(), kCFRunLoopDefaultMode);

    CFRelease(session);
}

bool enumerateVolumes(void* bridge, QList<NativeVolumeManager::Volume>& volumes)
{
    volumes.clear();

    DASessionRef const session = static_cast<DASessionRef>(bridge);

    if (session == nullptr)
    {
        return false;
    }

    struct statfs* mounts = nullptr;

    const int count = getmntinfo(&mounts, MNT_NOWAIT);

    bool found = false;

    for (int i = 0 ; i < count ; ++i)
    {
        // NOTE: The boot volume is enumerated as well: the collection
        // manager resolves the paths through the firmlink with it, as
        // the Solid MacOS backend lists the boot volume media too. The
        // storage menus are not affected, as they list the volumes
        // mounted under /Volumes only.

        const QString mountPath = QString::fromUtf8(mounts[i].f_mntonname);

        if (mountPath.isEmpty())
        {
            continue;
        }

        NativeVolumeManager::Volume volume;

        volume.mountPath  = mountPath;
        volume.fileSystem = QString::fromUtf8(mounts[i].f_fstypename);
        volume.isNetwork  = !(mounts[i].f_flags & MNT_LOCAL);
        volume.size       = static_cast<quint64>(mounts[i].f_bsize) * static_cast<quint64>(mounts[i].f_blocks);

        s_fillVolume(session, volume);

        volumes.append(volume);

        found = true;
    }

    return found;
}

} // namespace NativeVolumeManagerBridge

} // namespace Digikam
