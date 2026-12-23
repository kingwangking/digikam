/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : a generator of ODP presentation documents from images.
 *               ODP is the ISO/IEC 26300 OpenDocument Presentation format,
 *               see https://docs.oasis-open.org/office/OpenDocument/V1.3/
 *               The tool does not require any external dependency as LibreOffice
 *               to build the file: an ODP file is a ZIP archive with XML contents.
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QList>
#include <QString>
#include <QSize>
#include <QUrl>

// C++ includes

#include <functional>

namespace DigikamGenericOdpExportPlugin
{

/**
 * The ODP presentation generator.
 *
 * The presentation is built as a list of pages, each one showing an image
 * centered in the slide with an optional caption on top. A title page can be
 * added as first slide. The final ODP file is a standard ZIP archive following
 * the OpenDocument specification, which can be opened with LibreOffice Impress,
 * Calligra Stage, or any ODF-compliant application.
 *
 * Images already encoded as PNG or JPEG are embedded as-is. Other file formats
 * (HEIF, AVIF, TIFF, WEBP, RAW files, ...) are transcoded to JPEG through the digiKam
 * image loaders (DImg), with the quality set by setJpegQuality().
 *
 * Movie files (MOV, MP4, AVI, MKV, WEBM, ...) are embedded as-is in the document,
 * without any decoding: the ODF format supports video items rendered by the
 * presentation application, encoded with a draw:plugin element as LibreOffice does
 * with its native Insert Audio or Video feature.
 *
 * Typical use:
 *
 *      OdpWriter writer;
 *      writer.setPageSizeCm(28.0, 15.75);
 *      writer.setPresentationTitle(QString::fromUtf8("My presentation"));
 *      writer.setAddTitlePage(true);
 *      writer.addPage(QUrl::fromLocalFile(QString::fromUtf8("/tmp/1.jpg")), QString::fromUtf8("caption"));
 *      ...
 *      if (!writer.generate(QString::fromUtf8("/tmp/slides.odp")))
 *      {
 *          qWarning() << writer.errorString();
 *      }
 */
class OdpWriter
{
public:

    /**
     * The background style of the slides.
     */
    enum BackgroundStyle
    {
        DarkBackground = 0,
        LightBackground
    };

public:

    OdpWriter()  = default;
    ~OdpWriter() = default;

public:

    /**
     * Set the page size in centimeters. Usual sizes are 28.0 x 15.75 cm for 16:9 slides
     * and 25.4 x 19.05 cm for 4:3 slides.
     */
    void setPageSizeCm(qreal wCm, qreal hCm);

    /**
     * Set the presentation title, shown on the optional title page
     * and stored in the document metadata.
     */
    void setPresentationTitle(const QString& title);

    /**
     * Add a title page as first slide. Default: false.
     */
    void setAddTitlePage(bool add);

    /**
     * Set the slides background style. Default: dark.
     */
    void setBackgroundStyle(BackgroundStyle style);

    /**
     * Set the JPEG compression quality [1..100] used when an image must be transcoded.
     * Default: 90.
     */
    void setJpegQuality(int quality);

    /**
     * Add a new page at the end of the presentation with an image and an optional caption.
     * A null caption does not render a caption frame, and the image uses the whole slide.
     */
    void addPage(const QUrl& imageUrl, const QString& caption = QString());

    /**
     * Return the count of image pages already added.
     */
    int pagesCount() const;

    /**
     * Generate the ODP document at the given file path.
     * The parent directory must exist and be writable.
     * progress is an optional callback notified with the percentage of completion [0..100].
     * cancelRequested is an optional callback returning true when the operation must be aborted;
     * in this case the partially written file is removed and false is returned.
     * Return true if the file has been generated successfully, else errorString() gives details.
     */
    bool generate(const QString& odpFilePath,
                  const std::function<void(int)>& progress       = std::function<void(int)>(),
                  const std::function<bool()>&    cancelRequested = std::function<bool()>());

    /**
     * Return a human readable description of the last error, or an empty string.
     */
    QString errorString() const;

private:

    // Disable copy

    OdpWriter(const OdpWriter&)            = delete;
    OdpWriter& operator=(const OdpWriter&) = delete;

private:

    class Page
    {
    public:

        QUrl    url     = QUrl();
        QString caption = QString();
    };

    class PreparedImage
    {
    public:

        QString sourcePath = QString();
        QString storeName  = QString();
        QString mimeType   = QString();
        QSize   size       = QSize();
        bool    isMovie    = false;
    };

private:

    /**
     * Resolve the image to embed: PNG/JPEG files are used as-is, others are transcoded to JPEG
     * in the temporary directory. Return false if the image cannot be read.
     */
    bool prepareImage(const Page& page, int index, const QString& tmpDirPath, PreparedImage& out);

    /**
     * Build the XML parts of the ODP document.
     */
    QString buildContentXml(const QList<PreparedImage>& prepared)   const;
    QString buildStylesXml()                                        const;
    QString buildMetaXml()                                          const;
    QString buildManifestXml(const QList<PreparedImage>& prepared)  const;

private:

    qreal                 m_pageW       = 28.0;                         ///< Page width in cm.
    qreal                 m_pageH       = 15.75;                        ///< Page height in cm.
    QString               m_title       = QString();                    ///< Presentation title.
    bool                  m_addTitle    = false;                        ///< Add a title page.
    BackgroundStyle       m_bgStyle     = DarkBackground;               ///< Slides background.
    int                   m_jpegQuality = 90;                           ///< JPEG compression [1..100].
    QList<Page>           m_pages;                                       ///< Ordered list of pages.
    QString               m_error       = QString();                    ///< Last error.
};

} // namespace DigikamGenericOdpExportPlugin
