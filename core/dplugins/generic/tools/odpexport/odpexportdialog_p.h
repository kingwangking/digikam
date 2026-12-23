/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : ODP presentation export tool dialog - private container
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QCheckBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "odpexportdialog.h"
#include "odpexportsettings.h"
#include "ditemslist.h"
#include "dfileselector.h"
#include "dnuminput.h"
#include "dcombobox.h"
#include "dprogresswdg.h"

namespace DigikamGenericOdpExportPlugin
{

class Q_DECL_HIDDEN OdpExportDialog::Private
{

public:

    Private()  = default;
    ~Private() = default;

public:

    int              spacing         = 0;
    bool             canceled        = false;
    DItemsList*      listView        = nullptr;
    QLineEdit*       titleEdit       = nullptr;
    QCheckBox*       titlePageChk    = nullptr;
    DComboBox*       formatCombo     = nullptr;
    DComboBox*       captionCombo    = nullptr;
    DComboBox*       bgCombo         = nullptr;
    DIntNumInput*    qualityInput    = nullptr;
    DFileSelector*   odpSelector     = nullptr;
    QPushButton*     generateBtn     = nullptr;
    DProgressWdg*    progressBar     = nullptr;
    QTabWidget*      tabView         = nullptr;

    OdpExportSettings settings;
};

} // namespace DigikamGenericOdpExportPlugin
