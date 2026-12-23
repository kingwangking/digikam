/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : a generator of ODP presentation documents from images.
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "odpwriter.h"

// Qt includes

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QTemporaryDir>

// Local includes

#include "odpzipwriter.h"
#include "dimg.h"
#include "iccmanager.h"

namespace DigikamGenericOdpExportPlugin
{

namespace
{

const QString ODP_MIMETYPE = QString::fromLatin1("application/vnd.oasis.opendocument.presentation");

/**
 * The XML namespaces used in the ODF parts of the document.
 */
const QLatin1String ODF_NAMESPACES("xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
                                   "xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
                                   "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" "
                                   "xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" "
                                   "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" "
                                   "xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" "
                                   "xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                                   "xmlns:presentation=\"urn:oasis:names:tc:opendocument:xmlns:presentation:1.0\" "
                                   "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
                                   "xmlns:meta=\"urn:oasis:names:tc:opendocument:xmlns:meta:1.0\" "
                                   "office:version=\"1.3\"");

/**
 * Escape a string to be safely embedded in a XML contents or attribute value.
 */
QString escapeXml(const QString& text)
{
    QString t = text;
    t.replace(QLatin1Char('&'),  QLatin1String("&amp;"))
     .replace(QLatin1Char('<'),  QLatin1String("&lt;"))
     .replace(QLatin1Char('>'),  QLatin1String("&gt;"))
     .replace(QLatin1Char('"'),  QLatin1String("&quot;"))
     .replace(QLatin1Char('\''), QLatin1String("&apos;"));
    return t;
}

/**
 * Format a length in centimeters as expected by the ODF attributes.
 */
QString cm(qreal value)
{
    return QString::number(value, 'f', 3) + QLatin1String("cm");
}

/**
 * Compute the image frame geometry to fit an image centered inside a slide area,
 * preserving the aspect ratio.
 */
void fitFrame(qreal x, qreal y, qreal w, qreal h, const QSize& imgSize,
              qreal& fx, qreal& fy, qreal& fw, qreal& fh)
{
    if (!imgSize.isValid() || (imgSize.width() < 1) || (imgSize.height() < 1))
    {
        fx = x;
        fy = y;
        fw = w;
        fh = h;
        return;
    }

    const qreal ratio = qreal(imgSize.width()) / qreal(imgSize.height());

    fw = w;
    fh = w / ratio;

    if (fh > h)
    {
        fh = h;
        fw = h * ratio;
    }

    fx = x + (w - fw) / 2.0;
    fy = y + (h - fh) / 2.0;
}

/**
 * Return the ODF media type for a movie file suffix, or an empty string if the
 * suffix does not design a movie file. The file is embedded as-is: no decoding
 * is done by the tool, the presentation application renders the movie itself.
 */
QString movieMimeType(const QString& suffix)
{
    if ((suffix == QLatin1String("mov")) || (suffix == QLatin1String("qt")))
    {
        return QLatin1String("video/quicktime");
    }

    if ((suffix == QLatin1String("mp4"))  || (suffix == QLatin1String("m4v")) ||
        (suffix == QLatin1String("mpg4")) || (suffix == QLatin1String("mp4v")))
    {
        return QLatin1String("video/mp4");
    }

    if (suffix == QLatin1String("avi"))
    {
        return QLatin1String("video/x-msvideo");
    }

    if (suffix == QLatin1String("mkv"))
    {
        return QLatin1String("video/x-matroska");
    }

    if (suffix == QLatin1String("webm"))
    {
        return QLatin1String("video/webm");
    }

    if ((suffix == QLatin1String("mpg")) || (suffix == QLatin1String("mpeg")) ||
        (suffix == QLatin1String("mpe")))
    {
        return QLatin1String("video/mpeg");
    }

    if (suffix == QLatin1String("wmv"))
    {
        return QLatin1String("video/x-ms-wmv");
    }

    if (suffix == QLatin1String("3gp"))
    {
        return QLatin1String("video/3gpp");
    }

    return QString();
}

} // namespace

// ----------------------------------------------------------------------

void OdpWriter::setPageSizeCm(qreal wCm, qreal hCm)
{
    if ((wCm > 1.0) && (hCm > 1.0))
    {
        m_pageW = wCm;
        m_pageH = hCm;
    }
}

void OdpWriter::setPresentationTitle(const QString& title)
{
    m_title = title;
}

void OdpWriter::setAddTitlePage(bool add)
{
    m_addTitle = add;
}

void OdpWriter::setBackgroundStyle(BackgroundStyle style)
{
    m_bgStyle = style;
}

void OdpWriter::setJpegQuality(int quality)
{
    m_jpegQuality = qBound(1, quality, 100);
}

void OdpWriter::addPage(const QUrl& imageUrl, const QString& caption)
{
    Page page;
    page.url     = imageUrl;
    page.caption = caption;
    m_pages.append(page);
}

int OdpWriter::pagesCount() const
{
    return m_pages.size();
}

QString OdpWriter::errorString() const
{
    return m_error;
}

bool OdpWriter::prepareImage(const Page& page, int index, const QString& tmpDirPath, PreparedImage& out)
{
    const QString path   = page.url.toLocalFile();
    const QString suffix = QFileInfo(path).suffix().toLower();

    // Movie files are embedded as-is, without any decoding: the ODF format supports
    // video items rendered by the presentation application with a dedicated draw:movie
    // element, as LibreOffice does with its native Insert Audio or Video feature.

    const QString movieMime = movieMimeType(suffix);

    if (!movieMime.isEmpty())
    {
        out.isMovie    = true;
        out.storeName  = QString::fromLatin1("Videos/vid%1.%2").arg(index, 3, 10, QLatin1Char('0')).arg(suffix);
        out.mimeType   = movieMime;
        out.sourcePath = path;

        return true;
    }

    // PNG and JPEG files are embedded as-is: no transcoding, no quality loss, fast I/O.
    // The file type is checked from the file suffix, as DImg loaders do.

    if ((suffix == QLatin1String("png")) || (suffix == QLatin1String("jpg")) || (suffix == QLatin1String("jpeg")))
    {
        QImageReader reader(path);
        reader.setAutoTransform(true);

        QSize size = reader.size();

        if (!size.isValid())
        {
            // The size cannot be probed: decode the image to get the dimensions.

            QImage image;

            if (!reader.read(&image))
            {
                m_error = QString::fromUtf8("Cannot decode image %1: %2.").arg(path, reader.errorString());
                return false;
            }

            size = image.size();
        }

        out.storeName  = QString::fromLatin1("Pictures/img%1.%2").arg(index, 3, 10, QLatin1Char('0'))
                                                              .arg((suffix == QLatin1String("png")) ? QLatin1String("png")
                                                                                                   : QLatin1String("jpg"));
        out.mimeType   = (suffix == QLatin1String("png")) ? QLatin1String("image/png") : QLatin1String("image/jpeg");
        out.sourcePath = path;
        out.size       = size;

        return true;
    }

    // Other file formats (HEIF, AVIF, TIFF, WEBP, RAW files, ...) are transcoded to JPEG
    // through DImg, which uses the digiKam image loaders dedicated for these formats.
    // QImageReader cannot be used here, as the image codecs available to Qt are not
    // the same than the ones bundled with the application.

    Digikam::DImg dimg;

    if (!dimg.load(path, false, true, false, false) || dimg.isNull())
    {
        m_error = QString::fromUtf8("Cannot decode image %1 with the digiKam image loaders.").arg(path);
        return false;
    }

    // Convert the image to sRGB before to transcode, as the slide show does not
    // handle the color profiles embedded in the items.

    Digikam::IccManager manager(dimg);
    manager.transformToSRGB();

    const QImage image = dimg.copyQImage();

    const QString target = QDir(tmpDirPath).filePath(QString::fromLatin1("img%1.jpg").arg(index, 3, 10, QLatin1Char('0')));
    QImageWriter writer(target, QByteArray("jpg"));
    writer.setQuality(m_jpegQuality);

    if (!writer.write(image))
    {
        m_error = QString::fromUtf8("Cannot transcode image %1: %2.").arg(path, writer.errorString());
        return false;
    }

    out.storeName  = QString::fromLatin1("Pictures/img%1.jpg").arg(index, 3, 10, QLatin1Char('0'));
    out.mimeType   = QLatin1String("image/jpeg");
    out.sourcePath = target;
    out.size       = image.size();

    return true;
}

QString OdpWriter::buildStylesXml() const
{
    const QString bgColor = (m_bgStyle == DarkBackground) ? QLatin1String("#101018")
                                                          : QLatin1String("#ffffff");

    // NOTE: this part follows the same structure than a styles.xml file generated by
    // LibreOffice, to be sure that the presentation application will apply the page size
    // and the background color. All attributes used there are defined by the ODF schema:
    // a fo:margin shortcut as example is not supported by page-layout-properties and
    // can lead the whole file to be rejected at import.

    return QString::fromLatin1(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<office:document-styles %1>\n"
        "  <office:automatic-styles>\n"
        "    <style:page-layout style:name=\"PM0\">\n"
        "      <style:page-layout-properties fo:page-width=\"%2\" fo:page-height=\"%3\" "
        "style:print-orientation=\"landscape\" "
        "fo:margin-top=\"0cm\" fo:margin-bottom=\"0cm\" fo:margin-left=\"0cm\" fo:margin-right=\"0cm\"/>\n"
        "    </style:page-layout>\n"
        "    <style:style style:name=\"dp1\" style:family=\"drawing-page\">\n"
        "      <style:drawing-page-properties presentation:background-visible=\"true\" "
        "presentation:background-objects-visible=\"true\" "
        "draw:fill-color=\"%4\" "
        "presentation:display-footer=\"false\" "
        "presentation:display-page-number=\"false\"/>\n"
        "    </style:style>\n"
        "  </office:automatic-styles>\n"
        "  <office:master-styles>\n"
        "    <style:master-page style:name=\"Default\" style:page-layout-name=\"PM0\" draw:style-name=\"dp1\"/>\n"
        "  </office:master-styles>\n"
        "</office:document-styles>\n"
           )
           .arg(ODF_NAMESPACES,
                cm(m_pageW),
                cm(m_pageH),
                bgColor);
}

QString OdpWriter::buildMetaXml() const
{
    return QString::fromLatin1(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<office:document-meta %1>\n"
        "  <office:meta>\n"
        "    <meta:generator>digiKam/ODP Export Plugin</meta:generator>\n"
        "    <dc:title>%2</dc:title>\n"
        "  </office:meta>\n"
        "</office:document-meta>\n"
           )
           .arg(ODF_NAMESPACES,
                escapeXml(m_title));
}

QString OdpWriter::buildManifestXml(const QList<PreparedImage>& prepared) const
{
    QString entries = QString::fromLatin1(
        "  <manifest:file-entry manifest:full-path=\"/\" manifest:version=\"1.3\" manifest:media-type=\"%1\"/>\n"
        "  <manifest:file-entry manifest:full-path=\"content.xml\" manifest:media-type=\"text/xml\"/>\n"
        "  <manifest:file-entry manifest:full-path=\"styles.xml\" manifest:media-type=\"text/xml\"/>\n"
        "  <manifest:file-entry manifest:full-path=\"meta.xml\" manifest:media-type=\"text/xml\"/>\n"
           )
           .arg(ODP_MIMETYPE);

    for (const PreparedImage& img : std::as_const(prepared))
    {
        entries += QString::fromLatin1("  <manifest:file-entry manifest:full-path=\"%1\" manifest:media-type=\"%2\"/>\n")
                       .arg(img.storeName,
                            img.mimeType);
    }

    return QString::fromLatin1(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<manifest:manifest xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" manifest:version=\"1.3\">\n"
        "%1"
        "</manifest:manifest>\n"
           )
           .arg(entries);
}

QString OdpWriter::buildContentXml(const QList<PreparedImage>& prepared) const
{
    const qreal margin   = 1.0;   // cm
    const qreal captionH = 1.5;   // cm

    const QString captionColor = (m_bgStyle == DarkBackground) ? QLatin1String("#e8e8f0")
                                                               : QLatin1String("#202020");

    const QString titleColor   = (m_bgStyle == DarkBackground) ? QLatin1String("#ffffff")
                                                               : QLatin1String("#101010");

    // Automatic styles.

    // NOTE: the slide background is defined by a drawing-page style embedded in this
    // content.xml part, not only by the master page from styles.xml: some presentation
    // applications do not apply the master page of generated files at import, and the
    // styles defined in the contents are always applied.

    const QString pageBgColor = (m_bgStyle == DarkBackground) ? QLatin1String("#101018")
                                                              : QLatin1String("#ffffff");

    QString autoStyles = QString::fromLatin1(
        "    <style:style style:name=\"dpPage\" style:family=\"drawing-page\">\n"
        "      <style:drawing-page-properties draw:fill-color=\"%1\" "
        "presentation:display-footer=\"false\" presentation:display-page-number=\"false\"/>\n"
        "    </style:style>\n"
        "    <style:style style:name=\"grImage\" style:family=\"graphic\">\n"
        "      <style:graphic-properties draw:stroke=\"none\" draw:fill=\"none\"/>\n"
        "    </style:style>\n"
        "    <style:style style:name=\"grCaption\" style:family=\"graphic\">\n"
        "      <style:graphic-properties draw:stroke=\"none\" draw:fill=\"none\" "
        "                                 draw:textarea-vertical-align=\"middle\" fo:padding=\"0.1cm\"/>\n"
        "    </style:style>\n"
        "    <style:style style:name=\"P1\" style:family=\"paragraph\">\n"
        "      <style:paragraph-properties fo:text-align=\"center\"/>\n"
        "      <style:text-properties fo:color=\"%2\" fo:font-size=\"40pt\" fo:font-weight=\"bold\"/>\n"
        "    </style:style>\n"
        "    <style:style style:name=\"P2\" style:family=\"paragraph\">\n"
        "      <style:paragraph-properties fo:text-align=\"center\"/>\n"
        "      <style:text-properties fo:color=\"%3\" fo:font-size=\"20pt\"/>\n"
        "    </style:style>\n"
           )
           .arg(pageBgColor,
                titleColor,
                captionColor);

    // Pages.

    QString pages;
    int pageNumber = 0;

    if (m_addTitle)
    {
        ++pageNumber;

        const qreal w = qMin<qreal>(24.0, m_pageW - 2.0 * margin);
        const qreal h = 3.0;

        pages += QString::fromLatin1(
            "    <draw:page draw:name=\"page%1\" draw:master-page-name=\"Default\" draw:style-name=\"dpPage\">\n"
            "      <draw:frame draw:style-name=\"grCaption\" svg:x=\"%2\" svg:y=\"%3\" svg:width=\"%4\" svg:height=\"%5\">\n"
            "        <draw:text-box>\n"
            "          <text:p text:style-name=\"P1\">%6</text:p>\n"
            "        </draw:text-box>\n"
            "      </draw:frame>\n"
            "    </draw:page>\n"
                   )
                   .arg(QString::number(pageNumber),
                        cm((m_pageW - w) / 2.0),
                        cm((m_pageH - h) / 2.0),
                        cm(w),
                        cm(h),
                        escapeXml(m_title));
    }

    for (int imgIndex = 0 ; imgIndex < prepared.size() ; ++imgIndex)
    {
        ++pageNumber;

        const PreparedImage& img     = prepared.at(imgIndex);
        const Page&         page    = m_pages.at(imgIndex);
        const bool          withCap = !page.caption.isEmpty();

        qreal areaX = margin;
        qreal areaY = margin;
        qreal areaW = m_pageW - 2.0 * margin;
        qreal areaH = m_pageH - 2.0 * margin;

        QString pageXml = QString::fromLatin1(
            "    <draw:page draw:name=\"page%1\" draw:master-page-name=\"Default\" draw:style-name=\"dpPage\">\n"
                           )
                           .arg(QString::number(pageNumber));

        if (withCap)
        {
            pageXml += QString::fromLatin1(
                "      <draw:frame draw:style-name=\"grCaption\" svg:x=\"%1\" svg:y=\"%2\" svg:width=\"%3\" svg:height=\"%4\">\n"
                "        <draw:text-box>\n"
                "          <text:p text:style-name=\"P2\">%5</text:p>\n"
                "        </draw:text-box>\n"
                "      </draw:frame>\n"
                       )
                       .arg(cm(margin),
                            cm(margin),
                            cm(areaW),
                            cm(captionH),
                            escapeXml(page.caption));

            areaY += captionH;
            areaH -= captionH;
        }

        qreal fx = 0.0, fy = 0.0, fw = 0.0, fh = 0.0;

        // NOTE: the movie dimensions are not known by the tool: a 16:9 area is used,
        // which fits the usual video ratios and the widescreen slide format.

        fitFrame(areaX, areaY, areaW, areaH, img.isMovie ? QSize(16, 9) : img.size, fx, fy, fw, fh);

        if (img.isMovie)
        {
            // NOTE: the movie items are encoded with a draw:plugin element, as LibreOffice
            // does with its native Insert Audio or Video feature: a draw:movie element is
            // defined by the ODF specification, but the presentation import does not
            // handle it. The media file is embedded in the archive, as the images do.

            pageXml += QString::fromLatin1(
                "      <draw:frame draw:style-name=\"grImage\" svg:x=\"%1\" svg:y=\"%2\" svg:width=\"%3\" svg:height=\"%4\">\n"
                "        <draw:plugin xlink:href=\"%5\" xlink:type=\"simple\" xlink:show=\"embed\" xlink:actuate=\"onLoad\" "
                "draw:mime-type=\"%6\">\n"
                "          <draw:param draw:name=\"Loop\" draw:value=\"false\"/>\n"
                "          <draw:param draw:name=\"Mute\" draw:value=\"false\"/>\n"
                "          <draw:param draw:name=\"VolumeDB\" draw:value=\"0\"/>\n"
                "        </draw:plugin>\n"
                "      </draw:frame>\n"
                "    </draw:page>\n"
                       )
                       .arg(cm(fx),
                            cm(fy),
                            cm(fw),
                            cm(fh),
                            img.storeName,
                            img.mimeType);
        }
        else
        {
            pageXml += QString::fromLatin1(
                "      <draw:frame draw:style-name=\"grImage\" svg:x=\"%1\" svg:y=\"%2\" svg:width=\"%3\" svg:height=\"%4\">\n"
                "        <draw:image xlink:href=\"%5\" xlink:type=\"simple\" xlink:show=\"embed\" xlink:actuate=\"onLoad\" "
                "draw:mime-type=\"%6\"><text:p/></draw:image>\n"
                "      </draw:frame>\n"
                "    </draw:page>\n"
                       )
                       .arg(cm(fx),
                            cm(fy),
                            cm(fw),
                            cm(fh),
                            img.storeName,
                            img.mimeType);
        }

        pages += pageXml;
    }

    return QString::fromLatin1(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<office:document-content %1>\n"
        "  <office:automatic-styles>\n"
        "%2"
        "  </office:automatic-styles>\n"
        "  <office:body>\n"
        "    <office:presentation>\n"
        "%3"
        "    </office:presentation>\n"
        "  </office:body>\n"
        "</office:document-content>\n"
           )
           .arg(ODF_NAMESPACES,
                autoStyles,
                pages);
}

bool OdpWriter::generate(const QString& odpFilePath,
                         const std::function<void(int)>& progress,
                         const std::function<bool()>& cancelRequested)
{
    m_error.clear();

    if (m_pages.isEmpty())
    {
        m_error = QString::fromUtf8("No images to export.");
        return false;
    }

    if (cancelRequested && cancelRequested())
    {
        m_error = QString::fromUtf8("The operation has been canceled.");
        return false;
    }

    QTemporaryDir tmpDir;

    if (!tmpDir.isValid())
    {
        m_error = QString::fromUtf8("Cannot create a temporary directory.");
        return false;
    }

    // Resolve and prepare all images to embed.

    QList<PreparedImage> prepared;
    prepared.reserve(m_pages.size());

    const int totalSteps = (2 * m_pages.size()) + 1;
    int step             = 0;

    for (int i = 0 ; i < m_pages.size() ; ++i)
    {
        PreparedImage out;

        if (!prepareImage(m_pages.at(i), i + 1, tmpDir.path(), out))
        {
            return false;
        }

        prepared.append(out);

        ++step;

        if (progress)
        {
            progress(step * 100 / totalSteps);
        }

        if (cancelRequested && cancelRequested())
        {
            m_error = QString::fromUtf8("The operation has been canceled.");
            return false;
        }
    }

    // Build the ODP file as a ZIP archive.

    OdpZipWriter zip(odpFilePath);

    // NOTE: the 'mimetype' file must be the first entry in the archive, without compression.

    zip.addFile(QLatin1String("mimetype"), ODP_MIMETYPE.toLatin1());
    zip.addFile(QLatin1String("META-INF/manifest.xml"), buildManifestXml(prepared).toUtf8());
    zip.addFile(QLatin1String("content.xml"),           buildContentXml(prepared).toUtf8());
    zip.addFile(QLatin1String("styles.xml"),            buildStylesXml().toUtf8());
    zip.addFile(QLatin1String("meta.xml"),              buildMetaXml().toUtf8());

    if (!zip.success())
    {
        m_error = zip.errorString();
        QFile::remove(odpFilePath);
        return false;
    }

    for (const PreparedImage& img : std::as_const(prepared))
    {
        QFile file(img.sourcePath);

        if (!zip.addFile(img.storeName, &file))
        {
            m_error = zip.errorString();
            file.close();
            QFile::remove(odpFilePath);
            return false;
        }

        file.close();

        ++step;

        if (progress)
        {
            progress(step * 100 / totalSteps);
        }

        if (cancelRequested && cancelRequested())
        {
            m_error = QString::fromUtf8("The operation has been canceled.");
            QFile::remove(odpFilePath);
            return false;
        }
    }

    if (!zip.close())
    {
        m_error = zip.errorString();
        QFile::remove(odpFilePath);
        return false;
    }

    if (progress)
    {
        progress(100);
    }

    return true;
}

} // namespace DigikamGenericOdpExportPlugin
