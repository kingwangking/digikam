/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-19
 * Description : a plugin to export items to ODP presentation.
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "odpexportplugin.h"

// Qt includes

#include <QPointer>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "odpexportdialog.h"

namespace DigikamGenericOdpExportPlugin
{

OdpExportPlugin::OdpExportPlugin(QObject* const parent)
    : DPluginGeneric(parent)
{
}

void OdpExportPlugin::cleanUp()
{
    delete m_toolDlg;
}

QString OdpExportPlugin::name() const
{
    return i18n("ODP Presentation Export");
}

QString OdpExportPlugin::iid() const
{
    return QLatin1String(DPLUGIN_IID);
}

QIcon OdpExportPlugin::icon() const
{
    return QIcon::fromTheme(QLatin1String("x-office-presentation"));
}

QString OdpExportPlugin::description() const
{
    return i18n("A tool to export images as ODP presentation");
}

QString OdpExportPlugin::details() const
{
    return i18n("<p>This tool allows users to generate a presentation in the OpenDocument "
                "Presentation format (ODP) from a list of images.</p>"
                "<p>Items to export can be selected one by one and reordered as necessary. "
                "Each slide shows an image with an optional caption, and a title page can "
                "be added at the beginning of the presentation.</p>"
                "<p>The ODP format is standardized by the ISO/IEC 26300 specification. "
                "The document is generated directly by the tool, without any external "
                "dependency as LibreOffice installed on your computer, and can be edited "
                "after-wards with any ODF-compliant office application.</p>");
}

QString OdpExportPlugin::handbookSection() const
{
    return QLatin1String("post_processing");
}

QString OdpExportPlugin::handbookChapter() const
{
    return QLatin1String("odp_export");
}

QList<DPluginAuthor> OdpExportPlugin::authors() const
{
    return QList<DPluginAuthor>()
            << DPluginAuthor(QString::fromUtf8("Wilbert Berendsen"),
                             QString::fromUtf8("wilbert at kde dot org"),
                             QString::fromUtf8("(C) 2004"),
                             i18n("Original Feature Request Author"))
            << DPluginAuthor(QString::fromUtf8("Gilles Caulier"),
                             QString::fromUtf8("caulier dot gilles at gmail dot com"),
                             QString::fromUtf8("(C) 2026"),
                             i18n("Developer and Maintainer"))
            ;
}

void OdpExportPlugin::setup(QObject* const parent)
{
    DPluginAction* const ac = new DPluginAction(parent);
    ac->setIcon(icon());
    ac->setText(i18nc("@action", "Create ODP Presentation..."));
    ac->setObjectName(QLatin1String("odpexport"));
    ac->setActionCategory(DPluginAction::GenericTool);

    connect(ac, SIGNAL(triggered(bool)),
            this, SLOT(slotOdpExport()));

    addAction(ac);
}

void OdpExportPlugin::slotOdpExport()
{
    if (!reactivateToolDialog(m_toolDlg))
    {
        delete m_toolDlg;
        m_toolDlg = new OdpExportDialog(nullptr, infoIface(sender()));
        m_toolDlg->setPlugin(this);
        m_toolDlg->show();
    }
}

} // namespace DigikamGenericOdpExportPlugin

#include "moc_odpexportplugin.cpp"
