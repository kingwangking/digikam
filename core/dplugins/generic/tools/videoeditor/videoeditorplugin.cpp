/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-23
 * Description : digiKam plugin to run Video Editor.
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "videoeditorplugin.h"

// Qt includes

#include <QApplication>
#include <QMessageBox>
#include <QPointer>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "videoeditordlg.h"

namespace DigikamGenericVideoEditorPlugin
{

VideoEditorPlugin::VideoEditorPlugin(QObject* const parent)
    : DPluginGeneric(parent)
{
}

void VideoEditorPlugin::cleanUp()
{
    delete m_toolDlg;
}

QString VideoEditorPlugin::name() const
{
    return i18n("Video Editor");
}

QString VideoEditorPlugin::iid() const
{
    return QLatin1String(DPLUGIN_IID);
}

QIcon VideoEditorPlugin::icon() const
{
    // NOTE: use a dedicated icon, distinct from the video slideshow tool.

    return QIcon::fromTheme(QLatin1String("edit-cut"));
}

QString VideoEditorPlugin::description() const
{
    return i18n("A tool to perform basic single-file video editing");
}

QString VideoEditorPlugin::details() const
{
    return i18n("<p>This tool allows users to apply basic editing operations to a video file:</p>"
                "<ul>"
                "<li>Select a region of interest in a long video and trim it losslessly.</li>"
                "<li>Change the video orientation stored in the container metadata.</li>"
                "</ul>"
                "<p>The original file is never modified: the result is saved as a new file "
                "next to the original, and the stream copy keeps the original quality.</p>");
}

QList<DPluginAuthor> VideoEditorPlugin::authors() const
{
    return QList<DPluginAuthor>()
            << DPluginAuthor(QString::fromUtf8("Gilles Caulier"),
                             QString::fromUtf8("caulier dot gilles at gmail dot com"),
                             QString::fromUtf8("(C) 2026"),
                             i18n("Author and Maintainer"))
            ;
}

void VideoEditorPlugin::setup(QObject* const parent)
{
    DPluginAction* const ac = new DPluginAction(parent);
    ac->setIcon(icon());
    ac->setText(i18nc("@action", "Edit Video..."));
    ac->setObjectName(QLatin1String("videoeditor"));
    ac->setActionCategory(DPluginAction::GenericTool);

    connect(ac, SIGNAL(triggered(bool)),
            this, SLOT(slotVideoEditor()));

    addAction(ac);
}

void VideoEditorPlugin::slotVideoEditor()
{
    DInfoInterface* const iface = infoIface(sender());

    QUrl url;

    if (iface)
    {
        url = iface->currentActiveItem();

        if (url.isEmpty())
        {
            const QList<QUrl> selected = iface->currentSelectedItems();

            if (!selected.isEmpty())
            {
                url = selected.first();
            }
        }
    }

    if (url.isEmpty())
    {
        QMessageBox::warning(nullptr, qApp->applicationName(),
                              i18n("Please select a video file first."));
        return;
    }

    if (!reactivateToolDialog(m_toolDlg))
    {
        delete m_toolDlg;
        m_toolDlg = new VideoEditorDlg(nullptr, iface);
        m_toolDlg->setPlugin(this);
        m_toolDlg->setVideo(url);
        m_toolDlg->show();
    }
}

} // namespace DigikamGenericVideoEditorPlugin

#include "moc_videoeditorplugin.cpp"
