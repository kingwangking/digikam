/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-11
 * Description : Wayland wp_color_manager_v1 surface color management helpers
 *
 * SPDX-FileCopyrightText: 2026 by Madhur Dhillon <madhurdhillon7 at gmail dot com>
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QByteArray>
#include <QList>
#include <QString>

// Local includes

#include "digikam_config.h"
#include "digikam_export.h"
#include "iccprofile.h"

class QWidget;

namespace Digikam
{

/**
 * Protocol-neutral values matching wp_color_manager_v1 enums so unit tests and
 * pure color-target selection compile cleanly without Wayland protocol headers.
 */
namespace WaylandCmProto
{
    constexpr quint32 FeatureIccV2V4                    = 0;
    constexpr quint32 FeatureParametric                 = 1;
    constexpr quint32 FeatureSetPrimaries               = 2;
    constexpr quint32 FeatureSetTfPower                 = 3;

    constexpr quint32 IntentPerceptual                  = 0;
    constexpr quint32 IntentRelative                    = 1;
    constexpr quint32 IntentSaturation                  = 2;
    constexpr quint32 IntentAbsolute                    = 3;
    constexpr quint32 IntentRelativeBpc                 = 4;

    constexpr quint32 PrimariesSRGB                     = 1;
    constexpr quint32 PrimariesPalM                     = 2;
    constexpr quint32 PrimariesPal                      = 3;
    constexpr quint32 PrimariesNtsc                     = 4;
    constexpr quint32 PrimariesGenericFilm              = 5;
    constexpr quint32 PrimariesBT2020                   = 6;
    constexpr quint32 PrimariesCie1931XYZ               = 7;
    constexpr quint32 PrimariesDciP3                    = 8;
    constexpr quint32 PrimariesDisplayP3                = 9;
    constexpr quint32 PrimariesAdobeRGB                 = 10;

    constexpr quint32 TransferBt1886                    = 1;
    constexpr quint32 TransferGamma22                   = 2;
    constexpr quint32 TransferGamma28                   = 3;
    constexpr quint32 TransferSt240                     = 4;
    constexpr quint32 TransferExtLinear                 = 5;
    constexpr quint32 TransferSRGBDeprecated            = 9;
    constexpr quint32 TransferExtSRGBDeprecated         = 10;
    constexpr quint32 TransferSt2084PQ                  = 11;
    constexpr quint32 TransferSt428                     = 12;
    constexpr quint32 TransferHlg                       = 13;
    constexpr quint32 TransferCompoundPower24           = 14;

    inline constexpr quint32 bit(quint32 enumValue)
    {
        return (enumValue < 32U) ? (1U << enumValue) : 0U;
    }
}

class DIGIKAM_EXPORT WaylandColorPrimaries
{
public:

    double  rx             = 0.0;
    double  ry             = 0.0;
    double  gx             = 0.0;
    double  gy             = 0.0;
    double  bx             = 0.0;
    double  by             = 0.0;
    double  wx             = 0.0;
    double  wy             = 0.0;
    quint32 namedPrimaries = 0;

public:

    bool   isValid()                                                       const;
    double cie1976Area()                                                   const;
    bool   matches(const WaylandColorPrimaries& other,
                   double tolerance = 1.0e-3)                              const;
    quint32 matchNamedPrimaries(quint32 supportedNamedMask,
                                double tolerance = 1.0e-3)                 const;
    QString label()                                                        const;

    static WaylandColorPrimaries sRGB();
    static WaylandColorPrimaries displayP3();
    static WaylandColorPrimaries adobeRGB();
    static WaylandColorPrimaries bt2020();
    static WaylandColorPrimaries fromNamedPrimaries(quint32 namedId);
};

class DIGIKAM_EXPORT WaylandDescriptionInfo
{
public:

    WaylandColorPrimaries primaries;
    WaylandColorPrimaries targetPrimaries;
    bool                  hasPrimaries       = false;
    bool                  hasTargetPrimaries = false;
    quint32               namedPrimaries     = 0;
    bool                  hasNamedPrimaries  = false;
    quint32               namedTransfer      = 0;
    bool                  hasTfNamed         = false;
    quint32               tfPowerScaled      = 0;       ///< power * 10000 per protocol
    bool                  hasTfPower         = false;
    QByteArray            iccData;

public:

    WaylandColorPrimaries effectiveDisplayPrimaries()                      const;
    IccProfile            toOutputIccProfile()                             const;
};

enum class WaylandCanvasMode
{
    ManagedPreviews = 0,
    ManagedView     = 1
};

inline bool isWaylandCanvasColorManagedActive(WaylandCanvasMode mode,
                                              bool              enableCM,
                                              bool              useManagedView,
                                              bool              useManagedPreviews,
                                              bool              softProofing)
{
    if (!enableCM)
    {
        return false;
    }

    return (mode == WaylandCanvasMode::ManagedView)
           ? (useManagedView || softProofing)
           : useManagedPreviews;
}

class DIGIKAM_EXPORT WaylandCanvasSelection
{
public:

    WaylandColorPrimaries chosenPrimaries;
    quint32               namedPrimaries = 0;
    bool                  useSetPrimaries = false;
    bool                  useGamma22Named = true;
    bool                  isWideGamut     = false;
    IccProfile            targetProfile;
};

/**
 * Selects the target SDR Gamma 2.2 surface color space for a canvas given its
 * compositor preferred description and all connected Wayland outputs.
 *
 * When multiple outputs have differing gamuts (> 1% CIE u'v' chromaticity area),
 * the widest physical output gamut is chosen so multi-monitor windows avoid
 * gamut clipping on wider panels (KWin / Mutter feedback returns only the
 * surface's current single output).
 *
 * Known Step 2 limitation: when two connected monitors have complementary wide
 * gamuts of comparable area (e.g. AdobeRGB + Display-P3), the single monitor
 * with the larger CIE 1976 (u', v') area is chosen rather than expanding to
 * the convex-hull union (BT.2020), because widening 8-bit integer QPixmap
 * surfaces to BT.2020 introduces visible quantization banding on SDR content.
 *
 * Transfer function stays SDR Gamma 2.2 because digiKam renders into 8-bit
 * integer QPixmap buffers.
 */
DIGIKAM_EXPORT WaylandCanvasSelection selectCanvasColorTarget(
    const WaylandDescriptionInfo&        surfacePreferred,
    const QList<WaylandDescriptionInfo>& connectedOutputs,
    quint32                              supportedFeaturesMask,
    quint32                              supportedNamedPrimariesMask,
    quint32                              supportedNamedTfsMask);

/**
 * Resolves the effective surface color target from the protocol-negotiated
 * target and whether color-managed display is currently active for that canvas
 * (F12 Color-Managed View / Previews toggle, master enableCM, or soft proofing).
 * When inactive, the canvas reverts to baseline sRGB + Gamma 2.2 so bypassed
 * sRGB buffers are not stretched into wide-gamut primaries by the compositor.
 */
DIGIKAM_EXPORT WaylandCanvasSelection applyCanvasColorManagedState(
    const WaylandCanvasSelection& negotiated,
    bool                          colorManagedActive);

#ifdef HAVE_WAYLAND_COLOR_MANAGEMENT

/**
 * Abstract controller interface bridging IccSettings with the live Wayland
 * wp_color_manager_v1 surface manager compiled in waylandcolormanagement.cpp.
 */
class WaylandColorController
{
public:

    virtual ~WaylandColorController() = default;

    virtual bool       ensureActive(bool enableCM,
                                    bool useManagedView,
                                    bool useManagedPreviews)                      = 0;
    virtual void       registerCanvasWidget(QWidget* const surfaceWidget,
                                            QWidget* const aliasWidget,
                                            WaylandCanvasMode mode)               = 0;
    virtual void       setCanvasSoftProofing(const QWidget* const surfaceWidget,
                                             bool enabled)                        = 0;
    virtual void       refreshCanvasStates(bool enableCM,
                                           bool useManagedView,
                                           bool useManagedPreviews)               = 0;
    virtual IccProfile canvasProfileForWidget(const QWidget* const widget)  const = 0;
    virtual IccProfile displayProfileForWidget(const QWidget* const widget) const = 0;
    virtual void       shutdown()                                                 = 0;
};

WaylandColorController* createWaylandColorController();

#endif // HAVE_WAYLAND_COLOR_MANAGEMENT

} // namespace Digikam
