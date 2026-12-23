/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-14
 * Description : Apple ImageCaptureCore camera bridge item requests implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "capturecorecamera_p_bridge.h"

@implementation DKCaptureCoreBridge (Requests)

#pragma mark - Item operations

/**
 * Request the embedded JPEG thumbnail data of the camera file and convert it
 * to an image. The block based request is delivered on a background queue.
 */
- (BOOL)itemThumbnailIn:(NSString*)virtualPath
                itemName:(NSString*)itemName
               timeoutMs:(int)timeoutMs
               thumbnail:(QImage*)thumbnail
{
    __block ICCameraFile* file = nil;

    [self runOnMainThread:^
    {
        file = [self fileItemInVirtualPath:virtualPath itemName:itemName];
    } timeoutMs:timeoutMs];

    if (file == nil)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: no camera item found for the thumbnail request:"
                                      << QString::fromUtf8([itemName UTF8String]);
        return NO;
    }

    DKCaptureCoreRequestContext* const ctx = DKCaptureCoreRequestCreate();

    [self runOnMainThread:^
    {
        [file requestThumbnailDataWithOptions:nil
                                   completion:^(NSData* _Nullable data, NSError* _Nullable error)
        {
            ctx->data  = [data retain];
            ctx->error = [error retain];
            dispatch_semaphore_signal(ctx->done);
        }];
    } timeoutMs:timeoutMs];

    const int waitResult = [self waitRequestContext:ctx timeoutMs:timeoutMs];
    const BOOL completed = (waitResult == 0);

    QImage image;

    if (completed && (ctx->error == nil) && (ctx->data != nil))
    {
        image = QImage::fromData(static_cast<const uchar*>([ctx->data bytes]),
                                 static_cast<int>([ctx->data length]));
    }

    if (completed && ((ctx->error != nil) || (ctx->data == nil)))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the thumbnail of the camera item cannot be received:"
                                      << QString::fromUtf8([itemName UTF8String])
                                      << QString::fromUtf8([[ctx->error localizedDescription] UTF8String]);
    }

    if (completed)
    {
        DKCaptureCoreRequestRelease(ctx);
    }

    if (image.isNull())
    {
        return NO;
    }

    *thumbnail = image;

    return YES;
}

/**
 * Download the camera file to the given local file path. The delegate based
 * request is delivered on the main thread, and the bridge is the download
 * delegate. The saved file is moved to the requested path when the device
 * saved it under a different name.
 */
- (BOOL)downloadItemIn:(NSString*)virtualPath
              itemName:(NSString*)itemName
              saveFile:(NSString*)saveFile
             timeoutMs:(int)timeoutMs
{
    __block ICCameraFile* file = nil;

    [self runOnMainThread:^
    {
        file = [self fileItemInVirtualPath:virtualPath itemName:itemName];
    } timeoutMs:timeoutMs];

    if (file == nil)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: no camera item found for the download request:"
                                      << QString::fromUtf8([itemName UTF8String]);
        return NO;
    }

    NSString* const directory = [saveFile stringByDeletingLastPathComponent];
    NSString* const filename  = [saveFile lastPathComponent];

    if ((directory.length == 0) || (filename.length == 0))
    {
        return NO;
    }

    DKCaptureCoreRequestContext* const ctx = DKCaptureCoreRequestCreate();

    [self runOnMainThread:^
    {
        NSDictionary* const options =
        @{
            ICDownloadsDirectoryURL : [NSURL fileURLWithPath:directory isDirectory:YES],
            ICSaveAsFilename        : filename,
            ICOverwrite             : @YES
        };

        m_downloadInFlight = YES;

        [m_camera requestDownloadFile:file
                               options:options
                      downloadDelegate:self
                     didDownloadSelector:@selector(didDownloadFile:error:options:contextInfo:)
                           contextInfo:(void*)ctx];
    } timeoutMs:timeoutMs];

    const int waitResult = [self waitRequestContext:ctx timeoutMs:timeoutMs];
    const BOOL completed = (waitResult == 0);

    BOOL success = NO;

    if (completed && (ctx->error == nil))
    {
        // The device may have saved the file under a different name than the
        // requested one, for instance when the downloaded item is a converted
        // asset: move the saved file to the requested path in that case.

        NSString* const savedFilename = ctx->string;

        if ((savedFilename != nil) && ![savedFilename isEqualToString:filename])
        {
            NSString* const savedPath  = [directory stringByAppendingPathComponent:savedFilename];
            NSError* moveError         = nil;

            [[NSFileManager defaultManager] removeItemAtPath:saveFile error:nil];
            [[NSFileManager defaultManager] moveItemAtPath:savedPath toPath:saveFile error:&moveError];

            if (moveError != nil)
            {
                qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the downloaded file cannot be moved to the requested path:"
                                              << QString::fromUtf8([[moveError localizedDescription] UTF8String]);
            }
            else
            {
                success = YES;
            }
        }
        else
        {
            success = YES;
        }
    }
    else if (completed)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera item cannot be downloaded:"
                                      << QString::fromUtf8([itemName UTF8String])
                                      << QString::fromUtf8([[ctx->error localizedDescription] UTF8String]);
    }

    if (completed)
    {
        DKCaptureCoreRequestRelease(ctx);
    }

    return success;
}

/**
 * Delete the camera file. The block based request is delivered on a
 * background queue, and the completion reports the overall state of the
 * deletion.
 */
- (BOOL)deleteItemIn:(NSString*)virtualPath
            itemName:(NSString*)itemName
           timeoutMs:(int)timeoutMs
{
    __block ICCameraFile* file = nil;

    [self runOnMainThread:^
    {
        file = [self fileItemInVirtualPath:virtualPath itemName:itemName];
    } timeoutMs:timeoutMs];

    if (file == nil)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: no camera item found for the deletion request:"
                                      << QString::fromUtf8([itemName UTF8String]);
        return NO;
    }

    DKCaptureCoreRequestContext* const ctx = DKCaptureCoreRequestCreate();

    [self runOnMainThread:^
    {
        m_deleteInFlight = YES;

        [m_camera requestDeleteFiles:@[file]
                         deleteFailed:^(NSDictionary<ICDeleteError, ICCameraItem*>* errors)
        {
            Q_UNUSED(errors);

            // The delete failures are reported through the completion block,
            // which carries the overall state of the request.
        }
                           completion:^(NSDictionary<ICDeleteResult, NSArray<ICCameraItem*>*>* result,
                                        NSError* _Nullable error)
        {
            Q_UNUSED(result);

            ctx->success = (error == nil);
            ctx->error   = [error retain];
            m_deleteInFlight = NO;
            dispatch_semaphore_signal(ctx->done);
        }];
    } timeoutMs:timeoutMs];

    const int waitResult = [self waitRequestContext:ctx timeoutMs:timeoutMs];
    const BOOL completed = (waitResult == 0);

    BOOL success = NO;

    if (completed && ctx->success)
    {
        success = YES;
    }
    else if (completed)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera item cannot be deleted:"
                                      << QString::fromUtf8([itemName UTF8String])
                                      << QString::fromUtf8([[ctx->error localizedDescription] UTF8String]);
    }

    if (completed)
    {
        DKCaptureCoreRequestRelease(ctx);
    }

    return success;
}

/**
 * Upload the local file to the camera device. ImageCaptureCore does not take
 * a target folder in parameter: the device decides where the file is stored,
 * and the landed virtual folder path is searched in the content tree once the
 * upload has completed. The delegate based request is delivered on the main
 * thread.
 */
- (BOOL)uploadLocalFile:(NSString*)localFile
               itemName:(NSString*)itemName
              timeoutMs:(int)timeoutMs
           landedFolder:(QString*)landedFolder
{
    DKCaptureCoreRequestContext* const ctx = DKCaptureCoreRequestCreate();

    [self runOnMainThread:^
    {
        [m_camera requestUploadFile:[NSURL fileURLWithPath:localFile]
                             options:@{}
                       uploadDelegate:self
                      didUploadSelector:@selector(didUploadFile:error:contextInfo:)
                            contextInfo:(void*)ctx];
    } timeoutMs:timeoutMs];

    const int waitResult = [self waitRequestContext:ctx timeoutMs:timeoutMs];
    const BOOL completed = (waitResult == 0);

    BOOL success = NO;

    if (completed && (ctx->error == nil))
    {
        success = YES;

        __block NSString* landedPath = nil;

        [self runOnMainThread:^
        {
            [self searchFileItemNamed:itemName inItems:[m_camera contents] landedPath:&landedPath];
        } timeoutMs:30000];

        if (landedPath != nil)
        {
            *landedFolder = QString::fromUtf8([landedPath UTF8String]);
        }
        else
        {
            *landedFolder = QLatin1Char('/');
        }
    }
    else if (completed)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the local file cannot be uploaded to the camera device:"
                                      << QString::fromUtf8([[ctx->error localizedDescription] UTF8String]);
    }

    if (completed)
    {
        DKCaptureCoreRequestRelease(ctx);
    }

    return success;
}

/**
 * Take a picture with the camera device while it is tethered, and fill the
 * information of the new item. The tethered capture is enabled for the
 * duration of the request, and the new item is detected through the content
 * events delivered by the device.
 */
- (BOOL)takePictureTimeoutMs:(int)timeoutMs itemInfo:(Digikam::CamItemInfo*)info
{
    __block BOOL canCapture = NO;

    [self runOnMainThread:^
    {
        canCapture = ((m_camera != nil) && [self deviceHasCapability:ICCameraDeviceCanTakePicture]);
    } timeoutMs:timeoutMs];

    if (!canCapture)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera device does not support the tethered capture";

        return NO;
    }

    [self runOnMainThread:^
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: take a picture with the camera device";

        m_waitingForCapture = YES;

        [m_camera requestEnableTethering];
        [m_camera requestTakePicture];
    } timeoutMs:timeoutMs];

    const BOOL captured = [self waitForSemaphore:m_captureDone timeoutMs:timeoutMs];

    __block BOOL filled = NO;

    // The item information is filled on the main thread into a heap buffer:
    // when the hop does not complete, the block can still run later on the
    // main thread after the caller frame is gone, and it must not write
    // through the pointer of the caller stack.

    Digikam::CamItemInfo* const capturedInfo = new Digikam::CamItemInfo();

    if ([self runOnMainThread:^
    {
        m_waitingForCapture = NO;

        if (m_capturedFile != nil)
        {
            NSString* const path = [self virtualPathForFolder:[m_capturedFile parentFolder]];

            DKCaptureCoreFillItemInfo(*capturedInfo, m_capturedFile, QString::fromUtf8([path UTF8String]));

            [m_capturedFile release];
            m_capturedFile = nil;

            filled = YES;
        }

        [m_camera requestDisableTethering];
    } timeoutMs:30000])
    {
        *info = *capturedInfo;
        delete capturedInfo;
    }

    return captured && filled;
}

#pragma mark - ICCameraDeviceDownloadDelegate

- (void)didDownloadFile:(ICCameraFile*)file
                  error:(NSError* _Nullable)error
                options:(NSDictionary<NSString*, id>*)options
            contextInfo:(void* _Nullable)contextInfo
{
    Q_UNUSED(file);

    DKCaptureCoreRequestContext* const ctx = (DKCaptureCoreRequestContext*)contextInfo;

    if (ctx == nullptr)
    {
        return;
    }

    ctx->error  = [error retain];
    ctx->string = [[options objectForKey:ICSavedFilename] retain];

    m_downloadInFlight = NO;

    dispatch_semaphore_signal(ctx->done);
}

- (void)didReceiveDownloadProgressForFile:(ICCameraFile*)file
                           downloadedBytes:(off_t)downloadedBytes
                                  maxBytes:(off_t)maxBytes
{
    // Only report the start and the completion of the transfer, to not flood
    // the debug output with the progress of the large files.

    Q_UNUSED(file);

    if (downloadedBytes >= maxBytes)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera item download is complete:"
                                      << (qint64)maxBytes << "bytes";
    }
}

#pragma mark - Upload delegate

- (void)didUploadFile:(NSURL*)fileURL
                 error:(NSError* _Nullable)error
           contextInfo:(void* _Nullable)contextInfo
{
    Q_UNUSED(fileURL);

    DKCaptureCoreRequestContext* const ctx = (DKCaptureCoreRequestContext*)contextInfo;

    if (ctx == nullptr)
    {
        return;
    }

    ctx->error = [error retain];

    dispatch_semaphore_signal(ctx->done);
}

@end


namespace Digikam
{

namespace CaptureCoreBridge
{

void* create(const QString& deviceUuid)
{
    DKCaptureCoreBridge* const bridge = [[DKCaptureCoreBridge alloc]
                                            initWithDeviceUuid:[NSString stringWithUTF8String:deviceUuid.toUtf8().constData()]];

    return bridge;
}

bool connectCamera(void* const bridge, const int timeoutMs)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) connectWithTimeoutMs:timeoutMs];
}

void disconnectCamera(void* const bridge)
{
    if (bridge)
    {
        [((DKCaptureCoreBridge*)bridge) disconnect];
    }
}

void cancelOperations(void* const bridge)
{
    if (bridge)
    {
        [((DKCaptureCoreBridge*)bridge) cancel];
    }
}

void destroy(void* const bridge)
{
    if (bridge)
    {
        [((DKCaptureCoreBridge*)bridge) shutdown];
    }
}

bool deviceInfo(void* const bridge, CaptureCoreDeviceInfo& info)
{
    if (bridge == nullptr)
    {
        return false;
    }

    [((DKCaptureCoreBridge*)bridge) fillDeviceInfo:&info];

    return !info.deviceUuid.isEmpty();
}

bool waitForContent(void* const bridge, const int timeoutMs)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) waitForContentTimeoutMs:timeoutMs];
}

QStringList subFolderNames(void* const bridge, const QString& folder, bool& ok)
{
    QStringList names;
    ok = false;

    if (bridge == nullptr)
    {
        return names;
    }

    ok = [((DKCaptureCoreBridge*)bridge) collectSubFolderNamesAt:DKCaptureCoreNSString(folder)
                                                            names:&names];

    return names;
}

bool listItemsInfo(void* const bridge, const QString& folder, CamItemInfoList& infos)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) collectItemsInfoIn:DKCaptureCoreNSString(folder)
                                                        infos:&infos];
}

bool findItemInfo(void* const bridge, const QString& folder, const QString& itemName, CamItemInfo& info)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) findItemInfoIn:DKCaptureCoreNSString(folder)
                                                 itemName:DKCaptureCoreNSString(itemName)
                                                     info:&info];
}

bool itemThumbnail(void* const bridge, const QString& folder, const QString& itemName,
                   const int timeoutMs, QImage& thumbnail)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) itemThumbnailIn:DKCaptureCoreNSString(folder)
                                                   itemName:DKCaptureCoreNSString(itemName)
                                                  timeoutMs:timeoutMs
                                                  thumbnail:&thumbnail];
}

bool downloadFile(void* const bridge, const QString& folder, const QString& itemName,
                  const QString& saveFile, const int timeoutMs)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) downloadItemIn:DKCaptureCoreNSString(folder)
                                                 itemName:DKCaptureCoreNSString(itemName)
                                                 saveFile:DKCaptureCoreNSString(saveFile)
                                                timeoutMs:timeoutMs];
}

bool deleteFile(void* const bridge, const QString& folder, const QString& itemName, const int timeoutMs)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) deleteItemIn:DKCaptureCoreNSString(folder)
                                               itemName:DKCaptureCoreNSString(itemName)
                                              timeoutMs:timeoutMs];
}

bool uploadFile(void* const bridge, const QString& localFile, const QString& itemName,
                const int timeoutMs, QString& landedFolder)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) uploadLocalFile:DKCaptureCoreNSString(localFile)
                                                   itemName:DKCaptureCoreNSString(itemName)
                                                  timeoutMs:timeoutMs
                                               landedFolder:&landedFolder];
}

bool takePicture(void* const bridge, const int timeoutMs, CamItemInfo& info)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreBridge*)bridge) takePictureTimeoutMs:timeoutMs
                                                       itemInfo:&info];
}

} // namespace CaptureCoreBridge

} // namespace Digikam
