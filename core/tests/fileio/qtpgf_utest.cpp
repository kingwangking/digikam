/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2009-02-04
 * Description : an unit-test to check Qt PGF interface
 *
 * SPDX-FileCopyrightText: 2011-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "qtpgf_utest.h"

// Qt includes

#include <QTest>
#include <QFile>
#include <QBuffer>
#include <QImage>
#include <QTemporaryDir>

// Windows includes

#ifdef Q_OS_WIN
#   include <QScopeGuard>
#   include <windows.h>
#endif

// Local includes

#include "digikam_debug.h"
#include "dtestdatadir.h"
#include "pgfutils.h"

using namespace Digikam;

namespace
{

QImage sampleImage()
{
    QImage img(256, 170, QImage::Format_ARGB32);
    img.fill(qRgba(15, 70, 180, 90));
    img.setPixel(1, 1, qRgba(210, 45, 80, 160));

    return img;
}

} // namespace

QTEST_GUILESS_MAIN(QtPGFTest)

QtPGFTest::QtPGFTest(QObject* const parent)
    : QObject(parent)
{
}

void QtPGFTest::testCreatesNewFile()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QImage img   = sampleImage();
    const QString path = directory.filePath(QStringLiteral("test-\u6f22.pgf"));
    QVERIFY2(PGFUtils::writePGFImageFile(img, path, 0), "Cannot create PGF file");

    QFile file(path);
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));
    QImage decoded;
    QVERIFY(PGFUtils::readPGFImageData(file.readAll(), decoded));
    QCOMPARE(decoded, img);
}

void QtPGFTest::testOverwritesAndTruncates()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QImage img = sampleImage();
    QByteArray expected;
    QVERIFY(PGFUtils::writePGFImageData(img, expected, 0));

    const QByteArray previous(expected.size() + 128, 'x');
    QFile file(directory.filePath(QLatin1String("existing.pgf")));
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
    QCOMPARE(file.write(previous), previous.size());
    file.close();

    QVERIFY2(PGFUtils::writePGFImageFile(img, file.fileName(), 0), "Cannot overwrite PGF file");
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));
    QCOMPARE(file.readAll(), expected);
}

void QtPGFTest::testRejectsNullImage_data()
{
    QTest::addColumn<bool>("existingFile");
    QTest::newRow("fresh")    << false;
    QTest::newRow("existing") << true;
}

void QtPGFTest::testRejectsNullImage()
{
    QFETCH(bool, existingFile);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QByteArray previous("previous contents");
    QFile file(directory.filePath(QLatin1String("destination.pgf")));

    if (existingFile)
    {
        QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
        QCOMPARE(file.write(previous), previous.size());
        file.close();
    }

    QVERIFY(!PGFUtils::writePGFImageFile(QImage(), file.fileName(), 0));

    if (existingFile)
    {
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));
        QCOMPARE(file.readAll(), previous);
    }
    else
    {
        QVERIFY(!file.exists());
    }
}

void QtPGFTest::testRejectsUnavailableDestination()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString unavailable = directory.filePath(QLatin1String("missing/file.pgf"));
    QVERIFY(!PGFUtils::writePGFImageFile(sampleImage(), unavailable, 0));
}

#ifdef Q_OS_WIN

void QtPGFTest::testBlockedWritePreservesFile()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QByteArray previous("previous contents");
    QFile file(directory.filePath(QLatin1String("held-open.pgf")));
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
    QCOMPARE(file.write(previous), previous.size());
    file.close();

    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));
    QVERIFY(!PGFUtils::writePGFImageFile(sampleImage(), file.fileName(), 0));
    QCOMPARE(file.readAll(), previous);
}

void QtPGFTest::testOverwritePreservesAlternateStream()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString path = directory.filePath(QLatin1String("existing.pgf"));

    {
        const HANDLE file = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ | GENERIC_WRITE, 0,
                                        nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(file != INVALID_HANDLE_VALUE);
        const auto closeFile = qScopeGuard([file]() { CloseHandle(file); });

        DWORD flags = 0;
        QVERIFY(GetVolumeInformationByHandleW(file, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0));

        if (!(flags & FILE_NAMED_STREAMS))
        {
            QSKIP("The temporary volume does not support named streams");
        }
    }

    const QByteArray previous("previous alternate stream contents");
    QFile stream(path + QLatin1String(":digikam-test"));
    QVERIFY2(stream.open(QIODevice::WriteOnly), qPrintable(stream.errorString()));
    QCOMPARE(stream.write(previous), previous.size());
    QVERIFY2(stream.flush(), qPrintable(stream.errorString()));
    stream.close();

    QVERIFY2(PGFUtils::writePGFImageFile(sampleImage(), path, 0), "Cannot overwrite PGF file");
    QVERIFY2(stream.open(QIODevice::ReadOnly), "The alternate stream could not be reopened after overwrite");
    QCOMPARE(stream.readAll(), previous);
}

#endif

void QtPGFTest::testQtPGFIface()
{
    clock_t    start, end;
    QImage     img;
    QByteArray pgfData, jpgData, pngData;

    // QImage => PGF conversion

    qCDebug(DIGIKAM_TESTS_LOG) << "Using LibPGF version: " << PGFUtils::libPGFVersion();

    QString fname = DTestDataDir::TestData(QString::fromUtf8("core/tests/fileio"))
                       .root().path() + QLatin1String("/test.png");
    qCDebug(DIGIKAM_TESTS_LOG) << "Test Data File:" << fname;

    QVERIFY2(img.load(fname, "PNG"), "Cannot load PNG test image");

    qCDebug(DIGIKAM_TESTS_LOG) << "Generate PGF file using data stream";

    start = clock();

    // Write QImage as PGF file using data stream.

    QVERIFY2(PGFUtils::writePGFImageData(img, pgfData, 0, true),
             "Cannot write PGF data stream");

    end   = clock();

    qCDebug(DIGIKAM_TESTS_LOG) << "PGF Encoding time: " << double(end - start)/CLOCKS_PER_SEC << " s";

    // Write PGF file.

    QFile file(QLatin1String("test-datastream.pgf"));

    QVERIFY2(file.open(QIODevice::WriteOnly),
             "Cannot open PGF file to write");

    QDataStream stream(&file);
    stream.writeRawData(pgfData.data(), pgfData.size());
    file.close();

    // PGF => QImage conversion

    qCDebug(DIGIKAM_TESTS_LOG) << "Load PGF file generated by data stream";

    start = clock();

    QVERIFY2(PGFUtils::readPGFImageData(pgfData, img, true),
             "Cannot load PGF data stream to bytearray");

    end   = clock();

    QVERIFY2(img.save(QLatin1String("test2.png"), "PNG"),
             "Cannot generate second test PNG image");

    qCDebug(DIGIKAM_TESTS_LOG) << "PGF Decoding time: " << double(end - start)/CLOCKS_PER_SEC << " s";

    // JPEG tests for comparisons.

    QVERIFY2(img.load(fname, "PNG"), "Cannot load PNG test image");

    qCDebug(DIGIKAM_TESTS_LOG) << "Generate JPG file to compare performances";

    start = clock();

    QBuffer buffer(&jpgData);
    buffer.open(QIODevice::WriteOnly);

    // Here we will use JPEG quality = 85 to reduce artifacts.

    QVERIFY2(img.save(&buffer, "JPEG", 85),
             "Cannot save JPEG version");  // Here we will use JPEG quality = 85 to reduce artifacts.

    QVERIFY2(!jpgData.isNull(), "JPEG data stream is null");

    end   = clock();

    qCDebug(DIGIKAM_TESTS_LOG) << "JPG Encoding time: " << double(end - start)/CLOCKS_PER_SEC << " s";

    start = clock();

    buffer.open(QIODevice::ReadOnly);
    QVERIFY2(img.load(&buffer, "JPEG"),
             "Cannot load JPEG data stream to byte array");

    end   = clock();

    qCDebug(DIGIKAM_TESTS_LOG) << "JPG Decoding time: " << double(end - start)/CLOCKS_PER_SEC << " s";

    // PNG tests for comparisons.

    QVERIFY2(img.load(fname, "PNG"), "Cannot load PNG test image");

    qCDebug(DIGIKAM_TESTS_LOG) << "Generate PNG file to compare performances";

    start = clock();

    QBuffer buffer2(&pngData);
    buffer2.open(QIODevice::WriteOnly);
    QVERIFY2(img.save(&buffer2, "PNG", 100),
             "Cannot load PNG data stream to byte array");

    QVERIFY2(!pngData.isNull(), "PNG data stream is null");

    end   = clock();

    qCDebug(DIGIKAM_TESTS_LOG) << "PNG Encoding time: " << double(end - start)/CLOCKS_PER_SEC << " s";

    start = clock();

    buffer2.open(QIODevice::ReadOnly);
    QVERIFY2(img.load(&buffer2, "PNG"),
             "Cannot load PNG data stream to byte array");

    QVERIFY2(!pngData.isNull(), "PNG data stream is null");

    end   = clock();

    qCDebug(DIGIKAM_TESTS_LOG) << "PNG Decoding time: " << double(end - start)/CLOCKS_PER_SEC << " s";
}

#include "moc_qtpgf_utest.cpp"
