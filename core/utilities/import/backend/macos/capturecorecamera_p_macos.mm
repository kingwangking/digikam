/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-09
 * Description : Apple ImageCaptureCore camera interface MacOS private implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "capturecorecamera_p_bridge.h"

@implementation DKCaptureCoreBridge

#pragma mark - Bridge lifecycle

- (id)initWithDeviceUuid:(NSString*)deviceUuid
{
    if (!(self = [super init]))
    {
        return nil;
    }

    m_browser           = nil;
    m_camera           = nil;
    m_deviceUuid       = [deviceUuid retain];
    m_cancelled        = NO;
    m_catalogComplete  = NO;
    m_waitingForCapture = NO;
    m_downloadInFlight = NO;
    m_deleteInFlight   = NO;
    m_capturedFile     = nil;
    m_deviceFound      = dispatch_semaphore_create(0);
    m_sessionOpened    = dispatch_semaphore_create(0);
    m_contentReady     = dispatch_semaphore_create(0);
    m_captureDone      = dispatch_semaphore_create(0);
    m_collectedItems   = [[NSMutableArray alloc] init];
    m_collectedItemSet = [[NSMutableSet alloc] init];

    return self;
}

- (void)dealloc
{
    // The normal shutdown path releases and nils the device handles before
    // the object is destroyed. These releases only matter if the bridge is
    // destroyed without a prior shutdown call.

    [m_browser release];
    [m_camera release];
    [m_capturedFile release];
    [m_deviceUuid release];
    [m_collectedItems release];
    [m_collectedItemSet release];

    [super dealloc];
}

#pragma mark - Browsing and connection

- (void)startBrowsing
{
    if (m_browser == nil)
    {
        m_browser = [[ICDeviceBrowser alloc] init];
        [m_browser setDelegate:self];

        // The browsed device type mask combines the camera device type with
        // all the device location types supported by ImageCaptureCore: local
        // USB and FireWire devices, devices shared by another host, Bonjour
        // devices, and paired Bluetooth devices. The device type and the
        // device location constants belong to two distinct enum types: they
        // are combined as NSUInteger and the result is cast back to the
        // ICDeviceTypeMask type of the browsedDeviceTypeMask property.

        const NSUInteger browsedTypeMask = (NSUInteger)ICDeviceTypeMaskCamera
                                         | (NSUInteger)ICDeviceLocationTypeMaskLocal
                                         | (NSUInteger)ICDeviceLocationTypeMaskShared
                                         | (NSUInteger)ICDeviceLocationTypeMaskBonjour
                                         | (NSUInteger)ICDeviceLocationTypeMaskBluetooth;

        [m_browser setBrowsedDeviceTypeMask:(ICDeviceTypeMask)browsedTypeMask];
    }

    if (![m_browser isBrowsing])
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: start browsing for camera devices with ImageCaptureCore";
        [m_browser start];
    }
}

- (void)cancel
{
    m_cancelled = YES;

    // Cancel the file transfers in progress on the camera device. The flags
    // are only read on the main thread where the requests are issued.

    dispatch_async(dispatch_get_main_queue(), ^
    {
        if (m_downloadInFlight)
        {
            qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: cancel the download in progress on the camera device";
            [m_camera cancelDownload];
        }

        if (m_deleteInFlight)
        {
            qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: cancel the deletion in progress on the camera device";
            [m_camera cancelDelete];
        }
    });
}

- (BOOL)waitForSemaphore:(dispatch_semaphore_t)sem timeoutMs:(int)timeoutMs
{
    const int sliceMs = 100;
    int waitedMs       = 0;

    while (waitedMs < timeoutMs)
    {
        if (m_cancelled)
        {
            return NO;
        }

        const int waitMs            = qMin(sliceMs, timeoutMs - waitedMs);
        const dispatch_time_t slice = dispatch_time(DISPATCH_TIME_NOW, (int64_t)waitMs * NSEC_PER_MSEC);

        if (dispatch_semaphore_wait(sem, slice) == 0)
        {
            return YES;
        }

        waitedMs += waitMs;
    }

    return NO;
}

/**
 * Run the work block on the main thread where the ImageCaptureCore device
 * objects are accessed, and wait for its completion. The main thread can be
 * blocked for the whole duration of the camera teardown, waiting for this
 * worker thread to end: an unbounded dispatch_sync to the main queue from
 * here would deadlock the two threads against each other, so the block is
 * served asynchronously and the completion is waited in slices honoring
 * the cancellation flag.
 *
 * The block can still run on the main thread after the wait gave up: it
 * must only write memory owned by itself or by the bridge, never through
 * the stack of this caller. The semaphore of a cancelled hop is leaked so
 * the late completion block never signals a released semaphore, which
 * stays bounded by the number of the cancelled hops.
 */
- (BOOL)runOnMainThread:(void (^)(void))work timeoutMs:(int)timeoutMs
{
    if ([NSThread isMainThread])
    {
        work();

        return YES;
    }

    dispatch_semaphore_t const done = dispatch_semaphore_create(0);

    dispatch_async(dispatch_get_main_queue(), ^
    {
        work();
        dispatch_semaphore_signal(done);
    });

    const BOOL completed = [self waitForSemaphore:done timeoutMs:timeoutMs];

    if (completed)
    {
        dispatch_release(done);
    }

    return completed;
}

- (BOOL)waitForContentTimeoutMs:(int)timeoutMs
{
    // The content catalog completion flag is only set on the main thread
    // where the delegate callbacks are delivered. The semaphore is signaled
    // once and stays signaled, so a catalog completed before the wait is
    // still detected.
    //
    // A device which was already enumerated in a previous session of the
    // same process does not receive the catalog completion delegate message
    // again when its session is re-opened: the completion percentage
    // reported by the device is the reliable completion state, and it is
    // read on the main thread where the device properties are safe.

    __block BOOL      complete = NO;
    __block NSUInteger percent = 0;

    [self runOnMainThread:^
    {
        complete = m_catalogComplete;
        percent  = ((m_camera != nil) ? [m_camera contentCatalogPercentCompleted] : 0);
    } timeoutMs:timeoutMs];

    if (complete || (percent >= 100))
    {
        return YES;
    }

    // The contents of a locked Apple device are only enumerated once its
    // media is unlocked, which can take a long time: the wait is sliced in
    // rounds reporting the progress instead of a long silent busy state.
    //
    // The enumeration duration of the content catalog is unbounded, as it
    // grows with the number of items hosted by the device: a device with
    // seven thousand items takes minutes to enumerate. The wait gives up
    // only when the enumeration stalls without progress, and follows the
    // completion percentage reported by the device until then, so the
    // listing of a large device does not fail while its catalog grows.

    const int catalogWaitSliceMs   = 10000;
    const int catalogStallTimeoutMs = 60000;
    const int catalogTotalTimeoutMs = qMax(timeoutMs, 1800000);

    int elapsedMs                  = 0;
    int stallElapsedMs             = 0;
    NSUInteger lastPercent         = percent;

    while (elapsedMs < catalogTotalTimeoutMs)
    {
        const int sliceMs = qMin(catalogWaitSliceMs, catalogTotalTimeoutMs - elapsedMs);

        if ([self waitForSemaphore:m_contentReady timeoutMs:sliceMs])
        {
            return YES;
        }

        elapsedMs       += sliceMs;
        stallElapsedMs  += sliceMs;

        if (m_cancelled)
        {
            break;
        }

        // The catalog may have completed without the delegate message being
        // delivered again, as for a device which was already enumerated in
        // a previous session: the completion state is polled at each round.

        [self runOnMainThread:^
        {
            complete = m_catalogComplete;
            percent  = ((m_camera != nil) ? [m_camera contentCatalogPercentCompleted] : 0);
        } timeoutMs:timeoutMs];

        if (complete || (percent >= 100))
        {
            return YES;
        }

        if (percent != lastPercent)
        {
            lastPercent     = percent;
            stallElapsedMs  = 0;
        }
        else if (stallElapsedMs >= catalogStallTimeoutMs)
        {
            qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera device content catalog enumeration has stalled:"
                                          << (stallElapsedMs / 1000) << "s without progress at"
                                          << percent << "% complete";

            break;
        }

        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: still waiting for the camera device content catalog:"
                                      << (elapsedMs / 1000) << "s elapsed"
                                      << percent << "% complete";
    }

    return NO;
}

- (int)waitRequestContext:(DKCaptureCoreRequestContext*)ctx timeoutMs:(int)timeoutMs
{
    // Wait for the completion of the asynchronous request, and return the
    // ownership of the request context:
    //
    // - 0: the completion arrived in time, the caller reads the results and
    //      releases the context;
    // - 1: the completion arrived during the grace period following a
    //      cancellation or a timeout, the context is released by this method
    //      and the results are not relevant anymore;
    // - 2: the completion never arrived, the context is leaked so the
    //      completion block never writes into a released context.
    //
    // The grace period is not honored when the operation is cancelled: the
    // cancellation flag unblocks the worker thread immediately, and the
    // context is leaked in that case, which is bounded by the number of
    // cancelled requests.

    static const int s_cancelGraceMs = 60000;

    if ([self waitForSemaphore:ctx->done timeoutMs:timeoutMs])
    {
        return 0;
    }

    if ([self waitForSemaphore:ctx->done timeoutMs:s_cancelGraceMs])
    {
        DKCaptureCoreRequestRelease(ctx);

        return 1;
    }

    qCWarning(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the ImageCaptureCore request did not complete, its context is leaked";

    return 2;
}

- (BOOL)connectWithTimeoutMs:(int)timeoutMs
{
    // Start the device browser on the main run loop where the ImageCaptureCore
    // delegate callbacks are delivered.

    [self runOnMainThread:^
    {
        [self startBrowsing];
    } timeoutMs:timeoutMs];

    // Wait for the matching camera device to be enumerated. A locked or
    // sleeping Apple device can be delivered by ImageCaptureCore tens of
    // seconds after the browsing started, so the wait is sliced in rounds
    // reporting the progress instead of a long silent busy state.

    const int deviceWaitSliceMs = 10000;
    int elapsedMs               = 0;
    BOOL deviceFound            = NO;

    while (!deviceFound && (elapsedMs < timeoutMs))
    {
        const int sliceMs = qMin(deviceWaitSliceMs, timeoutMs - elapsedMs);

        deviceFound = [self waitForSemaphore:m_deviceFound timeoutMs:sliceMs];
        elapsedMs  += sliceMs;

        if (!deviceFound)
        {
            if (m_cancelled)
            {
                break;
            }

            qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: still waiting for the camera device to be delivered by ImageCaptureCore:"
                                          << (elapsedMs / 1000) << "s elapsed";
        }
    }

    if (!deviceFound)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: no camera device matching the device UUID has been found with ImageCaptureCore";

        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: if the device is locked or asleep, unlock or wake it and retry the connection";

        return NO;
    }

    if (m_camera == nil)
    {
        // The device has been removed while the connection was pending.

        return NO;
    }

    // Open a session on the camera device. The request completes when the
    // delegate receives the device:didOpenSessionWithError: message.

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: request a session on the camera device"
                                  << "uuid" << QString::fromUtf8([m_deviceUuid UTF8String]);

    [self runOnMainThread:^
    {
        [m_camera setDelegate:self];
        [m_camera requestOpenSession];
    } timeoutMs:timeoutMs];

    if (![self waitForSemaphore:m_sessionOpened timeoutMs:timeoutMs])
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: timeout while opening a session on the camera device with ImageCaptureCore";

        return NO;
    }

    if (m_camera == nil)
    {
        // The device has been removed while the session was opening.

        return NO;
    }

    return YES;
}

- (void)disconnect
{
    [self runOnMainThread:^
    {
        if (m_camera && [m_camera hasOpenSession])
        {
            qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: close the session on the camera device";
            [m_camera requestCloseSession];
        }
    } timeoutMs:30000];
}

- (void)shutdown
{
    // The browser and the delegates are released asynchronously on the main
    // run loop: the delegates are invalidated before the bridge object is
    // destroyed, and a synchronous dispatch is avoided here so that the
    // CaptureCoreCamera destructor never deadlocks against a main run loop
    // being torn down at application exit.

    dispatch_async(dispatch_get_main_queue(), ^
    {
        [m_camera setDelegate:nil];
        [m_browser setDelegate:nil];
        [m_browser stop];
        [m_browser release];
        m_browser = nil;
        [m_camera release];
        m_camera = nil;
        [m_capturedFile release];
        m_capturedFile = nil;
        dispatch_release(m_deviceFound);
        dispatch_release(m_sessionOpened);
        dispatch_release(m_contentReady);
        dispatch_release(m_captureDone);
        [self release];
    });
}

#pragma mark - Device information

- (void)fillDeviceInfo:(Digikam::CaptureCoreDeviceInfo*)info
{
    // The device properties are read on the main thread into a heap buffer:
    // when the hop does not complete, the block can still run later on the
    // main thread after the caller frame is gone, and it must not write
    // through the pointer of the caller stack.

    Digikam::CaptureCoreDeviceInfo* const filled = new Digikam::CaptureCoreDeviceInfo();

    if ([self runOnMainThread:^
    {
        filled->deviceName      = QString::fromUtf8([[m_camera name] UTF8String]);
        filled->deviceUuid      = QString::fromUtf8([[m_camera UUIDString] UTF8String]);
        filled->deviceKind      = QString::fromUtf8([[m_camera productKind] UTF8String]);
        filled->deviceTransport = QString::fromUtf8([[m_camera transportType] UTF8String]);

        for (ICDeviceCapability const capability in [m_camera capabilities])
        {
            const QString name = QString::fromUtf8([capability UTF8String]);

            filled->capabilities << name;

            if ([capability isEqualToString:ICCameraDeviceCanDeleteOneFile])
            {
                filled->canDeleteOneFile = true;
            }
            else if ([capability isEqualToString:ICCameraDeviceCanReceiveFile])
            {
                filled->canReceiveFile = true;
            }
            else if ([capability isEqualToString:ICCameraDeviceCanTakePicture])
            {
                filled->canTakePicture = true;
            }
        }

        filled->batteryLevelAvailable = [m_camera batteryLevelAvailable];
        filled->batteryLevel          = filled->batteryLevelAvailable ? (int)[m_camera batteryLevel] : -1;
    } timeoutMs:30000])
    {
        *info = *filled;
        delete filled;
    }
}

- (BOOL)deviceHasCapability:(ICDeviceCapability)capability
{
    return [[m_camera capabilities] containsObject:capability];
}

#pragma mark - ICDeviceBrowserDelegate

- (void)deviceBrowser:(ICDeviceBrowser*)browser didAddDevice:(ICDevice*)device moreComing:(BOOL)moreComing
{
    Q_UNUSED(moreComing);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: device added by the ImageCaptureCore browser:"
                                  << QString::fromUtf8([[device name] UTF8String])
                                  << "uuid" << QString::fromUtf8([[device UUIDString] UTF8String])
                                  << "kind" << QString::fromUtf8([[device productKind] UTF8String])
                                  << "transport" << QString::fromUtf8([[device transportType] UTF8String]);

    if ([device isKindOfClass:[ICCameraDevice class]])
    {
        if ((m_camera == nil) &&
            (([m_deviceUuid length] == 0) || [[device UUIDString] isEqualToString:m_deviceUuid]))
        {
            [m_camera release];
            m_camera = [(ICCameraDevice*)device retain];
            dispatch_semaphore_signal(m_deviceFound);
        }
    }
}

- (void)deviceBrowser:(ICDeviceBrowser*)browser didRemoveDevice:(ICDevice*)device moreGoing:(BOOL)moreGoing
{
    Q_UNUSED(moreGoing);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: device removed by the ImageCaptureCore browser:"
                                  << QString::fromUtf8([[device name] UTF8String]);

    if (device == (ICDevice*)m_camera)
    {
        [m_camera release];
        m_camera = nil;

        // The items accumulated from the content catalog delegate messages
        // belong to the removed device: they are forgotten with it.

        [m_collectedItems removeAllObjects];
        [m_collectedItemSet removeAllObjects];

        // Unblock a pending connection wait: the camera device is gone.

        dispatch_semaphore_signal(m_deviceFound);
        dispatch_semaphore_signal(m_sessionOpened);
    }
}

- (void)deviceBrowserDidEnumerateLocalDevices:(ICDeviceBrowser*)browser
{
    Q_UNUSED(browser);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the ImageCaptureCore local device enumeration is complete";
}

#pragma mark - ICDeviceDelegate

- (void)device:(ICDevice*)device didOpenSessionWithError:(NSError*)error
{
    if (error)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera session cannot be opened with ImageCaptureCore:"
                                      << QString::fromUtf8([[error localizedDescription] UTF8String]);

        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the connection continues: ImageCaptureCore may complete the session"
                                         " once the device media becomes available";
    }
    else
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: session opened on the camera device"
                                      << QString::fromUtf8([[device name] UTF8String]);
    }

    dispatch_semaphore_signal(m_sessionOpened);
}

- (void)device:(ICDevice*)device didCloseSessionWithError:(NSError*)error
{
    if (error)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera session cannot be closed with ImageCaptureCore:"
                                      << QString::fromUtf8([[error localizedDescription] UTF8String]);
    }
    else
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: session closed on the camera device"
                                      << QString::fromUtf8([[device name] UTF8String]);
    }
}

- (void)didRemoveDevice:(ICDevice*)device
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera device has been removed:"
                                  << QString::fromUtf8([[device name] UTF8String]);

    if (device == (ICDevice*)m_camera)
    {
        [m_camera release];
        m_camera = nil;

        // The items accumulated from the content catalog delegate messages
        // belong to the removed device: they are forgotten with it.

        [m_collectedItems removeAllObjects];
        [m_collectedItemSet removeAllObjects];

        // Unblock a pending connection wait: the camera device is gone.

        dispatch_semaphore_signal(m_deviceFound);
        dispatch_semaphore_signal(m_sessionOpened);
    }
}

- (void)deviceDidBecomeReady:(ICDevice*)device
{
    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera device is ready to receive requests:"
                                  << QString::fromUtf8([[device name] UTF8String]);
}

- (void)device:(ICDevice*)device didEncounterError:(NSError*)error
{
    // The framework reports empty transition errors when the media of an
    // Apple device is unlocked: only the meaningful errors are logged.

    if ([error localizedDescription].length == 0)
    {
        return;
    }

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreCamera: the camera device encountered an error with ImageCaptureCore:"
                                  << QString::fromUtf8([[device name] UTF8String])
                                  << QString::fromUtf8([[error localizedDescription] UTF8String]);
}

@end
