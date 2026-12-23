/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : a minimal ZIP archive writer dedicated to build ODF files.
 *               ODF containers are ZIP archives, as described there:
 *               https://docs.oasis-open.org/office/OpenDocument/V1.3/OpenDocument-v1.3-part3.html
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>

namespace DigikamGenericOdpExportPlugin
{

/**
 * A minimal ZIP archive writer dedicated to create ODF files, as ODP presentation documents.
 *
 * This class does not use any external dependency as KArchive or Qt private API:
 * the ZIP format is written by hand with QDataStream. ODF constraints are honored:
 * - Files are stored without compression. As embedded media are already compressed
 *   (JPEG/PNG images), this does not increase the size of the final archive significantly.
 * - The first archived file must be the 'mimetype' file, as defined by the ODF specification.
 *   The caller is responsible to push this file first with addFile().
 * - File names are encoded with UTF-8, as the corresponding ZIP flag is set.
 *
 * Typical use:
 *
 *      OdpZipWriter zip(QString::fromUtf8("/tmp/slideshow.odp"));
 *      zip.addFile(QString::fromLatin1("mimetype"), QByteArray("application/vnd.oasis.opendocument.presentation"));
 *      zip.addFile(QString::fromLatin1("content.xml"), content.toUtf8());
 *      ...
 *      zip.close();
 *
 * If an error occurs, errorString() return a human readable description of the problem.
 */
class OdpZipWriter
{
public:

    explicit OdpZipWriter(const QString& fileName);
    ~OdpZipWriter();

public:

    /**
     * Add a file to the archive with the contents of a memory buffer.
     * Return false if the operation failed.
     */
    bool addFile(const QString& fileName, const QByteArray& data);

    /**
     * Add a file to the archive, streaming the contents of a seekable QIODevice.
     * The device is read from its current position to its end.
     * The device size must be lower than 4 GiB.
     * Return false if the operation failed.
     */
    bool addFile(const QString& fileName, QIODevice* const device);

    /**
     * Finalize the archive by writing the central directory and the end record.
     * The file is closed after-wards. This method is called by the destructor if required.
     * Return false if the operation failed.
     */
    bool close();

    /**
     * Return true if no error occurred while writing the archive.
     */
    bool success() const;

    /**
     * Return a human readable description of the last error, or an empty string.
     */
    QString errorString() const;

private:

    // Disable copy

    OdpZipWriter(const OdpZipWriter&)            = delete;
    OdpZipWriter& operator=(const OdpZipWriter&) = delete;

private:

    struct CentralEntry
    {
        QString name;
        quint32 crc   = 0;
        quint32 size  = 0;
        quint32 offset = 0;
    };

private:

    /**
     * Write a local file header and stream the file contents.
     */
    bool writeLocalFile(const QString& fileName, QIODevice* const device);

private:

    QFile               m_file;
    QList<CentralEntry> m_entries;
    QString             m_error;
    bool                m_success = false;
    bool                m_closed  = false;
};

} // namespace DigikamGenericOdpExportPlugin
