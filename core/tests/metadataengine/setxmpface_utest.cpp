/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2013-02-21
 * Description : an unit-test to set and clear faces in Picassa format with DMetadata
 *
 * SPDX-FileCopyrightText: 2013      by Veaceslav Munteanu <veaceslav dot munteanu90 at gmail dot com>
 * SPDX-FileCopyrightText: 2019-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "setxmpface_utest.h"

// Qt includes

#include <QFile>
#include <QMultiMap>
#include <QRectF>

QTEST_MAIN(SetXmpFaceTest)

SetXmpFaceTest::SetXmpFaceTest(QObject* const parent)
    : AbstractUnitTest(parent)
{
}

void SetXmpFaceTest::testSetXmpFace()
{
    setXmpFace(m_originalImageFolder + QLatin1String("nikon-e2100.jpg"));
}

void SetXmpFaceTest::setXmpFace(const QString& file)
{
    qCDebug(DIGIKAM_TESTS_LOG) << "File to process:          " << file;

    QString filePath = m_tempDir.filePath(QFileInfo(file).fileName().trimmed());

    qCDebug(DIGIKAM_TESTS_LOG) << "Temporary target file:    " << filePath;

    bool ret = !filePath.isNull();
    QVERIFY(ret);

    // Copy image file in temporary dir.
    QFile::remove(filePath);
    QFile target(file);
    ret = target.copy(filePath);
    QVERIFY(ret);

    QScopedPointer<DMetadata> meta(new DMetadata);
    ret = meta->load(filePath);
    QVERIFY(ret);

    qCDebug(DIGIKAM_TESTS_LOG) << "Add region with face tags in file...";

    QMultiMap<QString, QVariant> faces;

    QString name  = QLatin1String("Bob Marley");
    QRectF rect(10, 100, 60, 80);
    faces.insert(name, QVariant(rect));

    QString name2 = QLatin1String("Alice in wonderland");
    QRectF rect2(20, 40, 90, 70);
    faces.insert(name2, QVariant(rect2));

    ret = meta->setItemFacesMap(faces, true);
    QVERIFY(ret);

    ret = meta->applyChanges();
    QVERIFY(ret);

    qCDebug(DIGIKAM_TESTS_LOG) << "Check if face tags are well assigned in file...";

    QScopedPointer<DMetadata> meta2(new DMetadata);
    ret = meta2->load(filePath);
    QVERIFY(ret);

    QMultiMap<QString, QVariant> faces2;
    ret = meta2->getItemFacesMap(faces2);
    QVERIFY(ret);

    QVERIFY(!faces2.isEmpty());
    QVERIFY(faces2.contains(name));
    QVERIFY(faces2.contains(name2));
    QVERIFY(faces2.value(name)  == rect);
    QVERIFY(faces2.value(name2) == rect2);
    ret = meta2->applyChanges();
    QVERIFY(ret);

    qCDebug(DIGIKAM_TESTS_LOG) << "Clear face tags from file...";

    QScopedPointer<DMetadata> meta3(new DMetadata);
    ret = meta3->load(filePath);
    QVERIFY(ret);

    meta3->removeItemFacesMap();
    ret = meta3->applyChanges();
    QVERIFY(ret);

    qCDebug(DIGIKAM_TESTS_LOG) << "Check if face tags are well removed from file...";

    QScopedPointer<DMetadata> meta4(new DMetadata);
    ret = meta4->load(filePath);
    QVERIFY(ret);

    QMultiMap<QString, QVariant> faces4;
    ret = meta4->getItemFacesMap(faces4);
    QVERIFY(!ret);   // Empty map must be returned
}

void SetXmpFaceTest::testReadUnnamedMwgRegion_data()
{
    QTest::addColumn<QList<int> >("unnamed");

    QTest::newRow("first")  << QList<int>({ 1 });
    QTest::newRow("middle") << QList<int>({ 2 });
    QTest::newRow("last")   << QList<int>({ 3 });
    QTest::newRow("all")    << QList<int>({ 1, 2, 3 });
}

void SetXmpFaceTest::testReadUnnamedMwgRegion()
{
    // An MWG region without a name must not hide the regions after it.
    // See bug 530323.

    QFETCH(QList<int>, unnamed);

    const QString file     = m_originalImageFolder + QLatin1String("nikon-e2100.jpg");
    const QString filePath = m_tempDir.filePath(QLatin1String("unnamed-region.jpg"));

    QFile::remove(filePath);
    QVERIFY(QFile::copy(file, filePath));

    // Regions are written in key order: Alice is region 1, Bob 2, Carol 3.

    const QStringList names = { QLatin1String("Alice"),
                                QLatin1String("Bob"),
                                QLatin1String("Carol") };

    const QList<QRectF> rects = { QRectF(0.10, 0.20, 0.10, 0.10),
                                  QRectF(0.40, 0.20, 0.10, 0.10),
                                  QRectF(0.70, 0.20, 0.10, 0.10) };

    QMultiMap<QString, QVariant> faces;

    for (int i = 0 ; i < names.size() ; ++i)
    {
        faces.insert(names.at(i), QVariant(rects.at(i)));
    }

    QScopedPointer<DMetadata> meta(new DMetadata);
    QVERIFY(meta->load(filePath));
    QVERIFY(meta->setItemFacesMap(faces, true));

    // Keep only the MWG regions, and remove the names to test.

    for (int index = 1 ; index <= names.size() ; ++index)
    {
        const QString winKey = QString::fromLatin1("Xmp.MP.RegionInfo/MPRI:Regions[%1]/MPReg:").arg(index);
        QVERIFY(meta->removeXmpTag((winKey + QLatin1String("PersonDisplayName")).toLatin1().constData()));
        QVERIFY(meta->removeXmpTag((winKey + QLatin1String("Rectangle")).toLatin1().constData()));
    }

    for (int index : std::as_const(unnamed))
    {
        const QString nameKey = QString::fromLatin1("Xmp.mwg-rs.Regions/mwg-rs:RegionList[%1]/mwg-rs:Name").arg(index);
        QVERIFY(meta->removeXmpTag(nameKey.toLatin1().constData()));
    }

    QVERIFY(meta->applyChanges());

    QScopedPointer<DMetadata> meta2(new DMetadata);
    QVERIFY(meta2->load(filePath));

    QMultiMap<QString, QVariant> faces2;
    meta2->getItemFacesMap(faces2);

    QCOMPARE(faces2.size(), names.size() - unnamed.size());

    for (int i = 0 ; i < names.size() ; ++i)
    {
        if (unnamed.contains(i + 1))
        {
            QVERIFY(!faces2.contains(names.at(i)));
        }
        else
        {
            QVERIFY(faces2.contains(names.at(i)));

            // The reader parses the coordinates as float.

            const QRectF rect = faces2.value(names.at(i)).toRectF();

            QVERIFY(qAbs(rect.x()      - rects.at(i).x())      < 0.0001);
            QVERIFY(qAbs(rect.y()      - rects.at(i).y())      < 0.0001);
            QVERIFY(qAbs(rect.width()  - rects.at(i).width())  < 0.0001);
            QVERIFY(qAbs(rect.height() - rects.at(i).height()) < 0.0001);
        }
    }
}

#include "moc_setxmpface_utest.cpp"
