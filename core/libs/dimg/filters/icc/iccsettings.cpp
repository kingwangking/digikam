/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2009-08-09
 * Description : central place for ICC settings - Common implementations.
 *
 * SPDX-FileCopyrightText: 2005-2006 by F.J. Cruz <fj dot cruz at supercable dot es>
 * SPDX-FileCopyrightText: 2005-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 * SPDX-FileCopyrightText: 2009-2011 by Marcel Wiesweg <marcel dot wiesweg at gmx dot de>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "iccsettings_p.h"

namespace Digikam
{

class Q_DECL_HIDDEN IccSettingsCreator
{
public:

    IccSettings object;
};

Q_GLOBAL_STATIC(IccSettingsCreator, creator)

// -----------------------------------------------------------------------------------------------

IccSettings::IccSettings()
    : QObject(),
      d      (new Private)
{
    IccTransform::init();
    readFromConfig();
    qRegisterMetaType<ICCSettingsContainer>("ICCSettingsContainer");

    if (qGuiApp)
    {
        connect(qGuiApp, &QGuiApplication::screenAdded,
                this, [this](QScreen*)
            {
                QMutexLocker lock(&d->mutex);
                d->screenProfiles.clear();
            });

        connect(qGuiApp, &QGuiApplication::screenRemoved,
                this, [this](QScreen*)
            {
                QMutexLocker lock(&d->mutex);
                d->screenProfiles.clear();
            });
    }
}

IccSettings::~IccSettings()
{
    delete d;
}

IccSettings* IccSettings::instance()
{
    return &creator->object;
}

bool IccSettings::Private::isCompositorColorManaged()
{
    std::optional<bool> cached;

    {
        QMutexLocker lock(&mutex);
        cached = compositorColorManaged;
    }

    if (!qGuiApp || QCoreApplication::closingDown())
    {
        return cached.value_or(false);
    }

    bool managed = false;

    if (cached.has_value())
    {
        managed = *cached;
    }
    else
    {
        managed = qApp->platformName().startsWith(QLatin1String("wayland")) &&
                  hasWaylandColorManagerProtocol();

        QMutexLocker lock(&mutex);

        if (!compositorColorManaged.has_value())
        {
            compositorColorManaged = managed;
        }

        managed = *compositorColorManaged;
    }

    if (managed && qApp->platformName().startsWith(QLatin1String("wayland")))
    {
        if (QThread::currentThread() == qGuiApp->thread())
        {
            ensureWaylandControllerStarted();
        }
        else
        {
            QMetaObject::invokeMethod(qGuiApp, [this]()
                {
                    if (!QCoreApplication::closingDown())
                    {
                        ensureWaylandControllerStarted();
                    }
                },
                Qt::QueuedConnection);
        }
    }

    return managed;
}

bool IccSettings::isCompositorColorManaged() const
{
    return d->isCompositorColorManaged();
}

ICCSettingsContainer IccSettings::settings()
{
    QMutexLocker lock(&d->mutex);
    ICCSettingsContainer s(d->settings);

    return s;
}

IccProfile IccSettings::compositorTargetProfile()
{
    /*
     * Single source of truth for the canonical compositor-managed UI baseline
     * (and non-wide canvas / F12-off fallback): wp_color_manager_v1 v2
     * provides no piecewise transfer description (ICC file aside), and both
     * KWin and Mutter converge on gamma22 for UI content
     * (https://gitlab.gnome.org/GNOME/mutter/-/merge_requests/4584), making
     * sRGB + gamma22 the canonical UI description across the compositor
     * ecosystem baseline (KWin and Mutter).
     */
    return IccProfile::sRGBGamma22();
}

void IccSettings::registerManagedCanvasWidget(QWidget* const surfaceWidget,
                                              QWidget* const lookupAlias,
                                              CanvasManagementMode mode)
{
    if (!surfaceWidget || !d->isCompositorColorManaged())
    {
        return;
    }

    const WaylandCanvasMode waylandMode = (mode == ManagedView)
                                        ? WaylandCanvasMode::ManagedView
                                        : WaylandCanvasMode::ManagedPreviews;

    d->registerManagedCanvasWidget(surfaceWidget, lookupAlias, waylandMode);
}

void IccSettings::setManagedCanvasSoftProofing(QWidget* const surfaceWidget,
                                               bool enabled)
{
    if (!surfaceWidget || !d->isCompositorColorManaged())
    {
        return;
    }

    d->setManagedCanvasSoftProofing(surfaceWidget, enabled, this);
}

IccProfile IccSettings::compositorDisplayProfile(QWidget* const widget) const
{
    if (!d->isCompositorColorManaged())
    {
        return IccProfile();
    }

    const IccProfile display = d->waylandDisplayProfile(widget);

    return display.isNull() ? compositorTargetProfile() : display;
}

IccProfile IccSettings::monitorProfile(QWidget* const widget)
{
    if (d->isCompositorColorManaged())
    {
        const IccProfile canvasProfile = d->waylandCanvasProfile(widget);

        if (!canvasProfile.isNull())
        {
            return canvasProfile;
        }

        return compositorTargetProfile();
    }

    // system-wide profile set?

    IccProfile profile = d->profileFromDesktop(widget);

    if (!profile.isNull())
    {
        return profile;
    }

    QMutexLocker lock(&d->mutex);

    if (!d->settings.monitorProfile.isNull())
    {
        return IccProfile(d->settings.monitorProfile);
    }
    else
    {
        return IccProfile::sRGB();
    }
}

bool IccSettings::monitorProfileFromSystem() const
{
    if (d->isCompositorColorManaged())
    {
        return true;
    }

    // First, look into cache

    {
        QMutexLocker lock(&d->mutex);

        for (const IccProfile& profile : std::as_const(d->screenProfiles))
        {
            if (!profile.isNull())
            {   // cppcheck-suppress useStlAlgorithm
                return true;
            }
        }
    }

    // Second, check all toplevel widgets

    QList<QWidget*> topLevels = qApp->topLevelWidgets();

    for (QWidget* const widget : std::as_const(topLevels))
    {
        if (!d->profileFromDesktop(widget).isNull())
        {
            return true;
        }
    }

    return false;
}

void IccSettings::loadAllProfilesProperties()
{
    allProfiles();
    const int size = d->profiles.size();

    for (int i = 0 ; i < size ; ++i)
    {
        IccProfile& profile = d->profiles[i];

        if (!profile.isOpen())
        {
            profile.description();
            profile.type();
            profile.close();
        }
        else
        {
            profile.description();
            profile.type();
        }
    }
}

QList<IccProfile> IccSettings::profilesForDescription(const QString& description)
{
    QList<IccProfile> profiles;

    if (description.isEmpty())
    {
        return profiles;
    }

    const auto pros = allProfiles();

    for (IccProfile profile : pros)
    {
        if (profile.description() == description)
        {
            profiles << profile;
        }
    }

    return profiles;
}

QList<IccProfile> IccSettings::outputProfiles()
{
    QList<IccProfile> profiles;

    const auto pros = allProfiles();

    for (IccProfile profile : pros)
    {
        if (profile.type() == IccProfile::Output)
        {
            profiles << profile;
        }
    }

    return profiles;
}

QList<IccProfile> IccSettings::inputProfiles()
{
    QList<IccProfile> profiles;
    const auto pros = allProfiles();

    for (IccProfile profile : pros)
    {
        switch (profile.type())
        {
            case IccProfile::Input:
            case IccProfile::ColorSpace:
            {
                profiles << profile;
                break;
            }

            default:
            {
                break;
            }
        }
    }

    return profiles;
}

QList<IccProfile> IccSettings::displayProfiles()
{
    QList<IccProfile> profiles;
    const auto pros = allProfiles();

    for (IccProfile profile : pros)
    {
        if (profile.type() == IccProfile::Display)
        {
            profiles << profile;
        }
    }

    return profiles;
}

QList<IccProfile> IccSettings::workspaceProfiles()
{
    QList<IccProfile> profiles;
    const auto pros = allProfiles();

    for (IccProfile profile : pros)
    {
        switch (profile.type())
        {
            case IccProfile::Display:
            case IccProfile::ColorSpace:
            {
                profiles << profile;
                break;
            }

            default:
            {
                break;
            }
        }
    }

    return profiles;
}

QList<IccProfile> IccSettings::allProfiles()
{
    QString extraPath;
    {
        QMutexLocker lock(&d->mutex);

        if (!d->profiles.isEmpty())
        {
            return d->profiles;
        }

        extraPath = d->settings.iccFolder;
    }

    QList<IccProfile> profiles;

    // get system paths, e.g. /usr/share/color/icc

    QStringList paths = IccProfile::defaultSearchPaths();

    // add user-specified path

    if (!extraPath.isEmpty() && !paths.contains(extraPath))
    {
        paths << extraPath;
    }

    // check search directories

    profiles << d->scanDirectories(paths);
    profiles.removeIf([](const IccProfile& profile)
    {
        const QString path = profile.filePath();
        return IccProfile::resolveSavedPath(path) != path;
    });

    // load profiles that come with RawEngine

    const auto defaults = IccProfile::defaultProfiles();

    for (const IccProfile& profile : defaults)
    {
        if (!profiles.contains(profile))
        {
            profiles << profile;
        }
    }

    QMutexLocker lock(&d->mutex);
    d->profiles = profiles;

    return d->profiles;
}

void IccSettings::setIccPath(const QString& path)
{
    ICCSettingsContainer old, current;

    {
        QMutexLocker lock(&d->mutex);

        if (path == d->settings.iccFolder)
        {
            return;
        }

        d->profiles.clear();
        old                   = d->settings;
        d->settings.iccFolder = path;
        current               = d->settings;
    }

    d->writeManagedViewToConfig();

    Q_EMIT signalSettingsChanged();
    Q_EMIT signalICCSettingsChanged(current, old);
}

bool IccSettings::isEnabled() const
{
    return d->settings.enableCM;
}

bool IccSettings::useManagedPreviews() const
{
    return (isEnabled() && d->settings.useManagedPreviews);
}

void IccSettings::readFromConfig()
{
    ICCSettingsContainer old, s;
    s = d->readFromConfig();

    {
        QMutexLocker lock(&d->mutex);
        old         = d->settings;
        d->settings = s;
    }

    d->refreshWaylandCanvasStates(this);

    Q_EMIT signalSettingsChanged();
    Q_EMIT signalICCSettingsChanged(s, old);
}

void IccSettings::setSettings(const ICCSettingsContainer& settings)
{
    ICCSettingsContainer old;

    {
        QMutexLocker lock(&d->mutex);

        if (settings.iccFolder != d->settings.iccFolder)
        {
            d->profiles.clear();
        }

        old         = d->settings;
        d->settings = settings;
    }

    d->writeToConfig();
    d->refreshWaylandCanvasStates(this);

    Q_EMIT signalSettingsChanged();
    Q_EMIT signalICCSettingsChanged(settings, old);
}

void IccSettings::setUseManagedView(bool useManagedView)
{
    ICCSettingsContainer old, current;

    {
        QMutexLocker lock(&d->mutex);
        old                        = d->settings;
        d->settings.useManagedView = useManagedView;
        current                    = d->settings;
    }

    d->writeManagedViewToConfig();
    d->refreshWaylandCanvasStates(this);

    Q_EMIT signalSettingsChanged();
    Q_EMIT signalICCSettingsChanged(current, old);
}

void IccSettings::setUseManagedPreviews(bool useManagedPreviews)
{
    ICCSettingsContainer old, current;

    {
        QMutexLocker lock(&d->mutex);
        old                            = d->settings;
        d->settings.useManagedPreviews = useManagedPreviews;
        current                        = d->settings;
    }

    d->writeManagedPreviewsToConfig();
    d->refreshWaylandCanvasStates(this);

    Q_EMIT signalSettingsChanged();
    Q_EMIT signalICCSettingsChanged(current, old);
}

void IccSettings::setCompositorColorManagedForTest(bool managed)
{
    QMutexLocker lock(&d->mutex);
    d->compositorColorManaged = managed;
}

void IccSettings::setTestCanvasNegotiatedProfileForTest(QWidget* const surfaceWidget,
                                                        const IccProfile& profile)
{
    if (!surfaceWidget)
    {
        return;
    }

    d->setTestCanvasNegotiatedProfile(surfaceWidget, profile, this);
}

void IccSettings::resetCompositorColorManagedForTest()
{
    {
        QMutexLocker lock(&d->mutex);
        d->compositorColorManaged.reset();
    }

    QMutexLocker testLock(&d->testCanvasMutex);
    d->testCanvasEntries.clear();
    d->testCanvasAliases.clear();
}

} // namespace Digikam

#include "moc_iccsettings.cpp"
