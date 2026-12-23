/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2008-12-26
 * Description : a tool to export items to Facebook web service
 *
 * Copyright (C) 2008-2009 by Luka Renko <lure at kubuntu dot org>
 * Copyright (C) 2008-2021 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * This program is free software; you can redistribute it
 * and/or modify it under the terms of the GNU General
 * Public License as published by the Free Software Foundation;
 * either version 2, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * ============================================================ */

#include "fbwidget.h"

// Qt includes

#include <QLabel>
#include <QSpinBox>
#include <QCheckBox>
#include <QGroupBox>
#include <QRadioButton>
#include <QButtonGroup>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QComboBox>
#include <QApplication>
#include <QStyle>
#include <QMessageBox>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "ditemslist.h"
#include "dprogresswdg.h"
#include "wstoolutils.h"

namespace DigikamGenericFaceBookPlugin
{

FbWidget::FbWidget(QWidget* const parent,
                   DInfoInterface* const iface,
                   const QString& toolName)
    : WSSettingsWidget(parent, iface, toolName),
      m_clientId(nullptr),
      m_clientSecret(nullptr)
{
    getUploadBox()->hide();
    getSizeBox()->hide();

    connect(getReloadBtn(), SIGNAL(clicked()),
            this, SLOT(slotReloadAlbumsRequest()));

    // -- Facebook OAuth credentials (see bug #182838)

    QGroupBox* const credBox      = new QGroupBox(i18n("Facebook"), getSettingsBox());
    QGridLayout* const credLayout = new QGridLayout(credBox);

    QLabel* const idLbl           = new QLabel(i18n("App ID:"), credBox);
    m_clientId                   = new QLineEdit(credBox);
    m_clientId->setClearButtonEnabled(true);

    QLabel* const secretLbl      = new QLabel(i18n("App Secret:"), credBox);
    m_clientSecret               = new QLineEdit(credBox);
    m_clientSecret->setEchoMode(QLineEdit::Password);
    m_clientSecret->setClearButtonEnabled(true);

    QPushButton* const credInfoBtn = new QPushButton(
        QIcon::fromTheme(QLatin1String("dialog-information")),
        i18nc("@action: button", "How to Create your own Credentials..."),
        credBox);

    connect(credInfoBtn, &QPushButton::clicked, this, [this]()
    {
        QMessageBox::information(this,
            i18nc("@title: window", "Facebook OAuth Credentials"),
            i18nc("@info",
                "Facebook has blocked the shared digiKam application used by this tool "
                "(see https://bugs.kde.org/show_bug.cgi?id=182838).\n\n"
                "You can create your own Facebook application online for free:\n\n"
                "1. Create an application at https://developers.facebook.com/apps "
                "(type \"None\" or \"Business\", no special product is required).\n"
                "2. In \"Facebook Login\" for this product, in the \"Settings\" section, "
                "add \"http://localhost:8000/\" to the \"Valid OAuth Redirect URIs\".\n"
                "3. In \"Settings\" -> \"Basic\", copy the App ID and the App Secret "
                "in the tool settings, and log-in again.\n\n"
                "While your application stays in the \"Development\" mode, the login only "
                "works with the Facebook accounts registered as application roles "
                "(administrators, developers or testers). This is enough to export photos "
                "to your own account: no App Review by Facebook is required."));
    });

    credLayout->addWidget(idLbl,          0, 0, 1, 1);
    credLayout->addWidget(m_clientId,    0, 1, 1, 1);
    credLayout->addWidget(secretLbl,     1, 0, 1, 1);
    credLayout->addWidget(m_clientSecret, 1, 1, 1, 1);
    credLayout->addWidget(credInfoBtn,  2, 0, 1, 2);
    credLayout->setColumnStretch(1, 10);

    QStringList creds = WSToolUtils::readUserCredentials(QLatin1String("Facebook"));

    if (creds.size() == 2)
    {
        m_clientId->setText(creds.at(0));
        m_clientSecret->setText(creds.at(1));
    }

    connect(m_clientId, SIGNAL(editingFinished()),
            this, SLOT(slotSaveUserCredentials()));

    connect(m_clientSecret, SIGNAL(editingFinished()),
            this, SLOT(slotSaveUserCredentials()));

    addWidgetToSettingsBox(credBox);
}

FbWidget::~FbWidget()
{
}

void FbWidget::updateLabels(const QString& name, const QString& url)
{
    QString web(QLatin1String("https://www.facebook.com"));

    if (!url.isEmpty())
        web = url;

    getHeaderLbl()->setText(QString::fromLatin1(
        "<b><h2><a href='%1'>"
        "<font color=\"#3B5998\">Facebook</font>"
        "</a></h2></b>").arg(web));
    if (name.isEmpty())
    {
        getUserNameLabel()->clear();
    }
    else
    {
        getUserNameLabel()->setText(QString::fromLatin1("<b>%1</b>").arg(name));
    }
}

void FbWidget::slotReloadAlbumsRequest()
{
    Q_EMIT reloadAlbums(0);
}

void FbWidget::slotSaveUserCredentials()
{
    WSToolUtils::saveUserCredentials(QLatin1String("Facebook"),
                                     m_clientId->text(),
                                     m_clientSecret->text());
}

} // namespace DigikamGenericFaceBookPlugin
