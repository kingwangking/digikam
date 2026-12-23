/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-10
 * Description : Apple ImageCaptureCore camera device detection MacOS private implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "capturecoredetection_p.h"

// MacOS headers

#import <ImageCaptureCore/ImageCaptureCore.h>
#import <dispatch/dispatch.h>

/**
 * The DKCaptureCoreDetectionBridge class implements the bridge between the
 * CaptureCoreDetection singleton and the asynchronous delegate based
 * ImageCaptureCore device browser.
 *
 * Design notes, following the camera bridge of the CaptureCoreCamera driver:
 *
 * - All the ImageCaptureCore delegate callbacks are delivered on the main
 *   thread, as documented in ICDevice.h. The bridge therefore starts the
 *   device browser on the main run loop with Grand Central Dispatch, and a
 *   caller of the device listing which runs on a worker thread waits for the
 *   completion of the local device enumeration on a dispatch semaphore. A
 *   caller on the main thread cannot wait, as the enumeration callbacks
 *   would never be delivered: the current listing is returned instead.
 *
 * - The ICDeviceBrowser enumerates the camera devices of all the transports
 *   supported by ImageCaptureCore: local USB and FireWire devices, devices
 *   shared by another host, Bonjour devices, and paired Bluetooth devices.
 *   Every discovered camera device is retained in the listing until it is
 *   removed by the browser.
 *
 * - The hotplug events are reported to the owner detection singleton through
 *   the CaptureCoreDetectionBridgeAccess helper, which is the only C++ code
 *   allowed to call the private notification methods of the singleton. The
 *   notifications are delivered on the main thread, where the delegate
 *   callbacks arrive.
 */

/**
 * Run the block on the application main thread, where the ImageCaptureCore
 * delegate callbacks are delivered. The block runs directly when the caller
 * is already on the main thread, as a synchronous dispatch of the main queue
 * from the main thread would deadlock.
 */
static void DKCaptureCoreDetectionOnMain(void (^block)(void))
{
    if ([NSThread isMainThread])
    {
        block();
    }
    else
    {
        dispatch_sync(dispatch_get_main_queue(), block);
    }
}

namespace Digikam
{

/**
 * The helper struct gives the Objective-C bridge access to the private
 * notification methods of the detection singleton, which are not part of
 * the public class API.
 */
struct CaptureCoreDetectionBridgeAccess
{
    static void deviceAdded(CaptureCoreDetection* const detection,
                           const QString& deviceUuid, const QString& deviceName)
    {
        detection->deviceAdded(deviceUuid, deviceName);
    }

    static void deviceRemoved(CaptureCoreDetection* const detection,
                              const QString& deviceUuid, const QString& deviceName)
    {
        detection->deviceRemoved(deviceUuid, deviceName);
    }
};

} // namespace Digikam

@interface DKCaptureCoreDetectionBridge : NSObject <ICDeviceBrowserDelegate>
{
    @private

    ICDeviceBrowser*                       m_browser;
    NSMutableArray<ICCameraDevice*>*       m_devices;
    Digikam::CaptureCoreDetection*          m_owner;
    BOOL                                   m_enumerated;
    dispatch_semaphore_t                    m_enumeratedDone;
}

- (id)initWithOwner:(Digikam::CaptureCoreDetection*)owner;

- (void)startBrowsing;
- (void)shutdown;

- (BOOL)collectDevices:(QList<Digikam::CaptureCoreDetection::Device>*)devices
             timeoutMs:(int)timeoutMs;

@end

@implementation DKCaptureCoreDetectionBridge

#pragma mark - Bridge lifecycle

- (id)initWithOwner:(Digikam::CaptureCoreDetection*)owner
{
    if (!(self = [super init]))
    {
        return nil;
    }

    m_browser        = nil;
    m_devices        = [[NSMutableArray alloc] init];
    m_owner          = owner;
    m_enumerated     = NO;
    m_enumeratedDone = dispatch_semaphore_create(0);

    // Start the device browser on the main run loop where the delegate
    // callbacks are delivered. The detection singleton is created once per
    // application session, and the browsing runs until the shutdown.

    DKCaptureCoreDetectionOnMain(^
    {
        [self startBrowsing];
    });

    return self;
}

- (void)dealloc
{
    // The normal shutdown path releases and nils the browser and the device
    // listing before the object is destroyed. These releases only matter if
    // the bridge is destroyed without a prior shutdown call.

    [m_browser release];
    [m_devices release];

    [super dealloc];
}

#pragma mark - Browsing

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
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection: start browsing for camera devices with ImageCaptureCore";

        [m_browser start];
    }
}

- (void)shutdown
{
    // The browser and the delegate are released asynchronously on the main
    // run loop: the delegate is invalidated before the bridge object is
    // destroyed, and a synchronous dispatch is avoided here so that the
    // detection singleton destructor never deadlocks against a main run
    // loop being torn down at application exit.

    dispatch_async(dispatch_get_main_queue(), ^
    {
        [m_browser setDelegate:nil];

        if ([m_browser isBrowsing])
        {
            qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection: stop browsing for camera devices with ImageCaptureCore";

            [m_browser stop];
        }

        [m_browser release];
        m_browser = nil;

        // The mutable array releases the retained camera devices.

        [m_devices removeAllObjects];
        [m_devices release];
        m_devices = nil;

        dispatch_release(m_enumeratedDone);

        [self release];
    });
}

#pragma mark - Device listing

- (BOOL)collectDevices:(QList<Digikam::CaptureCoreDetection::Device>*)devices
             timeoutMs:(int)timeoutMs
{
    if (devices == NULL)
    {
        return NO;
    }

    // The device browser must be started on the main thread where the
    // delegate callbacks are delivered. The start is idempotent.

    DKCaptureCoreDetectionOnMain(^
    {
        [self startBrowsing];
    });

    // Wait for the completion of the local device enumeration when the
    // browsing has just been started. A caller on the main thread cannot
    // wait, as the enumeration callbacks would never be delivered: the
    // current listing is returned instead. The enumerated flag is only
    // written on the main thread, and the timeout bounds the wait of the
    // callers which run before the first enumeration completes.

    if (![NSThread isMainThread] && !m_enumerated)
    {
        dispatch_semaphore_wait(m_enumeratedDone,
                                dispatch_time(DISPATCH_TIME_NOW, (int64_t)timeoutMs * NSEC_PER_MSEC));
    }

    // The listing is read on the main thread, where the browsing callbacks
    // update it, whatever the calling thread is.

    DKCaptureCoreDetectionOnMain(^
    {
        for (ICCameraDevice* const device in m_devices)
        {
            Digikam::CaptureCoreDetection::Device info;

            info.uuid      = QString::fromUtf8([[device UUIDString] UTF8String]);
            info.name      = QString::fromUtf8([[device name] UTF8String]);
            info.transport = QString::fromUtf8([[device transportType] UTF8String]);

            devices->append(info);
        }
    });

    return !devices->isEmpty();
}

#pragma mark - ICDeviceBrowserDelegate

- (void)deviceBrowser:(ICDeviceBrowser*)browser didAddDevice:(ICDevice*)device moreComing:(BOOL)moreComing
{
    Q_UNUSED(moreComing);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection: device added by the ImageCaptureCore browser:"
                                  << QString::fromUtf8([[device name] UTF8String])
                                  << "uuid" << QString::fromUtf8([[device UUIDString] UTF8String])
                                  << "kind" << QString::fromUtf8([[device productKind] UTF8String])
                                  << "transport" << QString::fromUtf8([[device transportType] UTF8String]);

    if ([device isKindOfClass:[ICCameraDevice class]])
    {
        [m_devices addObject:[(ICCameraDevice*)device retain]];

        Digikam::CaptureCoreDetectionBridgeAccess::deviceAdded(m_owner,
                                                               QString::fromUtf8([[device UUIDString] UTF8String]),
                                                               QString::fromUtf8([[device name] UTF8String]));
    }
}

- (void)deviceBrowser:(ICDeviceBrowser*)browser didRemoveDevice:(ICDevice*)device moreGoing:(BOOL)moreGoing
{
    Q_UNUSED(moreGoing);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection: device removed by the ImageCaptureCore browser:"
                                  << QString::fromUtf8([[device name] UTF8String]);

    if (![device isKindOfClass:[ICCameraDevice class]])
    {
        return;
    }

    // The listing is walked by the ImageCaptureCore device UUID, which is
    // the stable identity of the device across the browsing events. The
    // removal is done on the array index, as the listing must not be
    // mutated while it is enumerated.

    NSString* const deviceUuid = [device UUIDString];

    for (NSUInteger i = 0; i < [m_devices count]; ++i)
    {
        ICCameraDevice* const known = [m_devices objectAtIndex:i];

        if ([[known UUIDString] isEqualToString:deviceUuid])
        {
            [m_devices removeObjectAtIndex:i];

            Digikam::CaptureCoreDetectionBridgeAccess::deviceRemoved(m_owner,
                                                                     QString::fromUtf8([deviceUuid UTF8String]),
                                                                     QString::fromUtf8([[device name] UTF8String]));

            break;
        }
    }
}

- (void)deviceBrowserDidEnumerateLocalDevices:(ICDeviceBrowser*)browser
{
    Q_UNUSED(browser);

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "CaptureCoreDetection: the ImageCaptureCore local device enumeration is complete"
                                  << "with" << [m_devices count] << "camera devices";

    // The enumeration completion is only notified once by the browser: the
    // flag keeps the state for the callers which wait for the first listing.

    m_enumerated = YES;

    dispatch_semaphore_signal(m_enumeratedDone);
}

@end

namespace Digikam
{

namespace CaptureCoreDetectionBridge
{

void* create(CaptureCoreDetection* const owner)
{
    DKCaptureCoreDetectionBridge* const bridge = [[DKCaptureCoreDetectionBridge alloc]
                                                     initWithOwner:owner];

    return bridge;
}

void destroy(void* const bridge)
{
    if (bridge)
    {
        [((DKCaptureCoreDetectionBridge*)bridge) shutdown];
    }
}

bool enumerateDevices(void* const bridge, const int timeoutMs, QList<CaptureCoreDetection::Device>& devices)
{
    if (bridge == nullptr)
    {
        return false;
    }

    return [((DKCaptureCoreDetectionBridge*)bridge) collectDevices:&devices
                                                         timeoutMs:timeoutMs];
}

} // namespace CaptureCoreDetectionBridge

} // namespace Digikam
