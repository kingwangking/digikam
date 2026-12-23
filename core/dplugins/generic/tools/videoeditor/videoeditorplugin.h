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

#pragma once

// Qt includes

#include <QPointer>

// Local includes

#include "dplugingeneric.h"

#define DPLUGIN_IID "org.kde.digikam.plugin.generic.VideoEditor"

using namespace Digikam;

namespace DigikamGenericVideoEditorPlugin
{

class VideoEditorDlg;

class VideoEditorPlugin : public DPluginGeneric
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID DPLUGIN_IID)
    Q_INTERFACES(Digikam::DPluginGeneric)

public:

    explicit VideoEditorPlugin(QObject* const parent = nullptr);
    ~VideoEditorPlugin()              override = default;

    QString name()                 const override;
    QString iid()                  const override;
    QIcon   icon()                 const override;
    QString details()              const override;
    QString description()          const override;
    QList<DPluginAuthor> authors() const override;

    void setup(QObject* const) override;
    void cleanUp()                       override;

private Q_SLOTS:

    void slotVideoEditor();

private:

    QPointer<VideoEditorDlg> m_toolDlg;
};

} // namespace DigikamGenericVideoEditorPlugin
