/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-01
 * Description : unit tests for IccSettings monitor profile resolution.
 *
 * SPDX-FileCopyrightText: 2026 by Madhur Dhillon <madhurdhillon7 at gmail dot com>
 * SPDX-FileCopyrightText: 2026 by Andreas Winther
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "iccsettings_utest.h"

// Qt includes

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QWidget>

// KDE includes

#include <kconfig.h>
#include <kconfiggroup.h>

// C++ includes

#include <cmath>

// Local includes

#include "dimg.h"
#include "iccmanager.h"
#include "iccprofile.h"
#include "iccsettings.h"
#include "iccsettingscontainer.h"
#include "icctransform.h"
#include "waylandcolormanagement_p.h"

using namespace Digikam;

QTEST_MAIN(IccSettingsTest)

void IccSettingsTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
}

void IccSettingsTest::cleanupTestCase()
{
    QStandardPaths::setTestModeEnabled(false);
}

void IccSettingsTest::testOptionalProfilesRemainEmpty()
{
    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    KConfig config(fixture.filePath(QStringLiteral("icc.conf")), KConfig::SimpleConfig);
    KConfigGroup group = config.group(QStringLiteral("Color Management"));
    ICCSettingsContainer settings;
    settings.readFromConfig(group);
    QVERIFY(settings.defaultInputProfile.isEmpty());
    QVERIFY(settings.defaultProofProfile.isEmpty());
    QVERIFY(settings.lastSpecifiedInputProfile.isEmpty());
}

void IccSettingsTest::testBundledProfileLoads_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::newRow("sRGB")       << QStringLiteral("srgb-d65.icm");
    QTest::newRow("Adobe RGB")  << QStringLiteral("compatibleWithAdobeRGB1998.icc");
    QTest::newRow("ProPhoto")   << QStringLiteral("prophoto.icm");
    QTest::newRow("Wide Gamut") << QStringLiteral("widegamut.icm");
}

void IccSettingsTest::testBundledProfileLoads()
{
    QFETCH(QString, fileName);
    QFile shipped(QFINDTESTDATA(QStringLiteral("../../data/profiles/") + fileName));
    QVERIFY(shipped.open(QIODevice::ReadOnly));

    IccProfile profile(QStringLiteral(":/digikam/profiles/") + fileName);
    QVERIFY(profile.open());
    QCOMPARE(profile.data(), shipped.readAll());
}

void IccSettingsTest::testRestoresLegacyProfileSetting_data()
{
    QTest::addColumn<int>("field");
    QTest::addColumn<QString>("relativePath");
    QTest::addColumn<QString>("retainedProfile");
    QTest::addColumn<bool>("expectStock");

    const QString oldStockPath = QStringLiteral("old install/share/digikam/profiles/prophoto.icm");
    const QString otherPath    = QStringLiteral("my-digikam/profiles/prophoto.icm");
    const QString proPhoto     = QStringLiteral("prophoto.icm");
    const QString wideGamut    = QStringLiteral("widegamut.icm");

    QTest::newRow("workspace")    << 0 << oldStockPath << QString() << true;
    QTest::newRow("monitor")      << 1 << oldStockPath << QString() << true;
    QTest::newRow("input")        << 2 << oldStockPath << QString() << true;
    QTest::newRow("proof")        << 3 << oldStockPath << QString() << true;
    QTest::newRow("last assign")  << 4 << oldStockPath << QString() << true;
    QTest::newRow("last input")   << 5 << oldStockPath << QString() << true;
    QTest::newRow("retained")     << 0 << oldStockPath << proPhoto  << true;
    QTest::newRow("replaced")     << 0 << oldStockPath << wideGamut << false;
    QTest::newRow("custom")       << 0 << otherPath    << wideGamut << false;
    QTest::newRow("missing custom") << 3 << otherPath  << QString() << false;
}

void IccSettingsTest::testRestoresLegacyProfileSetting()
{
    QFETCH(int, field);
    QFETCH(QString, relativePath);
    QFETCH(QString, retainedProfile);
    QFETCH(bool, expectStock);

    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QString path = fixture.filePath(relativePath);

    if (!retainedProfile.isEmpty())
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QVERIFY(QFile::copy(QFINDTESTDATA(QStringLiteral("../../data/profiles/") + retainedProfile), path));
    }

    const struct
    {
        const char* key;
        QString ICCSettingsContainer::*profile;
    } fields[] =
    {
        { "WorkProfileFile",              &ICCSettingsContainer::workspaceProfile },
        { "MonitorProfileFile",           &ICCSettingsContainer::monitorProfile },
        { "InProfileFile",                &ICCSettingsContainer::defaultInputProfile },
        { "ProofProfileFile",             &ICCSettingsContainer::defaultProofProfile },
        { "LastSpecifiedAssignProfile",   &ICCSettingsContainer::lastSpecifiedAssignProfile },
        { "LastSpecifiedInputProfile",    &ICCSettingsContainer::lastSpecifiedInputProfile }
    };

    KConfig config(fixture.filePath(QStringLiteral("icc.conf")), KConfig::SimpleConfig);
    KConfigGroup group = config.group(QStringLiteral("Color Management"));
    group.writeEntry(fields[field].key, path);

    ICCSettingsContainer settings;
    settings.readFromConfig(group);
    QCOMPARE(settings.*fields[field].profile, expectStock ? QStringLiteral(":/digikam/profiles/prophoto.icm") : path);
}

void IccSettingsTest::testSameSizeReplacementProfileRemainsSelected()
{
    const QByteArray stock = IccProfile::proPhotoRGB().data();
    constexpr qsizetype profileCreatorOffset = 80;
    constexpr qsizetype signatureSize = 4;
    QVERIFY(stock.size() >= profileCreatorOffset + signatureSize);

    QByteArray replacement = stock;
    replacement.replace(profileCreatorOffset, signatureSize, "test");
    QCOMPARE(replacement.size(), stock.size());
    QVERIFY(replacement != stock);

    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QString directory = fixture.filePath(QStringLiteral("digikam/profiles"));
    QVERIFY(QDir().mkpath(directory));
    const QString path = directory + QStringLiteral("/prophoto.icm");
    QFile profile(path);
    QVERIFY(profile.open(QIODevice::WriteOnly));
    QCOMPARE(profile.write(replacement), replacement.size());
    profile.close();
    QVERIFY(IccProfile(path).open());

    QCOMPARE(IccProfile::resolveSavedPath(path), path);
}

void IccSettingsTest::testEmbeddedWorkspaceRoundTrip()
{
    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QString path = fixture.filePath(QStringLiteral("icc.conf"));
    {
        KConfig config(path, KConfig::SimpleConfig);
        KConfigGroup group = config.group(QStringLiteral("Color Management"));
        ICCSettingsContainer settings;
        settings.workspaceProfile = QStringLiteral(":/digikam/profiles/prophoto.icm");
        settings.writeToConfig(group);
    }

    KConfig config(path, KConfig::SimpleConfig);
    KConfigGroup group = config.group(QStringLiteral("Color Management"));
    ICCSettingsContainer settings;
    settings.readFromConfig(group);
    QCOMPARE(settings.workspaceProfile, QStringLiteral(":/digikam/profiles/prophoto.icm"));
}

void IccSettingsTest::testLegacyCopiesInProfileCatalog()
{
    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QString directory = fixture.filePath(QStringLiteral("digikam/profiles"));
    QVERIFY(QDir().mkpath(directory));
    const QString identical = directory + QStringLiteral("/widegamut.icm");
    const QString distinct  = directory + QStringLiteral("/prophoto.icm");
    QVERIFY(QFile::copy(QFINDTESTDATA("../../data/profiles/widegamut.icm"), identical));
    QVERIFY(QFile::copy(QFINDTESTDATA("../../data/profiles/srgb-d65.icm"), distinct));

    IccSettings* const settings = IccSettings::instance();
    const QString oldPath = settings->settings().iccFolder;
    const auto restorePath = qScopeGuard([settings, oldPath] { settings->setIccPath(oldPath); });
    settings->setIccPath(directory);

    QStringList paths;

    for (const IccProfile& profile : settings->allProfiles())
    {
        paths << profile.filePath();
    }

    QCOMPARE(paths.count(QStringLiteral(":/digikam/profiles/widegamut.icm")), 1);
    QVERIFY(!paths.contains(identical));
    QVERIFY(paths.contains(distinct));
}

void IccSettingsTest::testInaccessibleLegacyProfileRemainsSelected()
{
#ifdef Q_OS_UNIX
    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QString parent = fixture.filePath(QStringLiteral("old install"));
    const QString path = parent + QStringLiteral("/share/digikam/profiles/prophoto.icm");
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QVERIFY(QFile::copy(QFINDTESTDATA("../../data/profiles/widegamut.icm"), path));

    const auto restore = qScopeGuard([&parent]
    {
        QFile::setPermissions(parent, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    });
    QVERIFY(QFile::setPermissions(parent, QFileDevice::ReadOwner | QFileDevice::WriteOwner));

    if (QFileInfo::exists(path))
    {
        QSKIP("The test process can traverse a directory without search permission.");
    }

    KConfig config(fixture.filePath(QStringLiteral("icc.conf")), KConfig::SimpleConfig);
    KConfigGroup group = config.group(QStringLiteral("Color Management"));
    group.writePathEntry("ProofProfileFile", path);

    ICCSettingsContainer settings;
    settings.readFromConfig(group);
    QCOMPARE(settings.defaultProofProfile, path);
#else
    QSKIP("Requires POSIX directory search permissions.");
#endif
}

void IccSettingsTest::testMissingCustomWorkspaceDoesNotUseStockBasename()
{
#if defined(Q_OS_LINUX)
    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QByteArray oldDataDirs = qgetenv("XDG_DATA_DIRS");
    const auto restore = qScopeGuard([&oldDataDirs] { qputenv("XDG_DATA_DIRS", oldDataDirs); });
    QVERIFY(qputenv("XDG_DATA_DIRS", QFile::encodeName(fixture.path())));
    QVERIFY(QDir().mkpath(fixture.filePath(QStringLiteral("digikam/profiles"))));
    const QString stock = fixture.filePath(QStringLiteral("digikam/profiles/prophoto.icm"));
    QVERIFY(QFile::copy(QFINDTESTDATA("../../data/profiles/prophoto.icm"), stock));
    QCOMPARE(QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                    QStringLiteral("digikam/profiles/prophoto.icm")), stock);

    KConfig config(fixture.filePath(QStringLiteral("icc.conf")), KConfig::SimpleConfig);
    KConfigGroup group = config.group(QStringLiteral("Color Management"));
    const QString missing = fixture.filePath(QStringLiteral("custom/prophoto.icm"));
    group.writePathEntry("WorkProfileFile", missing);

    ICCSettingsContainer settings;
    settings.readFromConfig(group);
    QCOMPARE(settings.workspaceProfile, QStringLiteral(":/digikam/profiles/srgb-d65.icm"));
    QCOMPARE(group.readPathEntry("WorkProfileFile", QString()), missing);
#else
    QSKIP("Uses XDG_DATA_DIRS to isolate the legacy lookup.");
#endif
}

void IccSettingsTest::testDistinctProfileFromLegacyDataRootIsListed()
{
#if defined(Q_OS_LINUX)
    const QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QByteArray oldDataDirs = qgetenv("XDG_DATA_DIRS");
    const auto restoreDataDirs = qScopeGuard([&oldDataDirs] { qputenv("XDG_DATA_DIRS", oldDataDirs); });
    QVERIFY(qputenv("XDG_DATA_DIRS", QFile::encodeName(fixture.path())));
    QVERIFY(QDir().mkpath(fixture.filePath(QStringLiteral("digikam/profiles"))));
    const QString legacy = fixture.filePath(QStringLiteral("digikam/profiles/prophoto.icm"));
    QVERIFY(QFile::copy(QFINDTESTDATA("../../data/profiles/widegamut.icm"), legacy));

    IccSettings* const settings = IccSettings::instance();
    const QString oldPath = settings->settings().iccFolder;
    const auto restorePath = qScopeGuard([settings, oldPath] { settings->setIccPath(oldPath); });
    settings->setIccPath(fixture.filePath(QStringLiteral("no extra profiles")));
    QVERIFY(settings->allProfiles().contains(IccProfile(legacy)));
#else
    QSKIP("Uses XDG_DATA_DIRS to isolate the legacy lookup.");
#endif
}

void IccSettingsTest::testMonitorProfileFallbackAndCaching()
{
    IccSettings* const settings = IccSettings::instance();
    QVERIFY(settings != nullptr);

    IccProfile first  = settings->monitorProfile(nullptr);
    IccProfile second = settings->monitorProfile(nullptr);

    QVERIFY(!first.isNull());
    QVERIFY(first == second);
}

void IccSettingsTest::testMonitorProfileFromSystemSafeWithNullWidget()
{
    IccSettings* const settings = IccSettings::instance();
    QVERIFY(settings != nullptr);

    // Must not crash when called with unshown widgets or without a display compositor.

    QWidget unshownWidget;
    IccProfile profile = settings->monitorProfile(&unshownWidget);
    QVERIFY(!profile.isNull());

    const bool fromSystemFirst  = settings->monitorProfileFromSystem();
    const bool fromSystemSecond = settings->monitorProfileFromSystem();
    QCOMPARE(fromSystemFirst, fromSystemSecond);
}

void IccSettingsTest::testCompositorColorManagedDefaultAndSafe()
{
    IccSettings* const settings = IccSettings::instance();
    QVERIFY(settings != nullptr);

    // Under non-Wayland platforms (e.g. offscreen QPA in CI), compositor management is false.

    QVERIFY(!settings->isCompositorColorManaged());
    QCOMPARE(settings->isCompositorColorManaged(), false);

    IccProfile display = IccManager::displayProfile(nullptr);
    QVERIFY(!display.isNull());
}

void IccSettingsTest::testDisplayTransformSRGBContract()
{
    IccProfile srgb = IccProfile::sRGB();
    QVERIFY(srgb.open());

    IccProfile adobe = IccProfile::adobeRGB();
    QVERIFY(adobe.open());

    QTemporaryFile workspaceFile;
    QString workspacePath = srgb.filePath();

    if (workspacePath.isEmpty())
    {
        QVERIFY(workspaceFile.open());
        workspaceFile.write(srgb.data());
        workspaceFile.flush();
        workspacePath = workspaceFile.fileName();
    }

    ICCSettingsContainer settings;
    settings.enableCM         = true;
    settings.workspaceProfile = workspacePath;

    // sRGB content toward an sRGB-assumed compositor surface skips LittleCMS transform.

    DImg srgbImage(8, 8, false, false);
    srgbImage.setIccProfile(srgb);
    IccManager srgbManager(srgbImage, settings);
    IccTransform srgbTrans = srgbManager.displayTransform(IccProfile::sRGB());
    QVERIFY(!srgbTrans.willHaveEffect());

    // Wide-gamut content toward an sRGB-assumed surface still converts into sRGB.

    DImg adobeImage(8, 8, false, false);
    adobeImage.setIccProfile(adobe);
    IccManager adobeManager(adobeImage, settings);
    IccTransform adobeTrans = adobeManager.displayTransform(IccProfile::sRGB());
    QVERIFY(adobeTrans.willHaveEffect());

    IccProfile output = adobeTrans.outputProfile();
    QVERIFY(output.isSameProfileAs(srgb));

    // QImage display helper assumes sRGB input; targeting sRGB must remain a no-op.

    QImage qimg(8, 8, QImage::Format_ARGB32);
    qimg.fill(Qt::red);
    const QImage original = qimg;
    IccManager::transformForDisplay(qimg, IccProfile::sRGB());
    QCOMPARE(qimg, original);
}

void IccSettingsTest::testCompositorGamma22TargetContract()
{
    IccSettings* const iccSettings = IccSettings::instance();
    QVERIFY(iccSettings != nullptr);

    struct CompositorManagedResetGuard
    {
        IccSettings* settings = nullptr;

        ~CompositorManagedResetGuard()
        {
            if (settings)
            {
                settings->resetCompositorColorManagedForTest();
            }
        }
    } guard{iccSettings};

    IccProfile srgb    = IccProfile::sRGB();
    IccProfile gamma22 = IccProfile::sRGBGamma22();
    IccProfile adobe   = IccProfile::adobeRGB();

    QVERIFY(srgb.open());
    QVERIFY(!gamma22.isNull());
    QVERIFY(gamma22.open());
    QVERIFY(adobe.open());

    IccProfile compositorTarget = IccSettings::compositorTargetProfile();

    QCOMPARE(gamma22.type(), IccProfile::Display);
    QCOMPARE(gamma22.description(), QStringLiteral("sRGB (Pure Gamma 2.2)"));
    QVERIFY(!gamma22.isSameProfileAs(srgb));
    QVERIFY(gamma22.isSameProfileAs(compositorTarget));

    QTemporaryFile workspaceFile;
    QString workspacePath = srgb.filePath();

    if (workspacePath.isEmpty())
    {
        QVERIFY(workspaceFile.open());
        workspaceFile.write(srgb.data());
        workspaceFile.flush();
        workspacePath = workspaceFile.fileName();
    }

    ICCSettingsContainer cmSettings;
    cmSettings.enableCM         = true;
    cmSettings.workspaceProfile = workspacePath;

    auto makeGrayAdobeImage = [&adobe]()
    {
        DImg img(8, 8, false, false);
        uchar* const pixels = img.bits();

        for (uint i = 0 ; i < img.numPixels() ; ++i)
        {
            pixels[i * 4 + 0] = 16;
            pixels[i * 4 + 1] = 16;
            pixels[i * 4 + 2] = 16;
            pixels[i * 4 + 3] = 255;
        }

        img.setIccProfile(adobe);

        return img;
    };

    // 1. Non-compositor-managed mode: wide-gamut input must target piecewise srgb-d65.

    iccSettings->setCompositorColorManagedForTest(false);
    QVERIFY(!iccSettings->isCompositorColorManaged());

    DImg nonManagedImage = makeGrayAdobeImage();
    IccManager nonManagedManager(nonManagedImage, cmSettings);
    IccTransform nonManagedTrans = nonManagedManager.displayTransform(IccProfile::sRGB());

    QVERIFY(nonManagedTrans.willHaveEffect());
    IccProfile nonManagedOutput = nonManagedTrans.outputProfile();
    QVERIFY(nonManagedOutput.isSameProfileAs(srgb));
    QVERIFY(!nonManagedOutput.isSameProfileAs(gamma22));

    nonManagedManager.transformForDisplay(IccProfile::sRGB());
    const DImg nonManagedResult = nonManagedManager.image();
    QVERIFY(nonManagedResult.getIccProfile().isSameProfileAs(srgb));

    // 2. Compositor-managed mode: wide-gamut input must target pure gamma 2.2.

    iccSettings->setCompositorColorManagedForTest(true);
    QVERIFY(iccSettings->isCompositorColorManaged());
    QVERIFY(iccSettings->monitorProfileFromSystem());
    QVERIFY(iccSettings->monitorProfile(nullptr).isSameProfileAs(gamma22));

    DImg managedImage = makeGrayAdobeImage();
    IccManager managedManager(managedImage, cmSettings);
    IccTransform managedTrans = managedManager.displayTransform(IccProfile::sRGB());

    QVERIFY(managedTrans.willHaveEffect());
    IccProfile managedOutput = managedTrans.outputProfile();
    QVERIFY(managedOutput.isSameProfileAs(gamma22));
    QVERIFY(!managedOutput.isSameProfileAs(srgb));

    managedManager.transformForDisplay(IccProfile::sRGB());
    const DImg managedResult = managedManager.image();
    QVERIFY(managedResult.getIccProfile().isSameProfileAs(gamma22));

    // Verify shadow curve actually differs from piecewise srgb-d65 on dark AdobeRGB grays.

    QVERIFY(managedResult.bits()[0] != nonManagedResult.bits()[0]);

    // Standard sRGB content remains bypassed under compositor-managed mode.

    DImg srgbImage(8, 8, false, false);
    srgbImage.setIccProfile(srgb);
    IccManager srgbManager(srgbImage, cmSettings);
    IccTransform srgbTrans = srgbManager.displayTransform(gamma22);
    QVERIFY(!srgbTrans.willHaveEffect());

    // QImage helper short-circuits under compositor-managed mode even with a wide profile.

    QImage qimg(8, 8, QImage::Format_ARGB32);
    qimg.fill(Qt::red);
    const QImage original = qimg;
    IccManager::transformForDisplay(qimg, adobe);
    QCOMPARE(qimg, original);
}

void IccSettingsTest::testFromPrimariesAndExtractRgbPrimaries()
{
    IccProfile p3 = IccProfile::fromPrimaries(
        0.6800, 0.3200,
        0.2650, 0.6900,
        0.1500, 0.0600,
        0.3127, 0.3290,
        2.2,
        QLatin1String("Wayland Display P3 Test"));

    QVERIFY(!p3.isNull());
    QVERIFY(p3.open());
    QCOMPARE(p3.description(), QLatin1String("Wayland Display P3 Test"));

    IccProfile gamma22 = IccProfile::sRGBGamma22();
    QVERIFY(!p3.isSameProfileAs(gamma22));

    double rx = 0.0, ry = 0.0, gx = 0.0, gy = 0.0, bx = 0.0, by = 0.0, wx = 0.0, wy = 0.0;
    QVERIFY(p3.extractRgbPrimaries(rx, ry, gx, gy, bx, by, wx, wy));
    QVERIFY(std::abs(rx - 0.6800) < 1.0e-3);
    QVERIFY(std::abs(ry - 0.3200) < 1.0e-3);
    QVERIFY(std::abs(gx - 0.2650) < 1.0e-3);
    QVERIFY(std::abs(gy - 0.6900) < 1.0e-3);
    QVERIFY(std::abs(bx - 0.1500) < 1.0e-3);
    QVERIFY(std::abs(by - 0.0600) < 1.0e-3);
    QVERIFY(std::abs(wx - 0.3127) < 1.0e-3);
    QVERIFY(std::abs(wy - 0.3290) < 1.0e-3);

    // Collinear / degenerate primaries must fail safely.

    IccProfile invalid = IccProfile::fromPrimaries(
        0.3, 0.3,
        0.4, 0.4,
        0.5, 0.5,
        0.3127, 0.3290,
        2.2);
    QVERIFY(invalid.isNull());
}

void IccSettingsTest::testWaylandCanvasTargetSelectionAndMultiMonitorMaxGamut()
{
    const quint32 kwinFeatures = WaylandCmProto::bit(WaylandCmProto::FeatureParametric) |
                                 WaylandCmProto::bit(WaylandCmProto::FeatureSetPrimaries);
    const quint32 namedPrimaries = WaylandCmProto::bit(WaylandCmProto::PrimariesSRGB)      |
                                   WaylandCmProto::bit(WaylandCmProto::PrimariesDisplayP3) |
                                   WaylandCmProto::bit(WaylandCmProto::PrimariesAdobeRGB)  |
                                   WaylandCmProto::bit(WaylandCmProto::PrimariesBT2020);
    const quint32 namedTfs = WaylandCmProto::bit(WaylandCmProto::TransferGamma22);

    // 1. Single sRGB monitor -> baseline sRGB Gamma 2.2 (non-wide).

    WaylandDescriptionInfo srgbOut;
    srgbOut.primaries         = WaylandColorPrimaries::sRGB();
    srgbOut.hasPrimaries      = true;
    srgbOut.namedPrimaries    = WaylandCmProto::PrimariesSRGB;
    srgbOut.hasNamedPrimaries = true;
    srgbOut.namedTransfer     = WaylandCmProto::TransferGamma22;
    srgbOut.hasTfNamed        = true;

    WaylandCanvasSelection singleSrgb = selectCanvasColorTarget(
        srgbOut, { srgbOut }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(!singleSrgb.isWideGamut);
    QCOMPARE(singleSrgb.namedPrimaries, WaylandCmProto::PrimariesSRGB);
    IccProfile srgbGamma22 = IccProfile::sRGBGamma22();
    QVERIFY(singleSrgb.targetProfile.isSameProfileAs(srgbGamma22));

    // 2. HDR container (BT.2020 + ST2084_PQ) with Display P3 physical target_primaries ->
    //    must select physical Display P3 gamut with SDR Gamma 2.2.

    WaylandDescriptionInfo hdrP3Out;
    hdrP3Out.primaries          = WaylandColorPrimaries::bt2020();
    hdrP3Out.hasPrimaries       = true;
    hdrP3Out.targetPrimaries    = WaylandColorPrimaries::displayP3();
    hdrP3Out.hasTargetPrimaries = true;
    hdrP3Out.namedTransfer      = WaylandCmProto::TransferSt2084PQ;
    hdrP3Out.hasTfNamed         = true;

    WaylandCanvasSelection hdrTarget = selectCanvasColorTarget(
        hdrP3Out, { hdrP3Out }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(hdrTarget.isWideGamut);
    QCOMPARE(hdrTarget.namedPrimaries, WaylandCmProto::PrimariesDisplayP3);
    QVERIFY(hdrTarget.useGamma22Named);

    // 3. Multi-monitor max gamut: surface preferred reports sRGB while another active output
    //    is AdobeRGB -> picks AdobeRGB so multi-monitor canvases do not clip wide-gamut monitors.

    WaylandDescriptionInfo adobeOut;
    adobeOut.primaries    = WaylandColorPrimaries::adobeRGB();
    adobeOut.hasPrimaries = true;

    WaylandCanvasSelection multiMonitor = selectCanvasColorTarget(
        srgbOut, { srgbOut, adobeOut }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(multiMonitor.isWideGamut);
    QCOMPARE(multiMonitor.namedPrimaries, WaylandCmProto::PrimariesAdobeRGB);
    QVERIFY(!multiMonitor.targetProfile.isSameProfileAs(srgbGamma22));

    // 4. Custom primaries use set_primaries when supported, and fall back to sRGB if absent.

    WaylandDescriptionInfo customOut;
    customOut.primaries = { 0.6700, 0.3200, 0.2300, 0.6800, 0.1480, 0.0580, 0.3127, 0.3290, 0 };
    customOut.hasPrimaries = true;

    WaylandCanvasSelection customSet = selectCanvasColorTarget(
        customOut, { customOut }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(customSet.isWideGamut);
    QVERIFY(customSet.useSetPrimaries);
    QCOMPARE(customSet.namedPrimaries, 0U);

    WaylandCanvasSelection customFallback = selectCanvasColorTarget(
        customOut, { customOut }, WaylandCmProto::bit(WaylandCmProto::FeatureParametric),
        WaylandCmProto::bit(WaylandCmProto::PrimariesSRGB), namedTfs);
    QVERIFY(!customFallback.isWideGamut);
    QCOMPARE(customFallback.namedPrimaries, WaylandCmProto::PrimariesSRGB);

    // 5. ICC file fallback extraction when no parametric primaries are delivered.

    IccProfile adobeFile = IccProfile::adobeRGB();
    WaylandDescriptionInfo iccOnlyOut;
    iccOnlyOut.iccData = adobeFile.data();
    QVERIFY(!iccOnlyOut.iccData.isEmpty());

    WaylandCanvasSelection fromIcc = selectCanvasColorTarget(
        iccOnlyOut, { iccOnlyOut }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(fromIcc.isWideGamut);
    QVERIFY(fromIcc.chosenPrimaries.matches(WaylandColorPrimaries::adobeRGB(), 5.0e-3));
}

void IccSettingsTest::testCompositorWideGamutCanvasTransform()
{
    IccSettings* const iccSettings = IccSettings::instance();
    IccProfile srgb                = IccProfile::sRGB();
    IccProfile gamma22             = IccSettings::compositorTargetProfile();
    IccProfile p3Gamma22           = IccProfile::fromPrimaries(
        0.6800, 0.3200,
        0.2650, 0.6900,
        0.1500, 0.0600,
        0.3127, 0.3290,
        2.2,
        QLatin1String("Wayland Canvas P3 Test"));

    QVERIFY(!srgb.isNull() && !gamma22.isNull() && !p3Gamma22.isNull());

    iccSettings->setCompositorColorManagedForTest(true);
    auto resetGuard = qScopeGuard([iccSettings]() {
        iccSettings->resetCompositorColorManagedForTest();
    });

    ICCSettingsContainer cmSettings;
    cmSettings.enableCM        = true;
    cmSettings.useManagedView  = true;
    cmSettings.renderingIntent = IccTransform::RelativeColorimetric;

    // Wide-gamut canvas profile must convert both sRGB and AdobeRGB sources to p3Gamma22
    // rather than flattening back to compositorTargetProfile() (sRGB Gamma 2.2).

    DImg srgbSource(8, 8, false, false);
    srgbSource.setIccProfile(srgb);
    IccManager srgbManager(srgbSource, cmSettings);
    IccTransform srgbToP3 = srgbManager.displayTransform(p3Gamma22);
    QVERIFY(srgbToP3.willHaveEffect());
    IccProfile actualOut = srgbToP3.outputProfile();
    QVERIFY(actualOut.isSameProfileAs(p3Gamma22));

    // Content already in p3Gamma22 bypasses conversion cleanly.

    DImg p3Source(8, 8, false, false);
    p3Source.setIccProfile(p3Gamma22);
    IccManager p3Manager(p3Source, cmSettings);
    IccTransform p3Noop = p3Manager.displayTransform(p3Gamma22);
    QVERIFY(!p3Noop.willHaveEffect());
}

void IccSettingsTest::testF12ColorManagedViewRoundTrip()
{
    IccSettings* const iccSettings = IccSettings::instance();
    const ICCSettingsContainer saved = iccSettings->settings();
    IccProfile srgb                = IccProfile::sRGB();
    IccProfile gamma22             = IccSettings::compositorTargetProfile();
    IccProfile p3Gamma22           = IccProfile::fromPrimaries(
        0.6800, 0.3200,
        0.2650, 0.6900,
        0.1500, 0.0600,
        0.3127, 0.3290,
        2.2,
        QLatin1String("Wayland F12 Round-Trip P3"));

    QVERIFY(!srgb.isNull() && !gamma22.isNull() && !p3Gamma22.isNull());

    // 1. Pure selection toggle helper reverts wide-gamut target to baseline sRGB + Gamma 2.2
    //    when color-managed display is disabled, and restores it when re-enabled.

    WaylandCanvasSelection negotiatedP3;
    negotiatedP3.chosenPrimaries = WaylandColorPrimaries::displayP3();
    negotiatedP3.namedPrimaries  = WaylandCmProto::PrimariesDisplayP3;
    negotiatedP3.useSetPrimaries = false;
    negotiatedP3.useGamma22Named = true;
    negotiatedP3.isWideGamut     = true;
    negotiatedP3.targetProfile   = p3Gamma22;

    WaylandCanvasSelection bypassed = applyCanvasColorManagedState(negotiatedP3, false);
    QVERIFY(!bypassed.isWideGamut);
    QCOMPARE(bypassed.namedPrimaries, WaylandCmProto::PrimariesSRGB);
    QVERIFY(bypassed.chosenPrimaries.matches(WaylandColorPrimaries::sRGB(), 1.0e-4));
    QVERIFY(bypassed.targetProfile.isSameProfileAs(gamma22));

    WaylandCanvasSelection restored = applyCanvasColorManagedState(negotiatedP3, true);
    QVERIFY(restored.isWideGamut);
    QCOMPARE(restored.namedPrimaries, WaylandCmProto::PrimariesDisplayP3);
    QVERIFY(restored.targetProfile.isSameProfileAs(p3Gamma22));

    // 2. Stateful IccSettings round-trip across ManagedView (F12 in Editor) and
    //    ManagedPreviews (F12 in Previews), including soft-proofing override and master enableCM.

    iccSettings->setCompositorColorManagedForTest(true);
    auto guard = qScopeGuard([iccSettings, saved]() {
        iccSettings->resetCompositorColorManagedForTest();
        iccSettings->setSettings(saved);
    });

    ICCSettingsContainer cm = saved;
    cm.enableCM             = true;
    cm.useManagedView       = true;
    cm.useManagedPreviews   = true;
    cm.renderingIntent      = IccTransform::RelativeColorimetric;
    iccSettings->setSettings(cm);

    QWidget editorView;
    QWidget editorViewport(&editorView);
    QWidget previewView;
    QWidget previewViewport(&previewView);

    iccSettings->registerManagedCanvasWidget(&editorViewport, &editorView, IccSettings::ManagedView);
    iccSettings->registerManagedCanvasWidget(&previewViewport, &previewView, IccSettings::ManagedPreviews);
    iccSettings->setTestCanvasNegotiatedProfileForTest(&editorViewport, p3Gamma22);
    iccSettings->setTestCanvasNegotiatedProfileForTest(&previewViewport, p3Gamma22);

    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(p3Gamma22));
    QVERIFY(iccSettings->monitorProfile(&editorView).isSameProfileAs(p3Gamma22));
    QVERIFY(iccSettings->monitorProfile(&previewViewport).isSameProfileAs(p3Gamma22));
    QVERIFY(iccSettings->monitorProfile(&previewView).isSameProfileAs(p3Gamma22));

    DImg srgbSource(8, 8, false, false);
    srgbSource.setIccProfile(srgb);

    QSignalSpy surfaceSpy(iccSettings, &IccSettings::signalSurfaceProfileChanged);
    QVERIFY(surfaceSpy.isValid());

    // F12 OFF in Editor: editor canvas drops back to sRGB + gamma22 while preview stays P3.

    iccSettings->setUseManagedView(false);
    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(gamma22));
    QVERIFY(iccSettings->monitorProfile(&editorView).isSameProfileAs(gamma22));
    QVERIFY(iccSettings->monitorProfile(&previewViewport).isSameProfileAs(p3Gamma22));
    QCOMPARE(surfaceSpy.count(), 1);
    QCOMPARE(surfaceSpy.takeFirst().first().value<QWidget*>(), &editorViewport);

    // Direct displayTransform query on disabled editor viewport stays on baseline sRGB bypass.

    QVERIFY(!IccManager(srgbSource, iccSettings->settings()).displayTransform(&editorViewport).willHaveEffect());

    // Soft proofing temporarily re-activates ManagedView wide gamut even when useManagedView=false.

    iccSettings->setManagedCanvasSoftProofing(&editorViewport, true);
    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(p3Gamma22));
    QCOMPARE(surfaceSpy.count(), 1);
    QCOMPARE(surfaceSpy.takeFirst().first().value<QWidget*>(), &editorViewport);

    iccSettings->setManagedCanvasSoftProofing(&editorViewport, false);
    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(gamma22));
    QCOMPARE(surfaceSpy.count(), 1);
    QCOMPARE(surfaceSpy.takeFirst().first().value<QWidget*>(), &editorViewport);

    // F12 ON in Editor: wide-gamut target P3 re-applies cleanly and converts sRGB -> P3.

    iccSettings->setUseManagedView(true);
    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(p3Gamma22));
    QCOMPARE(surfaceSpy.count(), 1);
    QCOMPARE(surfaceSpy.takeFirst().first().value<QWidget*>(), &editorViewport);

    IccTransform restoredTransform = IccManager(srgbSource, iccSettings->settings()).displayTransform(&editorViewport);
    QVERIFY(restoredTransform.willHaveEffect());
    IccProfile restoredOut = restoredTransform.outputProfile();
    QVERIFY(restoredOut.isSameProfileAs(p3Gamma22));

    // Preview F12 OFF / ON affects ManagedPreviews without disturbing ManagedView.

    iccSettings->setUseManagedPreviews(false);
    QVERIFY(iccSettings->monitorProfile(&previewViewport).isSameProfileAs(gamma22));
    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(p3Gamma22));
    QCOMPARE(surfaceSpy.count(), 1);
    QCOMPARE(surfaceSpy.takeFirst().first().value<QWidget*>(), &previewViewport);

    iccSettings->setUseManagedPreviews(true);
    QVERIFY(iccSettings->monitorProfile(&previewViewport).isSameProfileAs(p3Gamma22));
    QCOMPARE(surfaceSpy.count(), 1);
    QCOMPARE(surfaceSpy.takeFirst().first().value<QWidget*>(), &previewViewport);

    // Master enableCM = false drops both canvases back to baseline, then restores both.

    cm.enableCM = false;
    iccSettings->setSettings(cm);
    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(gamma22));
    QVERIFY(iccSettings->monitorProfile(&previewViewport).isSameProfileAs(gamma22));
    QCOMPARE(surfaceSpy.count(), 2);
    surfaceSpy.clear();

    cm.enableCM = true;
    iccSettings->setSettings(cm);
    QVERIFY(iccSettings->monitorProfile(&editorViewport).isSameProfileAs(p3Gamma22));
    QVERIFY(iccSettings->monitorProfile(&previewViewport).isSameProfileAs(p3Gamma22));
    QCOMPARE(surfaceSpy.count(), 2);
}

void IccSettingsTest::testOutputProfileChangeReevaluation()
{
    const quint32 kwinFeatures = WaylandCmProto::bit(WaylandCmProto::FeatureParametric) |
                                 WaylandCmProto::bit(WaylandCmProto::FeatureSetPrimaries);
    const quint32 namedPrimaries = WaylandCmProto::bit(WaylandCmProto::PrimariesSRGB)      |
                                   WaylandCmProto::bit(WaylandCmProto::PrimariesDisplayP3) |
                                   WaylandCmProto::bit(WaylandCmProto::PrimariesAdobeRGB)  |
                                   WaylandCmProto::bit(WaylandCmProto::PrimariesBT2020);
    const quint32 namedTfs = WaylandCmProto::bit(WaylandCmProto::TransferGamma22);

    WaylandDescriptionInfo srgbOut;
    srgbOut.primaries         = WaylandColorPrimaries::sRGB();
    srgbOut.hasPrimaries      = true;
    srgbOut.namedPrimaries    = WaylandCmProto::PrimariesSRGB;
    srgbOut.hasNamedPrimaries = true;

    WaylandDescriptionInfo adobeOut;
    adobeOut.primaries         = WaylandColorPrimaries::adobeRGB();
    adobeOut.hasPrimaries      = true;
    adobeOut.namedPrimaries    = WaylandCmProto::PrimariesAdobeRGB;
    adobeOut.hasNamedPrimaries = true;

    WaylandDescriptionInfo p3Out;
    p3Out.primaries         = WaylandColorPrimaries::displayP3();
    p3Out.hasPrimaries      = true;
    p3Out.namedPrimaries    = WaylandCmProto::PrimariesDisplayP3;
    p3Out.hasNamedPrimaries = true;

    // 1. Complementary wide gamuts connected (AdobeRGB + Display-P3):
    //    Step 2 selects single widest CIE 1976 (u', v') monitor (Display-P3 has larger
    //    perceptually-uniform (u', v') area than AdobeRGB) rather than expanding to BT.2020.

    WaylandCanvasSelection complementaryFromAdobe = selectCanvasColorTarget(
        adobeOut, { adobeOut, p3Out }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(complementaryFromAdobe.isWideGamut);
    QCOMPARE(complementaryFromAdobe.namedPrimaries, WaylandCmProto::PrimariesDisplayP3);
    QVERIFY(complementaryFromAdobe.namedPrimaries != WaylandCmProto::PrimariesBT2020);

    WaylandCanvasSelection complementaryFromP3 = selectCanvasColorTarget(
        p3Out, { p3Out, adobeOut }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(complementaryFromP3.isWideGamut);
    QCOMPARE(complementaryFromP3.namedPrimaries, WaylandCmProto::PrimariesDisplayP3);

    // 2. Desktop profile changes on compositor (AdobeRGB -> sRGB) with invalidated preferredInfo
    //    (matching WaylandSurfaceColorManager::requestOutputDescription invalidation flow):
    //    canvas cleanly drops back from AdobeRGB to baseline sRGB + Gamma 2.2.

    const WaylandDescriptionInfo invalidatedPref;
    WaylandCanvasSelection afterDesktopRevert = selectCanvasColorTarget(
        invalidatedPref, { srgbOut }, kwinFeatures, namedPrimaries, namedTfs);
    QVERIFY(!afterDesktopRevert.isWideGamut);
    QCOMPARE(afterDesktopRevert.namedPrimaries, WaylandCmProto::PrimariesSRGB);
    IccProfile srgbGamma22 = IccProfile::sRGBGamma22();
    QVERIFY(afterDesktopRevert.targetProfile.isSameProfileAs(srgbGamma22));
}
