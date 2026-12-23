/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-10
 * Description : unit test for batched row insertion into the table-view
 *               model on a bulk (initial) fill
 *
 * SPDX-FileCopyrightText: 2026 by Andreas Winther <git.tumble747@simplelogin.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

// Qt includes

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

// C++ includes

#include <functional>

// Local includes

#include "digikam_debug.h"

#include "albummanager.h"
#include "collectionlocation.h"
#include "collectionmanager.h"
#include "coredb.h"
#include "coredbaccess.h"
#include "dbengineparameters.h"
#include "facedbaccess.h"
#include "itemfiltermodel.h"
#include "itemfiltersettings.h"
#include "itemmodel.h"
#include "scancontroller.h"
#include "similaritydbaccess.h"
#include "tableview.h"
#include "tableview_columnfactory.h"
#include "tableview_model.h"
#include "tableview_shared.h"
#include "thumbnailsize.h"
#include "thumbsdbaccess.h"

using namespace Digikam;

// provide the getThumbnailSize() symbol the thumbnail column unit needs

namespace Digikam
{

ThumbnailSize TableView::getThumbnailSize() const
{
    return ThumbnailSize();
}

} // namespace Digikam

namespace
{

// expose the protected refresh API the way ItemAlbumModel drives it

class TestItemModel : public ItemModel
{
public:

    using ItemModel::ItemModel;
    using ItemModel::startRefresh;
    using ItemModel::finishRefresh;
};

} // namespace

class TableViewFillTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void initTestCase();
    void cleanupTestCase();

    void init();
    void cleanup();

    void bulkInsertEmitsOneInsertBatch();
    void bulkInsertDuringRefreshEmitsOneInsertBatch();
    void bulkInsertKeepsEveryRow();
    void bulkInsertWithFilteredRowEmitsOneBatchForAcceptedRows();
    void bulkInsertWithGroupLeaderAttachesSubitemsUnderLeader();
    void bulkInsertDuringRefreshResortsWhenRefreshFinishes();
    void singleRowInsertEmitsOneInsertBatch();
    void noResortWhenRefreshFinishesWhileInactive();
    void reactivationRunsTheDeferredResort();
    void resortAfterBulkFillEmitsOneModelReset();

private:

    // signal-driven wait; the watchdog only bounds failure, never gates success

    template <typename Sender, typename Signal>
    bool waitForSignal(Sender* const sender, Signal signal, const std::function<bool()>& condition)
    {
        QEventLoop loop;
        QTimer    watchdog;
        watchdog.setSingleShot(true);

        bool met = false;

        auto check = [&]()
        {
            if (condition())
            {
                met = true;
                loop.quit();
            }
        };

        connect(sender, signal, &loop, check);
        connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);

        check();

        if (!met)
        {
            watchdog.start(5000);
            loop.exec();
        }

        return met;
    }

    QList<ItemInfo> infosForIds() const;

private:

    QTemporaryDir    m_dir;
    QList<qlonglong> m_imageIds;
    qlonglong        m_extraId = 0;

    // rowsAboutToBeInserted emissions during a fill; one per insert batch

    int m_insertBatches = 0;

    QScopedPointer<TableViewShared>      m_shared;
    QScopedPointer<TestItemModel>        m_imageModel;
    QScopedPointer<ItemFilterModel>      m_filterModel;
    QScopedPointer<TableViewColumnFactory> m_columnFactory;
    QScopedPointer<TableViewModel>       m_tableViewModel;
};

void TableViewFillTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_dir.isValid());

    const QString collection = m_dir.filePath(QLatin1String("collection"));
    QVERIFY(QDir().mkpath(collection));

    const auto params = DbEngineParameters::parametersForSQLiteDefaultFile(m_dir.path());
    QVERIFY(AlbumManager::instance()->setDatabase(params, false, collection));
    AlbumManager::instance()->startScan();

    const auto location = CollectionManager::instance()->locationForAlbumRootPath(collection);
    QVERIFY(!location.isNull());

    CoreDbAccess access;
    const int album = access.db()->addAlbum(location.id(), QLatin1String("/Test"), QString(), QDate(), QString());
    QVERIFY(album > 0);

    // zero-padded names sort in insertion order, so row i holds m_imageIds[i]

    for (int i = 1 ; i <= 120 ; ++i)
    {
        const QString name = QStringLiteral("img%1.jpg").arg(i, 4, 10, QLatin1Char('0'));
        const qlonglong id = access.db()->addItem(album, name, DatabaseItem::Visible, DatabaseItem::Image,
                                                  QDateTime::currentDateTime(), 1, QString());
        QVERIFY(id > 0);

        m_imageIds << id;
    }

    const qlonglong extraId = access.db()->addItem(album, QLatin1String("img0121.jpg"), DatabaseItem::Visible,
                                                   DatabaseItem::Image, QDateTime::currentDateTime(), 1, QString());
    QVERIFY(extraId > 0);

    m_extraId = extraId;
}

void TableViewFillTest::cleanupTestCase()
{
    ScanController::instance()->shutDown();
    AlbumManager::instance()->cleanUp();
    CoreDbAccess::cleanUpDatabase();
    ThumbsDbAccess::cleanUpDatabase();
    FaceDbAccess::cleanUpDatabase();
    SimilarityDbAccess::cleanUpDatabase();
}

void TableViewFillTest::init()
{
    m_shared.reset(new TableViewShared());

    m_imageModel.reset(new TestItemModel());
    m_filterModel.reset(new ItemFilterModel());
    m_filterModel->setSourceItemModel(m_imageModel.data());

    m_shared->imageModel       = m_imageModel.data();
    m_shared->imageFilterModel = m_filterModel.data();
    m_shared->isActive         = true;

    m_columnFactory.reset(new TableViewColumnFactory(m_shared.data(), nullptr));
    m_shared->columnFactory = m_columnFactory.data();

    m_tableViewModel.reset(new TableViewModel(m_shared.data()));
    m_shared->tableViewModel = m_tableViewModel.data();

    m_tableViewModel->addColumnAt(TableViewColumnDescription(QLatin1String("filename"), QStringLiteral("Filename")));

    m_insertBatches = 0;

    connect(m_tableViewModel.data(), &QAbstractItemModel::rowsAboutToBeInserted, this,
            [this](const QModelIndex&, int, int)
    {
        ++m_insertBatches;
    });
}

void TableViewFillTest::cleanup()
{
    m_tableViewModel.reset();
    m_columnFactory.reset();
    m_filterModel.reset();
    m_imageModel.reset();
    m_shared.reset();
}

QList<ItemInfo> TableViewFillTest::infosForIds() const
{
    QList<ItemInfo> infos;

    for (const qlonglong id : std::as_const(m_imageIds))
    {
        infos << ItemInfo(id);
    }

    return infos;
}

void TableViewFillTest::bulkInsertEmitsOneInsertBatch()
{
    m_imageModel->addItemInfosSynchronously(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count())); }));

    QCOMPARE(m_insertBatches, 1);
}

void TableViewFillTest::bulkInsertDuringRefreshEmitsOneInsertBatch()
{
    m_imageModel->startRefresh();
    m_imageModel->addItemInfos(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count())); }));

    m_imageModel->finishRefresh();

    QVERIFY(waitForSignal(m_imageModel.data(), &ItemModel::allRefreshingFinished,
                          []() { return true; }));

    QCOMPARE(m_insertBatches, 1);
}

void TableViewFillTest::bulkInsertKeepsEveryRow()
{
    m_imageModel->addItemInfosSynchronously(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count())); }));

    QCOMPARE(m_tableViewModel->rowCount(QModelIndex()), int(m_imageIds.count()));
}

void TableViewFillTest::bulkInsertWithFilteredRowEmitsOneBatchForAcceptedRows()
{
    // the pre-count and append passes must agree on accepted rows, or the announced range mismatches the inserted rows

    qRegisterMetaType<Digikam::ItemFilterSettings>("ItemFilterSettings");

    QList<qlonglong> accepted = m_imageIds;
    accepted.removeAt(60);    // one row mid-batch is filtered out

    ItemFilterSettings settings;
    settings.setIdWhitelist(accepted, QLatin1String("fill-test"));

    QVERIFY(QMetaObject::invokeMethod(m_tableViewModel.data(), "slotFilterSettingsChanged",
                                      Qt::DirectConnection, Q_ARG(ItemFilterSettings, settings)));

    QList<QPair<int, int> > batches;

    connect(m_tableViewModel.data(), &QAbstractItemModel::rowsAboutToBeInserted, this,
            [&batches](const QModelIndex&, int first, int last)
    {
        batches << qMakePair(first, last);
    });

    m_imageModel->addItemInfosSynchronously(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count() - 1)); }));

    const QList<QPair<int, int> > expectedBatches = { qMakePair(0, int(m_imageIds.count() - 2)) };

    QCOMPARE(batches, expectedBatches);
}

void TableViewFillTest::bulkInsertWithGroupLeaderAttachesSubitemsUnderLeader()
{
    ItemInfo(m_imageIds.at(1)).addToGroup(ItemInfo(m_imageIds.at(0)));
    ItemInfo(m_imageIds.at(2)).addToGroup(ItemInfo(m_imageIds.at(0)));

    m_imageModel->addItemInfosSynchronously(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count() - 2)); }));

    const QModelIndex leader = m_tableViewModel->indexFromImageId(m_imageIds.at(0));
    QVERIFY(leader.isValid());

    QCOMPARE(m_tableViewModel->rowCount(leader), 2);

    ItemInfo(m_imageIds.at(1)).removeFromGroup();
    ItemInfo(m_imageIds.at(2)).removeFromGroup();
}

void TableViewFillTest::bulkInsertDuringRefreshResortsWhenRefreshFinishes()
{
    // infos are added in reverse name order, so the append order is visibly unsorted until the resort

    bool resortRan = false;

    connect(m_tableViewModel.data(), &QAbstractItemModel::modelAboutToBeReset, this,
            [&resortRan]()
    {
        resortRan = true;
    });

    QList<ItemInfo> reversed;

    for (auto it = m_imageIds.crbegin() ; it != m_imageIds.crend() ; ++it)
    {
        reversed << ItemInfo(*it);
    }

    m_imageModel->startRefresh();
    m_imageModel->addItemInfos(reversed);

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count())); }));

    m_imageModel->finishRefresh();

    // the end-of-fill resort's reset is the signal this waits on

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_tableViewModel.data()), &QAbstractItemModel::modelAboutToBeReset,
                          [&resortRan]() { return resortRan; }));

    QCOMPARE(m_tableViewModel->imageId(m_tableViewModel->index(0, 0)), m_imageIds.first());
}

void TableViewFillTest::singleRowInsertEmitsOneInsertBatch()
{
    m_imageModel->addItemInfosSynchronously(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count())); }));

    m_insertBatches = 0;

    m_imageModel->addItemInfosSynchronously(QList<ItemInfo>() << ItemInfo(m_extraId));

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count() + 1)); }));

    QCOMPARE(m_insertBatches, 1);
}

void TableViewFillTest::noResortWhenRefreshFinishesWhileInactive()
{
    // deactivating before the refresh finishes must suppress the end-of-refresh resort

    int resets = 0;

    connect(m_tableViewModel.data(), &QAbstractItemModel::modelAboutToBeReset, this,
            [&resets]()
    {
        ++resets;
    });

    bool refreshFinished = false;

    connect(m_imageModel.data(), &ItemModel::allRefreshingFinished, this,
            [&refreshFinished]()
    {
        refreshFinished = true;
    });

    m_imageModel->startRefresh();
    m_imageModel->addItemInfos(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count())); }));

    m_shared->isActive = false;

    m_imageModel->finishRefresh();

    QVERIFY(waitForSignal(m_imageModel.data(), &ItemModel::allRefreshingFinished,
                          [&refreshFinished]() { return refreshFinished; }));

    QCoreApplication::processEvents();

    QCOMPARE(resets, 0);
}

void TableViewFillTest::reactivationRunsTheDeferredResort()
{
    // deactivating before finishRefresh leaves sortRequired set with nothing scheduled

    // activate like the view does at startup, so outdated is cleared before the fill

    QVERIFY(QMetaObject::invokeMethod(m_tableViewModel.data(), "slotSetActive",
                                      Qt::DirectConnection, Q_ARG(bool, true)));

    QCoreApplication::processEvents();

    QList<ItemInfo> reversed;

    for (auto it = m_imageIds.crbegin() ; it != m_imageIds.crend() ; ++it)
    {
        reversed << ItemInfo(*it);
    }

    bool refreshFinished = false;

    connect(m_imageModel.data(), &ItemModel::allRefreshingFinished, this,
            [&refreshFinished]()
    {
        refreshFinished = true;
    });

    m_imageModel->startRefresh();
    m_imageModel->addItemInfos(reversed);

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_imageModel.data()), &QAbstractItemModel::rowsInserted,
                          [this]() { return (m_tableViewModel->rowCount(QModelIndex()) == int(m_imageIds.count())); }));

    m_shared->isActive = false;

    m_imageModel->finishRefresh();

    QVERIFY(waitForSignal(m_imageModel.data(), &ItemModel::allRefreshingFinished,
                          [&refreshFinished]() { return refreshFinished; }));

    QCoreApplication::processEvents();

    m_shared->isActive = true;

    QVERIFY(QMetaObject::invokeMethod(m_tableViewModel.data(), "slotSetActive",
                                      Qt::DirectConnection, Q_ARG(bool, true)));

    QCOMPARE(m_tableViewModel->imageId(m_tableViewModel->index(0, 0)), m_imageIds.first());
}

void TableViewFillTest::resortAfterBulkFillEmitsOneModelReset()
{
    int resets = 0;

    connect(m_tableViewModel.data(), &QAbstractItemModel::modelAboutToBeReset, this,
            [&resets]()
    {
        ++resets;
    });

    m_imageModel->addItemInfosSynchronously(infosForIds());

    QVERIFY(waitForSignal(static_cast<QAbstractItemModel*>(m_tableViewModel.data()), &QAbstractItemModel::modelReset,
                          [&resets]() { return (resets > 0); }));

    QCOMPARE(resets, 1);
}

QTEST_MAIN(TableViewFillTest)

#include "tableview_fill_utest.moc"
