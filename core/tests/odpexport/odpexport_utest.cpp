/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-20
 * Description : unit test for the ODP presentation generator
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

// Qt includes

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QUrl>
#include <QXmlStreamReader>
#include <QTest>

// Local includes

#include "odpwriter.h"

using namespace DigikamGenericOdpExportPlugin;

// ----------------------------------------------------------------------

/**
 * A minimal ZIP central directory reader dedicated to validate the ODP container.
 */
namespace
{

struct ZipEntry
{
    QString  name     = QString();
    quint16  method   = 0;
    quint32  crc      = 0;
    quint32  size     = 0;
    quint32  offset   = 0;
    QByteArray data   = QByteArray();
};

/**
 * Read a little endian 16 bits value at position.
 */
quint16 rd16(const QByteArray& bytes, qint64 pos)
{
    return static_cast<quint16>((static_cast<uchar>(bytes.at(pos))) |
                                (static_cast<uchar>(bytes.at(pos + 1)) << 8));
}

/**
 * Read a little endian 32 bits value at position.
 */
quint32 rd32(const QByteArray& bytes, qint64 pos)
{
    return static_cast<quint32>( (static_cast<uchar>(bytes.at(pos)))        |
                               ((static_cast<uchar>(bytes.at(pos + 1))) <<  8) |
                               ((static_cast<uchar>(bytes.at(pos + 2))) << 16) |
                               ((static_cast<uchar>(bytes.at(pos + 3))) << 24));
}

/**
 * Compute the CRC-32 checksum of a memory block, as defined by the ZIP specification.
 */
quint32 crc32(const uchar* const data, qint64 length)
{
    static quint32 table[256];
    static bool initialized = false;

    if (!initialized)
    {
        for (quint32 i = 0 ; i < 256 ; ++i)
        {
            quint32 c = i;

            for (int k = 0 ; k < 8 ; ++k)
            {
                c = (c & 1) ? (0xEDB88320U ^ (c >> 1)) : (c >> 1);
            }

            table[i] = c;
        }

        initialized = true;
    }

    quint32 crc = 0xFFFFFFFFU;

    for (qint64 i = 0 ; i < length ; ++i)
    {
        crc = table[(crc ^ data[i]) & 0xFFU] ^ (crc >> 8);
    }

    return (crc ^ 0xFFFFFFFFU);
}

/**
 * Parse the ZIP archive contents and fill the list of entries with their data.
 * Return false if the archive structure is not valid.
 */
bool readZipArchive(const QByteArray& bytes, QList<ZipEntry>& entries)
{
    // Find the end of central directory record.

    qint64 eocdPos = -1;

    for (qint64 i = bytes.size() - 22 ; i >= qMax<qint64>(0, bytes.size() - 22 - 65535) ; --i)
    {
        if ((rd32(bytes, i) == 0x06054b50))
        {
            eocdPos = i;
            break;
        }
    }

    if (eocdPos < 0)
    {
        qWarning() << "Cannot find the end of central directory record.";
        return false;
    }

    const quint16 count = rd16(bytes, eocdPos + 10);
    const quint32 cdPos = rd32(bytes, eocdPos + 16);

    qint64 pos = cdPos;

    for (quint16 i = 0 ; i < count ; ++i)
    {
        if (rd32(bytes, pos) != 0x02014b50)
        {
            qWarning() << "Invalid central directory entry signature.";
            return false;
        }

        ZipEntry entry;
        entry.method = rd16(bytes, pos + 10);
        entry.crc    = rd32(bytes, pos + 16);
        entry.size   = rd32(bytes, pos + 24);
        entry.offset = rd32(bytes, pos + 42);

        const quint16 nameLen = rd16(bytes, pos + 28);
        entry.name            = QString::fromUtf8(bytes.constData() + pos + 46, nameLen);

        // Read the local file header and the contents.

        if (rd32(bytes, entry.offset) != 0x04034b50)
        {
            qWarning() << "Invalid local file header signature for" << entry.name;
            return false;
        }

        const quint16 localNameLen = rd16(bytes, entry.offset + 26);
        const quint16 localExtra   = rd16(bytes, entry.offset + 28);
        const qint64  dataPos      = entry.offset + 30 + localNameLen + localExtra;

        entry.data = QByteArray(bytes.constData() + dataPos, static_cast<int>(entry.size));

        const quint32 computed = crc32(reinterpret_cast<const uchar*>(entry.data.constData()), entry.size);

        if (computed != entry.crc)
        {
            qWarning() << "CRC-32 checksum mismatch for" << entry.name;
            return false;
        }

        entries.append(entry);

        pos += 46 + nameLen;
    }

    return true;
}

/**
 * Check that a XML document is well formed.
 */
bool isWellFormedXml(const QByteArray& bytes, const QString& name)
{
    QXmlStreamReader xml(bytes);

    while (!xml.atEnd())
    {
        xml.readNext();
    }

    if (xml.hasError())
    {
        qWarning() << name << "is not well formed:" << xml.errorString();
        return false;
    }

    return true;
}

/**
 * Extract a file contents from the archive entries, or an empty byte array if not found.
 */
QByteArray findEntry(const QList<ZipEntry>& entries, const QString& name)
{
    for (const ZipEntry& entry : std::as_const(entries))
    {
        if (entry.name == name)
        {
            return entry.data;
        }
    }

    return QByteArray();
}

/**
 * Create a test image with a gradient, saved as PNG.
 */
QString createTestImage(const QString& path, int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);

    for (int y = 0 ; y < height ; ++y)
    {
        for (int x = 0 ; x < width ; ++x)
        {
            image.setPixel(x, y, qRgb((x * 255) / width, (y * 255) / height, 128));
        }
    }

    image.save(path, "PNG");

    return path;
}

} // namespace

// ----------------------------------------------------------------------

class OdpExportUtest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void testOdpGeneration();
};

void OdpExportUtest::testOdpGeneration()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    // Create three test images with different sizes, to check the aspect ratio handling.

    const QString img1 = createTestImage(QDir(tmpDir.path()).filePath(QLatin1String("img1.png")), 640, 480);   // 4:3
    const QString img2 = createTestImage(QDir(tmpDir.path()).filePath(QLatin1String("img2.png")), 1280, 720); // 16:9
    const QString img3 = createTestImage(QDir(tmpDir.path()).filePath(QLatin1String("img3.png")), 800, 800);   // 1:1

    // Create a fake movie file: the contents are not decoded by the generator,
    // the file is embedded as-is in the archive.

    const QString movie1 = QDir(tmpDir.path()).filePath(QLatin1String("movie1.mov"));

    {
        QFile movieFile(movie1);
        QVERIFY(movieFile.open(QIODevice::WriteOnly));

        movieFile.write(QByteArray("\x00\x00\x00\x14" "ftypqt  \x00\x00\x00\x00" "mdat", 20));
        movieFile.close();
    }

    const QString odpPath = QDir(tmpDir.path()).filePath(QLatin1String("slideshow.odp"));

    // Generate the presentation.

    OdpWriter writer;
    writer.setPageSizeCm(28.0, 15.75);
    writer.setPresentationTitle(QString::fromUtf8("Test Presentation"));
    writer.setAddTitlePage(true);
    writer.setBackgroundStyle(OdpWriter::DarkBackground);
    writer.setJpegQuality(90);

    writer.addPage(QUrl::fromLocalFile(img1), QString::fromUtf8("First caption"));
    writer.addPage(QUrl::fromLocalFile(img2), QString::fromUtf8("Second <caption> & \"entities\""));
    writer.addPage(QUrl::fromLocalFile(img3), QString());
    writer.addPage(QUrl::fromLocalFile(movie1), QString::fromUtf8("Movie caption"));

    QCOMPARE(writer.pagesCount(), 4);

    int progressCount = 0;

    const bool done = writer.generate(odpPath,
                                      [&progressCount](int percent)
                                      {
                                          ++progressCount;
                                          QVERIFY2((percent >= 0) && (percent <= 100), "Invalid progress value");
                                      });
    QVERIFY2(done, writer.errorString().toUtf8().constData());

    // 2*4 image steps + the final notification.

    QCOMPARE(progressCount, 9);

    qInfo().noquote() << "Generated" << odpPath << QFileInfo(odpPath).size() << "bytes";

    // Validate the ODP container structure.

    QFile file(odpPath);
    QVERIFY(file.open(QIODevice::ReadOnly));

    const QByteArray bytes = file.readAll();
    file.close();

    QList<ZipEntry> entries;
    QVERIFY2(readZipArchive(bytes, entries), "The generated archive is not a valid ZIP file.");

    // The ODF specification wants the 'mimetype' file as first entry, stored without compression.

    QVERIFY(!entries.isEmpty());
    QCOMPARE(entries.first().name, QLatin1String("mimetype"));
    QCOMPARE(entries.first().method, 0);
    QCOMPARE(entries.first().data, QByteArray("application/vnd.oasis.opendocument.presentation"));

    qInfo().noquote() << "Archive entries:" << entries.size();

    for (const ZipEntry& entry : std::as_const(entries))
    {
        qInfo().noquote() << "  -" << entry.name << entry.size << "bytes";
    }

    // The XML parts must be present and well formed.

    const QStringList xmlParts =
    {
        QLatin1String("META-INF/manifest.xml"),
        QLatin1String("content.xml"),
        QLatin1String("styles.xml"),
        QLatin1String("meta.xml")
    };

    for (const QString& part : std::as_const(xmlParts))
    {
        const QByteArray data = findEntry(entries, part);
        QVERIFY2(!data.isEmpty(), qPrintable(QLatin1String("Missing archive entry: ") + part));
        QVERIFY2(isWellFormedXml(data, part), qPrintable(part + QLatin1String(" is not well formed.")));
    }

    // The embedded images must be present and valid.

    const QStringList images =
    {
        QLatin1String("Pictures/img001.png"),
        QLatin1String("Pictures/img002.png"),
        QLatin1String("Pictures/img003.png")
    };

    int imageIndex = 0;

    for (const QString& img : std::as_const(images))
    {
        const QByteArray data = findEntry(entries, img);
        QVERIFY2(!data.isEmpty(), qPrintable(QLatin1String("Missing archive entry: ") + img));

        QImage image;
        QVERIFY2(image.loadFromData(data, "PNG"), qPrintable(QLatin1String("The embedded image is not a valid PNG file: ") + img));

        qInfo().noquote() << "  =" << img << image.size();

        switch (imageIndex)
        {
            case 0: QCOMPARE(image.size(), QSize(640, 480));  break;
            case 1: QCOMPARE(image.size(), QSize(1280, 720)); break;
            case 2: QCOMPARE(image.size(), QSize(800, 800));  break;
            default: break;
        }

        ++imageIndex;
    }

    // The movie must be embedded as-is with its media type in the manifest.

    {
        const QByteArray movieData = findEntry(entries, QLatin1String("Videos/vid004.mov"));
        QCOMPARE(movieData.size(), 20);

        const QByteArray manifest = findEntry(entries, QLatin1String("META-INF/manifest.xml"));
        QVERIFY(manifest.contains("video/quicktime"));
        QVERIFY(manifest.contains("Videos/vid004.mov"));

        qInfo().noquote() << "  =" << QLatin1String("Videos/vid004.mov") << movieData.size() << "bytes (movie)";
    }

    // The presentation must contain one title page plus one page per item,
    // with the background style referenced on each page.

    int pages        = 0;
    int imageFrames  = 0;
    int movieFrames  = 0;
    int pluginParams = 0;
    int styledPages  = 0;
    QXmlStreamReader xml(findEntry(entries, QLatin1String("content.xml")));

    while (!xml.atEnd())
    {
        xml.readNext();

        if (xml.isStartElement())
        {
            if (xml.name() == QLatin1String("page"))
            {
                ++pages;

                if (xml.attributes().value(QLatin1String("urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"),
                                            QLatin1String("style-name")) == QLatin1String("dpPage"))
                {
                    ++styledPages;
                }
            }
            else if ((xml.name() == QLatin1String("image")) &&
                     xml.attributes().value(QLatin1String("http://www.w3.org/1999/xlink"),
                                            QLatin1String("href")).toString().startsWith(QLatin1String("Pictures/")))
            {
                ++imageFrames;
            }
            else if ((xml.name() == QLatin1String("plugin")) &&
                     xml.attributes().value(QLatin1String("http://www.w3.org/1999/xlink"),
                                            QLatin1String("href")).toString().startsWith(QLatin1String("Videos/")))
            {
                ++movieFrames;
            }
            else if (xml.name() == QLatin1String("param"))
            {
                // The Loop, Mute and VolumeDB parameters are expected per movie.

                ++pluginParams;
            }
        }
    }

    QVERIFY(!xml.hasError());

    qInfo().noquote() << "Presentation pages:" << pages
                      << "image frames:" << imageFrames
                      << "movie frames:" << movieFrames
                      << "styled pages:" << styledPages;

    QCOMPARE(pages, 5);
    QCOMPARE(imageFrames, 3);
    QCOMPARE(movieFrames, 1);
    QCOMPARE(pluginParams, 3);
    QCOMPARE(styledPages, 5);
}

QTEST_MAIN(OdpExportUtest)

#include "odpexport_utest.moc"
