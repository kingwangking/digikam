/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : a minimal ZIP archive writer dedicated to build ODF files.
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "odpzipwriter.h"

// Qt includes

#include <QBuffer>
#include <QDataStream>
#include <QDateTime>
#include <QIODevice>

namespace DigikamGenericOdpExportPlugin
{

namespace
{

/**
 * CRC-32 lookup table for the ZIP file format, initialized once.
 */
struct Crc32Table
{
    quint32 t[256];

    Crc32Table()
    {
        for (quint32 i = 0 ; i < 256 ; ++i)
        {
            quint32 c = i;

            for (int k = 0 ; k < 8 ; ++k)
            {
                c = (c & 1) ? (0xEDB88320U ^ (c >> 1)) : (c >> 1);
            }

            t[i] = c;
        }
    }
};

const Crc32Table& crcTable()
{
    static const Crc32Table table;
    return table;
}

/**
 * Update a running CRC-32 checksum with a memory block.
 * The running checksum starts at 0xFFFFFFFF and the final value
 * is the running checksum XORed with 0xFFFFFFFF, as defined by the ZIP specification.
 */
quint32 crc32Update(quint32 crc, const uchar* const data, qint64 length)
{
    for (qint64 i = 0 ; i < length ; ++i)
    {
        crc = crcTable().t[(crc ^ data[i]) & 0xFFU] ^ (crc >> 8);
    }

    return crc;
}

/**
 * Convert the current date-time to the MS-DOS binary format used by the ZIP file entries.
 */
void dosDateTime(quint16& dosTime, quint16& dosDate)
{
    const QDateTime now = QDateTime::currentDateTime();

    dosTime = static_cast<quint16>((now.time().hour()   << 11) |
                                   (now.time().minute() <<  5) |
                                   (now.time().second() >>  1));

    dosDate = static_cast<quint16>(((now.date().year() - 1980) << 9) |
                                   (now.date().month()        << 5) |
                                    now.date().day());
}

} // namespace

// ----------------------------------------------------------------------

OdpZipWriter::OdpZipWriter(const QString& fileName)
{
    m_file.setFileName(fileName);

    if (!m_file.open(QIODevice::WriteOnly))
    {
        m_error = QString::fromUtf8("Cannot open file %1 for writing.").arg(fileName);
        return;
    }

    m_success = true;
}

OdpZipWriter::~OdpZipWriter()
{
    if (!m_closed)
    {
        close();
    }
}

bool OdpZipWriter::success() const
{
    return m_success;
}

QString OdpZipWriter::errorString() const
{
    return m_error;
}

bool OdpZipWriter::addFile(const QString& fileName, const QByteArray& data)
{
    QBuffer buffer;
    buffer.setData(data);

    if (!buffer.open(QIODevice::ReadOnly))
    {
        m_error = QString::fromUtf8("Cannot read the contents of file %1.").arg(fileName);
        return false;
    }

    return writeLocalFile(fileName, &buffer);
}

bool OdpZipWriter::addFile(const QString& fileName, QIODevice* const device)
{
    if (!device)
    {
        m_error = QString::fromUtf8("Null device to archive file %1.").arg(fileName);
        return false;
    }

    if (device->isSequential())
    {
        m_error = QString::fromUtf8("The device to archive file %1 is not seekable.").arg(fileName);
        return false;
    }

    return writeLocalFile(fileName, device);
}

bool OdpZipWriter::writeLocalFile(const QString& fileName, QIODevice* const device)
{
    if (!m_success)
    {
        return false;
    }

    if (m_closed)
    {
        m_error = QString::fromUtf8("The archive is already closed.");
        return false;
    }

    if (!device->isOpen() && !device->open(QIODevice::ReadOnly))
    {
        m_error = QString::fromUtf8("Cannot read the contents of file %1.").arg(fileName);
        return false;
    }

    const qint64 size64 = device->size();

    if (size64 > 0xFFFFFFFFLL)
    {
        m_error = QString::fromUtf8("File %1 is too large to be archived.").arg(fileName);
        return false;
    }

    const quint32    size         = static_cast<quint32>(size64);
    const QByteArray name8        = fileName.toUtf8();
    const qint64     localOffset  = m_file.pos();
    quint16          dosTime      = 0;
    quint16          dosDate      = 0;

    dosDateTime(dosTime, dosDate);

    QDataStream stream(&m_file);
    stream.setByteOrder(QDataStream::LittleEndian);

    // Write the local file header with a zeroed CRC placeholder, patched after-wards.
    // The CRC-32 field is located at offset 14 in the local file header.

    stream << quint32(0x04034b50)             // local file header signature
           << quint16(20)                     // version needed to extract
           << quint16(0x0800)                 // general purpose flags: UTF-8 file name
           << quint16(0)                      // compression method: stored
           << dosTime
           << dosDate
           << quint32(0)                      // CRC-32 placeholder
           << size                            // compressed size
           << size                            // uncompressed size
           << quint16(name8.size())
           << quint16(0);                     // extra field length

    stream.writeRawData(name8.constData(), name8.size());

    // Stream the file contents by chunks, updating the running CRC-32 checksum.

    quint32    crc  = 0xFFFFFFFFU;
    QByteArray buf(1024 * 1024, Qt::Uninitialized);

    for (qint64 rest = size64 ; rest > 0 ; )
    {
        const qint64 chunk = qMin<qint64>(rest, buf.size());
        const qint64 read  = device->read(buf.data(), chunk);

        if (read <= 0)
        {
            m_error = QString::fromUtf8("Cannot read the contents of file %1.").arg(fileName);
            return false;
        }

        crc = crc32Update(crc, reinterpret_cast<const uchar*>(buf.constData()), read);

        if (stream.writeRawData(buf.constData(), read) != read)
        {
            m_error = QString::fromUtf8("Cannot write the contents of file %1.").arg(fileName);
            return false;
        }

        rest -= read;
    }

    const quint32 finalCrc = (crc ^ 0xFFFFFFFFU);

    // Patch the local file header with the final CRC-32 checksum.

    const qint64 endPos = m_file.pos();

    if (!m_file.seek(localOffset + 14))
    {
        m_error = QString::fromUtf8("Cannot update the header of file %1.").arg(fileName);
        return false;
    }

    stream << finalCrc;

    m_file.seek(endPos);

    CentralEntry entry;
    entry.name   = fileName;
    entry.crc    = finalCrc;
    entry.size   = size;
    entry.offset = static_cast<quint32>(localOffset);
    m_entries.append(entry);

    return true;
}

bool OdpZipWriter::close()
{
    if (m_closed)
    {
        return m_success;
    }

    m_closed = true;

    if (!m_success)
    {
        return false;
    }

    const qint64 cdOffset = m_file.pos();

    quint16 dosTime = 0;
    quint16 dosDate = 0;
    dosDateTime(dosTime, dosDate);

    QDataStream stream(&m_file);
    stream.setByteOrder(QDataStream::LittleEndian);

    // Central directory.

    for (const CentralEntry& entry : std::as_const(m_entries))
    {
        const QByteArray name8 = entry.name.toUtf8();

        stream << quint32(0x02014b50)         // central directory signature
               << quint16(20)                  // version made by
               << quint16(20)                  // version needed to extract
               << quint16(0x0800)              // general purpose flags: UTF-8 file name
               << quint16(0)                   // compression method: stored
               << dosTime
               << dosDate
               << entry.crc
               << entry.size                   // compressed size
               << entry.size                   // uncompressed size
               << quint16(name8.size())
               << quint16(0)                   // extra field length
               << quint16(0)                   // file comment length
               << quint16(0)                   // disk number start
               << quint16(0)                   // internal file attributes
               << quint32(0)                   // external file attributes
               << entry.offset;

        stream.writeRawData(name8.constData(), name8.size());
    }

    const qint64 cdSize = m_file.pos() - cdOffset;

    if (m_entries.size() > 0xFFFF)
    {
        m_error = QString::fromUtf8("Too many files to archive.");
        m_success = false;
        return false;
    }

    // End of central directory record.

    stream << quint32(0x06054b50)             // end of central directory signature
           << quint16(0)                      // number of this disk
           << quint16(0)                      // disk with the start of the central directory
           << quint16(m_entries.size())       // total entries in this disk
           << quint16(m_entries.size())       // total entries
           << quint32(cdSize)
           << quint32(cdOffset)
           << quint16(0);                     // ZIP file comment length

    m_file.close();

    return m_success;
}

} // namespace DigikamGenericOdpExportPlugin
