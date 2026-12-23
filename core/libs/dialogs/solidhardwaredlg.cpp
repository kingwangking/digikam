/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2008-04-07
 * Description : Solid hardware list dialog
 *
 * SPDX-FileCopyrightText: 2008-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "solidhardwaredlg.h"

// Qt includes

#include <QStringList>
#include <QDateTime>
#include <QString>
#include <QLabel>
#include <QLayout>
#include <QGridLayout>
#include <QTreeWidget>
#include <QHeaderView>
#include <QMimeData>
#include <QClipboard>
#include <QApplication>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QLocale>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "digikam_config.h"
#include "hardwaremanager.h"

using namespace std;

namespace Digikam
{

namespace
{

QString kindToString(const HardwareManager::Volume& volume)
{
    switch (volume.kind)
    {
        case HardwareManager::Volume::UsbDiskKind:
            return i18nc("@item: volume kind", "USB disk");

        case HardwareManager::Volume::CardReaderKind:
            return i18nc("@item: volume kind", "Memory card");

        default:
            break;
    }

    return i18nc("@item: volume kind", "Unknown");
}

QString cardKindToString(const HardwareManager::Volume& volume)
{
    switch (volume.cardKind)
    {
        case HardwareManager::Volume::CompactFlash:
            return i18nc("@item: memory card type", "CompactFlash");

        case HardwareManager::Volume::MemoryStick:
            return i18nc("@item: memory card type", "Memory Stick");

        case HardwareManager::Volume::SmartMedia:
            return i18nc("@item: memory card type", "SmartMedia");

        case HardwareManager::Volume::SdMmc:
            return i18nc("@item: memory card type", "SD or MMC");

        case HardwareManager::Volume::Xd:
            return i18nc("@item: memory card type", "xD");

        default:
            break;
    }

    return i18nc("@item: memory card type", "Generic");
}

QString volumeStates(const HardwareManager::Volume& volume)
{
    QStringList states;

    if (volume.isMounted)
    {
        states << i18nc("@item: device state", "Mounted");
    }

    if (volume.isRemovable)
    {
        states << i18nc("@item: device state", "Removable");
    }

    if (volume.isHotpluggable)
    {
        states << i18nc("@item: device state", "Hotpluggable");
    }

    if (volume.isEjectable)
    {
        states << i18nc("@item: device state", "Ejectable");
    }

    if (volume.isUsb)
    {
        states << i18nc("@item: device state", "USB");
    }

    if (volume.isCameraVolume)
    {
        states << i18nc("@item: device state", "Camera volume");
    }

    if (volume.isOpticalDisc)
    {
        states << i18nc("@item: device state", "Optical disc");
    }

    if (volume.isInternal)
    {
        states << i18nc("@item: device state", "Internal");
    }

    if (volume.isIgnored)
    {
        states << i18nc("@item: device state", "Ignored by the desktop");
    }

    return states.join(QLatin1String(", "));
}

QTreeWidgetItem* createEventItem(QTreeWidget* const eventsList, const QString& text)
{
    QTreeWidgetItem* const titem = new QTreeWidgetItem(eventsList, QStringList()
                                           << QDateTime::currentDateTime().toString(Qt::ISODate)
                                           << text);
    titem->setData(0, Qt::UserRole, 0);

    return titem;
}

QTreeWidgetItem* createEventPropertyItem(QTreeWidgetItem* const parent, const QString& name, const QString& value)
{
    QTreeWidgetItem* const vitem = new QTreeWidgetItem(parent, QStringList() << name << value);
    vitem->setData(0, Qt::UserRole, 1);

    return vitem;
}

} // namespace

class Q_DECL_HIDDEN SolidHardwareDlg::Private
{
public:

    Private() = default;

    QLabel*        header       = nullptr;
    SearchTextBar* searchBar    = nullptr;
    QTreeWidget*   eventsList    = nullptr;

    QStringList    volumeUdis;   // The last listed volume device identities, for the hotplug events diff.
    QStringList    cameraUdis;   // The last listed camera device identities, for the hotplug events diff.
};

SolidHardwareDlg::SolidHardwareDlg(QWidget* const parent)
    : InfoDlg(parent),
      d      (new Private)
{
    setWindowTitle(i18nc("@title:window", "List of Detected Hardware"));

    d->header     = new QLabel(this);
    d->header->setText(i18nc("@label", "%1 detects and manages the storage volumes and the cameras\n"
                            "through the common hardware facade.\n"
                            "Press \"Refresh\" to update list if you plug a removable device.",
                       QApplication::applicationName()));
    d->searchBar  = new SearchTextBar(this, QLatin1String("SolidHardwareDlgSearchBar"));

    listView()->setHeaderLabels(QStringList() << QLatin1String("Properties") << QLatin1String("Value")); // Hidden header -> no i18n
    listView()->setSortingEnabled(true);
    listView()->setRootIsDecorated(true);
    listView()->setSelectionMode(QAbstractItemView::SingleSelection);
    listView()->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    listView()->setAllColumnsShowFocus(true);
    listView()->setColumnCount(2);
    listView()->header()->setSectionResizeMode(QHeaderView::Stretch);
    listView()->header()->hide();

    // --------------------------------------------------------

    d->eventsList = new QTreeWidget(this);
    d->eventsList->setSortingEnabled(true);
    d->eventsList->setRootIsDecorated(true);
    d->eventsList->setSelectionMode(QAbstractItemView::SingleSelection);
    d->eventsList->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    d->eventsList->setAllColumnsShowFocus(true);
    d->eventsList->setColumnCount(2);
    d->eventsList->sortItems(0, Qt::AscendingOrder);
    d->eventsList->header()->setSectionResizeMode(QHeaderView::Stretch);
    d->eventsList->header()->hide();

    tabView()->addTab(d->eventsList, i18nc("@title", "Hotplug Device Events"));
    tabView()->setTabText(0, i18nc("@title", "Devices List"));

    connect(HardwareManager::instance(), SIGNAL(signalHardwareChanged()),
            this, SLOT(slotHardwareChanged()));

    // --------------------------------------------------------

    buttonBox()->addButton(QDialogButtonBox::Reset);
    buttonBox()->button(QDialogButtonBox::Reset)->setText(i18nc("@action", "Refresh"));

    // --------------------------------------------------------

    QGridLayout* const  grid = dynamic_cast<QGridLayout*>(mainWidget()->layout());
    grid->addWidget(d->header,     1, 0, 1, -1);
    grid->addWidget(d->searchBar,  3, 0, 1, -1);

    // --------------------------------------------------------

    connect(d->searchBar, SIGNAL(signalSearchTextSettings(SearchTextSettings)),
            this, SLOT(slotSearchTextChanged(SearchTextSettings)));

    connect(buttonBox()->button(QDialogButtonBox::Reset), SIGNAL(clicked()),
            this, SLOT(slotPopulateDevices()));

    // --------------------------------------------------------

    slotPopulateDevices();
}

SolidHardwareDlg::~SolidHardwareDlg()
{
    delete d;
}

void SolidHardwareDlg::slotPopulateDevices()
{
    listView()->clear();

    HardwareManager* const hw = HardwareManager::instance();

    const HardwareManager::VolumeList volumes = hw->volumes();
    const HardwareManager::CameraList cameras = hw->cameras();

    d->volumeUdis.clear();
    d->cameraUdis.clear();

    // --------------------------------------------------------

    // NOTE: Data UserRole in column 0 is used to store index level of tree widget item.
    //       This value is used later in copy to clipboard to render hierarchy as text.

    QTreeWidgetItem* const volumesGroup = new QTreeWidgetItem(listView(), QStringList()
                                       << i18nc("@item: hardware device type", "Storage Volumes")
                                       << i18nc("@item: hardware device type description", "The storage volumes enumerated by the hardware facade"));
    volumesGroup->setData(0, Qt::UserRole, 0);

    for (const HardwareManager::Volume& volume : volumes)
    {
        QString title = volume.displayLabel;

        if (title.isEmpty())
        {
            title = volume.label;
        }

        if (title.isEmpty())
        {
            title = volume.mountPath;
        }

        if (title.isEmpty())
        {
            title = volume.udi.section(QLatin1Char('/'), -1);
        }

        QTreeWidgetItem* const titem = new QTreeWidgetItem(volumesGroup, QStringList() << title);
        titem->setData(0, Qt::UserRole, 1);

        QTreeWidgetItem* vitem = nullptr;

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: universal device ID", "Udi")       << (volume.udi.isEmpty()       ? i18nc("@item: device property", "empty") : volume.udi));
        vitem->setData(0, Qt::UserRole, 2);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device mount path",  "Mount Path") << (volume.mountPath.isEmpty() ? i18nc("@item: device property", "empty") : volume.mountPath));
        vitem->setData(0, Qt::UserRole, 2);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device name",        "Label")     << (volume.label.isEmpty()     ? i18nc("@item: device property", "empty") : volume.label));
        vitem->setData(0, Qt::UserRole, 2);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device property",    "UUID")       << (volume.uuid.isEmpty()      ? i18nc("@item: device property", "empty") : volume.uuid));
        vitem->setData(0, Qt::UserRole, 2);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device property",    "Size")       << QLocale().formattedDataSize(static_cast<qint64>(volume.size)));
        vitem->setData(0, Qt::UserRole, 2);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device property",    "Kind")       << kindToString(volume));
        vitem->setData(0, Qt::UserRole, 2);

        if (volume.kind == HardwareManager::Volume::CardReaderKind)
        {
            vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device property", "Card Type") << cardKindToString(volume));
            vitem->setData(0, Qt::UserRole, 2);
        }

        const QString states = volumeStates(volume);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device status",     "States")     << (states.isEmpty() ? i18nc("@item: device property", "none") : states));
        vitem->setData(0, Qt::UserRole, 2);

        d->volumeUdis << volume.udi;
    }

    QTreeWidgetItem* const camerasGroup = new QTreeWidgetItem(listView(), QStringList()
                                       << i18nc("@item: hardware device type", "Cameras")
                                       << i18nc("@item: hardware device type description", "The cameras enumerated by the hardware facade"));
    camerasGroup->setData(0, Qt::UserRole, 0);

    for (const HardwareManager::Camera& camera : cameras)
    {
        QString title = camera.displayName;

        if (title.isEmpty())
        {
            title = camera.udi.section(QLatin1Char('/'), -1);
        }

        QTreeWidgetItem* const titem = new QTreeWidgetItem(camerasGroup, QStringList() << title);
        titem->setData(0, Qt::UserRole, 1);

        QTreeWidgetItem* vitem = nullptr;

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: universal device ID",  "Udi")        << (camera.udi.isEmpty() ? i18nc("@item: device property", "empty") : camera.udi));
        vitem->setData(0, Qt::UserRole, 2);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device constructor",   "Vendor Id")  << QString::asprintf("0x%04x", static_cast<quint16>(camera.vendorId)));
        vitem->setData(0, Qt::UserRole, 2);

        vitem = new QTreeWidgetItem(titem, QStringList() << i18nc("@item: device name",         "Product Id") << QString::asprintf("0x%04x", static_cast<quint16>(camera.productId)));
        vitem->setData(0, Qt::UserRole, 2);

        d->cameraUdis << camera.udi;
    }
}

void SolidHardwareDlg::slotHardwareChanged()
{
    HardwareManager* const hw = HardwareManager::instance();

    const HardwareManager::VolumeList volumes = hw->volumes();
    const HardwareManager::CameraList cameras = hw->cameras();

    QStringList volumeUdis;
    QStringList cameraUdis;

    for (const HardwareManager::Volume& volume : volumes)
    {
        volumeUdis << volume.udi;
    }

    for (const HardwareManager::Camera& camera : cameras)
    {
        cameraUdis << camera.udi;
    }

    for (const QString& udi : std::as_const(volumeUdis))
    {
        if (d->volumeUdis.contains(udi))
        {
            continue;
        }

        QTreeWidgetItem* const titem = createEventItem(d->eventsList, i18nc("@item", "Storage Volume Added"));

        for (const HardwareManager::Volume& volume : volumes)
        {
            if (volume.udi == udi)
            {
                createEventPropertyItem(titem, i18nc("@item: device mount path", "Mount Path"), volume.mountPath);
                createEventPropertyItem(titem, i18nc("@item: device name",      "Label"),      volume.label);

                break;
            }
        }

        createEventPropertyItem(titem, i18nc("@item: universal device ID", "Udi"), udi);

        titem->setExpanded(true);
    }

    for (const QString& udi : std::as_const(d->volumeUdis))
    {
        if (volumeUdis.contains(udi))
        {
            continue;
        }

        QTreeWidgetItem* const titem = createEventItem(d->eventsList, i18nc("@item", "Storage Volume Removed"));

        createEventPropertyItem(titem, i18nc("@item: universal device ID", "Udi"), udi);

        titem->setExpanded(true);
    }

    for (const QString& udi : std::as_const(cameraUdis))
    {
        if (d->cameraUdis.contains(udi))
        {
            continue;
        }

        QTreeWidgetItem* const titem = createEventItem(d->eventsList, i18nc("@item", "Camera Added"));

        for (const HardwareManager::Camera& camera : cameras)
        {
            if (camera.udi == udi)
            {
                createEventPropertyItem(titem, i18nc("@item: device name", "Display Name"), camera.displayName);

                break;
            }
        }

        createEventPropertyItem(titem, i18nc("@item: universal device ID", "Udi"), udi);

        titem->setExpanded(true);
    }

    for (const QString& udi : std::as_const(d->cameraUdis))
    {
        if (cameraUdis.contains(udi))
        {
            continue;
        }

        QTreeWidgetItem* const titem = createEventItem(d->eventsList, i18nc("@item", "Camera Removed"));

        createEventPropertyItem(titem, i18nc("@item: universal device ID", "Udi"), udi);

        titem->setExpanded(true);
    }

    d->volumeUdis = volumeUdis;
    d->cameraUdis = cameraUdis;
}

QTreeWidget* SolidHardwareDlg::currentTreeView() const
{
    if (tabView()->currentIndex() == 0)
    {
        return (listView());
    }

    return (d->eventsList);
}

void SolidHardwareDlg::slotSearchTextChanged(const SearchTextSettings& settings)
{
    bool query     = false;
    int  results   = 0;
    Q_UNUSED(results);
    QString search = settings.text.toLower();

    QTreeWidgetItemIterator it(currentTreeView());

    while (*it)
    {
        QTreeWidgetItem* const item  = *it;

        if (
            item->text(0).toLower().contains(search, settings.caseSensitive) ||
            item->text(1).toLower().contains(search, settings.caseSensitive)
           )
        {
            ++results;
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

void SolidHardwareDlg::slotCopy2ClipBoard()
{
    QString textInfo;

    textInfo.append(QApplication::applicationName());
    textInfo.append(QLatin1String(" version "));
    textInfo.append(QApplication::applicationVersion());
    textInfo.append(QLatin1Char('\n'));

    QTreeWidgetItemIterator it(currentTreeView());

    while (*it)
    {
        int id = (*it)->data(0, Qt::UserRole).toInt();
        textInfo.append(QString().fill(QLatin1Char(' '), id*3));
        textInfo.append((*it)->text(0));
        textInfo.append(QLatin1String(": "));
        textInfo.append((*it)->text(1));
        textInfo.append(QLatin1Char('\n'));
        ++it;
    }

    QMimeData* const mimeData = new QMimeData();
    mimeData->setText(textInfo);
    QApplication::clipboard()->setMimeData(mimeData, QClipboard::Clipboard);
}

} // namespace Digikam

#include "moc_solidhardwaredlg.cpp"
