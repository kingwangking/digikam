/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Native MacOS volume UUID lookup through DiskArbitration implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "nativevolumeuuid.h"

#ifdef Q_OS_MACOS

// Qt includes

#include <QString>
#include <QVector>

// MacOS includes

#include <CoreFoundation/CoreFoundation.h>
#include <DiskArbitration/DiskArbitration.h>
#include <IOKit/IOKitLib.h>

namespace Digikam
{

namespace
{

QString qtFromCFString(CFStringRef cfString)
{
    QString string;

    if (cfString == nullptr)
    {
        return string;
    }

    const CFIndex length = CFStringGetLength(cfString);

    if (length > 0)
    {
        const CFIndex maxSize = CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8) + 1;
        QVector<char> buffer(maxSize);

        if (CFStringGetCString(cfString, buffer.data(), maxSize, kCFStringEncodingUTF8))
        {
            string = QString::fromUtf8(buffer.constData());
        }
    }

    return string;
}

} // namespace

QString nativeVolumeUUID(const QString& mountPath)
{
    if (mountPath.isEmpty())
    {
        return QString();
    }

    /**
     * The volume mounted at the given mount path is resolved through
     * DiskArbitration. The session is local to the lookup: the disk and
     * the media object are copied synchronously, and no run loop is
     * required, so the lookup is safe from any thread.
     */

    DASessionRef const session = DASessionCreate(kCFAllocatorDefault);

    if (session == nullptr)
    {
        return QString();
    }

    CFStringRef const mountPathCF = CFStringCreateWithCString(kCFAllocatorDefault,
                                                              mountPath.toUtf8().constData(),
                                                              kCFStringEncodingUTF8);

    CFURLRef const mountPathURL = CFURLCreateWithFileSystemPath(kCFAllocatorDefault,
                                                                mountPathCF,
                                                                kCFURLPOSIXPathStyle,
                                                                true);

    CFRelease(mountPathCF);

    if (mountPathURL == nullptr)
    {
        CFRelease(session);
        return QString();
    }

    DADiskRef const disk = DADiskCreateFromVolumePath(kCFAllocatorDefault, session, mountPathURL);

    CFRelease(mountPathURL);
    CFRelease(session);

    if (disk == nullptr)
    {
        return QString();
    }

    QString uuid;

    /**
     * The volume UUID is the IOKit "UUID" registry property of the media
     * object, exactly as the Solid MacOS backend reports it: the Solid
     * IOKit backend reads the media registry property, not the
     * DiskArbitration volume UUID. Reading the same property guarantees
     * the same UUID string, which is the requirement to keep the
     * collection identifiers and the download history fingerprints valid
     * in the database. The volumes without the IOKit property report an
     * empty UUID, exactly as the Solid MacOS backend does: the hardware
     * tests found such volumes (an NTFS USB key and a FAT SD card), and
     * the DiskArbitration volume UUID key is not read as a fallback, as
     * the Solid IOKit backend does not read it either.
     */

    CFTypeRef uuidValue      = nullptr;

    io_service_t const media = DADiskCopyIOMedia(disk);

    if (media)
    {
        uuidValue      = IORegistryEntryCreateCFProperty(media,
                                                        CFSTR("UUID"),
                                                        kCFAllocatorDefault,
                                                        0);

        IOObjectRelease(media);
    }

    CFRelease(disk);

    if (uuidValue != nullptr)
    {
        CFStringRef uuidString = nullptr;

        if (CFGetTypeID(uuidValue) == CFUUIDGetTypeID())
        {
            uuidString = CFUUIDCreateString(kCFAllocatorDefault, (CFUUIDRef)uuidValue);
        }
        else if (CFGetTypeID(uuidValue) == CFStringGetTypeID())
        {
            uuidString = (CFStringRef)uuidValue;

            if (uuidString != nullptr)
            {
                CFRetain(uuidString);
            }
        }

        if (uuidString != nullptr)
        {
            uuid = qtFromCFString(uuidString);
            CFRelease(uuidString);
        }
    }

    if (uuidValue != nullptr)
    {
        CFRelease(uuidValue);
    }

    return uuid;
}

} // namespace Digikam

#endif // Q_OS_MACOS
