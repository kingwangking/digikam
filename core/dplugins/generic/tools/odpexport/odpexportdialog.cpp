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

#include "odpexportdialog_p.h"

// Qt includes

#include <QCoreApplication>
#include <QLocale>
#include <QMessageBox>

// Local includes

#include "digikam_globals.h"
#include "odpwriter.h"

namespace DigikamGenericOdpExportPlugin
{

OdpExportDialog::OdpExportDialog(QObject* const /*parent*/,
                                 DInfoInterface* const iface)
    : DPluginDialog(nullptr, QLatin1String("ODP Export Dialog")),
      d            (new Private)
{
    setWindowTitle(i18nc("@title:window", "Export to ODP Presentation"));
    setModal(false);
    d->spacing = layoutSpacing();

    d->settings.iface = iface;

    // ---

    QWidget* const itemsSel = setupItemsView();
    setupSettingsView();

    // ---

    m_buttons->addButton(QDialogButtonBox::Cancel);
    d->generateBtn = m_buttons->addButton(i18nc("@action:button", "Generate..."),
                                          QDialogButtonBox::AcceptRole);
    d->generateBtn->setDefault(true);

    d->progressBar = new DProgressWdg(this);
    d->progressBar->hide();

    QVBoxLayout* const vlay = new QVBoxLayout(this);
    vlay->addWidget(itemsSel,       10);
    vlay->addWidget(d->tabView,     1);
    vlay->addWidget(d->progressBar);
    vlay->addWidget(m_buttons);
    vlay->setSpacing(d->spacing);
    setLayout(vlay);

    // ---

    connect(m_buttons->button(QDialogButtonBox::Cancel), &QPushButton::clicked,
            this, &OdpExportDialog::reject);

    connect(d->generateBtn, &QPushButton::clicked,
            this, &OdpExportDialog::accept);

    connect(d->progressBar, SIGNAL(signalProgressCanceled()),
            this, SLOT(slotProgressCanceled()));

    // ---

    readSettings();
}

OdpExportDialog::~OdpExportDialog()
{
    delete d;
}

void OdpExportDialog::slotSelectionChanged()
{
    // NOTE: only used to handle the list changes to update the interface in future.

    // TODO
}

void OdpExportDialog::slotProgressCanceled()
{
    d->canceled = true;
}

QString OdpExportDialog::buildCaption(const QUrl& url) const
{
    switch (d->settings.captionType)
    {
        case OdpExportSettings::FileNameCaption:
        {
            return url.fileName();
        }

        case OdpExportSettings::DateTimeCaption:
        {
            if (d->settings.iface)
            {
                DItemInfo info(d->settings.iface->itemInfo(url));

                if (info.dateTime().isValid())
                {
                    return QLocale().toString(info.dateTime(), QLocale::ShortFormat);
                }
            }

            return QString();
        }

        case OdpExportSettings::TitleCommentCaption:
        {
            if (d->settings.iface)
            {
                DItemInfo info(d->settings.iface->itemInfo(url));
                QString caption = info.title();

                if (caption.isEmpty())
                {
                    caption = info.comment();
                }

                if (!caption.isEmpty())
                {
                    return caption;
                }
            }

            return url.fileName();
        }

        default: // NoCaption
        {
            return QString();
        }
    }
}

QString OdpExportDialog::generatePresentation(const QString& odpFilePath)
{
    OdpWriter writer;

    qreal pageW = 0.0;
    qreal pageH = 0.0;
    OdpExportSettings::slideSizeCm((OdpExportSettings::SlideFormat)d->settings.slideFormat, pageW, pageH);

    writer.setPageSizeCm(pageW, pageH);
    writer.setPresentationTitle(d->settings.presentationTitle);
    writer.setAddTitlePage(d->settings.addTitlePage);
    writer.setBackgroundStyle(d->settings.backgroundStyle);
    writer.setJpegQuality(d->settings.jpegQuality);

    for (const QUrl& url : std::as_const(d->settings.inputImages))
    {
        writer.addPage(url, buildCaption(url));
    }

    // Dispatch the progress notifications to the progress manager.

    d->canceled = false;
    d->progressBar->show();
    d->progressBar->reset();
    d->progressBar->setMaximum(100);
    d->progressBar->progressScheduled(i18nc("@info", "ODP Presentation Export"), true, false);

    const bool done = writer.generate(odpFilePath,
                                      [this](int percent)                  // clazy:exclude=lambda-in-connect
                                      {
                                          d->progressBar->setValue(percent);
                                          QCoreApplication::processEvents();
                                      },
                                      [this]()                             // clazy:exclude=lambda-in-connect
                                      {
                                          return d->canceled;
                                      });

    d->progressBar->progressCompleted();
    d->progressBar->hide();

    if (done)
    {
        return QString();
    }

    return writer.errorString();
}

void OdpExportDialog::accept()
{
    const QList<QUrl> urls = d->listView->imageUrls();

    if (urls.isEmpty())
    {
        QMessageBox::information(this, i18nc("@title:window", "ODP Presentation Export"),
                                 i18nc("@info", "No items selected. Please add images to the list first."));
        return;
    }

    d->settings.inputImages = urls;
    d->settings.presentationTitle = d->titleEdit->text();

    QString odpFilePath = d->odpSelector->lineEdit()->text().trimmed();

    if (odpFilePath.isEmpty())
    {
        QMessageBox::information(this, i18nc("@title:window", "ODP Presentation Export"),
                                 i18nc("@info", "No output file selected. Please set the destination ODP file first."));
        return;
    }

    if (!odpFilePath.endsWith(QLatin1String(".odp"), Qt::CaseInsensitive))
    {
        odpFilePath += QLatin1String(".odp");
    }

    d->settings.lastOdpPath = odpFilePath;
    saveSettings();

    // Disable the tool during the processing, as the event loop is polled
    // by the progress notifications to refresh the interface.

    d->generateBtn->setEnabled(false);

    const QString error = generatePresentation(odpFilePath);

    d->generateBtn->setEnabled(true);

    if (error.isEmpty())
    {
        QMessageBox::information(this, i18nc("@title:window", "ODP Presentation Export"),
                                 i18nc("@info", "The presentation has been generated successfully at %1.",
                                       odpFilePath));
        QDialog::accept();
    }
    else
    {
        QMessageBox::warning(this, i18nc("@title:window", "ODP Presentation Export"),
                             i18nc("@info", "The presentation generation has failed or been aborted:\n%1",
                                   error));
    }
}

} // namespace DigikamGenericOdpExportPlugin

#include "moc_odpexportdialog.cpp"
