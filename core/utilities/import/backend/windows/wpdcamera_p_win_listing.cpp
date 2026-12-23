/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-14
 * Description : Windows Portable Devices camera bridge listings implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "wpdcamera_p_win.h"

#ifdef Q_OS_WIN

namespace Digikam
{

namespace
{

/**
 * @brief Fill the list with the content entries of the folder with the
 * given WPD object id.
 *
 * The hidden entries without a name are skipped.
 */
bool s_listFolderEntries(WpdSession& session, IPortableDeviceContent* const content,
                         const QString& parentObjectId, QList<WpdObjectEntry>& entries)
{
    // The entries of a folder are cached in the session: the camera
    // controller lists the folders and the items of the same folder
    // one after the other, and the object lookups of the item
    // operations walk the cached entries too. The content changes
    // made through the session drop the whole cache.

    if (session.folderEntries.contains(parentObjectId))
    {
        entries = session.folderEntries.value(parentObjectId);

        return true;
    }

    // The listing pace is measured for the support traces: the per
    // object property queries are one device transaction each, and
    // the slow device links need the listing durations told apart
    // from the stuck ones.

    QElapsedTimer timer;
    timer.start();

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the listing of the folder"
                                  << parentObjectId << "starts";

    IEnumPortableDeviceObjectIDs* enumerator = nullptr;

    const HRESULT enumHr = content->EnumObjects(0, (LPCWSTR)parentObjectId.utf16(), nullptr, &enumerator);

    if (FAILED(enumHr) || !enumerator)
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the content enumeration of"
                                        << parentObjectId << "failed with"
                                        << s_hresultLabel(enumHr);

        return false;
    }

    LPWSTR childIds[16]    = {};
    ULONG fetched          = 0;

    while (!session.cancelled && SUCCEEDED(enumerator->Next(16, childIds, &fetched)) && (fetched > 0))
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the folder" << parentObjectId
                                      << "returned" << fetched << "object ids";

        for (ULONG i = 0 ; i < fetched ; ++i)
        {
            const QString childId = QString::fromWCharArray(childIds[i]);

            CoTaskMemFree(childIds[i]);
            childIds[i] = nullptr;

            WpdObjectEntry entry;

            qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the object" << childId
                                          << "hosted in" << parentObjectId << "is read";

            if (s_readObjectEntry(content, childId, entry) && !(entry.name.isEmpty() && entry.fileName.isEmpty()))
            {
                entries << entry;
            }
        }
    }

    enumerator->Release();

    if (!session.cancelled)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the folder" << parentObjectId
                                      << "hosts" << entries.count() << "entries listed in"
                                      << timer.elapsed() << "ms";

        session.folderEntries.insert(parentObjectId, entries);
    }

    return true;
}

} // namespace

bool WpdCameraBridge::listFolders(void* session, const QString& folder, QStringList& subFolders)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the folders of" << folder
                                  << "are listed";

    ComApartment apartment;

    if (apartment.isFailed())
    {
        return false;
    }

    const QString parentObjectId = s_objectIdForFolder(*s, folder);

    if (parentObjectId.isEmpty())
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the object id of the folder"
                                        << folder << "is not resolved";

        return false;
    }

    IPortableDeviceContent* content = nullptr;

    if (FAILED(s->device->Content(&content)) || !content)
    {
        return false;
    }

    QList<WpdObjectEntry> entries;

    const bool listed = s_listFolderEntries(*s, content, parentObjectId, entries);

    content->Release();

    if (!listed)
    {
        return false;
    }

    for (const WpdObjectEntry& entry : entries)
    {
        if (!entry.isFolder)
        {
            continue;
        }

        // The service objects which are not storages, like the
        // rendering services, are not folders of the camera content
        // tree.

        if (IsEqualGUID(entry.contentType, WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT) &&
            !IsEqualGUID(entry.functionalCategory, WPD_FUNCTIONAL_CATEGORY_STORAGE))
        {
            continue;
        }

        // The devices with a picky property support report some folders
        // with an original file name only, as the Apple portable devices
        // do for the storage containers: the file name is the fallback
        // of the folder name, and the folders without any name are
        // skipped: an empty folder name would collapse every sub-folder
        // of the parent onto the parent path, and the walk would
        // request the same folder again and again.

        const QString folderName = entry.name.isEmpty() ? entry.fileName : entry.name;

        if (folderName.isEmpty())
        {
            continue;
        }

        subFolders << folderName;

        const QString subFolder = (folder == QLatin1String("/")) ? QString(QLatin1Char('/') + folderName)
                                                                 : QString(folder + QLatin1Char('/') + folderName);

        s->folderIds.insert(subFolder, entry.objectId);
    }

    return true;
}

bool WpdCameraBridge::listItemsInfo(void* session, const QString& folder, CamItemInfoList& infoList)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

    qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the items of" << folder
                                  << "are listed";

    ComApartment apartment;

    if (apartment.isFailed())
    {
        return false;
    }

    const QString parentObjectId = s_objectIdForFolder(*s, folder);

    if (parentObjectId.isEmpty())
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the object id of the folder"
                                        << folder << "is not resolved";

        return false;
    }

    IPortableDeviceContent* content = nullptr;

    if (FAILED(s->device->Content(&content)) || !content)
    {
        return false;
    }

    QList<WpdObjectEntry> entries;

    const bool listed = s_listFolderEntries(*s, content, parentObjectId, entries);

    content->Release();

    if (!listed)
    {
        return false;
    }

    for (const WpdObjectEntry& entry : entries)
    {
        if (entry.isFolder)
        {
            continue;
        }

        CamItemInfo info;

        s_fillItemInfo(folder, entry, info);

        s->itemIds.insert(folder + QLatin1Char('\n') + info.name, entry.objectId);

        infoList << info;
    }

    return true;
}

bool WpdCameraBridge::findItemInfo(void* session, const QString& folder, const QString& itemName, CamItemInfo& info)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

    // The items seen by the last listings are resolved through the
    // session map, and the other items are resolved by listing the
    // hosting folder.

    const QString itemKey = folder + QLatin1Char('\n') + itemName;

    QString objectId = s->itemIds.value(itemKey);

    if (objectId.isEmpty())
    {
        CamItemInfoList infoList;

        if (!listItemsInfo(session, folder, infoList))
        {
            return false;
        }

        objectId = s->itemIds.value(itemKey);

        if (objectId.isEmpty())
        {
            return false;
        }

        for (const CamItemInfo& current : infoList)
        {
            if (current.name == itemName)
            {
                info = current;

                return true;
            }
        }

        return false;
    }

    ComApartment apartment;

    if (apartment.isFailed())
    {
        return false;
    }

    IPortableDeviceContent* content = nullptr;

    if (FAILED(s->device->Content(&content)) || !content)
    {
        return false;
    }

    WpdObjectEntry entry;

    const bool read = s_readObjectEntry(content, objectId, entry);

    content->Release();

    if (!read)
    {
        return false;
    }

    s_fillItemInfo(folder, entry, info);

    return true;
}


} // namespace Digikam

#endif // Q_OS_WIN
