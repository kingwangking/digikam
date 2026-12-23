/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : ODP presentation export tool dialog - views methods
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "odpexportdialog_p.h"

namespace DigikamGenericOdpExportPlugin
{

QWidget* OdpExportDialog::setupItemsView()
{
    d->listView = new DItemsList(this);
    d->listView->setObjectName(QLatin1String("OdpExport ImagesList"));
    d->listView->setControlButtonsPlacement(DItemsList::ControlButtonsRight);
    d->listView->setControlButtons(DItemsList::Add      | DItemsList::Remove |
                                   DItemsList::MoveUp   | DItemsList::MoveDown |
                                   DItemsList::Clear    | DItemsList::Load    |
                                   DItemsList::Save);
    d->listView->setAllowRAW(true);       // NOTE: RAW files are transcoded to JPEG through DImg, as other image formats.
    d->listView->setIface(d->settings.iface);

    // Add all items currently selected in application.

    d->listView->loadImagesFromCurrentSelection();

    connect(d->listView, SIGNAL(signalImageListChanged()),
            this, SLOT(slotSelectionChanged()));

    return d->listView;
}

void OdpExportDialog::setupSettingsView()
{
    QWidget* const settings        = new QWidget(this);
    QGridLayout* const grid        = new QGridLayout(settings);

    QLabel* const titleLbl         = new QLabel(i18nc("@label", "Presentation Title:"), settings);
    d->titleEdit                   = new QLineEdit(settings);
    titleLbl->setBuddy(d->titleEdit);

    QLabel* const formatLbl        = new QLabel(i18nc("@label", "Slide Format:"), settings);
    d->formatCombo                 = new DComboBox(settings);
    d->formatCombo->addItem(i18nc("@item:inlistbox", "16:9 Widescreen"));
    d->formatCombo->addItem(i18nc("@item:inlistbox", "4:3 Standard"));
    d->formatCombo->addItem(i18nc("@item:inlistbox", "3:2 Photo"));
    d->formatCombo->addItem(i18nc("@item:inlistbox", "A4 Landscape"));
    formatLbl->setBuddy(d->formatCombo->combo());

    QLabel* const captionLbl        = new QLabel(i18nc("@label", "Slide Caption:"), settings);
    d->captionCombo                = new DComboBox(settings);
    d->captionCombo->addItem(i18nc("@item:inlistbox", "No Caption"));
    d->captionCombo->addItem(i18nc("@item:inlistbox", "File Name"));
    d->captionCombo->addItem(i18nc("@item:inlistbox", "Date and Time"));
    d->captionCombo->addItem(i18nc("@item:inlistbox", "Title or Comment"));
    captionLbl->setBuddy(d->captionCombo->combo());

    QLabel* const bgLbl            = new QLabel(i18nc("@label", "Slides Background:"), settings);
    d->bgCombo                     = new DComboBox(settings);
    d->bgCombo->addItem(i18nc("@item:inlistbox", "Dark"));
    d->bgCombo->addItem(i18nc("@item:inlistbox", "Light"));
    bgLbl->setBuddy(d->bgCombo->combo());

    d->titlePageChk                = new QCheckBox(i18nc("@option", "Add a Title Page as First Slide"), settings);

    QLabel* const qualityLbl       = new QLabel(i18nc("@label", "JPEG Compression:"), settings);
    d->qualityInput                = new DIntNumInput(settings);
    d->qualityInput->setRange(1, 100, 1);
    d->qualityInput->setDefaultValue(90);
    d->qualityInput->setSuffix(QLatin1String("%"));
    qualityLbl->setBuddy(d->qualityInput);

    QLabel* const outputLbl        = new QLabel(i18nc("@label", "Output File:"), settings);
    d->odpSelector                 = new DFileSelector(settings);
    d->odpSelector->setFileDlgMode(QFileDialog::AnyFile);
    d->odpSelector->setFileDlgFilter(i18nc("@item:inlistbox ODP file filter", "ODP Presentation (*.odp)"));
    d->odpSelector->setFileDlgTitle(i18nc("@title:window", "Select the Destination ODP File"));
    outputLbl->setBuddy(d->odpSelector->lineEdit());

    QLabel* const explanation      = new QLabel(settings);
    explanation->setOpenExternalLinks(true);
    explanation->setWordWrap(true);
    explanation->setFrameStyle(QFrame::Box | QFrame::Plain);
    explanation->setText(i18nc("@info",
        "This tool generates a presentation in the OpenDocument Presentation format (ODP), "
        "which can be opened with LibreOffice Impress or any ODF-compliant application. "
        "The file is generated directly, without any external dependency installed on your computer."));

    // ---

    grid->addWidget(titleLbl,      0, 0, 1, 1);
    grid->addWidget(d->titleEdit,  0, 1, 1, 1);
    grid->addWidget(formatLbl,    1, 0, 1, 1);
    grid->addWidget(d->formatCombo, 1, 1, 1, 1);
    grid->addWidget(captionLbl,   2, 0, 1, 1);
    grid->addWidget(d->captionCombo, 2, 1, 1, 1);
    grid->addWidget(bgLbl,        3, 0, 1, 1);
    grid->addWidget(d->bgCombo,   3, 1, 1, 1);
    grid->addWidget(d->titlePageChk, 4, 0, 1, 2);
    grid->addWidget(qualityLbl,   5, 0, 1, 1);
    grid->addWidget(d->qualityInput, 5, 1, 1, 1);
    grid->addWidget(outputLbl,    6, 0, 1, 1);
    grid->addWidget(d->odpSelector, 6, 1, 1, 1);
    grid->addWidget(explanation,  7, 0, 1, 2);
    grid->setRowStretch(8, 10);
    grid->setContentsMargins(d->spacing, d->spacing, d->spacing, d->spacing);
    grid->setSpacing(d->spacing);

    // ---

    d->tabView = new QTabWidget(this);
    d->tabView->addTab(settings, i18nc("@title:tab", "Settings"));
}

} // namespace DigikamGenericOdpExportPlugin
