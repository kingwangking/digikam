/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2009-02-04
 * Description : an unit-test to load PGF file scaled to QImage
 *
 * SPDX-FileCopyrightText: 2011-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "pgfscaled_utest.h"

// Qt includes

#include <QTest>
#include <QFile>
#include <QIODevice>
#include <QImage>
#include <QTemporaryDir>

// Windows includes

#ifdef Q_OS_WIN
#   include <QScopeGuard>
#   include <windows.h>
#endif

// Local includes

#include "dtestdatadir.h"
#include "pgfutils.h"

using namespace Digikam;

namespace
{

constexpr int previewSize = 1280;

QString fixturePath()
{
    return DTestDataDir::TestData(QString::fromUtf8("core/tests/fileio"))
                        .root().filePath(QLatin1String("4324477432.pgf"));
}

bool writeTruncatedInput(QFile& file)
{
    if (!file.open(QIODevice::WriteOnly))
    {
        return false;
    }

    // The signature passes the probe, but libPGF needs the rest of the header.
    const bool written = (file.write("PGF", 3) == 3) && file.flush();
    file.close();

    return written;
}

} // namespace

QTEST_GUILESS_MAIN(PGFScaledTest)

PGFScaledTest::PGFScaledTest(QObject* const parent)
    : QObject(parent)
{
}

void PGFScaledTest::testPGFScaled()
{
    QImage img;
    QVERIFY2(PGFUtils::loadPGFScaled(img, fixturePath(), previewSize), "Cannot load PGF scaled file");
    QCOMPARE(img.size(), QSize(2016, 1512));
    QCOMPARE(img.format(), QImage::Format_RGB32);
}

void PGFScaledTest::testAllowsAnotherReader()
{
    QFile file(fixturePath());
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));

    QImage img;
    QVERIFY2(PGFUtils::loadPGFScaled(img, file.fileName(), previewSize),
             "Cannot load PGF while another reader holds the file open");
}

void PGFScaledTest::testRejectsMissingInput()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QImage img;
    QVERIFY(!PGFUtils::loadPGFScaled(img, directory.filePath(QLatin1String("missing.pgf")), previewSize));
}

void PGFScaledTest::testRejectsTruncatedInput()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QFile file(directory.filePath(QLatin1String("truncated.pgf")));
    QVERIFY2(writeTruncatedInput(file), qPrintable(file.errorString()));

    QImage img;
    QVERIFY(!PGFUtils::loadPGFScaled(img, file.fileName(), previewSize));
}

#ifdef Q_OS_WIN

void PGFScaledTest::testRejectsOpenWriter()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const QString path = directory.filePath(QLatin1String("input.pgf"));
    QVERIFY(QFile::copy(fixturePath(), path));

    HANDLE writer = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    QVERIFY(writer != INVALID_HANDLE_VALUE);
    const auto closeWriter = qScopeGuard([writer]() { CloseHandle(writer); });

    QImage img;
    QVERIFY(!PGFUtils::loadPGFScaled(img, path, previewSize));
}

void PGFScaledTest::testReleasesInputHandle_data()
{
    QTest::addColumn<bool>("validInput");
    QTest::newRow("afterSuccess")     << true;
    QTest::newRow("afterDecodeError") << false;
}

void PGFScaledTest::testReleasesInputHandle()
{
    QFETCH(bool, validInput);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QFile file(directory.filePath(QLatin1String("input.pgf")));

    if (validInput)
    {
        QVERIFY2(QFile::copy(fixturePath(), file.fileName()), "Cannot copy PGF fixture");
    }
    else
    {
        QVERIFY2(writeTruncatedInput(file), qPrintable(file.errorString()));
    }

    QImage img;
    QCOMPARE(PGFUtils::loadPGFScaled(img, file.fileName(), previewSize), validInput);
    // On Windows a leaked read handle without delete sharing would block the rename.
    QVERIFY2(file.rename(directory.filePath(QLatin1String("renamed.pgf"))), qPrintable(file.errorString()));
}

#endif

#include "moc_pgfscaled_utest.cpp"
