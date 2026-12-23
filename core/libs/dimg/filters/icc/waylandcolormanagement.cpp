/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Wayland wp_color_manager_v1 surface color management controller
 *
 * SPDX-FileCopyrightText: 2026 by Madhur Dhillon <madhurdhillon7 at gmail dot com>
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "waylandcolormanagement_p.h"

// C++ / POSIX includes

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <sys/mman.h>
#include <unistd.h>

// Qt includes

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QScreen>
#include <QWidget>
#include <QWindow>

/*
 * Qt6::GuiPrivate ABI note:
 * QNativeInterface::Private::QWaylandWindow carries no binary compatibility
 * guarantee across Qt minor versions and is gated on optional Qt6::GuiPrivate.
 * Verified against Qt 6.10.2 (Ubuntu 26.04 / KWin 6.6.6); targeted for Qt 6.11.2
 * (mentor verification bench) and Qt 6.11.3 (AppImage bundle). Re-verify
 * wl_surface extraction and surfaceCreated/surfaceDestroyed signals on future
 * Qt minor upgrades (e.g. Qt 6.12.x / 6.13.x).
 */
#include <qpa/qplatformwindow_p.h>

// Wayland includes

#include <wayland-client.h>
#include "wayland-color-management-v1-client-protocol.h"

// Local includes

#include "digikam_debug.h"
#include "iccsettings.h"

namespace Digikam
{

namespace
{

constexpr uint32_t kMaxIccFileBytes = 64U * 1024U * 1024U;
constexpr char     kCanvasPropName[] = "digikam_canvas_surface";

int32_t toProtocolFixed(double value)
{
    return static_cast<int32_t>(std::llround(value * 1000000.0));
}

WaylandColorPrimaries fromProtocolCoords(int32_t rx, int32_t ry,
                                           int32_t gx, int32_t gy,
                                           int32_t bx, int32_t by,
                                           int32_t wx, int32_t wy)
{
    WaylandColorPrimaries p;
    p.rx = static_cast<double>(rx) / 1000000.0;
    p.ry = static_cast<double>(ry) / 1000000.0;
    p.gx = static_cast<double>(gx) / 1000000.0;
    p.gy = static_cast<double>(gy) / 1000000.0;
    p.bx = static_cast<double>(bx) / 1000000.0;
    p.by = static_cast<double>(by) / 1000000.0;
    p.wx = static_cast<double>(wx) / 1000000.0;
    p.wy = static_cast<double>(wy) / 1000000.0;

    return p;
}

/**
 * Tracks an active wp_image_description_v1 + optional wp_image_description_info_v1
 * lifecycle safely until ready/info-done or failure/cancellation.
 */
struct PendingDescriptionRead
{
    struct wp_image_description_v1*      desc         = nullptr;
    struct wp_image_description_info_v1* info         = nullptr;
    WaylandDescriptionInfo               parsed;
    uint32_t                             readyId      = 0;
    bool                                 fetchInfo    = true;
    std::function<void(bool ok, const WaylandDescriptionInfo&, uint32_t identity)> onDone;

    ~PendingDescriptionRead()
    {
        if (info)
        {
            wp_image_description_info_v1_destroy(info);
            info = nullptr;
        }

        if (desc)
        {
            wp_image_description_v1_destroy(desc);
            desc = nullptr;
        }
    }
};

struct RegisteredCanvas
{
    QPointer<QWidget> surfaceWidget;
    QPointer<QWidget> aliasWidget;
    WaylandCanvasMode mode         = WaylandCanvasMode::ManagedPreviews;
    bool              softProofing = false;
};

class WaylandSurfaceColorManager;

struct OutputEntry
{
    WaylandSurfaceColorManager*             owner    = nullptr;
    QPointer<QScreen>                       screen;
    struct wl_output*                       wlOutput = nullptr;
    struct wp_color_management_output_v1*   cmOutput = nullptr;
    std::unique_ptr<PendingDescriptionRead> activeRead;
    WaylandDescriptionInfo                  info;
    bool                                    hasInfo  = false;
};

struct SurfaceEntry
{
    WaylandSurfaceColorManager*                     owner             = nullptr;
    QPointer<QWindow>                               window;
    struct wl_surface*                              boundWlSurface    = nullptr;
    struct wl_surface*                              deadWlSurface     = nullptr;
    struct wp_color_management_surface_v1*          cmSurface         = nullptr;
    struct wp_color_management_surface_feedback_v1* feedback          = nullptr;

    struct wp_image_description_v1*                 negotiatedDesc    = nullptr;
    WaylandColorPrimaries                           negotiatedDescPrimaries;
    bool                                            hasNegotiatedDesc = false;
    bool                                            targetIsWideGamut = false;
    std::unique_ptr<PendingDescriptionRead>         pendingCustomDesc;
    std::unique_ptr<PendingDescriptionRead>         preferredRead;

    WaylandDescriptionInfo                          preferredInfo;
    bool                                            hasPreferred       = false;
    bool                                            isCanvas           = false;
    bool                                            acceptingSurface   = true;
    bool                                            needsUiTag         = false;
    bool                                            hasAppliedUiTag    = false;
    bool                                            hasAppliedPrimaries = false;
    WaylandColorPrimaries                           appliedPrimaries;
    IccProfile                                      activeProfile;
};

class WaylandSurfaceColorManager final : public QObject,
                                         public WaylandColorController
{
public:

    explicit WaylandSurfaceColorManager();
    ~WaylandSurfaceColorManager() override;

    bool       ensureActive(bool enableCM,
                            bool useManagedView,
                            bool useManagedPreviews)                      override;
    void       registerCanvasWidget(QWidget* const surfaceWidget,
                                    QWidget* const aliasWidget,
                                    WaylandCanvasMode mode)               override;
    void       setCanvasSoftProofing(const QWidget* const surfaceWidget,
                                     bool enabled)                        override;
    void       refreshCanvasStates(bool enableCM,
                                   bool useManagedView,
                                   bool useManagedPreviews)               override;
    IccProfile canvasProfileForWidget(const QWidget* const widget)  const override;
    IccProfile displayProfileForWidget(const QWidget* const widget) const override;
    void       shutdown()                                                 override;

protected:

    bool eventFilter(QObject* watched, QEvent* event)                     override;

private:

    void attachAllExisting();
    void attachWindow(QWindow* const window);
    void detachWindow(QWindow* const window);
    void detachWlSurface(SurfaceEntry& entry, bool windowStillAlive);
    void attachOutput(QScreen* const screen);
    void detachOutput(QScreen* const screen);

    bool isCanvasWindow(const QWindow* const window)                const;
    bool isCanvasColorManagedActive(const QWindow* const window)    const;
    QList<RegisteredCanvas> canvasesForWindow(const QWindow* const w) const;

    void createUiSrgbGamma22Description();
    void applyUiDescriptionToSurface(SurfaceEntry& entry);
    void requestSurfacePreferred(SurfaceEntry& entry);
    void requestOutputDescription(OutputEntry& entry);
    void reevaluateAllCanvases();
    void reevaluateCanvas(SurfaceEntry& entry);
    void applyBaselineSrgbTag(SurfaceEntry& entry, const IccProfile& targetProfile, bool profileChanged);
    void applyCanvasSelection(SurfaceEntry& entry, const WaylandCanvasSelection& selection);
    void updateCachedProfileForWindow(const QWindow* const window,
                                        const IccProfile&    profile,
                                        bool                 notifyChanged);
    void clearCachedProfilesForWidget(const QWidget* const widget);
    QList<WaylandDescriptionInfo> connectedOutputInfos()            const;

    uint32_t uiRenderIntent()                                       const;
    uint32_t canvasRenderIntent()                                   const;
    void     flushDisplay()                                         const;

    struct wp_image_description_v1* createParametricDesc(
        const WaylandColorPrimaries& primaries,
        uint32_t                     namedPrimaries,
        bool                         useSetPrimaries);

    // Wayland listener trampolines

    static void onRegistryGlobal(void* data, struct wl_registry* reg,
                                 uint32_t name, const char* interface, uint32_t version);
    static void onRegistryGlobalRemove(void* data, struct wl_registry* reg, uint32_t name);

    static void onMgrSupportedIntent(void* data, struct wp_color_manager_v1* mgr, uint32_t intent);
    static void onMgrSupportedFeature(void* data, struct wp_color_manager_v1* mgr, uint32_t feature);
    static void onMgrSupportedTfNamed(void* data, struct wp_color_manager_v1* mgr, uint32_t tf);
    static void onMgrSupportedPrimariesNamed(void* data, struct wp_color_manager_v1* mgr, uint32_t primaries);
    static void onMgrDone(void* data, struct wp_color_manager_v1* mgr);

    static void onOutputImageDescChanged(void* data, struct wp_color_management_output_v1* out);
    static void onFeedbackPreferredChanged(void* data,
                                           struct wp_color_management_surface_feedback_v1* fb,
                                           uint32_t identity);
    static void onFeedbackPreferredChanged2(void* data,
                                            struct wp_color_management_surface_feedback_v1* fb,
                                            uint32_t hi, uint32_t lo);

    static void onDescFailed(void* data, struct wp_image_description_v1* desc, uint32_t cause, const char* msg);
    static void onDescReady(void* data, struct wp_image_description_v1* desc, uint32_t identity);
    static void onDescReady2(void* data, struct wp_image_description_v1* desc, uint32_t hi, uint32_t lo);

    static void onInfoDone(void* data, struct wp_image_description_info_v1* info);
    static void onInfoIccFile(void* data, struct wp_image_description_info_v1* info, int32_t icc, uint32_t iccSize);
    static void onInfoPrimaries(void* data, struct wp_image_description_info_v1* info,
                                int32_t rx, int32_t ry, int32_t gx, int32_t gy,
                                int32_t bx, int32_t by, int32_t wx, int32_t wy);
    static void onInfoPrimariesNamed(void* data, struct wp_image_description_info_v1* info, uint32_t primaries);
    static void onInfoTfPower(void* data, struct wp_image_description_info_v1* info, uint32_t eexp);
    static void onInfoTfNamed(void* data, struct wp_image_description_info_v1* info, uint32_t tf);
    static void onInfoLuminances(void* data, struct wp_image_description_info_v1* info,
                                 uint32_t minLum, uint32_t maxLum, uint32_t refLum);
    static void onInfoTargetPrimaries(void* data, struct wp_image_description_info_v1* info,
                                      int32_t rx, int32_t ry, int32_t gx, int32_t gy,
                                      int32_t bx, int32_t by, int32_t wx, int32_t wy);
    static void onInfoTargetLuminance(void* data, struct wp_image_description_info_v1* info,
                                      uint32_t minLum, uint32_t maxLum);
    static void onInfoTargetMaxCll(void* data, struct wp_image_description_info_v1* info, uint32_t maxCll);
    static void onInfoTargetMaxFall(void* data, struct wp_image_description_info_v1* info, uint32_t maxFall);

    static const struct wl_registry_listener                        s_registryListener;
    static const struct wp_color_manager_v1_listener                s_managerListener;
    static const struct wp_color_management_output_v1_listener      s_outputListener;
    static const struct wp_color_management_surface_feedback_v1_listener s_feedbackListener;
    static const struct wp_image_description_v1_listener            s_descListener;
    static const struct wp_image_description_info_v1_listener       s_infoListener;

private:

    struct wl_display*                      m_display           = nullptr;
    struct wl_registry*                     m_registry          = nullptr;
    struct wp_color_manager_v1*             m_manager           = nullptr;
    uint32_t                                m_managerName       = 0;

    uint32_t                                m_supportedIntents  = 0;
    uint32_t                                m_supportedFeatures = 0;
    uint32_t                                m_supportedNamedTfs = 0;
    uint32_t                                m_supportedNamedPrimaries = 0;
    bool                                    m_capabilitiesDone  = false;
    bool                                    m_initialized       = false;
    bool                                    m_shutDown          = false;
    bool                                    m_enableCM          = true;
    bool                                    m_useManagedView    = true;
    bool                                    m_useManagedPreviews = true;

    std::unique_ptr<PendingDescriptionRead> m_uiDescBuild;
    struct wp_image_description_v1*         m_uiSrgbGamma22Desc = nullptr;

    std::vector<RegisteredCanvas>                         m_registeredCanvases;
    std::unordered_map<const QWindow*, SurfaceEntry>      m_surfaces;
    std::unordered_map<const QScreen*, OutputEntry>       m_outputs;

    mutable QMutex                          m_cacheMutex;
    QHash<quintptr, IccProfile>             m_widgetProfileCache;
    QHash<quintptr, IccProfile>             m_screenProfileCache;
};

// Listener tables ----------------------------------------------------------------------------

const struct wl_registry_listener WaylandSurfaceColorManager::s_registryListener =
{
    onRegistryGlobal,
    onRegistryGlobalRemove
};

const struct wp_color_manager_v1_listener WaylandSurfaceColorManager::s_managerListener =
{
    onMgrSupportedIntent,
    onMgrSupportedFeature,
    onMgrSupportedTfNamed,
    onMgrSupportedPrimariesNamed,
    onMgrDone
};

const struct wp_color_management_output_v1_listener WaylandSurfaceColorManager::s_outputListener =
{
    onOutputImageDescChanged
};

const struct wp_color_management_surface_feedback_v1_listener WaylandSurfaceColorManager::s_feedbackListener =
{
    onFeedbackPreferredChanged,
    onFeedbackPreferredChanged2
};

const struct wp_image_description_v1_listener WaylandSurfaceColorManager::s_descListener =
{
    onDescFailed,
    onDescReady,
    onDescReady2
};

const struct wp_image_description_info_v1_listener WaylandSurfaceColorManager::s_infoListener =
{
    onInfoDone,
    onInfoIccFile,
    onInfoPrimaries,
    onInfoPrimariesNamed,
    onInfoTfPower,
    onInfoTfNamed,
    onInfoLuminances,
    onInfoTargetPrimaries,
    onInfoTargetLuminance,
    onInfoTargetMaxCll,
    onInfoTargetMaxFall
};

// Implementation -----------------------------------------------------------------------------

WaylandSurfaceColorManager::WaylandSurfaceColorManager()
    : QObject()
{
}

WaylandSurfaceColorManager::~WaylandSurfaceColorManager()
{
    if (!m_shutDown)
    {
        shutdown();
    }
}

bool WaylandSurfaceColorManager::ensureActive(bool enableCM,
                                              bool useManagedView,
                                              bool useManagedPreviews)
{
    m_enableCM           = enableCM;
    m_useManagedView     = useManagedView;
    m_useManagedPreviews = useManagedPreviews;

    if (m_shutDown)
    {
        return false;
    }

    if (m_initialized)
    {
        return (m_manager != nullptr);
    }

    if (!qGuiApp || !qGuiApp->platformName().startsWith(QLatin1String("wayland")))
    {
        return false;
    }

    auto* const waylandApp = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();

    if (!waylandApp)
    {
        return false;
    }

    m_display = waylandApp->display();

    if (!m_display)
    {
        return false;
    }

    m_registry = wl_display_get_registry(m_display);

    if (!m_registry)
    {
        return false;
    }

    m_initialized = true;

    wl_registry_add_listener(m_registry, &s_registryListener, this);

    qGuiApp->installEventFilter(this);

    connect(qGuiApp, &QCoreApplication::aboutToQuit,
            this, [this]()
        {
            shutdown();
        });

    connect(qGuiApp, &QObject::destroyed,
            this, [this]()
        {
            shutdown();
        });

    connect(qGuiApp, &QGuiApplication::screenAdded,
            this, [this](QScreen* screen)
        {
            if (m_manager && m_capabilitiesDone)
            {
                attachOutput(screen);
                flushDisplay();
            }
        });

    connect(qGuiApp, &QGuiApplication::screenRemoved,
            this, [this](QScreen* screen)
        {
            detachOutput(screen);
        });

    flushDisplay();

    return true;
}

void WaylandSurfaceColorManager::shutdown()
{
    if (m_shutDown)
    {
        return;
    }

    m_shutDown = true;

    if (qGuiApp)
    {
        qGuiApp->removeEventFilter(this);
    }

    for (const RegisteredCanvas& rc : m_registeredCanvases)
    {
        if (rc.surfaceWidget)
        {
            rc.surfaceWidget->removeEventFilter(this);
        }
    }

    m_registeredCanvases.clear();

    for (auto& kv : m_surfaces)
    {
        detachWlSurface(kv.second, false);
    }

    m_surfaces.clear();

    for (auto& kv : m_outputs)
    {
        kv.second.activeRead.reset();

        if (kv.second.cmOutput)
        {
            wp_color_management_output_v1_destroy(kv.second.cmOutput);
            kv.second.cmOutput = nullptr;
        }
    }

    m_outputs.clear();
    m_uiDescBuild.reset();

    if (m_uiSrgbGamma22Desc)
    {
        wp_image_description_v1_destroy(m_uiSrgbGamma22Desc);
        m_uiSrgbGamma22Desc = nullptr;
    }

    if (m_manager)
    {
        wp_color_manager_v1_destroy(m_manager);
        m_manager = nullptr;
    }

    if (m_registry)
    {
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }

    {
        QMutexLocker lock(&m_cacheMutex);
        m_widgetProfileCache.clear();
        m_screenProfileCache.clear();
    }

    m_display = nullptr;
}

void WaylandSurfaceColorManager::registerCanvasWidget(QWidget* const surfaceWidget,
                                                      QWidget* const aliasWidget,
                                                      WaylandCanvasMode mode)
{
    if (m_shutDown || !surfaceWidget)
    {
        return;
    }

    ensureActive(m_enableCM, m_useManagedView, m_useManagedPreviews);

    for (auto& entry : m_registeredCanvases)
    {
        if (entry.surfaceWidget == surfaceWidget)
        {
            const bool modeChanged = (entry.mode != mode);
            entry.mode             = mode;

            if (aliasWidget && !entry.aliasWidget)
            {
                entry.aliasWidget = aliasWidget;
            }

            if (QWindow* const w = surfaceWidget->windowHandle())
            {
                attachWindow(w);

                if (modeChanged)
                {
                    auto it = m_surfaces.find(w);

                    if ((it != m_surfaces.end()) && it->second.isCanvas)
                    {
                        reevaluateCanvas(it->second);
                    }
                }

                flushDisplay();
            }

            return;
        }
    }

    surfaceWidget->setProperty(kCanvasPropName, true);

    if (!surfaceWidget->isWindow() && !surfaceWidget->testAttribute(Qt::WA_NativeWindow))
    {
        surfaceWidget->setAttribute(Qt::WA_NativeWindow, true);
    }

    RegisteredCanvas rc;
    rc.surfaceWidget = surfaceWidget;
    rc.aliasWidget   = aliasWidget;
    rc.mode          = mode;
    m_registeredCanvases.push_back(rc);

    {
        QMutexLocker lock(&m_cacheMutex);
        const IccProfile initial = IccSettings::compositorTargetProfile();
        m_widgetProfileCache.insert(reinterpret_cast<quintptr>(surfaceWidget), initial);

        if (aliasWidget)
        {
            m_widgetProfileCache.insert(reinterpret_cast<quintptr>(aliasWidget), initial);
        }
    }

    surfaceWidget->installEventFilter(this);

    connect(surfaceWidget, &QObject::destroyed,
            this, [this, surfaceWidget](QObject*)
        {
            clearCachedProfilesForWidget(surfaceWidget);
            m_registeredCanvases.erase(
                std::remove_if(m_registeredCanvases.begin(), m_registeredCanvases.end(),
                    [surfaceWidget](const RegisteredCanvas& item)
                    {
                        return !item.surfaceWidget || (item.surfaceWidget == surfaceWidget);
                    }),
                m_registeredCanvases.end());
        });

    if (aliasWidget && (aliasWidget != surfaceWidget))
    {
        connect(aliasWidget, &QObject::destroyed,
                this, [this, aliasWidget](QObject*)
            {
                clearCachedProfilesForWidget(aliasWidget);
            });
    }

    if (QWindow* const w = surfaceWidget->windowHandle())
    {
        attachWindow(w);
        flushDisplay();
    }
}

void WaylandSurfaceColorManager::setCanvasSoftProofing(const QWidget* const surfaceWidget,
                                                       bool enabled)
{
    if (m_shutDown || !surfaceWidget)
    {
        return;
    }

    bool anyChanged = false;

    for (auto& rc : m_registeredCanvases)
    {
        if ((rc.surfaceWidget == surfaceWidget) || (rc.aliasWidget == surfaceWidget))
        {
            if (rc.softProofing != enabled)
            {
                rc.softProofing = enabled;
                anyChanged      = true;

                if (rc.surfaceWidget)
                {
                    if (QWindow* const w = rc.surfaceWidget->windowHandle())
                    {
                        auto it = m_surfaces.find(w);

                        if ((it != m_surfaces.end()) && it->second.isCanvas)
                        {
                            reevaluateCanvas(it->second);
                        }
                    }
                }
            }
        }
    }

    if (anyChanged)
    {
        flushDisplay();
    }
}

void WaylandSurfaceColorManager::refreshCanvasStates(bool enableCM,
                                                     bool useManagedView,
                                                     bool useManagedPreviews)
{
    if (m_shutDown)
    {
        return;
    }

    m_enableCM           = enableCM;
    m_useManagedView     = useManagedView;
    m_useManagedPreviews = useManagedPreviews;

    reevaluateAllCanvases();
}

IccProfile WaylandSurfaceColorManager::canvasProfileForWidget(const QWidget* const widget) const
{
    if (!widget)
    {
        return IccProfile();
    }

    QMutexLocker lock(&m_cacheMutex);

    return m_widgetProfileCache.value(reinterpret_cast<quintptr>(widget), IccProfile());
}

IccProfile WaylandSurfaceColorManager::displayProfileForWidget(const QWidget* const widget) const
{
    QMutexLocker lock(&m_cacheMutex);

    const QScreen* screen = nullptr;

    if (widget)
    {
        screen = widget->screen();
    }

    if (!screen && qGuiApp)
    {
        screen = qGuiApp->primaryScreen();
    }

    if (screen)
    {
        const IccProfile found = m_screenProfileCache.value(reinterpret_cast<quintptr>(screen), IccProfile());

        if (!found.isNull())
        {
            return found;
        }
    }

    return IccProfile();
}

bool WaylandSurfaceColorManager::eventFilter(QObject* watched, QEvent* event)
{
    if (m_shutDown)
    {
        return false;
    }

    if (event->type() == QEvent::PlatformSurface)
    {
        if (auto* const window = qobject_cast<QWindow*>(watched))
        {
            auto* const pse = static_cast<QPlatformSurfaceEvent*>(event);

            if      (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated)
            {
                auto it = m_surfaces.find(window);

                if (it != m_surfaces.end())
                {
                    it->second.acceptingSurface = true;
                    it->second.deadWlSurface    = nullptr;
                }

                attachWindow(window);
                flushDisplay();
            }
            else if (pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            {
                detachWindow(window);
                flushDisplay();
            }
        }
    }
    else if ((event->type() == QEvent::WinIdChange) || (event->type() == QEvent::Show))
    {
        if (QCoreApplication::closingDown())
        {
            return QObject::eventFilter(watched, event);
        }

        if (auto* const widget = qobject_cast<QWidget*>(watched))
        {
            if (widget->isVisible())
            {
                if (QWindow* const w = widget->windowHandle())
                {
                    attachWindow(w);
                    flushDisplay();
                }
            }
        }
    }

    return QObject::eventFilter(watched, event);
}

bool WaylandSurfaceColorManager::isCanvasWindow(const QWindow* const window) const
{
    if (!window)
    {
        return false;
    }

    if (window->property(kCanvasPropName).toBool())
    {
        return true;
    }

    for (const RegisteredCanvas& rc : m_registeredCanvases)
    {
        if (rc.surfaceWidget && (rc.surfaceWidget->windowHandle() == window))
        {
            return true;
        }
    }

    return false;
}

QList<RegisteredCanvas> WaylandSurfaceColorManager::canvasesForWindow(const QWindow* const w) const
{
    QList<RegisteredCanvas> matches;

    for (const RegisteredCanvas& rc : m_registeredCanvases)
    {
        if (rc.surfaceWidget && (rc.surfaceWidget->windowHandle() == w))
        {
            matches.append(rc);
        }
    }

    return matches;
}

bool WaylandSurfaceColorManager::isCanvasColorManagedActive(const QWindow* const window) const
{
    const QList<RegisteredCanvas> matches = canvasesForWindow(window);

    if (matches.isEmpty())
    {
        return m_enableCM && m_useManagedPreviews;
    }

    for (const RegisteredCanvas& rc : matches)
    {
        if (isWaylandCanvasColorManagedActive(rc.mode,
                                              m_enableCM,
                                              m_useManagedView,
                                              m_useManagedPreviews,
                                              rc.softProofing))
        {
            return true;
        }
    }

    return false;
}

void WaylandSurfaceColorManager::clearCachedProfilesForWidget(const QWidget* const widget)
{
    if (!widget)
    {
        return;
    }

    QMutexLocker lock(&m_cacheMutex);
    m_widgetProfileCache.remove(reinterpret_cast<quintptr>(widget));
}

void WaylandSurfaceColorManager::attachAllExisting()
{
    if (!qGuiApp || !m_manager || !m_capabilitiesDone)
    {
        return;
    }

    const QList<QScreen*> screens = QGuiApplication::screens();

    for (QScreen* const screen : screens)
    {
        attachOutput(screen);
    }

    const QWindowList windows = QGuiApplication::allWindows();

    for (QWindow* const window : windows)
    {
        attachWindow(window);
    }

    flushDisplay();
}

void WaylandSurfaceColorManager::attachWindow(QWindow* const window)
{
    if (m_shutDown || QCoreApplication::closingDown() || !window || !m_manager || !m_capabilitiesDone)
    {
        return;
    }

    // Private QPA interface checked across Qt 6.10.2 (see top-of-file ABI note).

    auto* const ww = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();

    if (!ww)
    {
        return;
    }

    auto [it, inserted] = m_surfaces.try_emplace(window);
    SurfaceEntry& entry = it->second;

    if (inserted)
    {
        entry.owner  = this;
        entry.window = window;

        connect(window, &QObject::destroyed,
                this, [this, window](QObject*)
            {
                detachWindow(window);
            });

        connect(ww, &QNativeInterface::Private::QWaylandWindow::surfaceCreated,
                this, [this, window]()
            {
                auto found = m_surfaces.find(window);

                if (found != m_surfaces.end())
                {
                    found->second.acceptingSurface = true;
                    found->second.deadWlSurface    = nullptr;
                }

                attachWindow(window);
                flushDisplay();
            });

        connect(ww, &QNativeInterface::Private::QWaylandWindow::surfaceDestroyed,
                this, [this, window]()
            {
                auto found = m_surfaces.find(window);

                if (found != m_surfaces.end())
                {
                    found->second.acceptingSurface = false;
                    found->second.deadWlSurface    = found->second.boundWlSurface;
                    detachWlSurface(found->second, true);
                    flushDisplay();
                }
            });
    }

    struct wl_surface* const wlSurface = ww->surface();

    if (!wlSurface || !entry.acceptingSurface || (wlSurface == entry.deadWlSurface))
    {
        return;
    }

    const bool nowCanvas = isCanvasWindow(window);

    if ((entry.boundWlSurface == wlSurface) && entry.cmSurface)
    {
        if (!entry.isCanvas && nowCanvas)
        {
            entry.isCanvas       = true;
            entry.needsUiTag     = false;
            entry.hasAppliedUiTag = false;
            entry.feedback       = wp_color_manager_v1_get_surface_feedback(m_manager, wlSurface);
            wp_color_management_surface_feedback_v1_add_listener(entry.feedback, &s_feedbackListener, &entry);
            requestSurfacePreferred(entry);
            reevaluateCanvas(entry);
        }

        return;
    }

    if (entry.boundWlSurface != wlSurface)
    {
        detachWlSurface(entry, true);
    }

    entry.boundWlSurface = wlSurface;
    entry.isCanvas       = nowCanvas;
    entry.cmSurface      = wp_color_manager_v1_get_surface(m_manager, wlSurface);

    if (entry.isCanvas)
    {
        entry.feedback = wp_color_manager_v1_get_surface_feedback(m_manager, wlSurface);
        wp_color_management_surface_feedback_v1_add_listener(entry.feedback, &s_feedbackListener, &entry);
        applyUiDescriptionToSurface(entry);
        requestSurfacePreferred(entry);
        reevaluateCanvas(entry);
    }
    else
    {
        applyUiDescriptionToSurface(entry);
    }
}

void WaylandSurfaceColorManager::detachWlSurface(SurfaceEntry& entry, bool windowStillAlive)
{
    Q_UNUSED(windowStillAlive);

    entry.pendingCustomDesc.reset();
    entry.preferredRead.reset();

    if (entry.negotiatedDesc)
    {
        wp_image_description_v1_destroy(entry.negotiatedDesc);
        entry.negotiatedDesc = nullptr;
    }

    entry.hasNegotiatedDesc = false;
    entry.targetIsWideGamut = false;

    if (entry.feedback)
    {
        wp_color_management_surface_feedback_v1_destroy(entry.feedback);
        entry.feedback = nullptr;
    }

    if (entry.cmSurface)
    {
        wp_color_management_surface_v1_destroy(entry.cmSurface);
        entry.cmSurface = nullptr;
    }

    entry.boundWlSurface      = nullptr;
    entry.hasPreferred        = false;
    entry.needsUiTag          = false;
    entry.hasAppliedUiTag     = false;
    entry.hasAppliedPrimaries = false;
}

void WaylandSurfaceColorManager::detachWindow(QWindow* const window)
{
    auto it = m_surfaces.find(window);

    if (it == m_surfaces.end())
    {
        return;
    }

    detachWlSurface(it->second, false);
    m_surfaces.erase(it);
}

void WaylandSurfaceColorManager::attachOutput(QScreen* const screen)
{
    if (m_shutDown || !screen || !m_manager || !m_capabilitiesDone)
    {
        return;
    }

    if (m_outputs.find(screen) != m_outputs.end())
    {
        return;
    }

    auto* const ws = screen->nativeInterface<QNativeInterface::QWaylandScreen>();

    if (!ws || !ws->output())
    {
        return;
    }

    OutputEntry& entry = m_outputs[screen];
    entry.owner        = this;
    entry.screen       = screen;
    entry.wlOutput     = ws->output();
    entry.cmOutput     = wp_color_manager_v1_get_output(m_manager, entry.wlOutput);

    wp_color_management_output_v1_add_listener(entry.cmOutput, &s_outputListener, &entry);
    requestOutputDescription(entry);
}

void WaylandSurfaceColorManager::detachOutput(QScreen* const screen)
{
    auto it = m_outputs.find(screen);

    if (it == m_outputs.end())
    {
        return;
    }

    it->second.activeRead.reset();

    if (it->second.cmOutput)
    {
        wp_color_management_output_v1_destroy(it->second.cmOutput);
        it->second.cmOutput = nullptr;
    }

    m_outputs.erase(it);

    {
        QMutexLocker lock(&m_cacheMutex);
        m_screenProfileCache.remove(reinterpret_cast<quintptr>(screen));
    }

    reevaluateAllCanvases();
}

struct wp_image_description_v1* WaylandSurfaceColorManager::createParametricDesc(
    const WaylandColorPrimaries& primaries,
    uint32_t                     namedPrimaries,
    bool                         useSetPrimaries)
{
    if (!m_manager || ((m_supportedFeatures & WaylandCmProto::bit(WaylandCmProto::FeatureParametric)) == 0U))
    {
        return nullptr;
    }

    struct wp_image_description_creator_params_v1* const creator =
        wp_color_manager_v1_create_parametric_creator(m_manager);

    if (!creator)
    {
        return nullptr;
    }

    if (!useSetPrimaries && (namedPrimaries != 0U) &&
        ((m_supportedNamedPrimaries & WaylandCmProto::bit(namedPrimaries)) != 0U))
    {
        wp_image_description_creator_params_v1_set_primaries_named(creator, namedPrimaries);
    }
    else if (useSetPrimaries && primaries.isValid() &&
             ((m_supportedFeatures & WaylandCmProto::bit(WaylandCmProto::FeatureSetPrimaries)) != 0U))
    {
        wp_image_description_creator_params_v1_set_primaries(
            creator,
            toProtocolFixed(primaries.rx), toProtocolFixed(primaries.ry),
            toProtocolFixed(primaries.gx), toProtocolFixed(primaries.gy),
            toProtocolFixed(primaries.bx), toProtocolFixed(primaries.by),
            toProtocolFixed(primaries.wx), toProtocolFixed(primaries.wy)
        );
    }
    else if ((m_supportedNamedPrimaries & WaylandCmProto::bit(WaylandCmProto::PrimariesSRGB)) != 0U)
    {
        wp_image_description_creator_params_v1_set_primaries_named(creator, WP_COLOR_MANAGER_V1_PRIMARIES_SRGB);
    }
    else
    {
        wp_image_description_creator_params_v1_destroy(creator);

        return nullptr;
    }

    if ((m_supportedNamedTfs & WaylandCmProto::bit(WaylandCmProto::TransferGamma22)) != 0U)
    {
        wp_image_description_creator_params_v1_set_tf_named(creator, WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22);
    }
    else if ((m_supportedFeatures & WaylandCmProto::bit(WaylandCmProto::FeatureSetTfPower)) != 0U)
    {
        wp_image_description_creator_params_v1_set_tf_power(creator, 22000U);
    }
    else
    {
        wp_image_description_creator_params_v1_destroy(creator);

        return nullptr;
    }

    return wp_image_description_creator_params_v1_create(creator);
}

/*
 * wp_color_manager_v1 v2 provides no piecewise transfer description (ICC file
 * aside), and both KWin and Mutter converge on gamma22 for UI content
 * (https://gitlab.gnome.org/GNOME/mutter/-/merge_requests/4584), so
 * sRGB + gamma22 is the canonical UI description for Qt chrome and overlays.
 */
void WaylandSurfaceColorManager::createUiSrgbGamma22Description()
{
    if (m_uiSrgbGamma22Desc || m_uiDescBuild || !m_manager)
    {
        return;
    }

    struct wp_image_description_v1* const desc =
        createParametricDesc(WaylandColorPrimaries::sRGB(),
                             WP_COLOR_MANAGER_V1_PRIMARIES_SRGB,
                             false);

    if (!desc)
    {
        return;
    }

    m_uiDescBuild            = std::make_unique<PendingDescriptionRead>();
    m_uiDescBuild->desc      = desc;
    m_uiDescBuild->fetchInfo = false;
    m_uiDescBuild->onDone    = [this](bool ok, const WaylandDescriptionInfo&, uint32_t)
    {
        if (!ok || !m_uiDescBuild)
        {
            m_uiDescBuild.reset();

            return;
        }

        m_uiSrgbGamma22Desc  = m_uiDescBuild->desc;
        m_uiDescBuild->desc  = nullptr;
        m_uiDescBuild.reset();

        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland: shared UI sRGB+gamma22 image description ready";

        for (auto& kv : m_surfaces)
        {
            SurfaceEntry& se = kv.second;

            if (se.needsUiTag && se.cmSurface)
            {
                se.needsUiTag      = false;
                se.hasAppliedUiTag = true;

                wp_color_management_surface_v1_set_image_description(
                    se.cmSurface,
                    m_uiSrgbGamma22Desc,
                    se.isCanvas ? canvasRenderIntent() : uiRenderIntent());

                if (se.window)
                {
                    se.window->requestUpdate();
                }
            }
        }

        flushDisplay();
    };

    wp_image_description_v1_add_listener(desc, &s_descListener, m_uiDescBuild.get());
}

void WaylandSurfaceColorManager::applyUiDescriptionToSurface(SurfaceEntry& entry)
{
    if (!entry.cmSurface)
    {
        return;
    }

    if (!m_uiSrgbGamma22Desc)
    {
        entry.needsUiTag = true;
        createUiSrgbGamma22Description();

        return;
    }

    entry.needsUiTag     = false;
    entry.hasAppliedUiTag = true;

    wp_color_management_surface_v1_set_image_description(
        entry.cmSurface,
        m_uiSrgbGamma22Desc,
        uiRenderIntent());

    if (entry.window)
    {
        entry.window->requestUpdate();
    }
}

void WaylandSurfaceColorManager::requestSurfacePreferred(SurfaceEntry& entry)
{
    if (!entry.feedback)
    {
        return;
    }

    struct wp_image_description_v1* const prefDesc =
        wp_color_management_surface_feedback_v1_get_preferred(entry.feedback);

    if (!prefDesc)
    {
        return;
    }

    entry.preferredRead            = std::make_unique<PendingDescriptionRead>();
    entry.preferredRead->desc      = prefDesc;
    entry.preferredRead->fetchInfo = true;
    SurfaceEntry* const entryPtr   = &entry;

    entry.preferredRead->onDone    = [this, entryPtr](bool ok, const WaylandDescriptionInfo& info, uint32_t)
    {
        if (!entryPtr->window)
        {
            return;
        }

        entryPtr->preferredRead.reset();

        if (!ok)
        {
            return;
        }

        entryPtr->preferredInfo = info;
        entryPtr->hasPreferred  = true;
        reevaluateCanvas(*entryPtr);
    };

    wp_image_description_v1_add_listener(prefDesc, &s_descListener, entry.preferredRead.get());
}

void WaylandSurfaceColorManager::requestOutputDescription(OutputEntry& entry)
{
    if (!entry.cmOutput)
    {
        return;
    }

    struct wp_image_description_v1* const desc =
        wp_color_management_output_v1_get_image_description(entry.cmOutput);

    if (!desc)
    {
        return;
    }

    entry.activeRead            = std::make_unique<PendingDescriptionRead>();
    entry.activeRead->desc      = desc;
    entry.activeRead->fetchInfo = true;
    OutputEntry* const entryPtr = &entry;

    entry.activeRead->onDone    = [this, entryPtr](bool ok, const WaylandDescriptionInfo& info, uint32_t)
    {
        entryPtr->activeRead.reset();

        if (!ok || !entryPtr->screen)
        {
            return;
        }

        entryPtr->info    = info;
        entryPtr->hasInfo = true;

        const IccProfile outProfile = info.toOutputIccProfile();

        if (!outProfile.isNull())
        {
            QMutexLocker lock(&m_cacheMutex);
            m_screenProfileCache.insert(reinterpret_cast<quintptr>(entryPtr->screen.data()), outProfile);
        }

        // KDE Display Settings / compositor profile change flow:
        // wp_color_management_output_v1::image_description_changed -> requestOutputDescription()
        // updates OutputEntry::info, invalidates stale per-canvas preferred descriptions (so an
        // outdated wider preferredInfo cannot hold back a wide-gamut -> sRGB transition before
        // feedback.preferred_changed settles), and triggers reevaluateAllCanvases().

        for (auto& kv : m_surfaces)
        {
            if (kv.second.isCanvas)
            {
                kv.second.hasPreferred = false;
                requestSurfacePreferred(kv.second);
            }
        }

        reevaluateAllCanvases();
    };

    wp_image_description_v1_add_listener(desc, &s_descListener, entry.activeRead.get());
}

QList<WaylandDescriptionInfo> WaylandSurfaceColorManager::connectedOutputInfos() const
{
    QList<WaylandDescriptionInfo> list;

    for (const auto& kv : m_outputs)
    {
        if (kv.second.hasInfo)
        {
            list.append(kv.second.info);
        }
    }

    return list;
}

void WaylandSurfaceColorManager::reevaluateAllCanvases()
{
    for (auto& kv : m_surfaces)
    {
        if (kv.second.isCanvas)
        {
            reevaluateCanvas(kv.second);
        }
    }

    flushDisplay();
}

void WaylandSurfaceColorManager::reevaluateCanvas(SurfaceEntry& entry)
{
    if (!entry.isCanvas || !entry.cmSurface)
    {
        return;
    }

    // See selectCanvasColorTarget() for the Step 2 single-widest-monitor policy
    // when complementary wide gamuts (e.g. AdobeRGB + Display-P3) are connected.

    const WaylandDescriptionInfo emptyPref;
    const WaylandCanvasSelection negotiated = selectCanvasColorTarget(
        entry.hasPreferred ? entry.preferredInfo : emptyPref,
        connectedOutputInfos(),
        m_supportedFeatures,
        m_supportedNamedPrimaries,
        m_supportedNamedTfs);

    if (entry.hasNegotiatedDesc &&
        (!negotiated.isWideGamut ||
         !entry.negotiatedDescPrimaries.matches(negotiated.chosenPrimaries, 1.0e-4)))
    {
        wp_image_description_v1_destroy(entry.negotiatedDesc);
        entry.negotiatedDesc    = nullptr;
        entry.hasNegotiatedDesc = false;
    }

    const bool cmActive                  = isCanvasColorManagedActive(entry.window);
    const WaylandCanvasSelection selection =
        applyCanvasColorManagedState(negotiated, cmActive);

    if (entry.hasAppliedPrimaries &&
        entry.appliedPrimaries.matches(selection.chosenPrimaries, 1.0e-4) &&
        !entry.activeProfile.isNull())
    {
        IccProfile prev(entry.activeProfile);
        IccProfile next(selection.targetProfile);

        if (prev.isSameProfileAs(next))
        {
            return;
        }
    }

    applyCanvasSelection(entry, selection);
}

void WaylandSurfaceColorManager::applyBaselineSrgbTag(SurfaceEntry& entry,
                                                      const IccProfile& targetProfile,
                                                      bool profileChanged)
{
    if (m_uiSrgbGamma22Desc)
    {
        entry.needsUiTag = false;
        wp_color_management_surface_v1_set_image_description(
            entry.cmSurface,
            m_uiSrgbGamma22Desc,
            canvasRenderIntent());
    }
    else
    {
        entry.needsUiTag = true;
        createUiSrgbGamma22Description();
    }

    entry.activeProfile = targetProfile;
    updateCachedProfileForWindow(entry.window, entry.activeProfile, profileChanged);
}

void WaylandSurfaceColorManager::applyCanvasSelection(SurfaceEntry& entry,
                                                      const WaylandCanvasSelection& selection)
{
    entry.hasAppliedPrimaries = true;
    entry.appliedPrimaries    = selection.chosenPrimaries;

    const bool profileChanged = [&entry, &selection]()
    {
        if (entry.activeProfile.isNull())
        {
            return true;
        }

        IccProfile prev(entry.activeProfile);
        IccProfile next(selection.targetProfile);

        return !prev.isSameProfileAs(next);
    }();

    if (!selection.isWideGamut)
    {
        entry.targetIsWideGamut = false;
        entry.pendingCustomDesc.reset();

        applyBaselineSrgbTag(entry, selection.targetProfile, profileChanged);

        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland: canvas surface tagged sRGB (Gamma 2.2)";

        return;
    }

    entry.targetIsWideGamut = true;
    entry.needsUiTag        = false;

    if (entry.negotiatedDesc &&
        entry.hasNegotiatedDesc &&
        entry.negotiatedDescPrimaries.matches(selection.chosenPrimaries, 1.0e-4))
    {
        entry.pendingCustomDesc.reset();

        wp_color_management_surface_v1_set_image_description(
            entry.cmSurface,
            entry.negotiatedDesc,
            canvasRenderIntent());

        entry.activeProfile = selection.targetProfile;
        updateCachedProfileForWindow(entry.window, entry.activeProfile, profileChanged);

        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland: canvas surface restored cached"
                                  << selection.chosenPrimaries.label() << "(Gamma 2.2)";

        return;
    }

    entry.pendingCustomDesc.reset();

    struct wp_image_description_v1* const desc = createParametricDesc(
        selection.chosenPrimaries,
        selection.namedPrimaries,
        selection.useSetPrimaries);

    if (!desc)
    {
        entry.targetIsWideGamut = false;
        applyBaselineSrgbTag(entry, IccSettings::compositorTargetProfile(), profileChanged);

        return;
    }

    entry.pendingCustomDesc                 = std::make_unique<PendingDescriptionRead>();
    entry.pendingCustomDesc->desc           = desc;
    entry.pendingCustomDesc->fetchInfo      = false;
    SurfaceEntry* const entryPtr            = &entry;
    const WaylandColorPrimaries chosenPrims = selection.chosenPrimaries;
    const IccProfile targetProfile          = selection.targetProfile;
    const QString label                     = selection.chosenPrimaries.label();

    entry.pendingCustomDesc->onDone    = [this, entryPtr, chosenPrims, targetProfile, label, profileChanged](
        bool ok, const WaylandDescriptionInfo&, uint32_t)
    {
        if (!entryPtr->window || !entryPtr->cmSurface || !entryPtr->pendingCustomDesc)
        {
            return;
        }

        if (!ok)
        {
            entryPtr->pendingCustomDesc.reset();

            return;
        }

        struct wp_image_description_v1* const readyDesc = entryPtr->pendingCustomDesc->desc;
        entryPtr->pendingCustomDesc->desc = nullptr;
        entryPtr->pendingCustomDesc.reset();

        if (entryPtr->negotiatedDesc)
        {
            wp_image_description_v1_destroy(entryPtr->negotiatedDesc);
        }

        entryPtr->negotiatedDesc          = readyDesc;
        entryPtr->negotiatedDescPrimaries = chosenPrims;
        entryPtr->hasNegotiatedDesc       = true;

        if (!entryPtr->targetIsWideGamut)
        {
            return;
        }

        wp_color_management_surface_v1_set_image_description(
            entryPtr->cmSurface,
            readyDesc,
            canvasRenderIntent());

        entryPtr->activeProfile = targetProfile;

        updateCachedProfileForWindow(entryPtr->window, targetProfile, profileChanged);

        qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland: canvas surface tagged"
                                  << label << "(Gamma 2.2)";

        flushDisplay();
    };

    wp_image_description_v1_add_listener(desc, &s_descListener, entry.pendingCustomDesc.get());
    flushDisplay();
}

void WaylandSurfaceColorManager::updateCachedProfileForWindow(const QWindow* const window,
                                                              const IccProfile&    profile,
                                                              bool                 notifyChanged)
{
    if (!window)
    {
        return;
    }

    const QList<RegisteredCanvas> matches = canvasesForWindow(window);

    {
        QMutexLocker lock(&m_cacheMutex);

        for (const RegisteredCanvas& rc : matches)
        {
            if (rc.surfaceWidget)
            {
                m_widgetProfileCache.insert(reinterpret_cast<quintptr>(rc.surfaceWidget.data()), profile);
            }

            if (rc.aliasWidget)
            {
                m_widgetProfileCache.insert(reinterpret_cast<quintptr>(rc.aliasWidget.data()), profile);
            }
        }
    }

    if (const_cast<QWindow*>(window))
    {
        const_cast<QWindow*>(window)->requestUpdate();
    }

    if (notifyChanged && IccSettings::instance())
    {
        for (const RegisteredCanvas& rc : matches)
        {
            if (rc.surfaceWidget)
            {
                Q_EMIT IccSettings::instance()->signalSurfaceProfileChanged(rc.surfaceWidget.data());
            }
        }
    }
}

uint32_t WaylandSurfaceColorManager::uiRenderIntent() const
{
    return WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL;
}

uint32_t WaylandSurfaceColorManager::canvasRenderIntent() const
{
    if ((m_supportedIntents & WaylandCmProto::bit(WaylandCmProto::IntentRelativeBpc)) != 0U)
    {
        return WP_COLOR_MANAGER_V1_RENDER_INTENT_RELATIVE_BPC;
    }

    if ((m_supportedIntents & WaylandCmProto::bit(WaylandCmProto::IntentRelative)) != 0U)
    {
        return WP_COLOR_MANAGER_V1_RENDER_INTENT_RELATIVE;
    }

    return WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL;
}

void WaylandSurfaceColorManager::flushDisplay() const
{
    if (m_display && !m_shutDown)
    {
        wl_display_flush(m_display);
    }
}

// Static Wayland listener callbacks ----------------------------------------------------------

void WaylandSurfaceColorManager::onRegistryGlobal(void* data, struct wl_registry* reg,
                                                  uint32_t name, const char* interface, uint32_t version)
{
    auto* const self = static_cast<WaylandSurfaceColorManager*>(data);

    if (!self || self->m_shutDown || self->m_manager || !interface)
    {
        return;
    }

    if (std::strcmp(interface, wp_color_manager_v1_interface.name) == 0)
    {
        const uint32_t boundVer = std::min<uint32_t>(version, 1U);
        self->m_managerName     = name;
        self->m_manager         = static_cast<struct wp_color_manager_v1*>(
            wl_registry_bind(reg, name, &wp_color_manager_v1_interface, boundVer));

        if (self->m_manager)
        {
            wp_color_manager_v1_add_listener(self->m_manager, &s_managerListener, self);
            qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland: bound wp_color_manager_v1 version" << boundVer;
            self->flushDisplay();
        }
    }
}

void WaylandSurfaceColorManager::onRegistryGlobalRemove(void* data, struct wl_registry*, uint32_t name)
{
    auto* const self = static_cast<WaylandSurfaceColorManager*>(data);

    if (self && !self->m_shutDown && (self->m_manager != nullptr) && (name == self->m_managerName))
    {
        qCWarning(DIGIKAM_DIMG_LOG) << "ICM Wayland: wp_color_manager_v1 global removed";
        self->shutdown();
    }
}

void WaylandSurfaceColorManager::onMgrSupportedIntent(void* data, struct wp_color_manager_v1*, uint32_t intent)
{
    auto* const self = static_cast<WaylandSurfaceColorManager*>(data);

    if (self)
    {
        self->m_supportedIntents |= WaylandCmProto::bit(intent);
    }
}

void WaylandSurfaceColorManager::onMgrSupportedFeature(void* data, struct wp_color_manager_v1*, uint32_t feature)
{
    auto* const self = static_cast<WaylandSurfaceColorManager*>(data);

    if (self)
    {
        self->m_supportedFeatures |= WaylandCmProto::bit(feature);
    }
}

void WaylandSurfaceColorManager::onMgrSupportedTfNamed(void* data, struct wp_color_manager_v1*, uint32_t tf)
{
    auto* const self = static_cast<WaylandSurfaceColorManager*>(data);

    if (self)
    {
        self->m_supportedNamedTfs |= WaylandCmProto::bit(tf);
    }
}

void WaylandSurfaceColorManager::onMgrSupportedPrimariesNamed(void* data, struct wp_color_manager_v1*, uint32_t primaries)
{
    auto* const self = static_cast<WaylandSurfaceColorManager*>(data);

    if (self)
    {
        self->m_supportedNamedPrimaries |= WaylandCmProto::bit(primaries);
    }
}

void WaylandSurfaceColorManager::onMgrDone(void* data, struct wp_color_manager_v1*)
{
    auto* const self = static_cast<WaylandSurfaceColorManager*>(data);

    if (!self || self->m_shutDown)
    {
        return;
    }

    self->m_capabilitiesDone = true;
    self->createUiSrgbGamma22Description();
    self->attachAllExisting();
}

void WaylandSurfaceColorManager::onOutputImageDescChanged(void* data, struct wp_color_management_output_v1*)
{
    auto* const entry = static_cast<OutputEntry*>(data);

    if (!entry || !entry->owner || entry->owner->m_shutDown || !entry->cmOutput || !entry->screen)
    {
        return;
    }

    entry->owner->requestOutputDescription(*entry);
    entry->owner->flushDisplay();
}

void WaylandSurfaceColorManager::onFeedbackPreferredChanged(void* data,
                                                            struct wp_color_management_surface_feedback_v1*,
                                                            uint32_t)
{
    auto* const entry = static_cast<SurfaceEntry*>(data);

    if (!entry || !entry->owner || entry->owner->m_shutDown || !entry->feedback || !entry->window)
    {
        return;
    }

    entry->owner->requestSurfacePreferred(*entry);
    entry->owner->flushDisplay();
}

void WaylandSurfaceColorManager::onFeedbackPreferredChanged2(void* data,
                                                             struct wp_color_management_surface_feedback_v1* fb,
                                                             uint32_t, uint32_t)
{
    onFeedbackPreferredChanged(data, fb, 0);
}

void WaylandSurfaceColorManager::onDescFailed(void* data, struct wp_image_description_v1*,
                                              uint32_t cause, const char* msg)
{
    auto* const req = static_cast<PendingDescriptionRead*>(data);

    if (!req)
    {
        return;
    }

    qCDebug(DIGIKAM_DIMG_LOG) << "ICM Wayland: image description failed cause="
                              << cause << (msg ? msg : "");

    auto cb = std::move(req->onDone);

    if (cb)
    {
        cb(false, WaylandDescriptionInfo(), 0);
    }
}

void WaylandSurfaceColorManager::onDescReady(void* data, struct wp_image_description_v1* desc, uint32_t identity)
{
    auto* const req = static_cast<PendingDescriptionRead*>(data);

    if (!req)
    {
        return;
    }

    req->readyId = identity;

    if (!req->fetchInfo)
    {
        auto cb = std::move(req->onDone);

        if (cb)
        {
            cb(true, req->parsed, identity);
        }

        return;
    }

    req->info = wp_image_description_v1_get_information(desc);

    if (!req->info)
    {
        auto cb = std::move(req->onDone);

        if (cb)
        {
            cb(false, req->parsed, identity);
        }

        return;
    }

    wp_image_description_info_v1_add_listener(req->info, &s_infoListener, req);
}

void WaylandSurfaceColorManager::onDescReady2(void* data, struct wp_image_description_v1* desc,
                                              uint32_t, uint32_t lo)
{
    onDescReady(data, desc, lo);
}

void WaylandSurfaceColorManager::onInfoDone(void* data, struct wp_image_description_info_v1* info)
{
    auto* const req = static_cast<PendingDescriptionRead*>(data);

    if (!req)
    {
        return;
    }

    if (req->info == info)
    {
        wp_image_description_info_v1_destroy(info);
        req->info = nullptr;
    }

    auto cb = std::move(req->onDone);

    if (cb)
    {
        cb(true, req->parsed, req->readyId);
    }
}

void WaylandSurfaceColorManager::onInfoIccFile(void* data, struct wp_image_description_info_v1*,
                                               int32_t icc, uint32_t iccSize)
{
    auto* const req = static_cast<PendingDescriptionRead*>(data);

    if (req && (icc >= 0) && (iccSize > 0U) && (iccSize <= kMaxIccFileBytes))
    {
        void* const mapped = ::mmap(nullptr, iccSize, PROT_READ, MAP_PRIVATE, icc, 0);

        if (mapped != MAP_FAILED)
        {
            req->parsed.iccData = QByteArray(static_cast<const char*>(mapped),
                                             static_cast<qsizetype>(iccSize));
            ::munmap(mapped, iccSize);
        }
    }

    if (icc >= 0)
    {
        ::close(icc);
    }
}

void WaylandSurfaceColorManager::onInfoPrimaries(void* data, struct wp_image_description_info_v1*,
                                                 int32_t rx, int32_t ry, int32_t gx, int32_t gy,
                                                 int32_t bx, int32_t by, int32_t wx, int32_t wy)
{
    if (auto* const req = static_cast<PendingDescriptionRead*>(data))
    {
        req->parsed.primaries    = fromProtocolCoords(rx, ry, gx, gy, bx, by, wx, wy);
        req->parsed.hasPrimaries = true;
    }
}

void WaylandSurfaceColorManager::onInfoPrimariesNamed(void* data, struct wp_image_description_info_v1*,
                                                      uint32_t primaries)
{
    if (auto* const req = static_cast<PendingDescriptionRead*>(data))
    {
        req->parsed.namedPrimaries    = primaries;
        req->parsed.hasNamedPrimaries = true;
    }
}

void WaylandSurfaceColorManager::onInfoTfPower(void* data, struct wp_image_description_info_v1*, uint32_t eexp)
{
    if (auto* const req = static_cast<PendingDescriptionRead*>(data))
    {
        req->parsed.tfPowerScaled = eexp;
        req->parsed.hasTfPower    = true;
    }
}

void WaylandSurfaceColorManager::onInfoTfNamed(void* data, struct wp_image_description_info_v1*, uint32_t tf)
{
    if (auto* const req = static_cast<PendingDescriptionRead*>(data))
    {
        req->parsed.namedTransfer = tf;
        req->parsed.hasTfNamed    = true;
    }
}

void WaylandSurfaceColorManager::onInfoLuminances(void*, struct wp_image_description_info_v1*,
                                                  uint32_t, uint32_t, uint32_t)
{
}

void WaylandSurfaceColorManager::onInfoTargetPrimaries(void* data, struct wp_image_description_info_v1*,
                                                       int32_t rx, int32_t ry, int32_t gx, int32_t gy,
                                                       int32_t bx, int32_t by, int32_t wx, int32_t wy)
{
    if (auto* const req = static_cast<PendingDescriptionRead*>(data))
    {
        req->parsed.targetPrimaries    = fromProtocolCoords(rx, ry, gx, gy, bx, by, wx, wy);
        req->parsed.hasTargetPrimaries = true;
    }
}

void WaylandSurfaceColorManager::onInfoTargetLuminance(void*, struct wp_image_description_info_v1*,
                                                       uint32_t, uint32_t)
{
}

void WaylandSurfaceColorManager::onInfoTargetMaxCll(void*, struct wp_image_description_info_v1*, uint32_t)
{
}

void WaylandSurfaceColorManager::onInfoTargetMaxFall(void*, struct wp_image_description_info_v1*, uint32_t)
{
}

} // namespace

WaylandColorController* createWaylandColorController()
{
    return new WaylandSurfaceColorManager();
}

} // namespace Digikam
