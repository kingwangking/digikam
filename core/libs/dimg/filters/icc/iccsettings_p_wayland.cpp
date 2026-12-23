/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2009-08-09
 * Description : wrapper to capture the monitor profile under Linux/Wayland.
 *
 * SPDX-FileCopyrightText: 2005-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 * SPDX-FileCopyrightText: 2026 by Madhur Dhillon <madhurdhillon7 at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "iccsettings_p.h"

// C++ / POSIX & Qt includes

#include <cmath>
#include <QtGui/qtguiglobal.h>

#if defined(HAVE_WAYLAND) && defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN) && QT_CONFIG(wayland)
#   include <cerrno>
#   include <cstring>
#   include <poll.h>
#   include <QCoreApplication>
#   include <QElapsedTimer>
#   include <QMutex>
#   include <QMutexLocker>
#   include <wayland-client.h>
#endif

#ifdef HAVE_DBUS
#   include <QDBusArgument>
#   include <QDBusObjectPath>
#   include <QDBusReply>
#   include <QFile>
#   include <QMap>
#endif

/**
 * Architectural notes for Wayland monitor color management (B.K.O. #510795):
 *
 * Step 1 (current MR): Compositor-managed surfaces vs. colord fallback:
 *  1) When the Wayland compositor advertises `wp_color_manager_v1` in `wl_registry`,
 *     untagged Qt surfaces (`QMainWindow` / `QWidget`) are assumed sRGB by the compositor,
 *     which performs the final display conversion (from EDID parametric or calibrated
 *     descriptions). Fetching `icc_file` via the protocol and applying it in LittleCMS
 *     would cause double conversion and fails when no ICC file exists. Therefore digiKam
 *     exposes a compositor-managed state to `IccManager` and keeps display content sRGB-assumed
 *     (skipping monitor-ICC transforms).
 *  2) On Wayland compositors without `wp_color_manager_v1`, digiKam falls back to `colord`
 *     over system D-Bus (`org.freedesktop.ColorManager`, guarded by `HAVE_DBUS`, zero `libcolord`
 *     dependency) or to manual/configured settings.
 *
 * Step 2 (planned follow-up project, not in this MR): Full renderer takeover:
 *  - Isolate image/canvas rendering onto a dedicated native subsurface (`wl_subsurface`,
 *    comparable to Krita's `KRITA_USE_NATIVE_CANVAS_SURFACE` and `mpv` PR #17345 /
 *    commit 39c9d1acb), query `wp_color_management_surface_feedback_v1::get_preferred()`,
 *    support both parametric descriptions and ICC files in LittleCMS, and tag the subsurface
 *    with `wp_color_management_surface_v1::set_image_description()`.
 */

namespace Digikam
{

namespace
{

#if defined(HAVE_WAYLAND) && defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN) && QT_CONFIG(wayland)

QMutex s_waylandProtocolMutex;

constexpr int s_waylandTimeoutMs = 1500;

struct ScopedSyncCallback
{
    struct wl_callback* callback = nullptr;

    explicit ScopedSyncCallback(struct wl_callback* cb)
        : callback(cb)
    {
    }

    ~ScopedSyncCallback()
    {
        if (callback)
        {
            wl_callback_destroy(callback);
            callback = nullptr;
        }
    }

    Q_DISABLE_COPY_MOVE(ScopedSyncCallback)
};

struct WaylandRegistryProbeState
{
    struct wl_event_queue* queue           = nullptr;
    struct wl_display*     wrappedDisplay  = nullptr;
    struct wl_registry*    registry        = nullptr;
    bool                   hasColorManager = false;

    WaylandRegistryProbeState() = default;

    ~WaylandRegistryProbeState()
    {
        // Destroy every queue-bound proxy strictly before destroying the queue itself.

        if (registry)
        {
            wl_registry_destroy(registry);
            registry = nullptr;
        }

        if (wrappedDisplay)
        {
            wl_proxy_wrapper_destroy(wrappedDisplay);
            wrappedDisplay = nullptr;
        }

        if (queue)
        {
            wl_event_queue_destroy(queue);
            queue = nullptr;
        }
    }

    Q_DISABLE_COPY_MOVE(WaylandRegistryProbeState)
};

void syncCallbackDone(void* data, struct wl_callback* callback, uint32_t serial)
{
    Q_UNUSED(callback);
    Q_UNUSED(serial);
    auto* const done = static_cast<bool*>(data);
    *done            = true;
}

const struct wl_callback_listener s_syncListener =
{
    syncCallbackDone
};

bool flushWaylandDisplay(struct wl_display* const display,
                         int fd,
                         const QElapsedTimer& deadline,
                         int timeoutMs)
{
    while (true)
    {
        errno = 0;

        if (wl_display_flush(display) >= 0)
        {
            return true;
        }

        if (errno != EAGAIN)
        {
            return false;
        }

        const int remaining = timeoutMs - static_cast<int>(deadline.elapsed());

        if (remaining <= 0)
        {
            qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland: timed out flushing Wayland display requests";

            return false;
        }

        struct pollfd outPfd {};
        outPfd.fd     = fd;
        outPfd.events = POLLOUT;
        errno         = 0;
        const int ret = ::poll(&outPfd, 1, remaining);

        if (ret == 0)
        {
            qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland: timed out flushing Wayland display socket";

            return false;
        }

        if ((ret < 0) && (errno != EINTR))
        {
            return false;
        }
    }
}

template <typename Predicate>
bool dispatchQueueUntil(struct wl_display* const display,
                        struct wl_event_queue* const queue,
                        const QElapsedTimer& deadline,
                        int timeoutMs,
                        Predicate isDone)
{
    if (!display || !queue || (wl_display_get_error(display) != 0))
    {
        return false;
    }

    const int fd = wl_display_get_fd(display);

    if (fd < 0)
    {
        return false;
    }

    while (!isDone())
    {
        errno = 0;

        while (wl_display_prepare_read_queue(display, queue) != 0)
        {
            if (errno != EAGAIN)
            {
                return false;
            }

            if (wl_display_dispatch_queue_pending(display, queue) < 0)
            {
                return false;
            }

            if (isDone())
            {
                return true;
            }

            errno = 0;
        }

        // Thread holds an active prepare_read slot on `display`; every exit path from here
        // must call either wl_display_read_events() or wl_display_cancel_read().

        if (!flushWaylandDisplay(display, fd, deadline, timeoutMs))
        {
            wl_display_cancel_read(display);

            return false;
        }

        const int remaining = timeoutMs - static_cast<int>(deadline.elapsed());

        if (remaining <= 0)
        {
            wl_display_cancel_read(display);
            qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland: timed out waiting for compositor reply";

            return false;
        }

        struct pollfd inPfd {};
        inPfd.fd        = fd;
        inPfd.events    = POLLIN;
        errno           = 0;
        const int inRet = ::poll(&inPfd, 1, remaining);

        if (inRet == 0)
        {
            wl_display_cancel_read(display);
            qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland: timed out after" << timeoutMs
                                        << "ms waiting for color management events";

            return false;
        }

        if (inRet < 0)
        {
            wl_display_cancel_read(display);

            if (errno == EINTR)
            {
                continue;
            }

            return false;
        }

        if ((inPfd.revents & (POLLERR | POLLHUP | POLLNVAL)) && !(inPfd.revents & POLLIN))
        {
            wl_display_cancel_read(display);

            return false;
        }

        if (wl_display_read_events(display) < 0)
        {
            return false;
        }

        if (wl_display_dispatch_queue_pending(display, queue) < 0)
        {
            return false;
        }
    }

    return true;
}

void registryGlobal(void* data,
                    struct wl_registry* registry,
                    uint32_t name,
                    const char* interface,
                    uint32_t version)
{
    Q_UNUSED(registry);
    Q_UNUSED(name);
    Q_UNUSED(version);

    if (std::strcmp(interface, "wp_color_manager_v1") == 0)
    {
        auto* const state      = static_cast<WaylandRegistryProbeState*>(data);
        state->hasColorManager = true;
    }
}

void registryGlobalRemove(void* data, struct wl_registry* registry, uint32_t name)
{
    Q_UNUSED(data);
    Q_UNUSED(registry);
    Q_UNUSED(name);
}

const struct wl_registry_listener s_registryListener =
{
    registryGlobal,
    registryGlobalRemove
};

#endif // HAVE_WAYLAND && Q_OS_UNIX && !Q_OS_DARWIN && QT_CONFIG(wayland)

#ifdef HAVE_DBUS

QList<QDBusObjectPath> extractObjectPathList(const QVariant& variant)
{
    QList<QDBusObjectPath> paths;

    if (variant.canConvert<QDBusArgument>())
    {
        const QDBusArgument arg = variant.value<QDBusArgument>();

        if (arg.currentType() == QDBusArgument::ArrayType)
        {
            arg.beginArray();

            while (!arg.atEnd())
            {
                QDBusObjectPath path;
                arg >> path;

                if (!path.path().isEmpty())
                {
                    paths.append(path);
                }
            }

            arg.endArray();
        }
    }
    else if (variant.canConvert<QList<QDBusObjectPath>>())
    {
        paths = variant.value<QList<QDBusObjectPath>>();
    }

    return paths;
}

QMap<QString, QString> extractStringMap(const QVariant& variant)
{
    QMap<QString, QString> map;

    if (variant.canConvert<QDBusArgument>())
    {
        const QDBusArgument arg = variant.value<QDBusArgument>();

        if (arg.currentType() == QDBusArgument::MapType)
        {
            arg.beginMap();

            while (!arg.atEnd())
            {
                arg.beginMapEntry();
                QString key;
                QString val;
                arg >> key >> val;
                arg.endMapEntry();
                map.insert(key, val);
            }

            arg.endMap();
        }
    }

    return map;
}

int scoreColordDeviceMatch(QScreen* const screen, const QDBusInterface& deviceInterface)
{
    if (!screen)
    {
        return 0;
    }

    int score = 0;

    const QString screenName   = screen->name().trimmed();
    const QString screenModel  = screen->model().trimmed();
    const QString screenVendor = screen->manufacturer().trimmed();
    const QString screenSerial = screen->serialNumber().trimmed();

    const QMap<QString, QString> metadata = extractStringMap(deviceInterface.property("Metadata"));
    const QString xrandrName              = metadata.value(QLatin1String("XRANDR_name")).trimmed();
    const QString deviceId                = deviceInterface.property("DeviceId").toString();
    const QString model                   = deviceInterface.property("Model").toString().trimmed();
    const QString vendor                  = deviceInterface.property("Vendor").toString().trimmed();
    const QString serial                  = deviceInterface.property("Serial").toString().trimmed();

    if (!screenName.isEmpty() && (xrandrName.compare(screenName, Qt::CaseInsensitive) == 0))
    {
        score += 100;
    }
    else if (!screenName.isEmpty() && deviceId.contains(screenName, Qt::CaseInsensitive))
    {
        score += 50;
    }

    if (!screenSerial.isEmpty() && (serial.compare(screenSerial, Qt::CaseInsensitive) == 0))
    {
        score += 40;
    }

    if (!screenModel.isEmpty() && (model.compare(screenModel, Qt::CaseInsensitive) == 0))
    {
        score += 20;
    }

    if (!screenVendor.isEmpty() && (vendor.compare(screenVendor, Qt::CaseInsensitive) == 0))
    {
        score += 10;
    }

    return score;
}

bool profileFromWaylandColord(QScreen* const screen,
                              int screenNumber,
                              IccProfile& profile)
{
    qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): checking monitor profile for screen"
                              << screenNumber << (screen ? screen->name() : QString());

    QDBusConnection bus = QDBusConnection::systemBus();

    if (!bus.isConnected())
    {
        qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): cannot open a connection to D-Bus system.";

        return false;
    }

    QDBusInterface colordInterface
    (
        QLatin1String("org.freedesktop.ColorManager"),
        QLatin1String("/org/freedesktop/ColorManager"),
        QLatin1String("org.freedesktop.ColorManager"),
        bus
    );

    if (!colordInterface.isValid())
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): colord service unavailable:"
                                  << bus.lastError().message();

        return false;
    }

    QDBusReply<QList<QDBusObjectPath>> devicesReply = colordInterface.call(
        QLatin1String("GetDevicesByKind"),
        QLatin1String("display")
    );

    if (!devicesReply.isValid())
    {
        qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): error querying display devices:"
                                    << devicesReply.error().message();

        return false;
    }

    const QList<QDBusObjectPath> displayDevices = devicesReply.value();

    if (displayDevices.isEmpty())
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): no display devices registered.";

        return false;
    }

    QDBusObjectPath matchedDevice;
    int bestScore = 0;

    for (const QDBusObjectPath& candidatePath : displayDevices)
    {
        QDBusInterface deviceInterface
        (
            QLatin1String("org.freedesktop.ColorManager"),
            candidatePath.path(),
            QLatin1String("org.freedesktop.ColorManager.Device"),
            bus
        );

        if (!deviceInterface.isValid())
        {
            continue;
        }

        const QVariant kindVariant = deviceInterface.property("Kind");

        if (!kindVariant.isValid() || (kindVariant.toString() != QLatin1String("display")))
        {
            continue;
        }

        const QVariant enabledVariant = deviceInterface.property("Enabled");

        if (enabledVariant.isValid() && !enabledVariant.toBool())
        {
            continue;
        }

        const int score = scoreColordDeviceMatch(screen, deviceInterface);

        if (score > bestScore)
        {
            bestScore     = score;
            matchedDevice = candidatePath;
        }
    }

    // Single-display fallback when QScreen metadata is unavailable or unmatched.

    if (matchedDevice.path().isEmpty() && (displayDevices.size() == 1) && (screenNumber == 0))
    {
        matchedDevice = displayDevices.first();
    }

    if (matchedDevice.path().isEmpty())
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): no matching display device for screen"
                                  << screenNumber << (screen ? screen->name() : QString());

        return false;
    }

    QDBusInterface deviceInterface
    (
        QLatin1String("org.freedesktop.ColorManager"),
        matchedDevice.path(),
        QLatin1String("org.freedesktop.ColorManager.Device"),
        bus
    );

    if (!deviceInterface.isValid())
    {
        return false;
    }

    const QList<QDBusObjectPath> profilePaths = extractObjectPathList(deviceInterface.property("Profiles"));

    if (profilePaths.isEmpty())
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): no profiles assigned to"
                                  << matchedDevice.path();

        return false;
    }

    const QDBusObjectPath defaultProfilePath = profilePaths.first();

    QDBusInterface profileInterface
    (
        QLatin1String("org.freedesktop.ColorManager"),
        defaultProfilePath.path(),
        QLatin1String("org.freedesktop.ColorManager.Profile"),
        bus
    );

    if (!profileInterface.isValid())
    {
        qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): invalid profile interface for"
                                    << defaultProfilePath.path();

        return false;
    }

    const QString filename = profileInterface.property("Filename").toString();

    if (filename.isEmpty())
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): profile has no Filename property:"
                                  << defaultProfilePath.path();

        return false;
    }

    QFile profileFile(filename);

    if (!profileFile.open(QIODevice::ReadOnly))
    {
        qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): cannot open profile file" << filename;

        return false;
    }

    const QByteArray iccData = profileFile.readAll();
    profileFile.close();

    if (iccData.isEmpty())
    {
        return false;
    }

    IccProfile candidate(iccData);

    if (!candidate.open())
    {
        qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): invalid ICC data in" << filename;

        return false;
    }

    profile = candidate;

    qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland (colord): found monitor profile for screen"
                              << screenNumber << ":" << profile.description();

    return true;
}

#endif // HAVE_DBUS

} // namespace

bool IccSettings::Private::hasWaylandColorManagerProtocol() const
{
#if defined(HAVE_WAYLAND) && defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN) && QT_CONFIG(wayland)

    if (!qGuiApp || QCoreApplication::closingDown())
    {
        return false;
    }

    auto* const waylandApp = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();

    if (!waylandApp)
    {
        return false;
    }

    struct wl_display* const display = waylandApp->display();

    if (!display)
    {
        return false;
    }

    QMutexLocker protocolLock(&s_waylandProtocolMutex);

    if (wl_display_get_error(display) != 0)
    {
        return false;
    }

    WaylandRegistryProbeState state;
    state.queue = wl_display_create_queue(display);

    if (!state.queue)
    {
        return false;
    }

    state.wrappedDisplay = static_cast<struct wl_display*>(wl_proxy_create_wrapper(display));

    if (!state.wrappedDisplay)
    {
        return false;
    }

    wl_proxy_set_queue(reinterpret_cast<struct wl_proxy*>(state.wrappedDisplay), state.queue);
    state.registry = wl_display_get_registry(state.wrappedDisplay);

    if (!state.registry)
    {
        return false;
    }

    wl_registry_add_listener(state.registry, &s_registryListener, &state);

    QElapsedTimer deadline;
    deadline.start();

    bool syncDone = false;
    ScopedSyncCallback syncCallback(wl_display_sync(state.wrappedDisplay));

    if (!syncCallback.callback)
    {
        return false;
    }

    wl_callback_add_listener(syncCallback.callback, &s_syncListener, &syncDone);

    if (!dispatchQueueUntil(display, state.queue, deadline, s_waylandTimeoutMs,
                            [&syncDone]() { return syncDone; }))
    {
        return false;
    }

    if (state.hasColorManager)
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland: wp_color_manager_v1 advertised; "
                                     "display color management handled by compositor";
    }

    return state.hasColorManager;

#else

    return false;

#endif
}

bool IccSettings::Private::profileFromWayland(QScreen* const screen,
                                              int screenNumber,
                                              IccProfile& profile)
{
    if (isCompositorColorManaged())
    {
        Q_UNUSED(screen);
        Q_UNUSED(screenNumber);
        Q_UNUSED(profile);

        return false;
    }

#ifdef HAVE_DBUS

    if (profileFromWaylandColord(screen, screenNumber, profile))
    {
        return true;
    }

#else

    Q_UNUSED(screen);
    Q_UNUSED(screenNumber);
    Q_UNUSED(profile);

#endif // HAVE_DBUS

    return false;
}

namespace
{

bool toCie1976Uv(double x, double y, double& u, double& v)
{
    const double denom = (-2.0 * x) + (12.0 * y) + 3.0;

    if (!std::isfinite(x) || !std::isfinite(y) || (denom <= 1.0e-6))
    {
        return false;
    }

    u = (4.0 * x) / denom;
    v = (9.0 * y) / denom;

    return true;
}

bool validPoint(double x, double y)
{
    return (std::isfinite(x) && std::isfinite(y) &&
            (x >= 0.0) && (x <= 1.0) &&
            (y > 1.0e-4) && (y <= 1.0) &&
            ((x + y) <= 1.0001));
}

} // namespace

bool WaylandColorPrimaries::isValid() const
{
    if (!validPoint(rx, ry) ||
        !validPoint(gx, gy) ||
        !validPoint(bx, by) ||
        !validPoint(wx, wy) ||
        (wy <= 0.05))
    {
        return false;
    }

    return (cie1976Area() > 1.0e-6);
}

double WaylandColorPrimaries::cie1976Area() const
{
    double ur = 0.0, vr = 0.0;
    double ug = 0.0, vg = 0.0;
    double ub = 0.0, vb = 0.0;

    if (!toCie1976Uv(rx, ry, ur, vr) ||
        !toCie1976Uv(gx, gy, ug, vg) ||
        !toCie1976Uv(bx, by, ub, vb))
    {
        return 0.0;
    }

    return 0.5 * std::abs((ur * (vg - vb)) + (ug * (vb - vr)) + (ub * (vr - vg)));
}

bool WaylandColorPrimaries::matches(const WaylandColorPrimaries& other, double tolerance) const
{
    return (std::abs(rx - other.rx) <= tolerance) &&
           (std::abs(ry - other.ry) <= tolerance) &&
           (std::abs(gx - other.gx) <= tolerance) &&
           (std::abs(gy - other.gy) <= tolerance) &&
           (std::abs(bx - other.bx) <= tolerance) &&
           (std::abs(by - other.by) <= tolerance) &&
           (std::abs(wx - other.wx) <= tolerance) &&
           (std::abs(wy - other.wy) <= tolerance);
}

quint32 WaylandColorPrimaries::matchNamedPrimaries(quint32 supportedNamedMask, double tolerance) const
{
    const quint32 candidates[] =
    {
        WaylandCmProto::PrimariesSRGB,
        WaylandCmProto::PrimariesDisplayP3,
        WaylandCmProto::PrimariesAdobeRGB,
        WaylandCmProto::PrimariesBT2020,
        WaylandCmProto::PrimariesDciP3,
        WaylandCmProto::PrimariesPalM,
        WaylandCmProto::PrimariesPal,
        WaylandCmProto::PrimariesNtsc
    };

    for (quint32 id : candidates)
    {
        if ((supportedNamedMask & WaylandCmProto::bit(id)) == 0U)
        {
            continue;
        }

        const WaylandColorPrimaries named = fromNamedPrimaries(id);

        if (named.isValid() && matches(named, tolerance))
        {
            return id;
        }
    }

    return 0;
}

QString WaylandColorPrimaries::label() const
{
    if (matches(sRGB(), 1.5e-3))
    {
        return QLatin1String("sRGB");
    }

    if (matches(displayP3(), 1.5e-3))
    {
        return QLatin1String("Display P3");
    }

    if (matches(adobeRGB(), 1.5e-3))
    {
        return QLatin1String("Adobe RGB");
    }

    if (matches(bt2020(), 1.5e-3))
    {
        return QLatin1String("BT.2020");
    }

    return QLatin1String("Custom");
}

WaylandColorPrimaries WaylandColorPrimaries::sRGB()
{
    return { 0.6400, 0.3300, 0.3000, 0.6000, 0.1500, 0.0600, 0.3127, 0.3290, WaylandCmProto::PrimariesSRGB };
}

WaylandColorPrimaries WaylandColorPrimaries::displayP3()
{
    return { 0.6800, 0.3200, 0.2650, 0.6900, 0.1500, 0.0600, 0.3127, 0.3290, WaylandCmProto::PrimariesDisplayP3 };
}

WaylandColorPrimaries WaylandColorPrimaries::adobeRGB()
{
    return { 0.6400, 0.3300, 0.2100, 0.7100, 0.1500, 0.0600, 0.3127, 0.3290, WaylandCmProto::PrimariesAdobeRGB };
}

WaylandColorPrimaries WaylandColorPrimaries::bt2020()
{
    return { 0.7080, 0.2920, 0.1700, 0.7970, 0.1310, 0.0460, 0.3127, 0.3290, WaylandCmProto::PrimariesBT2020 };
}

WaylandColorPrimaries WaylandColorPrimaries::fromNamedPrimaries(quint32 namedId)
{
    switch (namedId)
    {
        case WaylandCmProto::PrimariesSRGB:
            return sRGB();

        case WaylandCmProto::PrimariesDisplayP3:
            return displayP3();

        case WaylandCmProto::PrimariesAdobeRGB:
            return adobeRGB();

        case WaylandCmProto::PrimariesBT2020:
            return bt2020();

        case WaylandCmProto::PrimariesDciP3:
            return { 0.6800, 0.3200, 0.2650, 0.6900, 0.1500, 0.0600, 0.3140, 0.3510, WaylandCmProto::PrimariesDciP3 };

        case WaylandCmProto::PrimariesPalM:
            return { 0.6700, 0.3300, 0.2100, 0.7100, 0.1400, 0.0800, 0.3100, 0.3160, WaylandCmProto::PrimariesPalM };

        case WaylandCmProto::PrimariesPal:
            return { 0.6400, 0.3300, 0.2900, 0.6000, 0.1500, 0.0600, 0.3127, 0.3290, WaylandCmProto::PrimariesPal };

        case WaylandCmProto::PrimariesNtsc:
            return { 0.6300, 0.3400, 0.3100, 0.5950, 0.1550, 0.0700, 0.3127, 0.3290, WaylandCmProto::PrimariesNtsc };

        case WaylandCmProto::PrimariesGenericFilm:
            return { 0.6810, 0.3190, 0.2430, 0.6920, 0.1450, 0.0490, 0.3100, 0.3160, WaylandCmProto::PrimariesGenericFilm };

        default:
            return {};
    }
}

WaylandColorPrimaries WaylandDescriptionInfo::effectiveDisplayPrimaries() const
{
    if (hasTargetPrimaries && targetPrimaries.isValid())
    {
        return targetPrimaries;
    }

    if (hasPrimaries && primaries.isValid())
    {
        return primaries;
    }

    if (hasNamedPrimaries)
    {
        const WaylandColorPrimaries named = WaylandColorPrimaries::fromNamedPrimaries(namedPrimaries);

        if (named.isValid())
        {
            return named;
        }
    }

    if (!iccData.isEmpty())
    {
        IccProfile profile(iccData);
        WaylandColorPrimaries extracted;

        if (profile.extractRgbPrimaries(extracted.rx, extracted.ry,
                                        extracted.gx, extracted.gy,
                                        extracted.bx, extracted.by,
                                        extracted.wx, extracted.wy))
        {
            return extracted;
        }
    }

    return {};
}

IccProfile WaylandDescriptionInfo::toOutputIccProfile() const
{
    if (!iccData.isEmpty())
    {
        IccProfile iccProfile(iccData);

        if (iccProfile.open())
        {
            return iccProfile;
        }
    }

    const WaylandColorPrimaries displayPrimaries = effectiveDisplayPrimaries();

    if (!displayPrimaries.isValid())
    {
        return IccProfile();
    }

    double gamma = 2.2;

    if (hasTfPower && (tfPowerScaled >= 1000U) && (tfPowerScaled <= 100000U))
    {
        gamma = static_cast<double>(tfPowerScaled) / 10000.0;
    }
    else if (hasTfNamed)
    {
        switch (namedTransfer)
        {
            case WaylandCmProto::TransferGamma28:
                gamma = 2.8;
                break;

            case WaylandCmProto::TransferExtLinear:
                gamma = 1.0;
                break;

            case WaylandCmProto::TransferBt1886:
            case WaylandCmProto::TransferCompoundPower24:
                gamma = 2.4;
                break;

            default:
                gamma = 2.2;
                break;
        }
    }

    if (displayPrimaries.matches(WaylandColorPrimaries::sRGB(), 2.0e-4) &&
        (std::abs(gamma - 2.2) <= 1.0e-3))
    {
        return IccProfile::sRGBGamma22();
    }

    const QString desc = QString::fromLatin1("Wayland Display (%1, Gamma %2)")
                             .arg(displayPrimaries.label())
                             .arg(gamma, 0, 'f', 1);

    return IccProfile::fromPrimaries(displayPrimaries.rx, displayPrimaries.ry,
                                     displayPrimaries.gx, displayPrimaries.gy,
                                     displayPrimaries.bx, displayPrimaries.by,
                                     displayPrimaries.wx, displayPrimaries.wy,
                                     gamma,
                                     desc);
}

WaylandCanvasSelection selectCanvasColorTarget(
    const WaylandDescriptionInfo&        surfacePreferred,
    const QList<WaylandDescriptionInfo>& connectedOutputs,
    quint32                              supportedFeaturesMask,
    quint32                              supportedNamedPrimariesMask,
    quint32                              supportedNamedTfsMask)
{
    WaylandCanvasSelection result;
    result.useGamma22Named = (supportedNamedTfsMask & WaylandCmProto::bit(WaylandCmProto::TransferGamma22)) != 0U;

    const WaylandColorPrimaries preferred = surfacePreferred.effectiveDisplayPrimaries();
    WaylandColorPrimaries candidate       = preferred.isValid() ? preferred : WaylandColorPrimaries::sRGB();
    double candidateArea                  = candidate.cie1976Area();
    bool hasChosenValid                   = preferred.isValid();

    for (const WaylandDescriptionInfo& out : connectedOutputs)
    {
        const WaylandColorPrimaries outPrim = out.effectiveDisplayPrimaries();

        if (!outPrim.isValid())
        {
            continue;
        }

        const double outArea = outPrim.cie1976Area();

        // Known Step 2 limitation: for complementary wide gamuts (e.g. AdobeRGB + Display-P3),
        // pick the single monitor with the largest CIE 1976 (u', v') gamut area rather than
        // expanding to BT.2020, avoiding 8-bit integer QPixmap quantization banding on SDR surfaces.

        if (!hasChosenValid || (outArea > candidateArea * 1.01))
        {
            candidate      = outPrim;
            candidateArea  = outArea;
            hasChosenValid = true;
        }
    }

    const bool hasSetPrimaries = (supportedFeaturesMask & WaylandCmProto::bit(WaylandCmProto::FeatureSetPrimaries)) != 0U;
    quint32 matchedNamed       = candidate.matchNamedPrimaries(supportedNamedPrimariesMask,
                                                               hasSetPrimaries ? 2.0e-4 : 1.5e-3);

    if (matchedNamed != 0U)
    {
        result.chosenPrimaries = WaylandColorPrimaries::fromNamedPrimaries(matchedNamed);
        result.namedPrimaries  = matchedNamed;
        result.useSetPrimaries = false;
    }
    else if (hasSetPrimaries)
    {
        result.chosenPrimaries = candidate;
        result.namedPrimaries  = 0;
        result.useSetPrimaries = true;
    }
    else
    {
        result.chosenPrimaries = WaylandColorPrimaries::sRGB();
        result.namedPrimaries  = (supportedNamedPrimariesMask & WaylandCmProto::bit(WaylandCmProto::PrimariesSRGB))
                                 ? WaylandCmProto::PrimariesSRGB
                                 : 0;
        result.useSetPrimaries = false;
    }

    if (result.chosenPrimaries.matches(WaylandColorPrimaries::sRGB(), 2.0e-4))
    {
        result.targetProfile = IccProfile::sRGBGamma22();
        result.isWideGamut   = false;
    }
    else
    {
        const QString desc = QString::fromLatin1("Wayland Surface (%1, Gamma 2.2)")
                                 .arg(result.chosenPrimaries.label());

        result.targetProfile = IccProfile::fromPrimaries(result.chosenPrimaries.rx, result.chosenPrimaries.ry,
                                                         result.chosenPrimaries.gx, result.chosenPrimaries.gy,
                                                         result.chosenPrimaries.bx, result.chosenPrimaries.by,
                                                         result.chosenPrimaries.wx, result.chosenPrimaries.wy,
                                                         2.2,
                                                         desc);

        if (result.targetProfile.isNull())
        {
            result.chosenPrimaries = WaylandColorPrimaries::sRGB();
            result.namedPrimaries  = (supportedNamedPrimariesMask & WaylandCmProto::bit(WaylandCmProto::PrimariesSRGB))
                                     ? WaylandCmProto::PrimariesSRGB
                                     : 0;
            result.useSetPrimaries = false;
            result.targetProfile   = IccProfile::sRGBGamma22();
            result.isWideGamut     = false;
        }
        else
        {
            result.isWideGamut = true;
        }
    }

    return result;
}

WaylandCanvasSelection applyCanvasColorManagedState(const WaylandCanvasSelection& negotiated,
                                                    bool                          colorManagedActive)
{
    if (colorManagedActive)
    {
        return negotiated;
    }

    WaylandCanvasSelection baseline;
    baseline.chosenPrimaries = WaylandColorPrimaries::sRGB();
    baseline.namedPrimaries  = WaylandCmProto::PrimariesSRGB;
    baseline.useSetPrimaries = false;
    baseline.useGamma22Named = negotiated.useGamma22Named;
    baseline.isWideGamut     = false;
    baseline.targetProfile   = IccProfile::sRGBGamma22();

    return baseline;
}

void IccSettings::Private::ensureWaylandControllerStarted()
{
#ifdef HAVE_WAYLAND_COLOR_MANAGEMENT

    bool enableCM           = false;
    bool useManagedView     = false;
    bool useManagedPreviews = false;

    {
        QMutexLocker settingsLock(&mutex);
        enableCM           = settings.enableCM;
        useManagedView     = settings.useManagedView;
        useManagedPreviews = settings.useManagedPreviews;
    }

    std::unique_ptr<WaylandColorController> created;

    {
        QMutexLocker lock(&waylandControllerMutex);

        if (waylandControllerAttempted)
        {
            return;
        }

        waylandControllerAttempted = true;
        created.reset(createWaylandColorController());
    }

    if (created && !created->ensureActive(enableCM, useManagedView, useManagedPreviews))
    {
        created.reset();
    }

    QMutexLocker lock(&waylandControllerMutex);
    waylandController = std::move(created);

#endif
}

void IccSettings::Private::registerManagedCanvasWidget(QWidget* const surfaceWidget,
                                                       QWidget* const lookupAlias,
                                                       WaylandCanvasMode mode)
{
#ifdef HAVE_WAYLAND_COLOR_MANAGEMENT

    ensureWaylandControllerStarted();

    WaylandColorController* ctrl = nullptr;

    {
        QMutexLocker lock(&waylandControllerMutex);
        ctrl = waylandController.get();
    }

    if (ctrl)
    {
        ctrl->registerCanvasWidget(surfaceWidget, lookupAlias, mode);

        return;
    }

#endif

    if (!surfaceWidget)
    {
        return;
    }

    const quintptr key      = reinterpret_cast<quintptr>(surfaceWidget);
    const quintptr aliasKey = reinterpret_cast<quintptr>(lookupAlias);
    bool isNewEntry         = false;

    {
        QMutexLocker lock(&testCanvasMutex);

        auto it = testCanvasEntries.find(key);

        if (it == testCanvasEntries.end())
        {
            TestCanvasEntry entry;
            entry.surfaceWidget = surfaceWidget;
            entry.aliasWidget   = lookupAlias;
            entry.mode          = mode;
            entry.activeProfile = IccSettings::compositorTargetProfile();
            testCanvasEntries.insert(key, entry);
            isNewEntry = true;
        }
        else
        {
            it->mode = mode;

            if (lookupAlias && !it->aliasWidget)
            {
                it->aliasWidget = lookupAlias;
            }
        }

        if (lookupAlias && (lookupAlias != surfaceWidget))
        {
            testCanvasAliases.insert(aliasKey, key);
        }
    }

    if (isNewEntry)
    {
        QObject::connect(surfaceWidget, &QObject::destroyed,
                         surfaceWidget, [this, key](QObject*)
            {
                QMutexLocker lock(&testCanvasMutex);
                const auto entryIt = testCanvasEntries.constFind(key);

                if ((entryIt != testCanvasEntries.constEnd()) && entryIt->aliasWidget)
                {
                    testCanvasAliases.remove(reinterpret_cast<quintptr>(entryIt->aliasWidget.data()));
                }

                testCanvasEntries.remove(key);
            });
    }
}

void IccSettings::Private::setManagedCanvasSoftProofing(QWidget* const surfaceWidget,
                                                        bool enabled,
                                                        IccSettings* const owner)
{
    if (!surfaceWidget)
    {
        return;
    }

#ifdef HAVE_WAYLAND_COLOR_MANAGEMENT

    WaylandColorController* ctrl = nullptr;

    {
        QMutexLocker lock(&waylandControllerMutex);
        ctrl = waylandController.get();
    }

    if (ctrl)
    {
        ctrl->setCanvasSoftProofing(surfaceWidget, enabled);

        return;
    }

#endif

    bool changed = false;

    {
        QMutexLocker lock(&testCanvasMutex);
        const quintptr rawKey = reinterpret_cast<quintptr>(surfaceWidget);
        const quintptr key    = testCanvasAliases.value(rawKey, rawKey);
        auto it               = testCanvasEntries.find(key);

        if ((it != testCanvasEntries.end()) && (it->softProofing != enabled))
        {
            it->softProofing = enabled;
            changed          = true;
        }
    }

    if (changed)
    {
        refreshWaylandCanvasStates(owner);
    }
}

void IccSettings::Private::refreshWaylandCanvasStates(IccSettings* const owner)
{
    bool managed            = false;
    bool enableCM           = false;
    bool useManagedView     = false;
    bool useManagedPreviews = false;

    {
        QMutexLocker lock(&mutex);
        managed            = compositorColorManaged.value_or(false);
        enableCM           = settings.enableCM;
        useManagedView     = settings.useManagedView;
        useManagedPreviews = settings.useManagedPreviews;
    }

    if (!managed)
    {
        return;
    }

#ifdef HAVE_WAYLAND_COLOR_MANAGEMENT

    WaylandColorController* ctrl = nullptr;

    {
        QMutexLocker lock(&waylandControllerMutex);
        ctrl = waylandController.get();
    }

    if (ctrl)
    {
        if (!qGuiApp || (QThread::currentThread() == qGuiApp->thread()))
        {
            ctrl->refreshCanvasStates(enableCM, useManagedView, useManagedPreviews);
        }
        else if (!QCoreApplication::closingDown())
        {
            QMetaObject::invokeMethod(qGuiApp, [this, enableCM, useManagedView, useManagedPreviews]()
                {
                    if (QCoreApplication::closingDown())
                    {
                        return;
                    }

                    QMutexLocker lock(&waylandControllerMutex);

                    if (waylandController)
                    {
                        waylandController->refreshCanvasStates(enableCM, useManagedView, useManagedPreviews);
                    }
                },
                Qt::QueuedConnection);
        }

        return;
    }

#endif

    QList<QPointer<QWidget>> changedWidgets;
    const IccProfile baseline = IccSettings::compositorTargetProfile();

    {
        QMutexLocker lock(&testCanvasMutex);

        for (auto it = testCanvasEntries.begin() ; it != testCanvasEntries.end() ; ++it)
        {
            const bool cmActive = isWaylandCanvasColorManagedActive(
                it->mode,
                enableCM,
                useManagedView,
                useManagedPreviews,
                it->softProofing);

            IccProfile nextProfile = (cmActive && !it->negotiatedProfile.isNull())
                                   ? it->negotiatedProfile
                                   : baseline;

            IccProfile prev(it->activeProfile);

            if (prev.isNull() || !prev.isSameProfileAs(nextProfile))
            {
                it->activeProfile = nextProfile;

                if (it->surfaceWidget)
                {
                    changedWidgets.append(it->surfaceWidget);
                }
            }
        }
    }

    if (owner)
    {
        for (const QPointer<QWidget>& w : std::as_const(changedWidgets))
        {
            if (w)
            {
                Q_EMIT owner->signalSurfaceProfileChanged(w.data());
            }
        }
    }
}

void IccSettings::Private::setTestCanvasNegotiatedProfile(QWidget* const surfaceWidget,
                                                          const IccProfile& profile,
                                                          IccSettings* const owner)
{
    if (!surfaceWidget)
    {
        return;
    }

    {
        QMutexLocker lock(&testCanvasMutex);
        const quintptr key = reinterpret_cast<quintptr>(surfaceWidget);
        TestCanvasEntry& entry = testCanvasEntries[key];
        entry.surfaceWidget    = surfaceWidget;
        entry.negotiatedProfile = profile;
    }

    refreshWaylandCanvasStates(owner);
}

IccProfile IccSettings::Private::waylandCanvasProfile(const QWidget* const widget) const
{
    if (!widget)
    {
        return IccProfile();
    }

#ifdef HAVE_WAYLAND_COLOR_MANAGEMENT

    WaylandColorController* ctrl = nullptr;

    {
        QMutexLocker lock(&waylandControllerMutex);
        ctrl = waylandController.get();
    }

    if (ctrl)
    {
        return ctrl->canvasProfileForWidget(widget);
    }

#endif

    QMutexLocker testLock(&testCanvasMutex);
    const quintptr rawKey = reinterpret_cast<quintptr>(widget);
    const quintptr key    = testCanvasAliases.value(rawKey, rawKey);
    const auto it         = testCanvasEntries.constFind(key);

    if (it != testCanvasEntries.constEnd())
    {
        return it->activeProfile;
    }

    return IccProfile();
}

IccProfile IccSettings::Private::waylandDisplayProfile(const QWidget* const widget) const
{
#ifdef HAVE_WAYLAND_COLOR_MANAGEMENT

    WaylandColorController* ctrl = nullptr;

    {
        QMutexLocker lock(&waylandControllerMutex);
        ctrl = waylandController.get();
    }

    if (ctrl)
    {
        return ctrl->displayProfileForWidget(widget);
    }

#else

    Q_UNUSED(widget);

#endif

    return IccProfile();
}

} // namespace Digikam
