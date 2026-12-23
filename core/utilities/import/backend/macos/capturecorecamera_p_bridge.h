/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-14
 * Description : Apple ImageCaptureCore camera bridge private interface
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

#include "capturecorecamera_p.h"

// MacOS headers

#import <ImageCaptureCore/ImageCaptureCore.h>
#import <dispatch/dispatch.h>

/**
 * The DKCaptureCoreBridge class implements the bridge between the synchronous
 * CaptureCoreCamera methods running in the CameraController worker thread and
 * the asynchronous delegate based ImageCaptureCore API.
 *
 * Design notes, verified against the ImageCaptureCore SDK headers:
 *
 * - All the ImageCaptureCore delegate callbacks are delivered on the main
 *   thread, as documented in ICDevice.h. The bridge therefore marshals every
 *   ImageCaptureCore request to the main run loop with Grand Central Dispatch,
 *   and the DKCamera worker thread waits on a dispatch semaphore with a
 *   generous timeout instead of running a private NSRunLoop thread.
 *
 * - The ICDeviceBrowser enumerates the camera devices, and every discovered
 *   device is logged. The camera device is matched by its ImageCaptureCore
 *   UUID, which is the port value used by the CaptureCoreCamera instances.
 *
 * - The DKCamera virtual methods are never called on the main thread: the
 *   CameraController worker thread blocks on the semaphore while the main
 *   thread delivers the delegate callbacks, so the main run loop keeps
 *   servicing the ImageCaptureCore events and the worker thread never
 *   deadlocks against the graphical user interface.
 *
 * - The device contents are addressed with virtual folder paths where "/" is
 *   the root: the paths are walked against the ICCameraFolder tree built by
 *   the device content enumeration. The content catalog is only addressable
 *   once the deviceDidBecomeReadyWithCompleteContentCatalog delegate message
 *   has been delivered, and the contents of an Apple device are only
 *   enumerated once its media has been unlocked: the bridge waits for that
 *   message before walking the tree.
 *
 * - The asynchronous requests allocate a request context on the heap holding
 *   the completion semaphore and the results. The worker thread owns the
 *   context and releases it after the completion has been waited: when the
 *   request is cancelled or times out, the worker thread keeps waiting for
 *   the completion during a grace period, as the ImageCaptureCore request is
 *   still in flight and the completion blocks write into the context. The
 *   context is leaked as the last resort if the completion never arrives, so
 *   a cancelled request never crashes the delegate.
 *
 * - The thumbnail requests use the block based ICCameraFile API, which is
 *   delivered on a background queue, and the deletion requests use the block
 *   based ICCameraDevice API. The download and upload requests use the
 *   delegate based ICCameraDevice API with a selector, which is delivered on
 *   the main thread: the bridge is the download delegate, and implements the
 *   upload delegate selector.
 */

NS_ASSUME_NONNULL_BEGIN

/**
 * The request context of an asynchronous ImageCaptureCore operation. The
 * structure is allocated by the worker thread, filled by the completion
 * block or the delegate callback, and released by the worker thread once the
 * completion has been waited. The Objective-C results are retained on
 * delivery and released with the context.
 */
typedef struct DKCaptureCoreRequestContext
{
    dispatch_semaphore_t done;

    BOOL      success;
    NSData*   data;
    NSError*  error;
    NSString* string;
} DKCaptureCoreRequestContext;

inline DKCaptureCoreRequestContext* DKCaptureCoreRequestCreate()
{
    DKCaptureCoreRequestContext* const ctx =
        (DKCaptureCoreRequestContext*)malloc(sizeof(DKCaptureCoreRequestContext));

    ctx->done    = dispatch_semaphore_create(0);
    ctx->success = NO;
    ctx->data    = nil;
    ctx->error   = nil;
    ctx->string  = nil;

    return ctx;
}

inline void DKCaptureCoreRequestRelease(DKCaptureCoreRequestContext* const ctx)
{
    if (ctx == nullptr)
    {
        return;
    }

    dispatch_release(ctx->done);
    [ctx->data release];
    [ctx->error release];
    [ctx->string release];
    free(ctx);
}

/**
 * Convert a digiKam string to an autoreleased NSString, as the QString data
 * must be encoded in UTF-8 to cross the C++ and Objective-C boundary.
 */
inline NSString* DKCaptureCoreNSString(const QString& string)
{
    return [NSString stringWithUTF8String:string.toUtf8().constData()];
}

/**
 * Fill the digiKam item information with the properties of the
 * ImageCaptureCore camera file. The item properties already carry the values
 * computed from the file metadata on the device, like the dimensions and the
 * creation dates. The mime type is filled by the C++ side, which owns the
 * file type filters.
 */
inline void DKCaptureCoreFillItemInfo(Digikam::CamItemInfo& info, ICCameraFile* const file,
                                      const QString& folderPath)
{
    info.name   = QString::fromUtf8([[file name] UTF8String]);
    info.folder = folderPath;
    info.size   = (qint64)[file fileSize];

    const NSInteger width  = [file width];
    const NSInteger height = [file height];

    info.width            = (width  > 0) ? (int)width  : -1;
    info.height           = (height > 0) ? (int)height : -1;
    info.readPermissions  = [file isLocked] ? 0 : 1;
    info.writePermissions = [file isLocked] ? 0 : 1;
    info.previewPossible  = false;

    NSDate* date = [file fileCreationDate];

    if (date == nil)
    {
        date = [file exifCreationDate];
    }

    if (date == nil)
    {
        date = [file creationDate];
    }

    if (date != nil)
    {
        info.ctime = Digikam::asDateTimeUTC(QDateTime::fromSecsSinceEpoch((qint64)[date timeIntervalSince1970]));
    }
    else
    {
        info.ctime = Digikam::asDateTimeUTC(QDateTime::currentDateTime());
    }
}

@interface DKCaptureCoreBridge : NSObject <ICDeviceBrowserDelegate, ICDeviceDelegate>
{
    @private

    ICDeviceBrowser*      m_browser;
    ICCameraDevice*       m_camera;
    NSString*             m_deviceUuid;
    BOOL                  m_cancelled;
    BOOL                  m_catalogComplete;
    BOOL                  m_waitingForCapture;
    BOOL                  m_downloadInFlight;
    BOOL                  m_deleteInFlight;
    ICCameraFile*         m_capturedFile;
    dispatch_semaphore_t  m_deviceFound;
    dispatch_semaphore_t  m_sessionOpened;
    dispatch_semaphore_t  m_contentReady;
    dispatch_semaphore_t  m_captureDone;
    NSMutableArray<ICCameraItem*>* m_collectedItems;
    NSMutableSet<ICCameraItem*>*   m_collectedItemSet;
}

- (id)initWithDeviceUuid:(NSString*)deviceUuid;

- (void)startBrowsing;
- (void)cancel;
- (BOOL)connectWithTimeoutMs:(int)timeoutMs;
- (void)disconnect;
- (void)shutdown;

- (BOOL)waitForSemaphore:(dispatch_semaphore_t)sem timeoutMs:(int)timeoutMs;
- (BOOL)waitForContentTimeoutMs:(int)timeoutMs;
- (int)waitRequestContext:(DKCaptureCoreRequestContext*)ctx timeoutMs:(int)timeoutMs;
/**
 * Run the work block on the main thread where the ImageCaptureCore device
 * objects are accessed, and wait for its completion. The main thread can be
 * blocked for the whole duration of the camera teardown, waiting for this
 * worker thread to end: an unbounded dispatch_sync to the main queue from
 * here would deadlock the two threads against each other, so the block is
 * served asynchronously and the completion is waited in slices honoring
 * the cancellation flag.
 */
- (BOOL)runOnMainThread:(void (^)(void))work timeoutMs:(int)timeoutMs;

- (void)fillDeviceInfo:(Digikam::CaptureCoreDeviceInfo*)info;
- (BOOL)deviceHasCapability:(ICDeviceCapability)capability;

@end

/**
 * The methods of the device content tree and the catalog delegates,
 * implemented in the content unit.
 */
@interface DKCaptureCoreBridge (Content) <ICCameraDeviceDelegate>

- (nullable NSArray<ICCameraItem*>*)itemsAtVirtualPath:(NSString*)virtualPath;
- (nullable ICCameraFile*)fileItemInVirtualPath:(NSString*)virtualPath itemName:(NSString*)itemName;
- (nullable ICCameraFile*)searchFileItemNamed:(NSString*)itemName
                                      inItems:(NSArray<ICCameraItem*>*)items
                                   landedPath:(NSString* _Nullable* _Nonnull)landedPath;
- (NSString*)virtualPathForFolder:(nullable ICCameraFolder*)folder;

- (BOOL)collectSubFolderNamesAt:(NSString*)virtualPath names:(QStringList*)names;
- (BOOL)collectItemsInfoIn:(NSString*)virtualPath infos:(Digikam::CamItemInfoList*)infos;
- (BOOL)findItemInfoIn:(NSString*)virtualPath itemName:(NSString*)itemName info:(Digikam::CamItemInfo*)info;

@end

/**
 * The methods of the item requests and the transfer delegates,
 * implemented in the requests unit.
 */
@interface DKCaptureCoreBridge (Requests) <ICCameraDeviceDownloadDelegate>

- (BOOL)itemThumbnailIn:(NSString*)virtualPath
                itemName:(NSString*)itemName
               timeoutMs:(int)timeoutMs
               thumbnail:(QImage*)thumbnail;

- (BOOL)downloadItemIn:(NSString*)virtualPath
              itemName:(NSString*)itemName
              saveFile:(NSString*)saveFile
             timeoutMs:(int)timeoutMs;

- (BOOL)deleteItemIn:(NSString*)virtualPath
            itemName:(NSString*)itemName
           timeoutMs:(int)timeoutMs;

- (BOOL)uploadLocalFile:(NSString*)localFile
               itemName:(NSString*)itemName
              timeoutMs:(int)timeoutMs
           landedFolder:(QString*)landedFolder;

- (BOOL)takePictureTimeoutMs:(int)timeoutMs itemInfo:(Digikam::CamItemInfo*)info;

@end

NS_ASSUME_NONNULL_END
