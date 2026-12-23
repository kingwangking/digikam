/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-10
 * Description : Unit tests for the title of date albums
 *
 * SPDX-FileCopyrightText: 2026 by Advaith SK <hestichero@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "datealbumtitle_utest.h"

// Qt includes

#include <QDate>
#include <QTest>

// Local includes

#include "album.h"

using namespace Digikam;

QTEST_MAIN(DateAlbumTitleTest)

void DateAlbumTitleTest::init()
{
    m_defaultLocale = QLocale();
}

void DateAlbumTitleTest::cleanup()
{
    QLocale::setDefault(m_defaultLocale);
}

void DateAlbumTitleTest::testMonthTitleUsesLocale_data()
{
    QTest::addColumn<QString>("locale");
    QTest::addColumn<QString>("title");

    QTest::newRow("English") << QString::fromLatin1("en_US") << QString::fromUtf8("February 2026");
    QTest::newRow("German")  << QString::fromLatin1("de_DE") << QString::fromUtf8("Februar 2026");
    QTest::newRow("Chinese") << QString::fromLatin1("zh_CN") << QString::fromUtf8("二月 2026");

    // Czech uses "února" inside a date, but "únor" as a standalone name.

    QTest::newRow("Czech")   << QString::fromLatin1("cs_CZ") << QString::fromUtf8("únor 2026");
}

void DateAlbumTitleTest::testMonthTitleUsesLocale()
{
    QFETCH(QString, locale);
    QFETCH(QString, title);

    QLocale::setDefault(QLocale(locale));

    DAlbum album(QDate(2026, 2, 1), false, DAlbum::Month);

    QCOMPARE(album.title(), title);
}

void DateAlbumTitleTest::testYearTitle()
{
    QLocale::setDefault(QLocale(QLatin1String("de_DE")));

    DAlbum album(QDate(2026, 1, 1), false, DAlbum::Year);

    QCOMPARE(album.title(), QLatin1String("2026"));
}

void DateAlbumTitleTest::testRootTitle()
{
    // The root date album has no date.

    QLocale::setDefault(QLocale(QLatin1String("de_DE")));

    DAlbum album(QDate(), true);

    QCOMPARE(album.title(), QString());
}
