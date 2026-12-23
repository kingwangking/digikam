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

#include "odpexportsettings.h"

// Qt includes

#include <QStandardPaths>

// KDE includes

#include <kconfiggroup.h>

namespace DigikamGenericOdpExportPlugin
{

void OdpExportSettings::slideSizeCm(SlideFormat format, qreal& wCm, qreal& hCm)
{
    switch (format)
    {
        case R4_3:
        {
            wCm = 25.4;
            hCm = 19.05;
            break;
        }

        case R3_2:
        {
            wCm = 25.4;
            hCm = 16.93;
            break;
        }

        case A4_LANDSCAPE:
        {
            wCm = 29.7;
            hCm = 21.0;
            break;
        }

        default: // R16_9
        {
            // NOTE: this is the standard 16:9 screen size used by LibreOffice Impress,
            // not the 13.333 x 7.5 inches widescreen format: this way, the slides are
            // rendered with the same page size, even if the page layout defined in the
            // styles.xml part is not applied by the presentation application.

            wCm = 28.0;
            hCm = 15.75;
            break;
        }
    }
}

void OdpExportSettings::readSettings(const KConfigGroup& group)
{
    presentationTitle = group.readEntry("PresentationTitle", QString());
    slideFormat       = group.readEntry("SlideFormat",       (int)R16_9);
    captionType       = group.readEntry("CaptionType",       (int)FileNameCaption);
    backgroundStyle   = (OdpWriter::BackgroundStyle)group.readEntry("BackgroundStyle",
                                                                     (int)OdpWriter::DarkBackground);
    addTitlePage      = group.readEntry("AddTitlePage", true);
    jpegQuality       = group.readEntry("JpegQuality",  90);
    lastOdpPath       = group.readEntry("LastOdpPath",
                                       QString(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
                                       + QLatin1String("/digikam-presentation.odp")));

    slideFormat = qBound<int>((int)R16_9, slideFormat, (int)LastSlideFormat - 1);
    captionType = qBound<int>((int)NoCaption, captionType, (int)LastCaptionType - 1);
    jpegQuality = qBound(1, jpegQuality, 100);
}

void OdpExportSettings::writeSettings(KConfigGroup& group)
{
    group.writeEntry("PresentationTitle", presentationTitle);
    group.writeEntry("SlideFormat",       slideFormat);
    group.writeEntry("CaptionType",       captionType);
    group.writeEntry("BackgroundStyle",   (int)backgroundStyle);
    group.writeEntry("AddTitlePage",      addTitlePage);
    group.writeEntry("JpegQuality",        jpegQuality);
    group.writeEntry("LastOdpPath",        lastOdpPath);
}

} // namespace DigikamGenericOdpExportPlugin
