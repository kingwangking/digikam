/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2003-02-10
 * Description : Camera type selection dialog
 *
 * SPDX-FileCopyrightText: 2003-2005 by Renchi Raju <renchi dot raju at gmail dot com>
 * SPDX-FileCopyrightText: 2006-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "cameraselection.h"

// Qt includes

#include <QButtonGroup>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QRadioButton>
#include <QTreeWidget>
#include <QUrl>
#include <QApplication>
#include <QStyle>
#include <QComboBox>
#include <QLineEdit>
#include <QStandardPaths>
#include <QDialogButtonBox>
#include <QVBoxLayout>
#include <QPushButton>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "digikam_config.h"
#include "digikam_globals.h"
#include "dlayoutbox.h"
#include "dfileselector.h"
#include "gphoto2/gpcamera.h"
#include "dtextedit.h"

#ifdef Q_OS_MACOS

#   include "capturecorecamera.h"
#   include "capturecoredetection.h"

#endif

#ifdef Q_OS_WIN

#   include "windows/wpdcamera.h"
#   include "wpddetection.h"

#endif

namespace Digikam
{

class Q_DECL_HIDDEN CameraSelection::Private
{
public:

    Private() = default;

public:

    QDialogButtonBox* buttons               = nullptr;

    QButtonGroup*     portButtonGroup       = nullptr;

    QRadioButton*     usbButton             = nullptr;
    QRadioButton*     serialButton          = nullptr;
    QRadioButton*     networkButton         = nullptr;

#ifdef Q_OS_MACOS

    QRadioButton*     iccButton              = nullptr;
    QComboBox*        iccDevicesComboBox     = nullptr;
    QRadioButton*     umsButton              = nullptr;

#endif

#ifdef Q_OS_WIN

    QRadioButton*     wpdButton              = nullptr;
    QComboBox*        wpdDevicesComboBox     = nullptr;

#endif

    QComboBox*        portPathComboBox      = nullptr;

    QString           UMSCameraNameActual;
    QString           UMSCameraNameShown;
    QString           PTPCameraNameShown;
    QString           PTPIPCameraNameShown;
    QString           networkPortPrefix     = QLatin1String("ptpip:");

    QStringList       serialPortList;

    QTreeWidget*      listView              = nullptr;

    DTextEdit*        titleEdit             = nullptr;
    QLineEdit*        networkEdit           = nullptr;

    DFileSelector*    umsMountURL           = nullptr;

    SearchTextBar*    searchBar             = nullptr;
};

CameraSelection::CameraSelection(QWidget* const parent)
    : QDialog(parent),
      d      (new Private)
{
    qApp->setOverrideCursor(Qt::WaitCursor);

    setWindowTitle(i18nc("@title:window", "Camera Configuration"));
    setModal(true);

    const int spacing       = layoutSpacing();


    d->buttons                 = new QDialogButtonBox(QDialogButtonBox::Help | QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    d->buttons->button(QDialogButtonBox::Ok)->setDefault(true);

    d->UMSCameraNameActual     = QLatin1String("Directory Browse");   // Don't be i18n!
    d->UMSCameraNameShown      = i18n("Mounted Camera");
    d->PTPCameraNameShown      = QLatin1String("USB PTP Class Camera");
    d->PTPIPCameraNameShown    = QLatin1String("PTP/IP Camera");

    QWidget* const page        = new QWidget(this);
    QGridLayout* mainBoxLayout = new QGridLayout(page);

    // --------------------------------------------------------------

    d->listView = new QTreeWidget(page);
    d->listView->setRootIsDecorated(false);
    d->listView->setSelectionMode(QAbstractItemView::SingleSelection);
    d->listView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    d->listView->setMinimumWidth(350);
    d->listView->setAllColumnsShowFocus(true);
    d->listView->setColumnCount(1);
    d->listView->setHeaderLabels(QStringList() << i18n("Camera List"));
    d->listView->setWhatsThis(i18n("<p>Select the camera name that you want to use here. All "
                                   "default settings on the right panel "
                                   "will be set automatically.</p><p>This list has been generated "
                                   "using the gphoto2 library installed on your computer.</p>"));

    d->searchBar = new SearchTextBar(page, QLatin1String("CameraSelectionSearchBar"));

    // --------------------------------------------------------------

    QGroupBox* const titleBox   = new QGroupBox(i18n("Camera Title"), page);
    QVBoxLayout* const gLayout1 = new QVBoxLayout(titleBox);
    d->titleEdit                = new DTextEdit(titleBox);
    d->titleEdit->setLinesVisible(1);
    d->titleEdit->setWhatsThis(i18n("<p>Set here the name used in digiKam interface to "
                                    "identify this camera.</p>"));

    gLayout1->addWidget(d->titleEdit);
    gLayout1->setContentsMargins(spacing, spacing, spacing, spacing);
    gLayout1->setSpacing(spacing);

    // --------------------------------------------------------------

    QGroupBox* const portPathBox = new QGroupBox(i18n("Camera Port Type"), page);
    QGridLayout* const gLayout2  = new QGridLayout(portPathBox);
    d->portButtonGroup           = new QButtonGroup(portPathBox);
    d->portButtonGroup->setExclusive(true);

    d->usbButton        = new QRadioButton(i18n("USB"), portPathBox);
    d->usbButton->setWhatsThis(i18n("<p>Select this option if your camera is connected to your "
                                    "computer using a USB cable.</p>"));

    d->serialButton     = new QRadioButton(i18nc("@item: serail port based camera", "Serial"), portPathBox);
    d->serialButton->setWhatsThis(i18n("<p>Select this option if your camera is connected to your "
                                       "computer using a serial cable.</p>"));

    d->networkButton    = new QRadioButton(i18n("Network"), portPathBox);
    d->networkButton->setWhatsThis(i18n("<p>Select this option if your camera is connected to your "
                                        "computer network.</p>"));

    d->portPathComboBox = new QComboBox(portPathBox);
    d->portPathComboBox->setDuplicatesEnabled(false);
    d->portPathComboBox->setWhatsThis(i18n("<p>Select the serial port to use on your computer here. "
                                           "This option is only required if you use a serial camera.</p>"));

    d->networkEdit      = new QLineEdit(portPathBox);
    d->networkEdit->setWhatsThis(i18n("<p>Enter here the network address of your camera.</p>"));
    d->networkEdit->setInputMask(QLatin1String("000.000.000.000"));
    d->networkEdit->setText(QLatin1String("192.168.001.001"));

#ifdef Q_OS_MACOS

    d->iccButton = new QRadioButton(i18n("ImageCaptureCore"), portPathBox);
    d->iccButton->setWhatsThis(i18n("<p>Select this option if your camera device is enumerated by the "
                                    "Apple ImageCaptureCore framework. The native camera devices "
                                    "support is used under MacOS, see bug 393416.</p>"));

    d->iccDevicesComboBox = new QComboBox(portPathBox);
    d->iccDevicesComboBox->setDuplicatesEnabled(false);
    d->iccDevicesComboBox->setWhatsThis(i18n("<p>Select the camera device enumerated by the Apple "
                                            "ImageCaptureCore framework here. The device is "
                                            "identified by its ImageCaptureCore UUID, which is "
                                            "used as the camera port.</p>"));

    d->umsButton = new QRadioButton(i18n("USB Mass Storage"), portPathBox);
    d->umsButton->setWhatsThis(i18n("<p>Select this option if your camera device is a mounted mass "
                                    "storage volume, like a memory card reader, a USB key, or a "
                                    "camera exposing its memory card as a disk. Set the mount "
                                    "path below.</p>"));

    // The GPhoto2 connection types are not used under MacOS: the GPhoto2
    // camera driver is always compiled as stubs there, see bug 393416.
    // The port type group shows the native port types only.

    d->usbButton->hide();
    d->serialButton->hide();
    d->networkButton->hide();
    d->portPathComboBox->hide();
    d->networkEdit->hide();

#endif

#ifdef Q_OS_WIN

    d->wpdButton = new QRadioButton(i18n("Windows Portable Device"), portPathBox);
    d->wpdButton->setWhatsThis(i18n("<p>Select this option if your camera or phone device is enumerated by "
                                    "the Windows Portable Devices API. The native portable devices support "
                                    "is used under Windows, see bug 388137. The MTP devices without a "
                                    "drive letter are listed here.</p>"));

    d->wpdDevicesComboBox = new QComboBox(portPathBox);
    d->wpdDevicesComboBox->setDuplicatesEnabled(false);
    d->wpdDevicesComboBox->setWhatsThis(i18n("<p>Select the portable device enumerated by the Windows "
                                            "Portable Devices API here. The device is identified by its "
                                            "native WPD device path, which is used as the camera port.</p>"));

#endif

    d->portButtonGroup->addButton(d->usbButton);
    d->portButtonGroup->addButton(d->serialButton);
    d->portButtonGroup->addButton(d->networkButton);

#ifdef Q_OS_MACOS

    d->portButtonGroup->addButton(d->iccButton);
    d->portButtonGroup->addButton(d->umsButton);

#endif

#ifdef Q_OS_WIN

    d->portButtonGroup->addButton(d->wpdButton);

#endif

    gLayout2->addWidget(d->usbButton,        0, 0, 1, 2);
    gLayout2->addWidget(d->serialButton,     1, 0, 1, 2);
    gLayout2->addWidget(d->portPathComboBox, 1, 1, 1, 2);
    gLayout2->addWidget(d->networkButton,    2, 0, 1, 2);
    gLayout2->addWidget(d->networkEdit,      2, 1, 1, 2);

#ifdef Q_OS_MACOS

    gLayout2->addWidget(d->iccButton,          3, 0);
    gLayout2->addWidget(d->iccDevicesComboBox, 3, 1);
    gLayout2->addWidget(d->umsButton,          4, 0);

    // The device column takes the free space when the dialog is resized.

    gLayout2->setColumnStretch(1, 10);

#endif

#ifdef Q_OS_WIN

    gLayout2->addWidget(d->wpdButton,          3, 0);
    gLayout2->addWidget(d->wpdDevicesComboBox, 3, 1);

    // The device column takes the free space when the dialog is resized.

    gLayout2->setColumnStretch(1, 10);

#endif

    gLayout2->setContentsMargins(spacing, spacing, spacing, spacing);
    gLayout2->setSpacing(spacing);

    // --------------------------------------------------------------

    QGroupBox* const umsMountBox = new QGroupBox(i18n("Camera Mount Path"), page);
    QVBoxLayout* const gLayout3  = new QVBoxLayout(umsMountBox);

    QLabel* const umsMountLabel = new QLabel(umsMountBox);
    umsMountLabel->setText(i18n("Note: only for USB/IEEE mass storage cameras."));

    d->umsMountURL = new DFileSelector(umsMountBox);
    d->umsMountURL->setFileDlgPath(QLatin1String("/mnt/camera"));
    d->umsMountURL->setFileDlgMode(QFileDialog::Directory);
    d->umsMountURL->setFileDlgOptions(QFileDialog::ShowDirsOnly);
    d->umsMountURL->setWhatsThis(i18n("<p>Set here the mount path to use on your computer. This "
                                      "option is only required if you use a <b>USB Mass Storage</b> "
                                      "camera.</p>"));

    gLayout3->addWidget(umsMountLabel);
    gLayout3->addWidget(d->umsMountURL);
    gLayout3->setContentsMargins(spacing, spacing, spacing, spacing);
    gLayout3->setSpacing(spacing);

    // --------------------------------------------------------------

    QWidget* const box2         = new QWidget(page);
    QGridLayout* const gLayout4 = new QGridLayout(box2);

    QLabel* const logo = new QLabel(box2);
    logo->setPixmap(QIcon::fromTheme(QLatin1String("digikam")).pixmap(QSize(48,48)));

    QLabel* const link = new QLabel(box2);
    link->setText(i18n("<p>To set a <b>USB Mass Storage</b> camera<br>"
                       "(which looks like a removable drive when mounted<br>"
                       "on your desktop), please use<br>"
                       "<a href=\"umscamera\">%1</a> from the camera list.</p>",
                       d->UMSCameraNameShown));

    QLabel* const link2 = new QLabel(box2);
    link2->setText(i18n("<p>To set a <b>Generic PTP USB Device</b><br>"
                        "(which uses Picture Transfer Protocol), please<br>"
                        "use <a href=\"ptpcamera\">%1</a> from the camera list.</p>",
                        d->PTPCameraNameShown));

    QLabel* const link3 = new QLabel(box2);
    link3->setText(i18n("<p>To set a <b>Generic PTP/IP Network Device</b><br>"
                        "(which uses Picture Transfer Protocol), please<br>"
                        "use <a href=\"ptpipcamera\">%1</a> from the camera list.</p>",
                        d->PTPIPCameraNameShown));

    QLabel* const explanation = new QLabel(box2);
    explanation->setOpenExternalLinks(true);
    explanation->setText(i18n("<p>A complete list of camera settings to use is<br>"
                              "available at <a href='https://www.figuiere.net/digicam/'>"
                              "this URL</a>.</p>"));

    gLayout4->setContentsMargins(spacing, spacing, spacing, spacing);
    gLayout4->setSpacing(spacing);
    gLayout4->addWidget(logo,        0, 0, 1, 1);
    gLayout4->addWidget(link,        0, 1, 2, 1);
    gLayout4->addWidget(link2,       2, 1, 2, 1);
    gLayout4->addWidget(link3,       4, 1, 2, 1);
    gLayout4->addWidget(explanation, 6, 1, 2, 1);

    // --------------------------------------------------------------

    mainBoxLayout->addWidget(d->listView,  0, 0, 6, 1);
    mainBoxLayout->addWidget(d->searchBar, 7, 0, 1, 1);
    mainBoxLayout->addWidget(titleBox,     0, 1, 1, 1);
    mainBoxLayout->addWidget(portPathBox,  1, 1, 1, 1);
    mainBoxLayout->addWidget(umsMountBox,  2, 1, 1, 1);
    mainBoxLayout->addWidget(box2,         3, 1, 2, 1);
#ifdef Q_OS_MACOS

    // The camera list column is hidden under MacOS: the settings column
    // takes the free space when the dialog is resized.

    mainBoxLayout->setColumnStretch(1, 10);

#else

    mainBoxLayout->setColumnStretch(0, 10);

#endif

    mainBoxLayout->setRowStretch(6, 10);
    mainBoxLayout->setContentsMargins(QMargins());
    mainBoxLayout->setSpacing(spacing);

    QVBoxLayout* const vbx = new QVBoxLayout(this);
    vbx->addWidget(page);
    vbx->addWidget(d->buttons);
    setLayout(vbx);

    // Connections --------------------------------------------------

    connect(link, SIGNAL(linkActivated(QString)),
            this, SLOT(slotUMSCameraLinkUsed()));

    connect(link2, SIGNAL(linkActivated(QString)),
            this, SLOT(slotPTPCameraLinkUsed()));

    connect(link3, SIGNAL(linkActivated(QString)),
            this, SLOT(slotPTPIPCameraLinkUsed()));

    connect(d->networkEdit, SIGNAL(textChanged(QString)),
            this, SLOT(slotNetworkEditChanged(QString)));

    connect(d->listView, SIGNAL(itemClicked(QTreeWidgetItem*,int)),
            this, SLOT(slotSelectionChanged(QTreeWidgetItem*,int)));

    connect(d->portButtonGroup, SIGNAL(idClicked(int)),
            this, SLOT(slotPortChanged()));

#ifdef Q_OS_MACOS

    connect(d->iccDevicesComboBox, SIGNAL(currentIndexChanged(int)),
            this, SLOT(slotIccDeviceChanged(int)));

#endif

#ifdef Q_OS_WIN

    connect(d->wpdDevicesComboBox, SIGNAL(currentIndexChanged(int)),
            this, SLOT(slotWpdDeviceChanged(int)));

#endif

    connect(d->searchBar, SIGNAL(signalSearchTextSettings(SearchTextSettings)),
            this, SLOT(slotSearchTextChanged(SearchTextSettings)));

    connect(d->buttons->button(QDialogButtonBox::Ok), SIGNAL(clicked()),
            this, SLOT(slotOkClicked()));

    connect(d->buttons->button(QDialogButtonBox::Cancel), SIGNAL(clicked()),
            this, SLOT(reject()));

    connect(d->buttons->button(QDialogButtonBox::Help), SIGNAL(clicked()),
            this, SLOT(slotHelp()));

    // Initialize  --------------------------------------------------

#ifndef HAVE_GPHOTO2

    // If digiKam is compiled without Gphoto2 support, we hide widgets relevant.

#   ifdef Q_OS_MACOS

    // The camera devices are enumerated natively through the Apple
    // ImageCaptureCore framework under MacOS, see bug 393416. The GPhoto2
    // camera list is not available: the native devices are proposed through
    // the ImageCaptureCore port type, and the mass storage camera entry
    // stays in the hidden list for the mount path flow.

    d->listView->hide();
    d->searchBar->hide();
    box2->hide();

    new QTreeWidgetItem(d->listView, QStringList() << d->UMSCameraNameShown);

    getIccDevicesList();

    if (d->iccDevicesComboBox->count() > 0)
    {
        d->iccButton->setChecked(true);
        d->titleEdit->setText(d->iccDevicesComboBox->currentText());
        slotPortChanged();
    }
    else
    {
        slotUMSCameraLinkUsed();
        slotSelectionChanged(d->listView->currentItem(), 0);
    }

#   else

    d->listView->hide();
    d->searchBar->hide();
    box2->hide();
    slotUMSCameraLinkUsed();

#   endif

#else

    getCameraList();
    getSerialPortList();

#   ifdef Q_OS_MACOS

    // The native camera devices are proposed in addition to the GPhoto2
    // camera list under MacOS.

    getIccDevicesList();

#   endif

#   ifdef Q_OS_WIN

    // The native portable devices are proposed in addition to the GPhoto2
    // camera list under Windows, as the GPhoto2 devices are not detected
    // there (bug 388137).

    getWpdDevicesList();

#   endif

#endif // HAVE_GPHOTO2

    qApp->restoreOverrideCursor();
}

CameraSelection::~CameraSelection()
{
    delete d;
}

void CameraSelection::slotUMSCameraLinkUsed()
{
    QList<QTreeWidgetItem*> list = d->listView->findItems(d->UMSCameraNameShown, Qt::MatchExactly, 0);

    if (!list.isEmpty())
    {
        QTreeWidgetItem* const item = list.first();

        if (item)
        {
            d->listView->setCurrentItem(item);
            d->listView->scrollToItem(item);
        }
    }
}

void CameraSelection::slotPTPCameraLinkUsed()
{
    QList<QTreeWidgetItem*> list = d->listView->findItems(d->PTPCameraNameShown, Qt::MatchExactly, 0);

    if (!list.isEmpty())
    {
        QTreeWidgetItem* const item = list.first();

        if (item)
        {
            d->listView->setCurrentItem(item);
            d->listView->scrollToItem(item);
        }
    }
}

void CameraSelection::slotPTPIPCameraLinkUsed()
{
    QList<QTreeWidgetItem*> list = d->listView->findItems(d->PTPIPCameraNameShown, Qt::MatchExactly, 0);

    if (!list.isEmpty())
    {
        QTreeWidgetItem* const item = list.first();

        if (item)
        {
            d->listView->setCurrentItem(item);
            d->listView->scrollToItem(item);
        }
    }
}

void CameraSelection::slotNetworkEditChanged(const QString& text)
{
    int cursorPosition   = d->networkEdit->cursorPosition();
    QStringList ipRanges = text.split(QLatin1Char('.'));

    for (int i = 0 ; i < ipRanges.count() ; ++i)
    {
        bool ok;

        for (int a = ipRanges.at(i).size() ; a < 3 ; ++a)
        {
            ipRanges[i].append(QLatin1Char('0'));
        }

        if (ipRanges.at(i).toInt(&ok) > 255)
        {
            ipRanges[i] = QLatin1String("255");
        }

        if (!ok)
        {
            ipRanges[i] = QLatin1String("000");
        }
    }

    d->networkEdit->setText(ipRanges.join(QLatin1Char('.')));
    d->networkEdit->setCursorPosition(cursorPosition);
}

void CameraSelection::setCamera(const QString& title, const QString& model,
                                const QString& port,  const QString& path)
{
    QString camModel(model);

    if (camModel == d->UMSCameraNameActual)
    {
        camModel = d->UMSCameraNameShown;
    }

#ifdef Q_OS_MACOS

    // A native ImageCaptureCore camera is seeded through its device UUID port,
    // as the device is not listed by the GPhoto2 camera list.

    if (CaptureCoreCamera::isDeviceUuidPort(port))
    {
        d->iccButton->setChecked(true);

        bool found = false;

        for (int i = 0 ; i < d->iccDevicesComboBox->count() ; ++i)
        {
            if (port == d->iccDevicesComboBox->itemData(i).toString())
            {
                d->iccDevicesComboBox->setCurrentIndex(i);
                found = true;

                break;
            }
        }

        if (!found)
        {
            // The device is not currently enumerated by the ImageCaptureCore
            // framework: a dedicated item preserves the device UUID port of
            // the entry, so that the configuration is not lost when the
            // entry is re-saved.

            d->iccDevicesComboBox->addItem(title, port);
            d->iccDevicesComboBox->setCurrentIndex(d->iccDevicesComboBox->count() - 1);
        }

        d->iccButton->setEnabled(true);
        d->titleEdit->setText(title);
        slotPortChanged();

        return;
    }

    // A mass storage camera entry is seeded with the USB Mass Storage port
    // type under MacOS, as the GPhoto2 connection types are not used there.

    if (camModel == d->UMSCameraNameShown)
    {
        d->umsButton->setChecked(true);
        slotPortChanged();
    }

#endif

#ifdef Q_OS_WIN

    // A native portable device is seeded through its WPD device path
    // port, as the device is not listed by the GPhoto2 camera list.

    if (WpdCamera::isWpdPort(port))
    {
        d->wpdButton->setChecked(true);

        bool found = false;

        for (int i = 0 ; i < d->wpdDevicesComboBox->count() ; ++i)
        {
            if (port == d->wpdDevicesComboBox->itemData(i).toString())
            {
                d->wpdDevicesComboBox->setCurrentIndex(i);
                found = true;

                break;
            }
        }

        if (!found)
        {
            // The device is not currently enumerated by the Windows
            // Portable Devices API: a dedicated item preserves the device
            // path port of the entry, so that the configuration is not
            // lost when the entry is re-saved.

            d->wpdDevicesComboBox->addItem(title, port);
            d->wpdDevicesComboBox->setCurrentIndex(d->wpdDevicesComboBox->count() - 1);
        }

        d->wpdButton->setEnabled(true);
        d->titleEdit->setText(title);
        slotPortChanged();

        return;
    }

#endif

    QList<QTreeWidgetItem*> list = d->listView->findItems(camModel, Qt::MatchExactly, 0);

    if (!list.isEmpty())
    {
        QTreeWidgetItem* const item = list.first();

        if (!item)
        {
            return;
        }

        d->listView->setCurrentItem(item);
        d->listView->scrollToItem(item);

        d->titleEdit->setText(title);

        if      (port.contains(QLatin1String("usb")))
        {
            d->usbButton->setChecked(true);
            slotPortChanged();
        }
        else if (port.contains(QLatin1String("serial")))
        {
            d->serialButton->setChecked(true);

            for (int i = 0 ; i < d->portPathComboBox->count() ; ++i)
            {
                if (port == d->portPathComboBox->itemText(i))
                {
                    d->portPathComboBox->setCurrentIndex(i);

                    break;
                }
            }

            slotPortChanged();
        }
        else if (port.startsWith(QLatin1String("ptpip:")) ||
                 port.startsWith(QLatin1String("ip:")))
        {
            d->networkPortPrefix = port.startsWith(QLatin1String("ip:")) ? QLatin1String("ip:")
                                                                        : QLatin1String("ptpip:");
            d->networkButton->setChecked(true);
            d->networkEdit->setText(port);
            slotPortChanged();
        }

        d->umsMountURL->setFileDlgPath(path);
    }
}

void CameraSelection::getCameraList()
{
    int count = 0;
    QStringList clist;
    QString cname;

    GPCamera::getSupportedCameras(count, clist);

    for (int i = 0 ; i < count ; ++i)
    {
        cname = clist.at(i);

        if (cname == d->UMSCameraNameActual)
        {
            new QTreeWidgetItem(d->listView, QStringList() << d->UMSCameraNameShown);
        }
        else
        {
            new QTreeWidgetItem(d->listView, QStringList() << cname);
        }
    }
}

void CameraSelection::getSerialPortList()
{
    QStringList plist;

    GPCamera::getSupportedPorts(plist);

    d->serialPortList.clear();

    for (int i = 0; i < plist.count() ; ++i)
    {
        if ((plist.at(i)).startsWith(QLatin1String("serial:")))
        {
            d->serialPortList.append(plist.at(i));
        }
    }
}

#ifdef Q_OS_MACOS

void CameraSelection::getIccDevicesList()
{
    d->iccDevicesComboBox->clear();

    const CaptureCoreDetection::DeviceList devices = CaptureCoreDetection::instance()->devices();

    for (const CaptureCoreDetection::Device& device : devices)
    {
        d->iccDevicesComboBox->addItem(device.name, device.uuid);
    }

    d->iccButton->setEnabled(d->iccDevicesComboBox->count() > 0);
}

void CameraSelection::slotIccDeviceChanged(int)
{
    d->titleEdit->setText(d->iccDevicesComboBox->currentText());
}

#endif

#ifdef Q_OS_WIN

void CameraSelection::getWpdDevicesList()
{
    d->wpdDevicesComboBox->clear();

    const WpdDetection::DeviceList devices = WpdDetection::instance()->devices();

    for (const WpdDetection::Device& device : devices)
    {
        d->wpdDevicesComboBox->addItem(device.name, device.uuid);
    }

    d->wpdButton->setEnabled(d->wpdDevicesComboBox->count() > 0);
}

void CameraSelection::slotWpdDeviceChanged(int)
{
    d->titleEdit->setText(d->wpdDevicesComboBox->currentText());
}

#endif

void CameraSelection::slotSelectionChanged(QTreeWidgetItem* item, int)
{
    if (!item)
    {
        return;
    }

    QString model(item->text(0));

    if (model == d->UMSCameraNameShown)
    {
        model = d->UMSCameraNameActual;

        d->titleEdit->setText(model);

        d->usbButton->setEnabled(true);
        d->usbButton->setChecked(false);
        d->usbButton->setEnabled(false);
        d->serialButton->setEnabled(true);
        d->serialButton->setChecked(false);
        d->serialButton->setEnabled(false);
        d->networkButton->setEnabled(true);
        d->networkButton->setChecked(false);
        d->networkButton->setEnabled(false);
        d->portPathComboBox->setEnabled(true);
        d->portPathComboBox->clear();
        d->portPathComboBox->insertItem(0, QLatin1String("NONE"));
        d->portPathComboBox->setEnabled(false);
        d->networkEdit->setEnabled(true);
        d->networkEdit->setText(QLatin1String("192.168.001.001"));
        d->networkEdit->setEnabled(false);

#ifdef Q_OS_MACOS

        // The mounted camera flow is driven by the USB Mass Storage port
        // type radio button under MacOS.

        d->umsButton->setChecked(true);
        d->iccDevicesComboBox->setEnabled(false);

#endif

#ifdef Q_OS_WIN

        // The mounted camera flow keeps the file mount path: the WPD
        // port type is not used.

        d->wpdDevicesComboBox->setEnabled(false);

#endif

        d->umsMountURL->setEnabled(true);
        d->umsMountURL->setFileDlgPath(QLatin1String("/mnt/camera"));

        return;
    }
    else
    {
        d->umsMountURL->setEnabled(true);
        d->umsMountURL->setFileDlgPath(QLatin1String("/"));
        d->umsMountURL->setEnabled(false);
    }

#ifdef Q_OS_MACOS

    d->iccButton->setEnabled(true);
    d->iccDevicesComboBox->setEnabled(d->iccButton->isChecked());

#endif

#ifdef Q_OS_WIN

    d->wpdButton->setEnabled(true);
    d->wpdDevicesComboBox->setEnabled(d->wpdButton->isChecked());

#endif

    d->titleEdit->setText(model);

    QStringList plist;
    GPCamera::getCameraSupportedPorts(model, plist);

    if (plist.contains(QLatin1String("serial")))
    {
        d->serialButton->setEnabled(true);
        d->serialButton->setChecked(true);
    }
    else
    {
        d->serialButton->setEnabled(true);
        d->serialButton->setChecked(false);
        d->serialButton->setEnabled(false);
    }

    if (plist.contains(QLatin1String("ptpip")) || plist.contains(QLatin1String("ip")))
    {
        d->networkPortPrefix = plist.contains(QLatin1String("ptpip")) ? QLatin1String("ptpip:")
                                                                     : QLatin1String("ip:");
        d->networkButton->setEnabled(true);
        d->networkButton->setChecked(true);
    }
    else
    {
        d->networkButton->setEnabled(true);
        d->networkButton->setChecked(false);
        d->networkButton->setEnabled(false);
    }

    if (plist.contains(QLatin1String("usb")))
    {
        d->usbButton->setEnabled(true);
        d->usbButton->setChecked(true);
    }
    else
    {
        d->usbButton->setEnabled(true);
        d->usbButton->setChecked(false);
        d->usbButton->setEnabled(false);
    }

    slotPortChanged();
}

void CameraSelection::slotPortChanged()
{
#ifdef Q_OS_MACOS

    if (d->iccButton->isChecked())
    {
        d->iccDevicesComboBox->setEnabled(true);
        d->portPathComboBox->clear();
        d->portPathComboBox->insertItem(0, QLatin1String("NONE"));
        d->networkEdit->setEnabled(false);
        d->umsMountURL->setEnabled(false);

        return;
    }

    d->iccDevicesComboBox->setEnabled(false);

#ifdef Q_OS_WIN

    if (d->wpdButton->isChecked())
    {
        // The WPD port type engages the native portable device flow:
        // the device list above is the camera port, and the root of the
        // device contents is the camera path.

        d->wpdDevicesComboBox->setEnabled(true);
        d->portPathComboBox->clear();
        d->portPathComboBox->insertItem(0, QLatin1String("NONE"));
        d->networkEdit->setEnabled(false);
        d->umsMountURL->setEnabled(false);

        return;
    }

    d->wpdDevicesComboBox->setEnabled(false);

#endif

    if (d->umsButton->isChecked())
    {
        // The USB Mass Storage port type engages the mounted camera flow:
        // the mount path group below is the camera path, and the mass
        // storage camera entry is selected in the hidden camera list.

        slotUMSCameraLinkUsed();
        d->titleEdit->setText(d->UMSCameraNameActual);

        d->portPathComboBox->clear();
        d->portPathComboBox->insertItem(0, QLatin1String("NONE"));
        d->networkEdit->setEnabled(false);
        d->umsMountURL->setEnabled(true);

        if (d->umsMountURL->fileDlgPath() == QLatin1String("/"))
        {
            d->umsMountURL->setFileDlgPath(QLatin1String("/mnt/camera"));
        }

        return;
    }

#endif

    if (d->usbButton->isChecked())
    {
        d->portPathComboBox->setEnabled(true);
        d->portPathComboBox->clear();
        d->portPathComboBox->insertItem(0, QLatin1String("usb:"));
        d->portPathComboBox->setEnabled(false);
        d->networkEdit->setEnabled(false);

        return;
    }

    if (d->networkButton->isChecked())
    {
        d->portPathComboBox->setEnabled(true);
        d->portPathComboBox->clear();
        d->portPathComboBox->insertItem(0, d->networkPortPrefix);
        d->portPathComboBox->setEnabled(false);
        d->networkEdit->setEnabled(true);

        return;
    }

    if (d->serialButton->isChecked())
    {
        d->portPathComboBox->setEnabled(true);
        d->portPathComboBox->clear();
        d->portPathComboBox->insertItems(0, d->serialPortList);
        d->networkEdit->setEnabled(false);
    }
}

QString CameraSelection::currentTitle() const
{
    return d->titleEdit->text();
}

QString CameraSelection::currentModel() const
{
#ifdef Q_OS_MACOS

    if (d->iccButton->isChecked())
    {
        return d->iccDevicesComboBox->currentText();
    }

#endif

#ifdef Q_OS_WIN

    if (d->wpdButton->isChecked())
    {
        return d->wpdDevicesComboBox->currentText();
    }

#endif

    QTreeWidgetItem* const item = d->listView->currentItem();

    if (!item)
    {
        return QString();
    }

    QString model(item->text(0));

    if (model == d->UMSCameraNameShown)
    {
        model = d->UMSCameraNameActual;
    }

    return model;
}

QString CameraSelection::currentPortPath() const
{
#ifdef Q_OS_MACOS

    if (d->iccButton->isChecked())
    {
        return d->iccDevicesComboBox->currentData().toString();
    }

#endif

#ifdef Q_OS_WIN

    if (d->wpdButton->isChecked())
    {
        return d->wpdDevicesComboBox->currentData().toString();
    }

#endif

    if (d->networkButton->isChecked())
    {
        return (d->portPathComboBox->currentText() +
                d->networkEdit->text());
    }
    else
    {
        return d->portPathComboBox->currentText();
    }
}

QString CameraSelection::currentCameraPath() const
{
#ifdef Q_OS_MACOS

    // The root folder of a native ImageCaptureCore camera device is always the
    // top level of its content catalog.

    if (d->iccButton->isChecked())
    {
        return QLatin1String("/");
    }

#endif

#ifdef Q_OS_WIN

    // The root folder of a native portable device is always the top
    // level of its content tree.

    if (d->wpdButton->isChecked())
    {
        return QLatin1String("/");
    }

#endif

    return d->umsMountURL->fileDlgPath();
}

void CameraSelection::slotOkClicked()
{
    Q_EMIT signalOkClicked(currentTitle(),    currentModel(),
                           currentPortPath(), currentCameraPath());
    accept();
}

void CameraSelection::slotSearchTextChanged(const SearchTextSettings& settings)
{
    bool query     = false;
    QString search = settings.text;

    QTreeWidgetItemIterator it(d->listView);

    while (*it)
    {
        QTreeWidgetItem* const item = *it;

        if (item->text(0).contains(search, settings.caseSensitive))
        {
            query = true;
            item->setHidden(false);
        }
        else
        {
            item->setHidden(true);
        }

        ++it;
    }

    d->searchBar->slotSearchResult(query);
}

void CameraSelection::slotHelp()
{
    openOnlineDocumentation(QLatin1String("setup_application"),
                            QLatin1String("camera_settings"));
}

} // namespace Digikam

#include "moc_cameraselection.cpp"
