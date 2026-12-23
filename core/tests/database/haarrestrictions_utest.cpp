/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Description : Tests for duplicate search album restrictions.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include <QImage>
#include <QTemporaryDir>
#include <QTest>

#include "coredb.h"
#include "coredbaccess.h"
#include "dbengineparameters.h"
#include "haariface.h"
#include "similaritydbaccess.h"

using namespace Digikam;

class HaarRestrictionsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void initTestCase();
    void cleanupTestCase();
    void restrictions_data();
    void restrictions();
    void grouping_data();
    void grouping();
    void singleton();

private:

    QTemporaryDir    m_tempDir;
    QList<int>       m_albums;
    QList<qlonglong> m_images;
};

void HaarRestrictionsTest::initTestCase()
{
    QVERIFY(m_tempDir.isValid());

    DbEngineParameters params;
    params.databaseType = DbEngineParameters::SQLiteDatabaseType();
    params.setCoreDatabasePath(m_tempDir.filePath(QLatin1String("core.db")));
    params.setSimilarityDatabasePath(m_tempDir.filePath(QLatin1String("similarity.db")));
    params.legacyAndDefaultChecks();

    CoreDbAccess::setParameters(params, CoreDbAccess::MainApplication);
    QVERIFY(CoreDbAccess::checkReadyForUse(nullptr));
    SimilarityDbAccess::setParameters(params);
    QVERIFY(SimilarityDbAccess::checkReadyForUse(nullptr));

    const int root = CoreDbAccess().db()->addAlbumRoot(CollectionLocation::Type::VolumeHardWired,
                                                      QLatin1String("test-root"), QLatin1String("/"), QString());
    const int otherRoot = CoreDbAccess().db()->addAlbumRoot(CollectionLocation::Type::VolumeHardWired,
                                                           QLatin1String("other-root"), QLatin1String("/"), QString());
    QVERIFY(root > 0);
    QVERIFY(otherRoot > 0);

    const QStringList paths = {
        QLatin1String("/"),
        QLatin1String("/Trips"),
        QLatin1String("/Trips/Day1"),
        QLatin1String("/Trips/Day1/Morning"),
        QLatin1String("/Trips/Day2"),
        QLatin1String("/Trips2"),
        QLatin1String("/Trips"),
        QLatin1String("/Trips2/Day1")
    };

    QImage image(128, 128, QImage::Format_RGB32);
    HaarIface index;

    for (int i = 0 ; i < paths.size() ; ++i)
    {
        const int album = CoreDbAccess().db()->addAlbum((i == 6) ? otherRoot : root, paths.at(i),
                                                       QString(), QDate::currentDate(), QString());
        QVERIFY(album > 0);
        m_albums << album;

        const qlonglong id = CoreDbAccess().db()->addItem(album, QLatin1String("test.png"),
                                                         DatabaseItem::Visible, DatabaseItem::Image,
                                                         QDateTime::currentDateTime(), 1, QLatin1String("test"));
        QVERIFY(id > 0);
        m_images << id;
        image.fill(qRgb(240 - i * 2, 20 + i, 30));
        QVERIFY(index.indexImage(id, image));
    }
}

void HaarRestrictionsTest::cleanupTestCase()
{
    SimilarityDbAccess::cleanUpDatabase();
    CoreDbAccess::cleanUpDatabase();
}

void HaarRestrictionsTest::restrictions_data()
{
    QTest::addColumn<int>("reference");
    QTest::addColumn<int>("candidate");
    QTest::addColumn<bool>("sameTree");

    QTest::newRow("same album")                << 1 << 1 << true;
    QTest::newRow("child")                     << 1 << 2 << true;
    QTest::newRow("parent")                    << 2 << 1 << true;
    QTest::newRow("deep descendant")           << 1 << 3 << true;
    QTest::newRow("deep ancestor")             << 3 << 1 << true;
    QTest::newRow("siblings")                  << 2 << 4 << false;
    QTest::newRow("shared prefix")             << 1 << 5 << false;
    QTest::newRow("shared prefix reversed")    << 5 << 1 << false;
    QTest::newRow("collection root")           << 0 << 3 << true;
    QTest::newRow("collection root reversed")  << 3 << 0 << true;
    QTest::newRow("different collections")     << 1 << 6 << false;
    QTest::newRow("other collection root")     << 0 << 6 << false;
}

void HaarRestrictionsTest::restrictions()
{
    QFETCH(int, reference);
    QFETCH(int, candidate);
    QFETCH(bool, sameTree);

    const QSet<qlonglong> images(m_images.begin(), m_images.end());
    HaarIface iface(images);
    const int refAlbum = m_albums.at(reference);
    const int album    = m_albums.at(candidate);

    QCOMPARE(iface.fulfillsRestrictions(1, album, 2, refAlbum, {}, HaarIface::SameAlbumTree), sameTree);
    QCOMPARE(iface.fulfillsRestrictions(1, album, 2, refAlbum, {}, HaarIface::DifferentAlbumTree), !sameTree);
    QVERIFY(iface.fulfillsRestrictions(1, album, 2, refAlbum, {}, HaarIface::None));
    QCOMPARE(iface.fulfillsRestrictions(1, album, 2, refAlbum, {}, HaarIface::SameAlbum), album == refAlbum);
    QCOMPARE(iface.fulfillsRestrictions(1, album, 2, refAlbum, {}, HaarIface::DifferentAlbum), album != refAlbum);

    for (const auto restriction : { HaarIface::SameAlbumTree, HaarIface::DifferentAlbumTree })
    {
        const bool expected = (restriction == HaarIface::SameAlbumTree) ? sameTree : !sameTree;
        QCOMPARE(iface.fulfillsRestrictions(1, album, 2, refAlbum, { album }, restriction), expected);
        QVERIFY(!iface.fulfillsRestrictions(1, album, 2, refAlbum, { -1 }, restriction));
        QVERIFY(iface.fulfillsRestrictions(2, refAlbum, 2, refAlbum, { -1 }, restriction));
        QVERIFY(!iface.fulfillsRestrictions(1, -1, 2, refAlbum, {}, restriction));
    }
}

void HaarRestrictionsTest::grouping_data()
{
    QTest::addColumn<int>("restriction");
    QTest::addColumn<int>("seed");
    QTest::addColumn<int>("reference");
    QTest::addColumn<QList<int> >("matches");

    QTest::newRow("same tree, changed reference")
        << int(HaarIface::SameAlbumTree) << 1 << 2 << QList<int>{0, 1, 2, 3, 4};
    QTest::newRow("different tree, changed reference")
        << int(HaarIface::DifferentAlbumTree) << 4 << 7 << QList<int>{2, 3, 4, 5, 6, 7};
    QTest::newRow("same tree, unchanged reference")
        << int(HaarIface::SameAlbumTree) << 2 << 2 << QList<int>{0, 1, 2, 3};
    QTest::newRow("different tree, unchanged reference")
        << int(HaarIface::DifferentAlbumTree) << 4 << 4 << QList<int>{2, 3, 4, 5, 6, 7};
    QTest::newRow("different album, changed reference")
        << int(HaarIface::DifferentAlbum) << 4 << 7 << QList<int>{0, 1, 2, 3, 4, 5, 6, 7};
    QTest::newRow("different album, unchanged reference")
        << int(HaarIface::DifferentAlbum) << 4 << 4 << QList<int>{0, 1, 2, 3, 4, 5, 6, 7};
}

void HaarRestrictionsTest::grouping()
{
    QFETCH(int, restriction);
    QFETCH(int, seed);
    QFETCH(int, reference);
    QFETCH(QList<int>, matches);

    const QSet<qlonglong> images(m_images.begin(), m_images.end());
    HaarIface iface(images);
    auto begin = images.constFind(m_images.at(seed));
    auto end   = begin;
    ++end;
    const auto mode = static_cast<HaarIface::DuplicatesSearchRestrictions>(restriction);
    const auto initialMatches = iface.bestMatchesForImageWithThreshold(m_images.at(seed), 0.9, 1.0, {}, mode);

    QList<qlonglong> expected;

    for (const int index : matches)
    {
        expected << m_images.at(index);
    }

    const auto results = iface.findDuplicates(images, begin, end, HaarIface::RefImageSelMethod::PreferFolder,
                                              { m_images.at(reference) }, 0.9, 1.0, mode, nullptr);
    QCOMPARE(results.size(), 1);
    const auto group = results.constFind(m_images.at(reference));
    QVERIFY(group != results.constEnd());
    QCOMPARE(group->second, expected);

    for (const qlonglong id : group->second)
    {
        const int album = m_albums.at(m_images.indexOf(id));
        QVERIFY(iface.fulfillsRestrictions(id, album, m_images.at(seed),
                                          m_albums.at(seed), {}, mode));
    }

    QVERIFY2(qAbs(group->first - initialMatches.first) < 0.000001,
             qPrintable(QString::fromLatin1("Group average %1, initial-reference average %2")
                        .arg(group->first, 0, 'g', 16).arg(initialMatches.first, 0, 'g', 16)));
}

void HaarRestrictionsTest::singleton()
{
    const QSet<qlonglong> images = { m_images.first() };

    for (const auto mode : { HaarIface::SameAlbumTree, HaarIface::DifferentAlbumTree })
    {
        HaarIface iface(images);
        const auto results = iface.findDuplicates(images, images.constBegin(), images.constEnd(),
                                                  HaarIface::RefImageSelMethod::OlderOrLarger,
                                                  {}, 0.9, 1.0, mode, nullptr);
        QVERIFY(results.isEmpty());
    }
}

QTEST_GUILESS_MAIN(HaarRestrictionsTest)

#include "haarrestrictions_utest.moc"
