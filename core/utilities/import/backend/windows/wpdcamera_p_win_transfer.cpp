/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-14
 * Description : Windows Portable Devices camera bridge transfers implementation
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
 * @brief Open the WPD resource stream of the item with the given
 * resource, like the default resource, which is the file content, or
 * the embedded thumbnail resource.
 */
bool s_openItemStream(IPortableDeviceContent* const content, const QString& objectId,
                      const PROPERTYKEY& resource, const DWORD streamMode,
                      IStream** stream)
{
    IPortableDeviceResources* resources = nullptr;

    if (FAILED(content->Transfer(&resources)) || !resources)
    {
        return false;
    }

    DWORD optimalTransferSize = 0;

    const HRESULT hr = resources->GetStream((LPCWSTR)objectId.utf16(),
                                            resource,
                                            streamMode,
                                            &optimalTransferSize,
                                            stream);

    resources->Release();

    return SUCCEEDED(hr);
}

/**
 * @brief Copy the WPD resource stream of the item to the local file.
 *
 * The transfer reports the progress through the callback.
 *
 * @return False when the item cannot be transferred, or when the
 * transfer has been cancelled.
 */
bool s_copyItemStreamToFile(WpdSession& session, IStream* const stream, const QString& saveFile, QString& errorMessage)
{
    QFile file(saveFile);

    if (!file.open(QIODevice::WriteOnly))
    {
        errorMessage = QLatin1String("The local file cannot be opened");

        return false;
    }

    char buffer[65536];

    while (true)
    {
        if (session.cancelled)
        {
            file.close();

            errorMessage = QLatin1String("The transfer has been cancelled");

            return false;
        }

        ULONG read = 0;

        const HRESULT hr = stream->Read(buffer, sizeof(buffer), &read);

        if (FAILED(hr))
        {
            file.close();

            errorMessage = QLatin1String("The device stream read failed");

            return false;
        }

        if (read == 0)
        {
            break;
        }

        if (file.write(buffer, (qint64)read) != (qint64)read)
        {
            file.close();

            errorMessage = QLatin1String("The local file write failed");

            return false;
        }
    }

    file.close();

    return true;
}

} // namespace

bool WpdCameraBridge::itemThumbnail(void* session, const QString& folder, const QString& itemName, QImage& thumbnail)
{
    // The portable devices expose the embedded item thumbnails, like
    // the MTP thumbnails, through the thumbnail resource of the
    // object: the resource is read first for every item kind,
    // including the movies, and the still images without a thumbnail
    // resource fall back to a full download scaled while it is read,
    // so the memory footprint stays bounded whatever the item size.

    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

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
    }

    // The embedded thumbnail resource fast path. The amount read is
    // bounded: a device which reports a huge or a broken resource
    // falls back to the full download below.

    ComApartment apartment;

    if (!apartment.isFailed())
    {
        IPortableDeviceContent* content = nullptr;

        if (SUCCEEDED(s->device->Content(&content)) && content)
        {
            IStream* stream = nullptr;

            const bool opened = s_openItemStream(content, objectId, WPD_RESOURCE_THUMBNAIL,
                                                 STGM_READ, &stream);

            if (opened && stream)
            {
                QByteArray bytes;

                bool complete = true;

                char buffer[65536];

                while (bytes.size() < (1024 * 1024))
                {
                    if (s->cancelled)
                    {
                        complete = false;

                        break;
                    }

                    ULONG read = 0;

                    if (FAILED(stream->Read(buffer, sizeof(buffer), &read)) || (read == 0))
                    {
                        break;
                    }

                    bytes.append(buffer, (int)read);
                }

                // The fast path is dropped when the resource reports
                // more bytes than the bound: the embedded thumbnail is
                // not what the device promised there.

                if (complete && (bytes.size() >= (1024 * 1024)))
                {
                    ULONG read = 0;

                    if (SUCCEEDED(stream->Read(buffer, 1, &read)) && (read > 0))
                    {
                        complete = false;
                    }
                }

                if (complete)
                {
                    const QImage image = QImage::fromData(bytes);

                    if (!image.isNull())
                    {
                        // The embedded thumbnails are small already:
                        // the oversized ones are scaled down, like the
                        // downloaded ones.

                        if ((image.width() > 512) || (image.height() > 512))
                        {
                            thumbnail = image.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                        }
                        else
                        {
                            thumbnail = image;
                        }

                        stream->Release();
                        content->Release();

                        return true;
                    }
                }
            }

            if (stream)
            {
                stream->Release();
            }

            content->Release();
        }
    }

    // The full download fallback for the still images.

    const QString suffix = itemName.section(QLatin1Char('.'), -1).toLower();

    const QByteArray suffixBytes = suffix.toLatin1();

    bool decodable = false;

    for (const QByteArray& supported : QImageReader::supportedImageFormats())
    {
        if (supported == suffixBytes)
        {
            decodable = true;

            break;
        }
    }

    if (!decodable)
    {
        return false;
    }

    QTemporaryFile tempFile;

    if (!tempFile.open())
    {
        return false;
    }

    const QString tempPath = tempFile.fileName();

    tempFile.close();

    if (!downloadItem(session, folder, itemName, tempPath))
    {
        QFile::remove(tempPath);

        return false;
    }

    QImageReader reader(tempPath);

    reader.setAutoTransform(true);

    const QSize size = reader.size();

    if (size.isValid() && (size.width() > 512))
    {
        reader.setScaledSize(size.scaled(512, 512, Qt::KeepAspectRatio));
    }

    thumbnail = reader.read();

    QFile::remove(tempPath);

    return !thumbnail.isNull();
}

bool WpdCameraBridge::downloadItem(void* session, const QString& folder, const QString& itemName, const QString& saveFile)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

    const QString itemKey = folder + QLatin1Char('\n') + itemName;

    QString objectId = s->itemIds.value(itemKey);

    if (objectId.isEmpty())
    {
        CamItemInfo info;

        if (!findItemInfo(session, folder, itemName, info))
        {
            return false;
        }

        objectId = s->itemIds.value(itemKey);
    }

    if (objectId.isEmpty())
    {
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

    IStream* stream = nullptr;

    const bool opened = s_openItemStream(content, objectId, WPD_RESOURCE_DEFAULT, STGM_READ, &stream);

    if (!opened)
    {
        content->Release();

        return false;
    }

    QString errorMessage;

    const bool copied = s_copyItemStreamToFile(*s, stream, saveFile, errorMessage);

    stream->Release();
    content->Release();

    if (!copied)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge::downloadItem: the transfer of"
                                      << itemName << "failed:" << errorMessage;
    }

    return copied;
}

bool WpdCameraBridge::uploadItem(void* session, const QString& folder, const QString& itemName,
                                 const QString& localFile, CamItemInfo& itemInfo)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

    QFile local(localFile);

    if (!local.open(QIODevice::ReadOnly))
    {
        return false;
    }

    const quint64 fileSize = (quint64)local.size();

    local.close();

    ComApartment apartment;

    if (apartment.isFailed())
    {
        return false;
    }

    const QString parentObjectId = s_objectIdForFolder(*s, folder);

    if (parentObjectId.isEmpty())
    {
        return false;
    }

    IPortableDeviceContent* content = nullptr;

    if (FAILED(s->device->Content(&content)) || !content)
    {
        return false;
    }

    IPortableDeviceValues* values = nullptr;

    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceValues,
                                  nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_IPortableDeviceValues,
                                  (void**)&values);

    if (FAILED(hr) || !values)
    {
        content->Release();

        return false;
    }

    values->SetStringValue(WPD_OBJECT_PARENT_ID, (LPCWSTR)parentObjectId.utf16());
    values->SetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, (LPCWSTR)itemName.utf16());
    values->SetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, fileSize);
    values->SetGuidValue(WPD_OBJECT_FORMAT,
                         s_objectFormatForSuffix(itemName.section(QLatin1Char('.'), -1).toLower()));

    IStream* stream                    = nullptr;
    DWORD optimalWriteSize             = 0;
    LPWSTR cookie                      = nullptr;

    hr = content->CreateObjectWithPropertiesAndData(values, &stream, &optimalWriteSize, &cookie);

    values->Release();

    if (cookie)
    {
        CoTaskMemFree(cookie);
    }

    if (FAILED(hr) || !stream)
    {
        content->Release();

        return false;
    }

    if (optimalWriteSize == 0)
    {
        optimalWriteSize = 65536;
    }

    QFile source(localFile);

    if (!source.open(QIODevice::ReadOnly))
    {
        stream->Release();
        content->Release();

        return false;
    }

    bool transferred = true;

    char* const buffer = new char[optimalWriteSize];

    while (!source.atEnd())
    {
        if (s->cancelled)
        {
            transferred = false;

            break;
        }

        const qint64 read = source.read(buffer, (qint64)optimalWriteSize);

        if (read <= 0)
        {
            transferred = false;

            break;
        }

        ULONG written = 0;

        const HRESULT writeResult = stream->Write(buffer, (ULONG)read, &written);

        if (FAILED(writeResult) || (written != (ULONG)read))
        {
            transferred = false;

            break;
        }
    }

    delete [] buffer;

    source.close();

    if (transferred)
    {
        stream->Commit(STGC_DEFAULT);
    }

    // The created object id is read from the data stream, and the new
    // object is listed like the other items.

    QString newObjectId;

    IPortableDeviceDataStream* dataStream = nullptr;

    if (SUCCEEDED(stream->QueryInterface(IID_IPortableDeviceDataStream, (void**)&dataStream)) && dataStream)
    {
        LPWSTR string = nullptr;

        if (SUCCEEDED(dataStream->GetObjectID(&string)) && string)
        {
            newObjectId = QString::fromWCharArray(string);

            CoTaskMemFree(string);
        }

        dataStream->Release();
    }

    stream->Release();

    const bool succeeded = transferred && !newObjectId.isEmpty();

    if (succeeded)
    {
        WpdObjectEntry entry;

        if (s_readObjectEntry(content, newObjectId, entry))
        {
            s_fillItemInfo(folder, entry, itemInfo);
        }
        else
        {
            itemInfo.folder = folder;
            itemInfo.name   = itemName;
        }

        s->itemIds.insert(folder + QLatin1Char('\n') + itemName, newObjectId);

        // The new object changes the content of the folder: the
        // cached entries are dropped, as the new item is listed with
        // the next enumeration of the folder.

        s->folderEntries.clear();
    }

    content->Release();

    return succeeded;
}

bool WpdCameraBridge::deleteItem(void* session, const QString& folder, const QString& itemName)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

    const QString itemKey = folder + QLatin1Char('\n') + itemName;

    QString objectId = s->itemIds.value(itemKey);

    if (objectId.isEmpty())
    {
        CamItemInfo info;

        if (!findItemInfo(session, folder, itemName, info))
        {
            return false;
        }

        objectId = s->itemIds.value(itemKey);
    }

    if (objectId.isEmpty())
    {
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

    IPortableDevicePropVariantCollection* objectIds = nullptr;

    HRESULT hr = CoCreateInstance(CLSID_PortableDevicePropVariantCollection,
                                  nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_IPortableDevicePropVariantCollection,
                                  (void**)&objectIds);

    if (FAILED(hr) || !objectIds)
    {
        content->Release();

        return false;
    }

    PROPVARIANT variant;

    PropVariantInit(&variant);
    variant.vt = VT_LPWSTR;

    // The PROPVARIANT strings must be allocated with the COM task
    // allocator: the collection releases the values with the PROPVARIANT
    // clearer at the end of the call.

    const int idLength = objectId.size();

    variant.pwszVal = (LPWSTR)CoTaskMemAlloc((idLength + 1) * sizeof(WCHAR));

    if (!variant.pwszVal)
    {
        objectIds->Release();
        content->Release();

        return false;
    }

    objectId.toWCharArray(variant.pwszVal);
    variant.pwszVal[idLength] = 0;

    objectIds->Add(&variant);

    PropVariantClear(&variant);

    IPortableDevicePropVariantCollection* results = nullptr;

    hr = content->Delete(PORTABLE_DEVICE_DELETE_NO_RECURSION, objectIds, &results);

    objectIds->Release();

    if (results)
    {
        results->Release();
    }

    content->Release();

    if (SUCCEEDED(hr))
    {
        s->itemIds.remove(itemKey);

        // The deleted object changes the content of the folder: the
        // cached entries are dropped, as the folder is enumerated
        // again with its next listing.

        s->folderEntries.clear();
    }

    return SUCCEEDED(hr);
}


} // namespace Digikam

#endif // Q_OS_WIN
