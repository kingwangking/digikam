/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2013-11-18
 * Description : a tool to export items to Google web services
 *
 * SPDX-FileCopyrightText: 2013      by Pankaj Kumar <me at panks dot me>
 * SPDX-FileCopyrightText: 2013-2020 by Caulier Gilles <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "gswidget.h"

// Qt includes

#include <QLabel>
#include <QIcon>
#include <QSpinBox>
#include <QCheckBox>
#include <QGroupBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QRadioButton>
#include <QButtonGroup>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPushButton>
#include <QApplication>
#include <QComboBox>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "wstoolutils.h"

namespace DigikamGenericGoogleServicesPlugin
{

GSWidget::GSWidget(QWidget* const parent,
                   DInfoInterface* const iface,
                   const GoogleService& service,
                   const QString& serviceName)
    : WSSettingsWidget(parent, iface, serviceName),
      m_service       (service)
{
    QGroupBox* const leafBox = new QGroupBox(QLatin1String(""), getSettingsBox());

    if (m_service == GoogleService::GPhotoExport)
    {
        QGridLayout* leafLayout   = new QGridLayout(leafBox);
        m_tagsBGrp                = new QButtonGroup(leafBox);
        QSpacerItem* const spacer = new QSpacerItem(1, 10, QSizePolicy::Expanding, QSizePolicy::Minimum);
        QLabel* const tagsLbl     = new QLabel(i18n("Tag path behavior :"), leafBox);

        QRadioButton* const leafTagsBtn     = new QRadioButton(i18n("Leaf tags only"), leafBox);
        leafTagsBtn->setWhatsThis(i18n("Export only the leaf tags of tag hierarchies"));
        QRadioButton* const splitTagsBtn    = new QRadioButton(i18n("Split tags"), leafBox);
        splitTagsBtn->setWhatsThis(i18n("Export the leaf tag and all ancestors as single tags."));
        QRadioButton* const combinedTagsBtn = new QRadioButton(i18n("Combined String"), leafBox);
        combinedTagsBtn->setWhatsThis(i18n("Build a combined tag string."));

        m_tagsBGrp->addButton(leafTagsBtn,     GPTagLeaf);
        m_tagsBGrp->addButton(splitTagsBtn,    GPTagSplit);
        m_tagsBGrp->addButton(combinedTagsBtn, GPTagCombined);

        leafLayout->addItem(spacer,            0, 1, 1, 1);
        leafLayout->addWidget(tagsLbl,         1, 1, 1, 1);
        leafLayout->addWidget(leafTagsBtn,     2, 1, 1, 1);
        leafLayout->addWidget(splitTagsBtn,    3, 1, 1, 1);
        leafLayout->addWidget(combinedTagsBtn, 4, 1, 1, 1);

        addWidgetToSettingsBox(leafBox);
    }

    // -- Google Services OAuth credentials (see bug #490397)

    QGroupBox* const credBox      = new QGroupBox(i18n("Google Services"), getSettingsBox());
    QGridLayout* const credLayout = new QGridLayout(credBox);

    QLabel* const idLbl           = new QLabel(i18n("OAuth Client ID:"), credBox);
    m_clientId                    = new QLineEdit(credBox);
    m_clientId->setClearButtonEnabled(true);

    QLabel* const secretLbl      = new QLabel(i18n("OAuth Client Secret:"), credBox);
    m_clientSecret                = new QLineEdit(credBox);
    m_clientSecret->setEchoMode(QLineEdit::Password);
    m_clientSecret->setClearButtonEnabled(true);

    QPushButton* const credInfoBtn = new QPushButton(
        QIcon::fromTheme(QLatin1String("dialog-information")),
        i18nc("@action: button", "How to Create your own Credentials..."),
        credBox);

    connect(credInfoBtn, &QPushButton::clicked, this, [this]()
    {
        QMessageBox::information(this,
            i18nc("@title: window", "Google Services OAuth Credentials"),
            i18nc("@info",
                "Google has blocked the shared digiKam API key used by these tools "
                "(see https://bugs.kde.org/show_bug.cgi?id=490397).\n\n"
                "You can create your own OAuth credentials online for free:\n\n"
                "1. Create a project at https://console.cloud.google.com/\n"
                "2. In \"APIs & Services\" -> \"Library\", enable the \"Google Photos Library API\" "
                "and/or the \"Google Drive API\".\n"
                "3. In \"APIs & Services\" -> \"OAuth consent screen\", select the \"External\" type "
                "and the \"Testing\" mode, and add your own Google account as test user.\n"
                "4. In \"APIs & Services\" -> \"Credentials\", create an OAuth Client ID with the "
                "\"Desktop application\" type. No redirect URI registration is required: digiKam "
                "uses the local loopback address.\n"
                "5. Copy the Client ID and the Client Secret in the tool settings, and log-in again.\n\n"
                "At login, Google shows an \"app not verified\" warning: this is expected while "
                "your project stays in the free \"Testing\" mode. Use \"Advanced\" -> \"Continue\"."));
    });

    credLayout->addWidget(idLbl,          0, 0, 1, 1);
    credLayout->addWidget(m_clientId,    0, 1, 1, 1);
    credLayout->addWidget(secretLbl,     1, 0, 1, 1);
    credLayout->addWidget(m_clientSecret, 1, 1, 1, 1);
    credLayout->addWidget(credInfoBtn,  2, 0, 1, 2);
    credLayout->setColumnStretch(1, 10);

    QStringList creds = WSToolUtils::readUserCredentials(QLatin1String("Google"));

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

    switch (m_service)
    {
        case GoogleService::GPhotoImport:
        {
            getNewAlbmBtn()->hide();
            getOptionsBox()->hide();
            imagesList()->hide();
            leafBox->hide();
            getSizeBox()->hide(); // (Trung) Hide this option temporary, until factorization
            break;
        }

        case GoogleService::GDrive:
        {
            getOriginalCheckBox()->show();
            getUploadBox()->hide();
            getSizeBox()->hide();
            leafBox->hide();
            break;
        }

        default:
        {
            getOriginalCheckBox()->show();
            getUploadBox()->hide();
            getSizeBox()->hide();
            leafBox->hide();    // Google has removed this function in the current API V3.
            getPhotoIdCheckBox()->show();
            break;
        }
    }
}

void GSWidget::slotSaveUserCredentials()
{
    WSToolUtils::saveUserCredentials(QLatin1String("Google"),
                                     m_clientId->text().trimmed(),
                                     m_clientSecret->text().trimmed());
}

void GSWidget::updateLabels(const QString& name, const QString& url)
{
    switch (m_service)
    {
        case GoogleService::GDrive:
        {
            QString web(QLatin1String("https://drive.google.com"));
            getHeaderLbl()->setText(QString::fromLatin1(
                "<b><h2><a href='%1'>"
                "<font color=\"#9ACD32\">Google Drive</font>"
                "</a></h2></b>").arg(web));
            break;
        }

        default:
        {
            getHeaderLbl()->setText(QString::fromLatin1(
                "<b><h2><a href='https://photos.google.com/%1'>"
                "<font color=\"#9ACD32\">Google Photos</font>"
                "</a></h2></b>").arg(url));
            break;
        }
    }

    if (name.isEmpty())
    {
        getUserNameLabel()->clear();
    }
    else
    {
        getUserNameLabel()->setText(QString::fromLatin1("<b>%1</b>").arg(name));
    }
}

} // namespace DigikamGenericGoogleServicesPlugin

#include "moc_gswidget.cpp"
