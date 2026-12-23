/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : ODP presentation export settings container.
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
#include <QUrl>

// Local includes

#include "dinfointerface.h"
#include "odpwriter.h"

class KConfigGroup;

using namespace Digikam;

namespace DigikamGenericOdpExportPlugin
{

class OdpExportSettings
{

public:

    /**
     * The slide format, i.e. the page size of the presentation.
     */
    enum SlideFormat
    {
        R16_9 = 0,          ///< 28 x 15.75 cm - widescreen presentation.
        R4_3,               ///< 25.4   x 19.05 cm - standard presentation.
        R3_2,               ///< 25.4   x 16.93  cm - photo ratio presentation.
        A4_LANDSCAPE,       ///< 29.7   x 21     cm - A4 landscape, to print slides.
        LastSlideFormat
    };

    /**
     * The caption shown on top of each slide.
     */
    enum CaptionType
    {
        NoCaption = 0,
        FileNameCaption,
        DateTimeCaption,
        TitleCommentCaption,
        LastCaptionType
    };

public:

    OdpExportSettings()  = default;
    ~OdpExportSettings() = default;

public:

    /**
     * Return the page size in centimeters for the given slide format.
     */
    static void slideSizeCm(SlideFormat format, qreal& wCm, qreal& hCm);

    /**
     * Read and write settings in config file between sessions.
     */
    void readSettings(const KConfigGroup& group);
    void writeSettings(KConfigGroup& group);

public:

    QString                   presentationTitle = QString();                 ///< Presentation title.
    int                       slideFormat       = R16_9;                     ///< Slide format ID.
    int                       captionType       = FileNameCaption;          ///< Caption type ID.
    OdpWriter::BackgroundStyle backgroundStyle = OdpWriter::DarkBackground; ///< Slides background style.
    bool                      addTitlePage      = true;                      ///< Add a title page.
    int                       jpegQuality       = 90;                        ///< JPEG compression [1..100].
    QString                   lastOdpPath       = QString();                 ///< Last ODP file path used.
    QList<QUrl>               inputImages;                                  ///< Ordered list of images to export.
    DInfoInterface*           iface             = nullptr;                   ///< Plugin host interface.
};

} // namespace DigikamGenericOdpExportPlugin
