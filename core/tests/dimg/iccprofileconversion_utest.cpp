/* ============================================================
 *
 * This file is a part of digiKam project
 * https://digikam.org
 *
 * Description : unit tests for saved ICC conversion settings
 *
 * SPDX-FileCopyrightText: 2026 by Andreas Winther
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

// Qt includes

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPluginLoader>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

// Local includes

#include "batchtool.h"
#include "dimg.h"
#include "dpluginbqm.h"
#include "dpluginloader.h"
#include "drawdecoding.h"
#include "dtestdatadir.h"
#include "iccprofile.h"
#include "metaengine.h"

using namespace Digikam;

class IccProfileConversionTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        MetaEngine::initializeExiv2();

        const QFileInfo pngPlugin(qEnvironmentVariable("DIGIKAM_TEST_PNG_PLUGIN"));
        const QFileInfo rawPlugin(qEnvironmentVariable("DIGIKAM_TEST_RAW_PLUGIN"));
        QVERIFY(pngPlugin.isFile());
        QVERIFY(rawPlugin.isFile());

        const QString paths = pngPlugin.absolutePath() + QLatin1Char(';') + rawPlugin.absolutePath();
        qputenv("DK_PLUGIN_PATH", paths.toUtf8());
        DPluginLoader::instance()->appendPluginToWhiteList(pngPlugin.baseName());
        DPluginLoader::instance()->appendPluginToWhiteList(rawPlugin.baseName());
        DPluginLoader::instance()->init();

        m_loader.setFileName(qEnvironmentVariable("DIGIKAM_TEST_ICC_PLUGIN"));
        auto* const plugin = qobject_cast<DPluginBqm*>(m_loader.instance());
        QVERIFY2(plugin, qPrintable(m_loader.errorString()));
        plugin->setup(&m_toolOwner);
        m_prototype = plugin->findToolByName(QStringLiteral("IccConvert"), &m_toolOwner);
        QVERIFY(m_prototype);
    }

    void cleanupTestCase()
    {
        DPluginLoader::instance()->cleanUp();
    }

    void testSavedBatchConversion_data()
    {
        QTest::addColumn<bool>("retainOldFile");
        QTest::addColumn<bool>("checkPixels");
        QTest::newRow("old file present, pixels")  << true  << true;
        QTest::newRow("old file present, profile") << true  << false;
        QTest::newRow("old file absent, pixels")   << false << true;
        QTest::newRow("old file absent, profile")  << false << false;
    }

    void testSavedBatchConversion()
    {
        QFETCH(bool, retainOldFile);
        QFETCH(bool, checkPixels);

        QObject toolOwner;
        BatchTool* const tool = m_prototype->clone(&toolOwner);

        const QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const QString oldPath = fixture.filePath(QStringLiteral("old install/share/digikam/profiles/prophoto.icm"));
        const QString proPhoto = QFINDTESTDATA("../../data/profiles/prophoto.icm");
        QVERIFY(!proPhoto.isEmpty());

        if (retainOldFile)
        {
            QVERIFY(QDir().mkpath(QFileInfo(oldPath).absolutePath()));
            QVERIFY(QFile::copy(proPhoto, oldPath));
        }

        const QString inputPath = fixture.filePath(QStringLiteral("input.png"));
        const QString outputPath = fixture.filePath(QStringLiteral("output.png"));
        IccProfile srgb(QFINDTESTDATA("../../data/profiles/srgb-d65.icm"));
        QVERIFY(srgb.open());
        DImg input(1, 1, false);
        input.setPixelColor(0, 0, DColor(200, 80, 40, 255, false));
        input.setIccProfile(srgb);
        QVERIFY(input.save(inputPath, QStringLiteral("PNG")));

        BatchToolSettings settings;
        settings.insert(QStringLiteral("ProfilePath"), oldPath);
        tool->setSettings(settings);
        tool->setInputUrl(QUrl::fromLocalFile(inputPath));
        tool->setOutputUrl(QUrl::fromLocalFile(outputPath));
        tool->setLastChainedTool(true);
        QVERIFY(tool->apply());

        const DImg output(outputPath);
        QVERIFY(!output.isNull());

        if (checkPixels)
        {
            QCOMPARE(output.getPixelColor(0, 0).getQColor(), QColor(139, 81, 41));
        }
        else
        {
            QCOMPARE(output.getIccProfile().data(), IccProfile(proPhoto).data());
        }
    }

    void testLegacyRawOutput_data()
    {
        QTest::addColumn<int>("colorSpace");
        QTest::addColumn<QString>("fileName");
        QTest::newRow("Wide Gamut") << int(DRawDecoderSettings::WIDEGAMMUT) << QStringLiteral("widegamut.icm");
        QTest::newRow("compatible Adobe RGB") << int(DRawDecoderSettings::ADOBERGB) << QStringLiteral("compatibleWithAdobeRGB1998.icc");
    }

    void testLegacyRawOutput()
    {
        QFETCH(int, colorSpace);
        QFETCH(QString, fileName);

        const auto data = DTestDataDir::TestData(QStringLiteral("core/tests/metadataengine"));
        const QString inputPath = data.root().filePath(QStringLiteral("_27A1417.CR2"));
        const QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        IccProfile target(QFINDTESTDATA(QStringLiteral("../../data/profiles/") + fileName));
        QVERIFY(target.open());

        DRawDecoderSettings settings;
        settings.halfSizeColorImage = true;
        settings.sixteenBitsImage = false;
        settings.RAWQuality = DRawDecoderSettings::BILINEAR;
        settings.outputColorSpace = static_cast<DRawDecoderSettings::OutputColorSpace>(colorSpace);
        const DImg expected(inputPath, nullptr, DRawDecoding(settings));
        QVERIFY(!expected.isNull());

        settings.outputColorSpace = DRawDecoderSettings::CUSTOMOUTPUTCS;
        settings.outputProfile = fixture.filePath(QStringLiteral("old install/share/digikam/profiles/") + fileName);
        const DImg actual(inputPath, nullptr, DRawDecoding(settings));
        QVERIFY(!actual.isNull());
        QCOMPARE(actual.getIccProfile().data(), target.data());
        QCOMPARE(actual.size(), expected.size());
        QCOMPARE(QByteArray::fromRawData(reinterpret_cast<const char*>(actual.bits()), actual.numBytes()),
                 QByteArray::fromRawData(reinterpret_cast<const char*>(expected.bits()), expected.numBytes()));
    }

private:

    QPluginLoader m_loader;
    QObject       m_toolOwner;
    BatchTool*    m_prototype = nullptr;
};

QTEST_GUILESS_MAIN(IccProfileConversionTest)

#include "iccprofileconversion_utest.moc"
