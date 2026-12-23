/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-10
 * Description : Apple ImageCaptureCore camera device detection private include
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Local includes

#include "capturecoredetection.h"

// Local includes

#include "digikam_debug.h"

#ifdef Q_OS_MACOS

namespace Digikam
{

/**
 * Bridge API between the C++ CaptureCoreDetection implementation and the
 * Objective-C ImageCaptureCore bridge living in the MacOS private
 * implementation. The bridge owns the device browser, which enumerates the
 * connected camera devices on the main run loop and reports the hotplug
 * events to the detection singleton.
 */
namespace CaptureCoreDetectionBridge
{

    /**
     * Create the bridge and start the browsing of the camera devices on the
     * application main thread. The bridge reports the hotplug events to the
     * owner detection singleton. The caller owns the returned handle and must
     * release it with destroy().
     */
    void* create(CaptureCoreDetection* owner);

    /**
     * Stop the browsing and release the ImageCaptureCore device handles.
     */
    void destroy(void* bridge);

    /**
     * Fill the list with the camera devices enumerated by ImageCaptureCore.
     * The local device enumeration is waited for up to the timeout in
     * milliseconds when the browser has just been started and the calling
     * thread is not the application main thread. Return true when at least
     * one camera device is enumerated.
     */
    bool enumerateDevices(void* bridge, int timeoutMs, QList<CaptureCoreDetection::Device>& devices);

} // namespace CaptureCoreDetectionBridge

class Q_DECL_HIDDEN CaptureCoreDetection::Private
{
public:

    Private()  = default;
    ~Private() = default;

public:

    /**
     * Opaque handle to the Objective-C bridge living in the MacOS private
     * implementation. The bridge owns the ImageCaptureCore device browser.
     * No Objective-C type can appear in this C++ header.
     */
    void* bridge = nullptr;
};

} // namespace Digikam

#endif // Q_OS_MACOS
