/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2009-08-07
 * Description : a wrapper class for an ICC color profile
 *
 * SPDX-FileCopyrightText: 2005-2006 by F.J. Cruz <fj dot cruz at supercable dot es>
 * SPDX-FileCopyrightText: 2005-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 * SPDX-FileCopyrightText: 2009-2011 by Marcel Wiesweg <marcel dot wiesweg at gmx dot de>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "iccprofile.h"
#include "digikam-lcms.h"

// C++ includes

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iterator>

// Qt includes

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QCryptographicHash>
#include <QStandardPaths>

// Local includes

#include "digikam_debug.h"
#include "dfileoperations.h"
#include "dimg.h"

namespace Digikam
{

class Q_DECL_HIDDEN IccProfile::Private : public QSharedData
{
public:

    Private() = default;

    explicit Private(const Private& other)
        : QSharedData(other)
    {
        operator = (other);
    }

    Private& operator=(const Private& other)
    {
        data        = other.data;
        filePath    = other.filePath;
        description = other.description;
        type        = other.type;
        close();
        handle      = nullptr;

        return *this;
    }

    ~Private()
    {
        close();
    }

    void close()
    {
        if (handle)
        {
            LcmsLock lock;
            dkCmsCloseProfile(handle);
            handle = nullptr;
        }
    }

public:

    QByteArray              data;
    QString                 filePath;
    QString                 description;

    IccProfile::ProfileType type            = IccProfile::InvalidType;

    cmsHPROFILE             handle          = nullptr;
};

// ----------------------------------------------------------------------------------

class Q_DECL_HIDDEN IccProfileStatic
{
public:

    IccProfileStatic() = default;

    QMutex     lcmsMutex;
    QString    adobeRGBPath;
    QByteArray srgbGamma22Data;
};

Q_GLOBAL_STATIC(IccProfileStatic, static_d)

// ----------------------------------------------------------------------------------

LcmsLock::LcmsLock()
{
    static_d->lcmsMutex.lock();
}

LcmsLock::~LcmsLock()
{
    static_d->lcmsMutex.unlock();
}

// ----------------------------------------------------------------------------------

IccProfile::IccProfile()
    : d(nullptr)
{
}

IccProfile::IccProfile(const QByteArray& data)
    : d(new Private)
{
    d->data = data;
}

IccProfile::IccProfile(const QString& filePath)
    : d(new Private)
{
    d->filePath = filePath;
}

namespace
{

constexpr QLatin1StringView sRGBFile("srgb-d65.icm");
constexpr QLatin1StringView compatibleAdobeRGBFile("compatibleWithAdobeRGB1998.icc");
constexpr QLatin1StringView wideGamutFile("widegamut.icm");
constexpr QLatin1StringView proPhotoFile("prophoto.icm");
constexpr QLatin1StringView bundledFiles[] = { sRGBFile, compatibleAdobeRGBFile, wideGamutFile, proPhotoFile };

QString bundledProfilePath(QLatin1StringView fileName)
{
    return QLatin1String("digikam/profiles/") + fileName;
}

IccProfile bundledProfile(QLatin1StringView fileName)
{
    const QString path = DFileOperations::locateDataFile(bundledProfilePath(fileName));
    return path.isEmpty() ? IccProfile() : IccProfile(path);
}

} // namespace

QString IccProfile::resolveSavedPath(const QString& path)
{
    const QString nativePath = QDir::fromNativeSeparators(path);

    if (nativePath.startsWith(QLatin1Char(':')) || !QDir::isAbsolutePath(nativePath))
    {
        return path;
    }

    const QFileInfo oldFile(nativePath);
    const QString fileName = oldFile.fileName();
    const auto bundled = std::find(std::begin(bundledFiles), std::end(bundledFiles), fileName);

    if (bundled == std::end(bundledFiles))
    {
        return path;
    }

    const QString relativePath = bundledProfilePath(*bundled);

    if (!QDir::cleanPath(nativePath).endsWith(QLatin1Char('/') + relativePath))
    {
        return path;
    }

    const QString resourcePath = QLatin1String(":/") + relativePath;
    QFile resource(resourcePath);

    if (!resource.open(QIODevice::ReadOnly))
    {
        return path;
    }

    if (!oldFile.exists())
    {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(oldFile.filesystemFilePath(), error);
        return (status.type() == std::filesystem::file_type::not_found) ? resourcePath : path;
    }

    if (oldFile.isFile() && (oldFile.size() == resource.size()))
    {
        QFile oldProfile(nativePath);

        if (oldProfile.open(QIODevice::ReadOnly) && (oldProfile.readAll() == resource.readAll()))
        {
            return resourcePath;
        }
    }

    return path;
}

IccProfile IccProfile::sRGB()
{
    // The srgb.icm file seems to have a whitepoint of D50, see #133913

    return bundledProfile(sRGBFile);
}

namespace
{

bool isValidChromaticityPoint(double x, double y)
{
    return (std::isfinite(x) && std::isfinite(y) &&
            (x >= 0.0) && (x <= 1.0) &&
            (y > 1.0e-4) && (y <= 1.0) &&
            ((x + y) <= 1.0001));
}

bool areValidRgbPrimaries(double rx, double ry,
                          double gx, double gy,
                          double bx, double by,
                          double wx, double wy)
{
    if (!isValidChromaticityPoint(rx, ry) ||
        !isValidChromaticityPoint(gx, gy) ||
        !isValidChromaticityPoint(bx, by) ||
        !isValidChromaticityPoint(wx, wy) ||
        (wy <= 0.05))
    {
        return false;
    }

    const double twiceArea = std::abs(rx * (gy - by) + gx * (by - ry) + bx * (ry - gy));

    return (twiceArea > 1.0e-5);
}

QByteArray buildRgbGammaProfileDataLocked(double rx, double ry,
                                          double gx, double gy,
                                          double bx, double by,
                                          double wx, double wy,
                                          double gamma,
                                          const QString& description)
{
    if (!areValidRgbPrimaries(rx, ry, gx, gy, bx, by, wx, wy) ||
        !std::isfinite(gamma) || (gamma < 0.1) || (gamma > 10.0))
    {
        return QByteArray();
    }

    const cmsCIExyY whitePoint = { wx, wy, 1.0 };

    const cmsCIExyYTRIPLE primaries =
    {
        { rx, ry, 1.0 },
        { gx, gy, 1.0 },
        { bx, by, 1.0 }
    };

    cmsToneCurve* const gammaCurve = cmsBuildGamma(nullptr, gamma);

    if (!gammaCurve)
    {
        return QByteArray();
    }

    cmsToneCurve* const transfer[3] = { gammaCurve, gammaCurve, gammaCurve };
    cmsHPROFILE const hProfile      = cmsCreateRGBProfile(&whitePoint, &primaries, transfer);
    cmsFreeToneCurve(gammaCurve);

    if (!hProfile)
    {
        return QByteArray();
    }

    cmsSetDeviceClass(hProfile, cmsSigDisplayClass);

    const QByteArray descBytes = (description.isEmpty()
                                  ? QString::fromLatin1("Wayland Display (Gamma %1)").arg(gamma, 0, 'f', 1)
                                  : description).toLatin1();

    cmsMLU* const descMlu = cmsMLUalloc(nullptr, 1);

    if (descMlu)
    {
        cmsMLUsetASCII(descMlu, "en", "US", descBytes.constData());
        cmsWriteTag(hProfile, cmsSigProfileDescriptionTag, descMlu);
        cmsMLUfree(descMlu);
    }

    cmsMLU* const cprtMlu = cmsMLUalloc(nullptr, 1);

    if (cprtMlu)
    {
        cmsMLUsetASCII(cprtMlu, "en", "US", "Public Domain");
        cmsWriteTag(hProfile, cmsSigCopyrightTag, cprtMlu);
        cmsMLUfree(cprtMlu);
    }

    QByteArray result;
    cmsUInt32Number size = 0;

    if (cmsSaveProfileToMem(hProfile, nullptr, &size) && (size > 0))
    {
        QByteArray data(static_cast<qsizetype>(size), Qt::Uninitialized);

        if (cmsSaveProfileToMem(hProfile, data.data(), &size))
        {
            data.resize(static_cast<qsizetype>(size));
            result = data;
        }
    }

    cmsCloseProfile(hProfile);

    return result;
}

bool invert3x3Matrix(const double m[3][3], double inv[3][3])
{
    const double det = m[0][0] * ((m[1][1] * m[2][2]) - (m[1][2] * m[2][1]))
                     - m[0][1] * ((m[1][0] * m[2][2]) - (m[1][2] * m[2][0]))
                     + m[0][2] * ((m[1][0] * m[2][1]) - (m[1][1] * m[2][0]));

    if (!std::isfinite(det) || (std::abs(det) < 1.0e-12))
    {
        return false;
    }

    const double invDet = 1.0 / det;
    inv[0][0] =  ((m[1][1] * m[2][2]) - (m[1][2] * m[2][1])) * invDet;
    inv[0][1] = -((m[0][1] * m[2][2]) - (m[0][2] * m[2][1])) * invDet;
    inv[0][2] =  ((m[0][1] * m[1][2]) - (m[0][2] * m[1][1])) * invDet;
    inv[1][0] = -((m[1][0] * m[2][2]) - (m[1][2] * m[2][0])) * invDet;
    inv[1][1] =  ((m[0][0] * m[2][2]) - (m[0][2] * m[2][0])) * invDet;
    inv[1][2] = -((m[0][0] * m[1][2]) - (m[0][2] * m[1][0])) * invDet;
    inv[2][0] =  ((m[1][0] * m[2][1]) - (m[1][1] * m[2][0])) * invDet;
    inv[2][1] = -((m[0][0] * m[2][1]) - (m[0][1] * m[2][0])) * invDet;
    inv[2][2] =  ((m[0][0] * m[1][1]) - (m[0][1] * m[1][0])) * invDet;

    return true;
}

cmsCIEXYZ multiply3x3Vector(const double m[3][3], const cmsCIEXYZ& v)
{
    return
    {
        (m[0][0] * v.X) + (m[0][1] * v.Y) + (m[0][2] * v.Z),
        (m[1][0] * v.X) + (m[1][1] * v.Y) + (m[1][2] * v.Z),
        (m[2][0] * v.X) + (m[2][1] * v.Y) + (m[2][2] * v.Z)
    };
}

} // namespace

IccProfile IccProfile::sRGBGamma22()
{
    /*
     * Build a programmatic LittleCMS parametric display profile with
     * sRGB (BT.709) primaries, CIE D65 white point, and a pure power 2.2
     * tone curve (not the IEC 61966-2-1 piecewise curve in srgb-d65.icm).
     *
     * Rationale (MR !530 / !564 / Bug 510795): wp_color_manager_v1 v2
     * provides no piecewise transfer description (ICC file aside), and both
     * KWin and Mutter (https://gitlab.gnome.org/GNOME/mutter/-/merge_requests/4584)
     * converge on gamma22 for UI and untagged content. Thus sRGB + gamma22 is
     * the canonical UI description across the compositor ecosystem baseline
     * (KWin and Mutter), avoiding shadow double-mapping discrepancies;
     * callers route through IccSettings::compositorTargetProfile() as a single
     * source of truth.
     */

    LcmsLock lock;

    if (static_d->srgbGamma22Data.isEmpty())
    {
        static_d->srgbGamma22Data = buildRgbGammaProfileDataLocked(
            0.6400, 0.3300,
            0.3000, 0.6000,
            0.1500, 0.0600,
            0.3127, 0.3290,
            2.2,
            QLatin1String("sRGB (Pure Gamma 2.2)")
        );
    }

    if (static_d->srgbGamma22Data.isEmpty())
    {
        return IccProfile();
    }

    return IccProfile(static_d->srgbGamma22Data);
}

IccProfile IccProfile::fromPrimaries(double rx, double ry,
                                     double gx, double gy,
                                     double bx, double by,
                                     double wx, double wy,
                                     double gamma,
                                     const QString& description)
{
    LcmsLock lock;

    const QByteArray data = buildRgbGammaProfileDataLocked(rx, ry,
                                                          gx, gy,
                                                          bx, by,
                                                          wx, wy,
                                                          gamma,
                                                          description);

    if (data.isEmpty())
    {
        return IccProfile();
    }

    return IccProfile(data);
}

bool IccProfile::extractRgbPrimaries(double& rx, double& ry,
                                      double& gx, double& gy,
                                      double& bx, double& by,
                                      double& wx, double& wy)
{
    if (!open())
    {
        return false;
    }

    LcmsLock lock;

    if (!d->handle || (dkCmsGetColorSpace(d->handle) != icSigRgbData))
    {
        return false;
    }

    cmsHPROFILE const xyzProfile = dkCmsCreateXYZProfile();

    if (!xyzProfile)
    {
        return false;
    }

    cmsHTRANSFORM const xform = dkCmsCreateTransform(d->handle, TYPE_RGB_DBL,
                                                     xyzProfile, TYPE_XYZ_DBL,
                                                     INTENT_RELATIVE_COLORIMETRIC,
                                                     cmsFLAGS_NOCACHE | cmsFLAGS_NOOPTIMIZE);
    dkCmsCloseProfile(xyzProfile);

    if (!xform)
    {
        return false;
    }

    double rgbSamples[4][3] =
    {
        { 1.0, 0.0, 0.0 },
        { 0.0, 1.0, 0.0 },
        { 0.0, 0.0, 1.0 },
        { 1.0, 1.0, 1.0 }
    };

    cmsCIEXYZ xyzOut[4] = {};
    dkCmsDoTransform(xform, rgbSamples, xyzOut, 4);
    dkCmsDeleteTransform(xform);

    // Relative colorimetric transforms yield D50 PCS XYZ values. Undo the
    // chromatic adaptation transform (ICC v4 'chad' matrix, or v2 media white
    // point relative to D50) to recover the true unadapted primaries and white.

    double invChad[3][3]    = { { 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 } };
    bool   hasInvChad       = false;
    bool   useWtptAdapt     = false;
    cmsCIEXYZ mediaWhite    = {};

    const auto* const chadTag = static_cast<const cmsCIEXYZ*>(
        cmsReadTag(d->handle, cmsSigChromaticAdaptationTag));

    if (chadTag)
    {
        const double m[3][3] =
        {
            { chadTag[0].X, chadTag[0].Y, chadTag[0].Z },
            { chadTag[1].X, chadTag[1].Y, chadTag[1].Z },
            { chadTag[2].X, chadTag[2].Y, chadTag[2].Z }
        };
        hasInvChad = invert3x3Matrix(m, invChad);
    }
    else if (dkCmsTakeMediaWhitePoint(&mediaWhite, d->handle))
    {
        useWtptAdapt = true;
    }

    cmsCIExyY xyOut[4] = {};

    for (int i = 0 ; i < 4 ; ++i)
    {
        cmsCIEXYZ unadapted = xyzOut[i];

        if (hasInvChad)
        {
            unadapted = multiply3x3Vector(invChad, xyzOut[i]);
        }
        else if (useWtptAdapt)
        {
            cmsAdaptToIlluminant(&unadapted, cmsD50_XYZ(), &mediaWhite, &xyzOut[i]);
        }

        if ((unadapted.X + unadapted.Y + unadapted.Z) <= 1.0e-6)
        {
            return false;
        }

        dkCmsXYZ2xyY(&xyOut[i], &unadapted);
    }

    if (!areValidRgbPrimaries(xyOut[0].x, xyOut[0].y,
                              xyOut[1].x, xyOut[1].y,
                              xyOut[2].x, xyOut[2].y,
                              xyOut[3].x, xyOut[3].y))
    {
        return false;
    }

    rx = xyOut[0].x;
    ry = xyOut[0].y;
    gx = xyOut[1].x;
    gy = xyOut[1].y;
    bx = xyOut[2].x;
    by = xyOut[2].y;
    wx = xyOut[3].x;
    wy = xyOut[3].y;

    return true;
}

IccProfile IccProfile::adobeRGB()
{
    const QString path = static_d->adobeRGBPath;
    return path.isEmpty() ? compatibleAdobeRGB() : IccProfile(path);
}

IccProfile IccProfile::compatibleAdobeRGB()
{
    return bundledProfile(compatibleAdobeRGBFile);
}

IccProfile IccProfile::wideGamutRGB()
{
    return bundledProfile(wideGamutFile);
}

IccProfile IccProfile::proPhotoRGB()
{
    return bundledProfile(proPhotoFile);
}

QList<IccProfile> IccProfile::defaultProfiles()
{
    QList<IccProfile> profiles;

    profiles << sRGB()
             << adobeRGB()
             << proPhotoRGB()
             << wideGamutRGB();

    const IccProfile compatibleAdobe = compatibleAdobeRGB();

    if (!compatibleAdobe.isNull() && !profiles.contains(compatibleAdobe))
    {
        profiles << compatibleAdobe;
    }

    for (QLatin1StringView fileName : bundledFiles)
    {
        const QString path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, bundledProfilePath(fileName));
        IccProfile profile(path);

        if (!path.isEmpty() && (resolveSavedPath(path) == path) && !profiles.contains(profile) && profile.open())
        {
            profiles << profile;
        }
    }

    return profiles;
}

IccProfile::IccProfile(const IccProfile& other)
    : d(other.d)
{
}

IccProfile::~IccProfile()
{
}

IccProfile& IccProfile::operator=(const IccProfile& other)
{
    d = other.d;

    return *this;
}

bool IccProfile::isNull() const
{
    return !d;
}

bool IccProfile::operator==(const IccProfile& other) const
{
    if (d == other.d)
    {
        return true;
    }

    if (d && other.d)
    {
        if (!d->filePath.isNull() || !other.d->filePath.isNull())
        {
            return (d->filePath == other.d->filePath);
        }

        if (!d->data.isNull() || other.d->data.isNull())
        {
            return (d->data == other.d->data);
        }
    }

    return false;
}

bool IccProfile::isSameProfileAs(IccProfile& other)
{
    if (d == other.d)
    {
        return true;
    }

    if (d && other.d)
    {
        // uses memcmp

        return (data() == other.data());
    }

    return false;
}

QByteArray IccProfile::data()
{
    if (!d)
    {
        return QByteArray();
    }

    if      (!d->data.isEmpty())
    {
        return d->data;
    }
    else if (!d->filePath.isNull())
    {
        QFile file(d->filePath);

        if (!file.open(QIODevice::ReadOnly))
        {
            return QByteArray();
        }

        d->data = file.readAll();
        file.close();

        return d->data;
    }

    return QByteArray();
}

bool IccProfile::open()
{
    if (!d)
    {
        return false;
    }

    if (d->handle)
    {
        return true;
    }

    if      (!d->data.isEmpty())
    {
        LcmsLock lock;
        d->handle = dkCmsOpenProfileFromMem(d->data.data(), (DWORD)d->data.size());
    }
    else if (!d->filePath.isNull())
    {
        // read file

        data();

        if (d->data.isEmpty())
        {
            return false;
        }

        LcmsLock lock;
        d->handle = dkCmsOpenProfileFromMem(d->data.data(), (DWORD)d->data.size());
    }

    return d->handle;
}

void IccProfile::close()
{
    if (!d)
    {
        return;
    }

    d->close();
}

bool IccProfile::isOpen() const
{
    if (!d)
    {
        return false;
    }

    return d->handle;
}

QString IccProfile::filePath() const
{
    if (!d)
    {
        return QString();
    }

    return d->filePath;
}

QString IccProfile::description()
{
    if (!d)
    {
        return QString();
    }

    if (!d->description.isNull())
    {
        return d->description;
    }

    if (!open())
    {
        return QString();
    }

    LcmsLock lock;

    if (!QString(dkCmsTakeProductDesc(d->handle)).isEmpty())
    {
        d->description = QString(dkCmsTakeProductDesc(d->handle)).replace(QLatin1Char('\n'), QLatin1Char(' '));
    }

    return d->description;
}

IccProfile::ProfileType IccProfile::type()
{
    if (!d)
    {
        return InvalidType;
    }

    if (d->type != InvalidType)
    {
        return d->type;
    }

    if (!open())
    {
        return InvalidType;
    }

    LcmsLock lock;

    switch ((int)dkCmsGetDeviceClass(d->handle))
    {
        case icSigInputClass:
        case 0x6e6b7066:        ///< 'nkbf', proprietary in Nikon profiles
        {
            d->type = Input;
            break;
        }

        case icSigDisplayClass:
        {
            d->type = Display;
            break;
        }

        case icSigOutputClass:
        {
            d->type = Output;
            break;
        }

        case icSigColorSpaceClass:
        {
            d->type = ColorSpace;
            break;
        }

        case icSigLinkClass:
        {
            d->type = DeviceLink;
            break;
        }

        case icSigAbstractClass:
        {
            d->type = Abstract;
            break;
        }

        case icSigNamedColorClass:
        {
            d->type = NamedColor;
            break;
        }

        default:
        {
            break;
        }
    }

    return d->type;
}

bool IccProfile::writeToFile(const QString& filePath)
{
    if (!d)
    {
        return false;
    }

    QByteArray profile = data();

    if (!profile.isEmpty())
    {
        QFile file(filePath);

        if (!file.open(QIODevice::WriteOnly))
        {
            return false;
        }

        if (file.write(profile) == -1)
        {
            return false;
        }

        file.close();
        return true;
    }

    return false;
}

void* IccProfile::handle() const
{
    if (!d)
    {
        return nullptr;
    }

    return d->handle;
}

QStringList IccProfile::defaultSearchPaths()
{
    QStringList paths;
    QStringList candidates;

    paths << QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QLatin1String("color/icc"), QStandardPaths::LocateDirectory);

#ifdef Q_OS_WIN

    candidates << QDir::rootPath() + QLatin1String("/Windows/System32/spool/drivers/color/");   // For Win10 and Win7
    candidates << QDir::rootPath() + QLatin1String("/Windows/Spool/Drivers/Color/");            // For Win2K and WinXP
    candidates << QDir::rootPath() + QLatin1String("/Windows/Color/");                          // For Win98 and WinMe

#elif defined (Q_OS_MACOS)

    // Use a scheme highly identical to the Linux scheme, adapted for MacPorts in /opt/local, ofcial PKG installer, and the OS X standard ColorSync directories

    candidates << QLatin1String("/System/Library/ColorSync/Profiles");
    candidates << QLatin1String("/Library/ColorSync/Profiles");
    candidates << QDir::homePath() + QLatin1String("/Library/ColorSync/Profiles");

    // MacPorts installs for KDE, so we include the XDG data dirs, including /usr/share/color/icc

    QStringList dataDirs = QString::fromLocal8Bit(qgetenv("XDG_DATA_DIRS")).split(QLatin1Char(':'), Qt::SkipEmptyParts);

    if (!dataDirs.contains(QLatin1String("/opt/local/share")))
    {
        dataDirs << QLatin1String("/opt/local/share");
    }

    if (!dataDirs.contains(macOSBundlePrefix() + QLatin1String("share")))
    {
        dataDirs << macOSBundlePrefix() + QLatin1String("share");
    }

    for (const QString& dataDir : std::as_const(dataDirs))
    {
        candidates << dataDir + QLatin1String("/color/icc");
    }

    // XDG_DATA_HOME

    QString dataHomeDir = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME"));

    if (!dataHomeDir.isEmpty())
    {
        candidates << dataHomeDir + QLatin1String("/color/icc");
        candidates << dataHomeDir + QLatin1String("/icc");
    }

    // home dir directories

    candidates << QDir::homePath() + QLatin1String("/.local/share/color/icc/");
    candidates << QDir::homePath() + QLatin1String("/.local/share/icc/");
    candidates << QDir::homePath() + QLatin1String("/.color/icc/");

#else // LINUX

    // XDG data dirs, including /usr/share/color/icc

    QStringList dataDirs = QString::fromLocal8Bit(qgetenv("XDG_DATA_DIRS")).split(QLatin1Char(':'), Qt::SkipEmptyParts);

    if (!dataDirs.contains(QLatin1String("/usr/share")))
    {
        dataDirs << QLatin1String("/usr/share");
    }

    if (!dataDirs.contains(QLatin1String("/usr/local/share")))
    {
        dataDirs << QLatin1String("/usr/local/share");
    }

    for (const QString& dataDir : std::as_const(dataDirs))
    {
        candidates << dataDir + QLatin1String("/color/icc");
    }

    // XDG_DATA_HOME

    QString dataHomeDir = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME"));

    if (!dataHomeDir.isEmpty())
    {
        candidates << dataHomeDir + QLatin1String("/color/icc");
        candidates << dataHomeDir + QLatin1String("/icc");
    }

    // home dir directories

    candidates << QDir::homePath() + QLatin1String("/.local/share/color/icc/");
    candidates << QDir::homePath() + QLatin1String("/.local/share/icc/");
    candidates << QDir::homePath() + QLatin1String("/.color/icc/");

#endif

    for (const QString& candidate : std::as_const(candidates))
    {
        QDir dir(candidate);

        if (dir.exists() && dir.isReadable())
        {
            QString path = dir.canonicalPath();

            if (!paths.contains(path))
            {
                paths << path;
            }
        }
    }
/*
    qCDebug(DIGIKAM_DIMG_LOG) << candidates << '\n' << paths;
*/
    return paths;
}

void IccProfile::considerOriginalAdobeRGB(const QString& filePath)
{
    if (!static_d->adobeRGBPath.isNull())
    {
        return;
    }

    QFile file(filePath);

    if (file.open(QIODevice::ReadOnly))
    {
        QCryptographicHash md5(QCryptographicHash::Md5);
        md5.addData(&file);
        file.close();

        if (md5.result().toHex() == QByteArray("dea88382d899d5f6e573b432473ae138"))
        {
            qCDebug(DIGIKAM_DIMG_LOG) << "The original Adobe RGB (1998) profile has been found at" << filePath;
            static_d->adobeRGBPath = filePath;
        }
    }
}

bool invert3x3Matrix(const double m[3][3], double inv[3][3])
{
    const double det = m[0][0] * ((m[1][1] * m[2][2]) - (m[1][2] * m[2][1]))
                     - m[0][1] * ((m[1][0] * m[2][2]) - (m[1][2] * m[2][0]))
                     + m[0][2] * ((m[1][0] * m[2][1]) - (m[1][1] * m[2][0]));

    if (!std::isfinite(det) || (std::abs(det) < 1.0e-12))
    {
        return false;
    }

    const double invDet = 1.0 / det;
    inv[0][0] =  ((m[1][1] * m[2][2]) - (m[1][2] * m[2][1])) * invDet;
    inv[0][1] = -((m[0][1] * m[2][2]) - (m[0][2] * m[2][1])) * invDet;
    inv[0][2] =  ((m[0][1] * m[1][2]) - (m[0][2] * m[1][1])) * invDet;
    inv[1][0] = -((m[1][0] * m[2][2]) - (m[1][2] * m[2][0])) * invDet;
    inv[1][1] =  ((m[0][0] * m[2][2]) - (m[0][2] * m[2][0])) * invDet;
    inv[1][2] = -((m[0][0] * m[1][2]) - (m[0][2] * m[1][0])) * invDet;
    inv[2][0] =  ((m[1][0] * m[2][1]) - (m[1][1] * m[2][0])) * invDet;
    inv[2][1] = -((m[0][0] * m[2][1]) - (m[0][1] * m[2][0])) * invDet;
    inv[2][2] =  ((m[0][0] * m[1][1]) - (m[0][1] * m[1][0])) * invDet;

    return true;
}

cmsCIEXYZ multiply3x3Vector(const double m[3][3], const cmsCIEXYZ& v)
{
    return
    {
        (m[0][0] * v.X) + (m[0][1] * v.Y) + (m[0][2] * v.Z),
        (m[1][0] * v.X) + (m[1][1] * v.Y) + (m[1][2] * v.Z),
        (m[2][0] * v.X) + (m[2][1] * v.Y) + (m[2][2] * v.Z)
    };
}

} // namespace Digikam
