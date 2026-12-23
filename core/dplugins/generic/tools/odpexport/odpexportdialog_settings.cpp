/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : ODP presentation export tool dialog - settings methods
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "odpexportdialog_p.h"

// KDE includes

#include <ksharedconfig.h>
#include <kconfiggroup.h>

namespace DigikamGenericOdpExportPlugin
{

void OdpExportDialog::readSettings()
{
    KSharedConfig::Ptr config = KSharedConfig::openConfig();
    KConfigGroup group        = config->group(QLatin1String("ODP Export Dialog Settings"));

    d->settings.readSettings(group);

    d->titleEdit->setText(d->settings.presentationTitle);
    d->formatCombo->setCurrentIndex(d->settings.slideFormat);
    d->captionCombo->setCurrentIndex(d->settings.captionType);
    d->bgCombo->setCurrentIndex((int)d->settings.backgroundStyle);
    d->titlePageChk->setChecked(d->settings.addTitlePage);
    d->qualityInput->setValue(d->settings.jpegQuality);
    d->odpSelector->lineEdit()->setText(d->settings.lastOdpPath);
}

void OdpExportDialog::saveSettings()
{
    d->settings.slideFormat     = d->formatCombo->currentIndex();
    d->settings.captionType     = d->captionCombo->currentIndex();
    d->settings.backgroundStyle = (d->bgCombo->currentIndex() == 1) ? OdpWriter::LightBackground
                                                                    : OdpWriter::DarkBackground;
    d->settings.addTitlePage    = d->titlePageChk->isChecked();
    d->settings.jpegQuality    = d->qualityInput->value();

    KSharedConfig::Ptr config = KSharedConfig::openConfig();
    KConfigGroup group        = config->group(QLatin1String("ODP Export Dialog Settings"));

    d->settings.writeSettings(group);
    config->sync();
}

} // namespace DigikamGenericOdpExportPlugin
