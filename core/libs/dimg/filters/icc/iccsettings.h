/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2009-08-09
 * Description : central place for ICC settings
 *
 * SPDX-FileCopyrightText: 2005-2006 by F.J. Cruz <fj dot cruz at supercable dot es>
 * SPDX-FileCopyrightText: 2005-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 * SPDX-FileCopyrightText: 2009-2011 by Marcel Wiesweg <marcel dot wiesweg at gmx dot de>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QObject>

// Local includes

#include "digikam_export.h"
#include "iccsettingscontainer.h"

class IccSettingsTest;

namespace Digikam
{

class IccProfile;

class DIGIKAM_EXPORT IccSettings : public QObject
{
    Q_OBJECT

public:

    enum CanvasManagementMode
    {
        ManagedPreviews = 0,
        ManagedView     = 1
    };

public:

    IccSettings();
    ~IccSettings() override;

    /**
     * Global container for ICC settings. All accessor methods are thread-safe.
     */
    static IccSettings* instance();

    /**
     * Returns the current ICC settings.
     */
    ICCSettingsContainer settings();

    /**
     * Returns if color management is enabled.
     */
    bool isEnabled()                const;

    /**
     * Returns if color management for previews is enabled.
     */
    bool useManagedPreviews()       const;

    /**
     * Returns the monitor profile (for color managed view).
     * If there are multiple screens, a system-wide settings specifies the monitor profile,
     * and the widget parameter is passed, the returned profile is for the widget's screen.
     * If no settings is specified, the default sRGB profile is returned.
     */
    IccProfile monitorProfile(QWidget* const widget = nullptr);

    /**
     * Returns if the monitor profile (as returned by monitorProfile())
     * is set system-wide, so that the monitorProfile field of the current settings
     * need not be set and will not be used by monitorProfile().
     */
    bool monitorProfileFromSystem() const;

    /**
     * Returns true when the active display compositor natively manages surface
     * color spaces (e.g. a Wayland compositor advertising wp_color_manager_v1).
     * When true, Qt UI surfaces use the canonical UI baseline space
     * (see compositorTargetProfile()) while registered canvases negotiate their
     * surface target with the compositor.
     */
    bool isCompositorColorManaged() const;

    /**
     * Single source of truth for the compositor-managed baseline profile
     * (pure gamma 2.2 matching the compositor ecosystem baseline across
     * KWin and Mutter).
     */
    static IccProfile compositorTargetProfile();

    /**
     * Registers @p surfaceWidget as a color-managed image canvas when the desktop
     * compositor supports wp_color_manager_v1. On Wayland, child widgets get a
     * dedicated native subsurface (Qt::WA_NativeWindow) so the compositor receives
     * per-canvas color descriptions without disturbing parent chrome/overlay surfaces.
     * An optional @p lookupAlias (e.g. parent QGraphicsView for its viewport()) is
     * also mapped so monitorProfile(lookupAlias) returns the same target profile.
     * Calling again with a more specific @p mode (e.g. ManagedView from Canvas)
     * updates the widget's toggle tracking mode.
     */
    void registerManagedCanvasWidget(QWidget* const surfaceWidget,
                                     QWidget* const lookupAlias = nullptr,
                                     CanvasManagementMode mode = ManagedPreviews);

    /**
     * Updates whether soft proofing is currently enabled on a registered canvas
     * so ManagedView surfaces keep their negotiated wide-gamut target while
     * soft proofing is active even if useManagedView is off.
     */
    void setManagedCanvasSoftProofing(QWidget* const surfaceWidget,
                                      bool enabled);

    /**
     * Returns the compositor-reported display output profile for @p widget's
     * screen when compositor color management is active, or compositorTargetProfile()
     * if unavailable.
     */
    IccProfile compositorDisplayProfile(QWidget* const widget = nullptr) const;

    /**
     * Sets the current ICC settings and writes them to config.
     */
    void setSettings(const ICCSettingsContainer& settings);

    /**
     * Set single parts of the settings
     */
    void setUseManagedView(bool useManagedView);
    void setUseManagedPreviews(bool useManagedPreviews);
    void setIccPath(const QString& path);

    QList<IccProfile> allProfiles();

    /**
     * Get available profiles suitable as workspace profile
     */
    QList<IccProfile> workspaceProfiles();

    /**
     * Get available profiles suitable as monitor/display profile
     */
    QList<IccProfile> displayProfiles();

    /**
     * Get available profiles suitable as input profile
     */
    QList<IccProfile> inputProfiles();

    /**
     * Get available profiles suitable as proof/output profiles
     */
    QList<IccProfile> outputProfiles();

    /**
     * Returns a list of profiles with the given description()
     */
    QList<IccProfile> profilesForDescription(const QString& description);

    /**
     * IccProfile caches some of its properties (description, type)
     * when it was read once. Subsequently, to read these values no
     * opening is needed. This ensures that all profiles have these
     * values read. May imply scanning and opening all profiles.
     */
    void loadAllProfilesProperties();

Q_SIGNALS:

    void signalSettingsChanged();
    void signalICCSettingsChanged(const ICCSettingsContainer& current, const ICCSettingsContainer& previous);
    void signalSurfaceProfileChanged(QWidget* const widget);

private:

    explicit IccSettings(QObject*);

    void readFromConfig();

private:

    class Private;
    Private* const d = nullptr;

    friend class Private;
    friend class ::IccSettingsTest;

    void setCompositorColorManagedForTest(bool managed);
    void setTestCanvasNegotiatedProfileForTest(QWidget* const surfaceWidget,
                                                const IccProfile& profile);
    void resetCompositorColorManagedForTest();
};

} // namespace Digikam
