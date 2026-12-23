/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-11-18
 * Description : An unit-test to verify Exiv2 tag localization
 *               and language synchronization with digiKam.
 *
 * SPDX-FileCopyrightText: 2026 by Madhur Dhillon <madhurdhillon7 at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "exiv2language_utest.h"

// Qt includes

#include <QTest>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QLibraryInfo>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

// Local includes

#include "metaengine.h"
#include "digikam_debug.h"

QTEST_GUILESS_MAIN(Exiv2LanguageTest)

using namespace Digikam;

Exiv2LanguageTest::Exiv2LanguageTest(QObject* const parent)
    : QObject(parent)
{
}

void Exiv2LanguageTest::initTestCase()
{
    MetaEngine::initializeExiv2();
    qCDebug(DIGIKAM_TESTS_LOG) << "Using Exiv2 Version:" << MetaEngine::Exiv2Version();
}

void Exiv2LanguageTest::testExiv2UntranslatedLanguageC()
{
    // Force LANGUAGE=C to test untranslated fallback

    MetaEngine::updateExiv2Language(QStringList() << QLatin1String("C"));

    MetaEngine meta;
    QString makeTitle   = meta.getExifTagTitle("Exif.Image.Make");
    qCDebug(DIGIKAM_TESTS_LOG) << "Make tag title with LANGUAGE=C:" << makeTitle;
    QCOMPARE(makeTitle, QString::fromUtf8("Manufacturer"));

    QString modelTitle  = meta.getExifTagTitle("Exif.Image.Model");
    qCDebug(DIGIKAM_TESTS_LOG) << "Model tag title with LANGUAGE=C:" << modelTitle;
    QCOMPARE(modelTitle, QString::fromUtf8("Model"));

    QString artistTitle = meta.getExifTagTitle("Exif.Image.Artist");
    qCDebug(DIGIKAM_TESTS_LOG) << "Artist tag title with LANGUAGE=C:" << artistTitle;
    QCOMPARE(artistTitle, QString::fromUtf8("Artist"));
}

void Exiv2LanguageTest::testExiv2EnglishKeepsLanguage()
{
    // English chosen in "Configure Language" with a German system: LANGUAGE
    // must still start with the English choice, as KLocalizedString reads it
    // again on language changes, and Exiv2 must not fall back to German.

    MetaEngine::updateExiv2Language(QStringList() << QLatin1String("en_US") << QLatin1String("de"));

    QVERIFY2(qgetenv("LANGUAGE").startsWith("en_US"), qgetenv("LANGUAGE").constData());

    MetaEngine meta;
    QCOMPARE(meta.getExifTagTitle("Exif.Image.Make"), QString::fromUtf8("Manufacturer"));
}

void Exiv2LanguageTest::testExiv2LocaleDirSkipsDirWithoutCatalog()
{
    // A locale dir without exiv2.mo, such as ~/.local/share/locale, must not
    // win over a later dir that holds the catalog.

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString empty  = tmp.filePath(QString::fromUtf8("empty/locale"));
    const QString first  = tmp.filePath(QString::fromUtf8("first/locale"));
    const QString second = tmp.filePath(QString::fromUtf8("sécond dir/locale"));

    QVERIFY(QDir().mkpath(empty + QLatin1String("/fr/LC_MESSAGES")));

    for (const QString& dir : { first, second })
    {
        QVERIFY(QDir().mkpath(dir + QLatin1String("/fr/LC_MESSAGES")));

        QFile mo(dir + QLatin1String("/fr/LC_MESSAGES/exiv2.mo"));
        QVERIFY(mo.open(QIODevice::WriteOnly));
    }

    const QStringList fr = QStringList() << QLatin1String("fr");

    QCOMPARE(MetaEngine::exiv2LocaleDir(QStringList() << empty << second, fr), second);
    QCOMPARE(MetaEngine::exiv2LocaleDir(QStringList() << QString() << empty << first << second, fr), first);

    // A catalog for a later language of the fallback chain still counts.

    QCOMPARE(MetaEngine::exiv2LocaleDir(QStringList() << empty << first,
                                        QStringList() << QLatin1String("de") << QLatin1String("fr")), first);

    // No catalog for any language: nothing to bind.

    QVERIFY(MetaEngine::exiv2LocaleDir(QStringList() << empty << first, QStringList() << QLatin1String("de")).isEmpty());
    QVERIFY(MetaEngine::exiv2LocaleDir(QStringList() << empty << first, QStringList() << QLatin1String("C")).isEmpty());
    QVERIFY(MetaEngine::exiv2LocaleDir(QStringList() << empty << first, QStringList()).isEmpty());
    QVERIFY(MetaEngine::exiv2LocaleDir(QStringList(), fr).isEmpty());
}

static bool hasExiv2MoCatalog(const QString& lang)
{
    const QString subPath        = QString::fromUtf8("/%1/LC_MESSAGES/exiv2.mo").arg(lang);
    const QStringList searchDirs =
    {
        QStandardPaths::locate(QStandardPaths::AppDataLocation, QString::fromUtf8("locale"), QStandardPaths::LocateDirectory),
        QStandardPaths::locate(QStandardPaths::GenericDataLocation, QString::fromUtf8("locale"), QStandardPaths::LocateDirectory),
        QLibraryInfo::path(QLibraryInfo::PrefixPath) + QString::fromUtf8("/share/locale"),
        QString::fromUtf8("/usr/share/locale"),
        QString::fromUtf8("/usr/local/share/locale")
    };

    for (const QString& dir : searchDirs)
    {
        if (!dir.isEmpty() && QFile::exists(dir + subPath))
        {
            return true;
        }
    }

    return false;
}

void Exiv2LanguageTest::testExiv2TranslatedLanguage()
{
    // Check if French or German exiv2.mo catalog is installed on this system

    bool hasFrench = hasExiv2MoCatalog(QLatin1String("fr"));
    bool hasGerman = hasExiv2MoCatalog(QLatin1String("de"));

    if (!hasFrench && !hasGerman)
    {
        QSKIP("No French or German exiv2.mo translation catalog found on system, skipping translation test.");
    }

    MetaEngine meta;

    if      (hasFrench)
    {
        MetaEngine::updateExiv2Language(QStringList() << QLatin1String("fr"));

        QString makeTitle   = meta.getExifTagTitle("Exif.Image.Make");
        qCDebug(DIGIKAM_TESTS_LOG) << "Make tag title with LANGUAGE=fr:" << makeTitle;
        QCOMPARE(makeTitle, QString::fromUtf8("Constructeur"));

        QString modelTitle  = meta.getExifTagTitle("Exif.Image.Model");
        qCDebug(DIGIKAM_TESTS_LOG) << "Model tag title with LANGUAGE=fr:" << modelTitle;
        QCOMPARE(modelTitle, QString::fromUtf8("Modèle"));

        QString artistTitle = meta.getExifTagTitle("Exif.Image.Artist");
        qCDebug(DIGIKAM_TESTS_LOG) << "Artist tag title with LANGUAGE=fr:" << artistTitle;
        QCOMPARE(artistTitle, QString::fromUtf8("Artiste"));
    }
    else if (hasGerman)
    {
        MetaEngine::updateExiv2Language(QStringList() << QLatin1String("de"));

        QString makeTitle   = meta.getExifTagTitle("Exif.Image.Make");
        qCDebug(DIGIKAM_TESTS_LOG) << "Make tag title with LANGUAGE=de:" << makeTitle;
        QCOMPARE(makeTitle, QString::fromUtf8("Hersteller"));

        QString modelTitle  = meta.getExifTagTitle("Exif.Image.Model");
        qCDebug(DIGIKAM_TESTS_LOG) << "Model tag title with LANGUAGE=de:" << modelTitle;
        QCOMPARE(modelTitle, QString::fromUtf8("Modell"));          // codespell:ignore Modell

        QString artistTitle = meta.getExifTagTitle("Exif.Image.Artist");
        qCDebug(DIGIKAM_TESTS_LOG) << "Artist tag title with LANGUAGE=de:" << artistTitle;
        QCOMPARE(artistTitle, QString::fromUtf8("Künstler"));
    }
}
