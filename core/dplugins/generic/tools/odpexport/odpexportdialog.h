/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : ODP presentation export tool dialog
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QUrl>

// Local includes

#include "dinfointerface.h"
#include "dplugindialog.h"

using namespace Digikam;

namespace DigikamGenericOdpExportPlugin
{

class OdpExportDialog : public DPluginDialog
{
    Q_OBJECT

public:

    explicit OdpExportDialog(QObject* const parent, DInfoInterface* const iface = nullptr);
    ~OdpExportDialog()              override;

private Q_SLOTS:

    void accept()                   override;
    void slotSelectionChanged();
    void slotProgressCanceled();

private:

    // Settings methods - odpexportdialog_settings.cpp

    void readSettings();
    void saveSettings();

    // Views methods - odpexportdialog_views.cpp

    QWidget* setupItemsView();
    void setupSettingsView();

    // Utils

    /**
     * Return an empty string if the presentation has been generated successfully,
     * else a human readable description of the error.
     */
    QString buildCaption(const QUrl& url) const;
    QString generatePresentation(const QString& odpFilePath);

private:

    /// @note disabled
    explicit OdpExportDialog(QWidget*) = delete;

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace DigikamGenericOdpExportPlugin
