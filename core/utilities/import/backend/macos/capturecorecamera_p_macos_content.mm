/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-14
 * Description : Apple ImageCaptureCore camera bridge content catalog implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "capturecorecamera_p_bridge.h"

@implementation DKCaptureCoreBridge (Content)

#pragma mark - Device content tree

/**
 * Return the items hosted at the given virtual folder path, where "/" is the
 * root of the device contents. The walk is done on the main thread where the
 * content tree is enumerated, and a missing folder returns nil.
 */
- (nullable NSArray<ICCameraItem*>*)itemsAtVirtualPath:(NSString*)virtualPath
{
    if (m_camera == nil)
    {
        return nil;
    }

    NSArray<ICCameraItem*>* items = [m_camera contents];

    if ([virtualPath isEqualToString:@"/"])
    {
        // The devices which deliver their content catalog through the
        // delegate only, like the Android phones driven through the PTP
        // transfer mode, keep an empty root contents: the items accumulated
        // from the delegate serve the listing of their root instead.

        if ([items count] == 0)
        {
            items = m_collectedItems;
        }

        return items;
    }

    for (NSString* const component in [virtualPath pathComponents])
    {
        if ([component isEqualToString:@"/"])
        {
            continue;
        }

        ICCameraFolder* folder = nil;

        for (ICCameraItem* const item in items)
        {
            if ([item isKindOfClass:[ICCameraFolder class]] &&
                [[item name] isEqualToString:component])
            {
                folder = (ICCameraFolder*)item;
                break;
            }
        }

        if (folder == nil)
        {
            return nil;
        }

        items = [folder contents];
    }

    return items;
}

/**
 * Return the virtual folder path hosting the given folder item, where nil
 * addresses the root of the device contents.
 */
- (NSString*)virtualPathForFolder:(nullable ICCameraFolder*)folder
{
    NSMutableArray<NSString*>* const components = [NSMutableArray array];

    for (ICCameraFolder* current = folder ; current != nil ; current = [current parentFolder])
    {
        NSString* const name = [current name];

        if (name != nil)
        {
            [components insertObject:name atIndex:0];
        }
    }

    if ([components count] == 0)
    {
        return @"/";
    }

    return [NSString stringWithFormat:@"/%@", [components componentsJoinedByString:@"/"]];
}

/**
 * Return the camera file hosted in the given virtual folder path with the
 * given item name.
 */
- (nullable ICCameraFile*)fileItemInVirtualPath:(NSString*)virtualPath itemName:(NSString*)itemName
{
    for (ICCameraItem* const item in [self itemsAtVirtualPath:virtualPath])
    {
        if ([item isKindOfClass:[ICCameraFile class]] &&
            [[item name] isEqualToString:itemName])
        {
            return (ICCameraFile*)item;
        }
    }

    return nil;
}

/**
 * Search the camera file with the given item name through the whole device
 * content tree, and return the virtual folder path hosting it. The search
 * is used to locate the files uploaded to the device, as ImageCaptureCore
 * decides itself where the uploaded files are stored.
 */
- (nullable ICCameraFile*)searchFileItemNamed:(NSString*)itemName
                                      inItems:(NSArray<ICCameraItem*>*)items
                                   landedPath:(NSString* _Nullable*)landedPath
{
    for (ICCameraItem* const item in items)
    {
        if ([item isKindOfClass:[ICCameraFile class]] &&
            [[item name] isEqualToString:itemName])
        {
            if (landedPath != NULL)
            {
                *landedPath = [self virtualPathForFolder:[item parentFolder]];
            }

            return (ICCameraFile*)item;
        }
    }

    for (ICCameraItem* const item in items)
    {
        if ([item isKindOfClass:[ICCameraFolder class]])
        {
            ICCameraFile* const found = [self searchFileItemNamed:itemName
                                                         inItems:[(ICCameraFolder*)item contents]
                                                      landedPath:landedPath];

            if (found != nil)
            {
                return found;
            }
        }
    }

    return nil;
}

/**
 * Collect the names of the sub-folders hosted in the given virtual folder
 * path. The walk is done on the main thread where the content tree is
 * enumerated.
 */
- (BOOL)collectSubFolderNamesAt:(NSString*)virtualPath names:(QStringList*)names
{
    __block BOOL ok = NO;

    // The names are collected on the main thread into a heap buffer: when
    // the hop does not complete, the block can still run later on the main
    // thread after the caller frame is gone, and it must not write through
    // the pointer of the caller stack.

    QStringList* const collected = new QStringList();

    if ([self runOnMainThread:^
    {
        if ((m_camera == nil) || ![m_camera hasOpenSession])
        {
            return;
        }

        NSArray<ICCameraItem*>* const items = [self itemsAtVirtualPath:virtualPath];

        if (items == nil)
        {
            return;
        }

        for (ICCameraItem* const item in items)
        {
            if ([item isKindOfClass:[ICCameraFolder class]])
            {
                *collected << QString::fromUtf8([[item name] UTF8String]);
            }
        }

        ok = YES;
    } timeoutMs:30000])
    {
        *names = *collected;
        delete collected;
    }

    return ok;
}

/**
 * Fill the list with the information of the camera files directly hosted in
 * the given virtual folder path. The walk is done on the main thread where
 * the content tree is enumerated.
 */
- (BOOL)collectItemsInfoIn:(NSString*)virtualPath infos:(Digikam::CamItemInfoList*)infos
{
    __block BOOL ok = NO;

    // The item information are collected on the main thread into a heap
    // buffer: when the hop does not complete, the block can still run later
    // on the main thread after the caller frame is gone, and it must not
    // write through the pointer of the caller stack.

    Digikam::CamItemInfoList* const collected = new Digikam::CamItemInfoList();

    if ([self runOnMainThread:^
    {
        if ((m_camera == nil) || ![m_camera hasOpenSession])
        {
            return;
        }

        NSArray<ICCameraItem*>* const items = [self itemsAtVirtualPath:virtualPath];

        if (items == nil)
        {
            return;
        }

        const QString folderPath = QString::fromUtf8([virtualPath UTF8String]);

        for (ICCameraItem* const item in items)
        {
            if ([item isKindOfClass:[ICCameraFile class]])
            {
                Digikam::CamItemInfo info;
                DKCaptureCoreFillItemInfo(info, (ICCameraFile*)item, folderPath);
                collected->append(info);
            }
        }

        // Tell what the collection of the folder harvested: the import of
        // the devices which expose their items with a different class than
        // ICCameraFile collects the items silently away otherwise.

        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: collected"
                                      << collected->size() << "files among"
                                      << [items count] << "items in"
                                      << folderPath;

        if ((collected->size() == 0) && ([items count] > 0))
        {
            qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the first item of the folder is not a file:"
                                          << QString::fromUtf8([NSStringFromClass([[items firstObject] class]) UTF8String]);
        }

        ok = YES;
    } timeoutMs:30000])
    {
        *infos = *collected;
        delete collected;
    }

    return ok;
}

/**
 * Find the camera file hosted in the given virtual folder path and fill its
 * information. The walk is done on the main thread where the content tree
 * is enumerated.
 */
- (BOOL)findItemInfoIn:(NSString*)virtualPath itemName:(NSString*)itemName info:(Digikam::CamItemInfo*)info
{
    __block BOOL found = NO;

    // The item information is filled on the main thread into a heap buffer:
    // when the hop does not complete, the block can still run later on the
    // main thread after the caller frame is gone, and it must not write
    // through the pointer of the caller stack.

    Digikam::CamItemInfo* const filled = new Digikam::CamItemInfo();

    if ([self runOnMainThread:^
    {
        ICCameraFile* const file = [self fileItemInVirtualPath:virtualPath itemName:itemName];

        if (file != nil)
        {
            DKCaptureCoreFillItemInfo(*filled, file, QString::fromUtf8([virtualPath UTF8String]));
            found = YES;
        }
    } timeoutMs:30000])
    {
        *info = *filled;
        delete filled;
    }

    return found;
}

#pragma mark - ICCameraDeviceDelegate

- (void)deviceDidBecomeReadyWithCompleteContentCatalog:(ICCameraDevice*)device
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera device content catalog is complete:"
                                  << QString::fromUtf8([[device name] UTF8String]);

    // The device contents are only addressable once the catalog enumeration
    // is complete: unblock the worker threads waiting for the contents.

    m_catalogComplete = YES;
    dispatch_semaphore_signal(m_contentReady);
}

- (void)cameraDevice:(ICCameraDevice*)camera didAddItems:(NSArray<ICCameraItem*>*)items
{
    Q_UNUSED(camera);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: items added to the camera device contents:"
                                  << [items count];

    // Detect the item captured while the device is tethered: the new items
    // are reported after the content catalog is complete, or they land in the
    // temporary store of the device.

    if (m_waitingForCapture && (m_capturedFile == nil))
    {
        for (ICCameraItem* const item in items)
        {
            if ([item isKindOfClass:[ICCameraFile class]] &&
                ([item wasAddedAfterContentCatalogCompleted] || [item isInTemporaryStore]))
            {
                m_capturedFile = [(ICCameraFile*)item retain];
                dispatch_semaphore_signal(m_captureDone);

                break;
            }
        }
    }

    // Some devices, like the Android phones driven through the PTP transfer
    // mode, deliver their whole content catalog through this delegate message
    // only, and the root contents of the device stay empty: the items are
    // kept as they arrive, and the root listing falls back to the
    // accumulated items.

    for (ICCameraItem* const item in items)
    {
        if (![m_collectedItemSet containsObject:item])
        {
            [m_collectedItemSet addObject:item];
            [m_collectedItems addObject:item];
        }
    }
}

- (void)cameraDevice:(ICCameraDevice*)camera didRemoveItems:(NSArray<ICCameraItem*>*)items
{
    Q_UNUSED(camera);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: items removed from the camera device contents:"
                                  << [items count];
}

- (void)cameraDevice:(ICCameraDevice*)camera
    didReceiveThumbnail:(CGImageRef _Nullable)thumbnail
    forItem:(ICCameraItem*)item
    error:(NSError* _Nullable)error
{
    Q_UNUSED(camera);
    Q_UNUSED(thumbnail);

    // The thumbnails are requested through the block based ICCameraFile API,
    // which does not deliver this delegate message: the implementation only
    // keeps the protocol conformance robust.

    if (error)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the thumbnail of the camera item cannot be received:"
                                      << QString::fromUtf8([[item name] UTF8String])
                                      << QString::fromUtf8([[error localizedDescription] UTF8String]);
    }
}

- (void)cameraDevice:(ICCameraDevice*)camera
    didReceiveMetadata:(NSDictionary* _Nullable)metadata
    forItem:(ICCameraItem*)item
    error:(NSError* _Nullable)error
{
    Q_UNUSED(camera);
    Q_UNUSED(metadata);

    // The item metadata dictionary is not used by this driver: the item
    // properties already carry the metadata based values. The
    // implementation only keeps the protocol conformance robust.

    if (error)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the metadata of the camera item cannot be received:"
                                      << QString::fromUtf8([[item name] UTF8String])
                                      << QString::fromUtf8([[error localizedDescription] UTF8String]);
    }
}

- (void)cameraDevice:(ICCameraDevice*)camera didRenameItems:(NSArray<ICCameraItem*>*)items
{
    Q_UNUSED(camera);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: items renamed on the camera device:"
                                  << [items count];
}

- (void)cameraDeviceDidChangeCapability:(ICCameraDevice*)camera
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: a capability changed on the camera device:"
                                  << QString::fromUtf8([[camera name] UTF8String]);
}

- (void)cameraDevice:(ICCameraDevice*)camera didReceivePTPEvent:(NSData*)eventData
{
    Q_UNUSED(camera);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: a PTP event has been received from the camera device:"
                                  << [eventData length] << "bytes";
}

- (void)cameraDeviceDidRemoveAccessRestriction:(ICDevice*)device
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the media of the Apple device is available again:"
                                  << QString::fromUtf8([[device name] UTF8String]);
}

- (void)cameraDeviceDidEnableAccessRestriction:(ICDevice*)device
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the media of the Apple device is locked:"
                                  << QString::fromUtf8([[device name] UTF8String]);
}

@end
