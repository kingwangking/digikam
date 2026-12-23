/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-14
 * Description : Windows Portable Devices camera bridge private interface
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

#include "wpdcamera_p.h"

// Qt includes

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QMetaObject>
#include <QPointer>
#include <QTemporaryFile>
#include <QTimeZone>

// Windows includes

#include <windows.h>
#include <objbase.h>                // COM base interfaces, CoInitializeEx
#include <wtypes.h>                 // PROPERTYKEY expected by propkeydef.h through portabledevice.h
#include <initguid.h>               // the WPD property and command GUIDs are defined locally
#include <portabledevice.h>
#include <portabledeviceapi.h>

#ifdef Q_OS_WIN

namespace Digikam
{

/**
 * @brief Format a COM result code for the failure traces: the raw HRESULT
 * values tell the device quirks apart, like the devices which reject
 * the content enumeration on the device object, in the support
 * traces captured on the user machines.
 */
inline QString s_hresultLabel(const HRESULT hr)
{
    return QString::asprintf("hr=0x%08X", (unsigned int)hr);
}

/**
 * @brief A COM apartment scope for one call.
 *
 * The WPD interfaces are apartment threaded, and the bridge operations
 * are called from the CameraController worker thread. The apartment is
 * created with the first bridge call of the thread and it is not
 * released when the call ends: the WPD interface pointers of the camera
 * session belong to the apartment where they were created, and
 * releasing it at the end of a call invalidates the session for the
 * following calls, as the devices report it with E_INVALIDARG. The
 * apartment is released by the system when the calling thread ends.
 */
class Q_DECL_HIDDEN ComApartment
{
public:

    ComApartment()
    {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

        m_failed = FAILED(hr);

        if (m_failed)
        {
            qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the COM apartment of the"
                                            << "calling thread is not initialized with"
                                            << s_hresultLabel(hr);
        }
    }

    bool isFailed() const
    {
        return m_failed;
    }

private:

    bool m_failed = true;
};

/**
 * @brief The kinds of the portable device events reported to the camera
 * instance. The events which are not listed are ignored.
 */
enum WpdDeviceEventKind
{
    EventObjectAdded,
    EventObjectRemoved,
    EventObjectUpdated,
    EventDeviceReset,
    EventCapabilitiesUpdated,
    EventUnknown
};

/**
 * @brief The device event callback registered with the portable device.
 *
 * The driver invokes the callback from its own worker thread: the event
 * parameters are read into plain data there, and the camera instance
 * is touched inside a queued call only, which runs in the thread
 * where the camera instance lives. The queued calls are cancelled
 * when the camera is destroyed, and the camera pointer is re-checked
 * at the delivery, so an event delivered while the session is
 * released cannot touch a dangling camera.
 */
class Q_DECL_HIDDEN WpdEventCallback : public IPortableDeviceEventCallback
{
public:

    explicit WpdEventCallback(WpdCamera* const camera)
        : m_camera(camera)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override
    {
        if (!ppvObject)
        {
            return E_INVALIDARG;
        }

        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IPortableDeviceEventCallback))
        {
            *ppvObject = static_cast<IPortableDeviceEventCallback*>(this);

            AddRef();

            return S_OK;
        }

        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return (ULONG)InterlockedIncrement(&m_ref);
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG ref = InterlockedDecrement(&m_ref);

        if (ref == 0)
        {
            delete this;
        }

        return (ULONG)ref;
    }

    HRESULT STDMETHODCALLTYPE OnEvent(IPortableDeviceValues* eventParameters) override
    {
        if (!eventParameters)
        {
            return S_OK;
        }

        WpdDeviceEventKind kind = EventUnknown;

        GUID eventId {};

        if (SUCCEEDED(eventParameters->GetGuidValue(WPD_EVENT_PARAMETER_EVENT_ID, &eventId)))
        {
            if (IsEqualGUID(eventId, WPD_EVENT_OBJECT_ADDED))
            {
                kind = EventObjectAdded;
            }
            else if (IsEqualGUID(eventId, WPD_EVENT_OBJECT_REMOVED))
            {
                kind = EventObjectRemoved;
            }
            else if (IsEqualGUID(eventId, WPD_EVENT_OBJECT_UPDATED))
            {
                kind = EventObjectUpdated;
            }
            else if (IsEqualGUID(eventId, WPD_EVENT_DEVICE_RESET))
            {
                kind = EventDeviceReset;
            }
            else if (IsEqualGUID(eventId, WPD_EVENT_DEVICE_CAPABILITIES_UPDATED))
            {
                kind = EventCapabilitiesUpdated;
            }
        }

        if (kind == EventUnknown)
        {
            return S_OK;
        }

        // The parent object of the added and the removed objects is
        // reported as a persistent unique identifier: the camera
        // content tree is walked again by the tethered follow-up to
        // resolve the camera folder path (bug 499726).

        QString parentPersistentId;

        LPWSTR parent = nullptr;

        if (SUCCEEDED(eventParameters->GetStringValue(WPD_EVENT_PARAMETER_OBJECT_PARENT_PERSISTENT_UNIQUE_ID, &parent)) && parent)
        {
            parentPersistentId = QString::fromWCharArray(parent);

            CoTaskMemFree(parent);
        }

        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdEventCallback: device event" << kind
                                      << "parent" << parentPersistentId;

        const QPointer<WpdCamera> camera = m_camera;

        if (camera.isNull())
        {
            return S_OK;
        }

        QMetaObject::invokeMethod(camera.data(), [camera, kind, parentPersistentId]()
        {
            if (camera.isNull())
            {
                return;
            }

            switch (kind)
            {
                case EventObjectAdded:
                {
                    Q_EMIT camera->signalObjectAdded(parentPersistentId);

                    break;
                }

                case EventObjectRemoved:
                {
                    Q_EMIT camera->signalObjectRemoved(parentPersistentId);

                    break;
                }

                case EventObjectUpdated:
                {
                    Q_EMIT camera->signalObjectUpdated(parentPersistentId);

                    break;
                }

                case EventDeviceReset:
                {
                    Q_EMIT camera->signalDeviceReset();

                    break;
                }

                case EventCapabilitiesUpdated:
                {
                    Q_EMIT camera->signalCapabilitiesUpdated();

                    break;
                }

                default:
                {
                    break;
                }
            }
        }, Qt::QueuedConnection);

        return S_OK;
    }

private:

    LONG m_ref = 1;

    QPointer<WpdCamera> m_camera;
};

/**
 * @brief An entry of the content enumeration of a folder.
 */
class Q_DECL_HIDDEN WpdObjectEntry
{
public:

    QString objectId;
    QString name;
    QString fileName;
    GUID contentType {};
    GUID functionalCategory {};
    quint64 size          = 0;
    QDateTime created;
    QDateTime modified;
    bool isFolder         = false;
};

/**
 * @brief The WPD session of a WpdCamera instance.
 *
 * The class owns the opened portable device and the object id maps of
 * the virtual camera folder paths. The class lives in the Windows
 * private implementation only.
 */
class Q_DECL_HIDDEN WpdSession
{
public:

    ~WpdSession()
    {
        // The event registration is released before the device session
        // is closed: the driver stops the event deliveries, so the
        // callback is not invoked on a closed session anymore.

        if (device && eventCallback && !eventCookie.isEmpty())
        {
            device->Unadvise((LPCWSTR)eventCookie.utf16());
        }

        if (eventCallback)
        {
            eventCallback->Release();

            eventCallback = nullptr;
        }

        if (device)
        {
            device->Close();
            device->Release();
        }
    }

    QString deviceId;
    IPortableDevice* device = nullptr;
    bool cancelled          = false;

    /// The device event callback registered with the portable device,
    /// and the registration cookie used to release the registration at
    /// the session destruction.

    WpdEventCallback* eventCallback = nullptr;
    QString eventCookie;

    /// The virtual camera folder paths to the WPD object ids.
    QHash<QString, QString> folderIds;

    /// The item names hosted in the virtual folder paths to the WPD
    /// object ids. The key is the folder path and the item name joined
    /// with a line feed.

    QHash<QString, QString> itemIds;

    /// The content entries of the WPD object ids: the camera
    /// controller lists the folders and the items of the same folder
    /// one after the other, so the entries are enumerated and read
    /// once per folder and the following listings are served from
    /// the session. The cache is dropped when the content is changed
    /// through the session, with a deletion or an upload.

    QHash<QString, QList<WpdObjectEntry>> folderEntries;
};

/**
 * @brief Convert the OLE Automation date of the WPD date properties to a UTC
 * date time. The OLE dates count the days since 1899-12-30, and the WPD
 * driver reports the object dates without a time zone: the values are
 * taken as UTC, like the other drivers take the file dates.
 */
inline QDateTime s_oleDateToDateTime(const double oleDate)
{
    if (oleDate <= 0.0)
    {
        return QDateTime();
    }

    const double daysSinceEpoch = (oleDate - 25569.0);

    return QDateTime::fromMSecsSinceEpoch(qRound64(daysSinceEpoch * 86400000.0), QTimeZone::utc());
}

/**
 * @brief Read the object properties of a content entry.
 *
 * The objects without an original file name and without an object
 * name, like the hidden service objects, report an empty entry name
 * and are skipped by the callers.
 */
inline bool s_readObjectEntry(IPortableDeviceContent* const content, const QString& objectId, WpdObjectEntry& entry)
{
    IPortableDeviceProperties* properties = nullptr;

    if (FAILED(content->Properties(&properties)) || !properties)
    {
        return false;
    }

    IPortableDeviceKeyCollection* keys = nullptr;

    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceKeyCollection,
                                  nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_IPortableDeviceKeyCollection,
                                  (void**)&keys);

    if (FAILED(hr) || !keys)
    {
        properties->Release();

        return false;
    }

    keys->Add(WPD_OBJECT_CONTENT_TYPE);
    keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME);
    keys->Add(WPD_OBJECT_NAME);
    keys->Add(WPD_OBJECT_SIZE);
    keys->Add(WPD_OBJECT_DATE_CREATED);
    keys->Add(WPD_OBJECT_DATE_MODIFIED);
    keys->Add(WPD_FUNCTIONAL_OBJECT_CATEGORY);

    IPortableDeviceValues* values = nullptr;

    hr = properties->GetValues((LPCWSTR)objectId.utf16(), keys, &values);

    // The devices with a picky property support reject the property
    // query of some objects, as the Apple portable devices reject
    // the storage objects with InvalidObjectHandle: the minimal set
    // needed to place the object in the content tree is queried
    // again before the object is given up.

    if (FAILED(hr) || !values)
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the properties of the object"
                                        << objectId << "are not reported with"
                                        << s_hresultLabel(hr) << "- retrying with the"
                                        << "minimal property set";

        keys->Clear();

        keys->Add(WPD_OBJECT_CONTENT_TYPE);
        keys->Add(WPD_OBJECT_NAME);
        keys->Add(WPD_FUNCTIONAL_OBJECT_CATEGORY);

        hr = properties->GetValues((LPCWSTR)objectId.utf16(), keys, &values);
    }

    keys->Release();
    properties->Release();

    if (FAILED(hr) || !values)
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge: the properties of the object"
                                        << objectId << "are not reported with"
                                        << s_hresultLabel(hr);

        return false;
    }

    entry.objectId = objectId;

    values->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &entry.contentType);
    values->GetGuidValue(WPD_FUNCTIONAL_OBJECT_CATEGORY, &entry.functionalCategory);

    ULONGLONG size = 0;

    if (SUCCEEDED(values->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &size)))
    {
        entry.size = (quint64)size;
    }

    auto readString = [&values](REFPROPERTYKEY key) -> QString
    {
        LPWSTR string = nullptr;

        if (SUCCEEDED(values->GetStringValue(key, &string)) && string)
        {
            const QString value = QString::fromWCharArray(string);

            CoTaskMemFree(string);

            return value;
        }

        return QString();
    };

    entry.name     = readString(WPD_OBJECT_NAME);
    entry.fileName = readString(WPD_OBJECT_ORIGINAL_FILE_NAME);

    // The WPD object dates are OLE Automation dates, read through the raw
    // property values: the typed getters of IPortableDeviceValues do not
    // carry the VT_DATE values.

    PROPVARIANT dateValue;

    PropVariantInit(&dateValue);

    if (SUCCEEDED(values->GetValue(WPD_OBJECT_DATE_CREATED, &dateValue)) && (dateValue.vt == VT_DATE))
    {
        entry.created = s_oleDateToDateTime(dateValue.date);
    }

    PropVariantClear(&dateValue);
    PropVariantInit(&dateValue);

    if (SUCCEEDED(values->GetValue(WPD_OBJECT_DATE_MODIFIED, &dateValue)) && (dateValue.vt == VT_DATE))
    {
        entry.modified = s_oleDateToDateTime(dateValue.date);
    }

    PropVariantClear(&dateValue);

    values->Release();

    // The folders and the storage functional objects are the folders of
    // the virtual camera content tree. The other functional objects,
    // like the rendering services, are skipped entirely.

    entry.isFolder = IsEqualGUID(entry.contentType, WPD_CONTENT_TYPE_FOLDER)
                     || IsEqualGUID(entry.contentType, WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT);

    return true;
}

/**
 * @brief Read the user visible name of the object.
 *
 * The storage roots of the device, like the phone internal storage
 * or the plugged cards, are named like the folders.
 */
inline QString s_objectName(IPortableDeviceContent* const content, const QString& objectId)
{
    WpdObjectEntry entry;

    if (!s_readObjectEntry(content, objectId, entry))
    {
        return QString();
    }

    // The devices with a picky property support report some objects
    // with an original file name only, as the Apple portable devices
    // do for the storage containers: the file name is the fallback
    // of the user visible name, in line with the folder names
    // reported by the listings.

    return entry.name.isEmpty() ? entry.fileName : entry.name;
}

/**
 * @brief Resolve the virtual camera folder path to its WPD object id.
 *
 * The root path addresses the device object. The known folders are
 * resolved through the session map, and the unknown folders are
 * resolved by walking the content tree from the root, as the folder
 * paths are built from the object names listed before.
 *
 * @return The WPD object id of the folder path, or a null string when
 * the path is not resolved.
 */
inline QString s_objectIdForFolder(WpdSession& session, const QString& folder)
{
    if (folder.isEmpty() || (folder == QLatin1String("/")))
    {
        return QString::fromWCharArray(WPD_DEVICE_OBJECT_ID);
    }

    if (session.folderIds.contains(folder))
    {
        return session.folderIds.value(folder);
    }

    // Walk the content tree from the root, folder by folder, and
    // register the resolved object ids in the session map.

    IPortableDeviceContent* content = nullptr;

    if (FAILED(session.device->Content(&content)) || !content)
    {
        return QString();
    }

    QString parentObjectId = QString::fromWCharArray(WPD_DEVICE_OBJECT_ID);
    QString currentPath     = QLatin1String("/");
    QString objectId        = QString();

    const QStringList segments = folder.split(QLatin1Char('/'), Qt::SkipEmptyParts);

    for (const QString& segment : segments)
    {
        IEnumPortableDeviceObjectIDs* enumerator = nullptr;

        if (FAILED(content->EnumObjects(0, (LPCWSTR)parentObjectId.utf16(), nullptr, &enumerator)) || !enumerator)
        {
            break;
        }

        objectId.clear();

        LPWSTR childIds[16] = {};
        ULONG fetched       = 0;

        while (objectId.isEmpty() && SUCCEEDED(enumerator->Next(16, childIds, &fetched)) && (fetched > 0))
        {
            // The whole batch is always drained, so the strings allocated
            // by the enumerator are released even when the segment is
            // found before the end of the batch.

            for (ULONG i = 0 ; i < fetched ; ++i)
            {
                if (!childIds[i])
                {
                    continue;
                }

                const QString childId = QString::fromWCharArray(childIds[i]);

                CoTaskMemFree(childIds[i]);
                childIds[i] = nullptr;

                if (objectId.isEmpty() && (s_objectName(content, childId) == segment))
                {
                    objectId = childId;
                }
            }
        }

        enumerator->Release();

        if (objectId.isEmpty())
        {
            break;
        }

        currentPath = (currentPath == QLatin1String("/")) ? QString(QLatin1Char('/') + segment)
                                                         : QString(currentPath + QLatin1Char('/') + segment);

        session.folderIds.insert(currentPath, objectId);

        parentObjectId = objectId;
    }

    content->Release();

    if (folder == currentPath)
    {
        return objectId;
    }

    return QString();
}

/**
 * @brief Fill the item information from the content entry.
 *
 * The item dates follow the file creation time, as the import history
 * uses the creation stamps of the files, with the modification stamp
 * as the fallback for the devices which do not report the creation
 * dates.
 */
inline void s_fillItemInfo(const QString& folder, const WpdObjectEntry& entry, CamItemInfo& info)
{
    info.folder   = folder;
    info.name     = entry.fileName.isEmpty() ? entry.name : entry.fileName;
    info.size     = (qint64)entry.size;
    info.ctime    = entry.created.isValid() ? entry.created : entry.modified;
    info.width    = -1;
    info.height   = -1;
}

/**
 * @brief The WPD object format for the common file name suffixes, as the
 * MTP devices require the object format at the upload time.
 *
 * The unknown suffixes are uploaded with the unspecified format, which
 * the MTP devices accept for the generic files.
 */
inline GUID s_objectFormatForSuffix(const QString& suffix)
{
    if ((suffix == QLatin1String("jpg")) || (suffix == QLatin1String("jpeg")))
    {
        return WPD_OBJECT_FORMAT_JFIF;
    }

    if (suffix == QLatin1String("png"))
    {
        return WPD_OBJECT_FORMAT_PNG;
    }

    if (suffix == QLatin1String("gif"))
    {
        return WPD_OBJECT_FORMAT_GIF;
    }

    if ((suffix == QLatin1String("tif")) || (suffix == QLatin1String("tiff")))
    {
        return WPD_OBJECT_FORMAT_TIFF;
    }

    if (suffix == QLatin1String("bmp"))
    {
        return WPD_OBJECT_FORMAT_BMP;
    }

    if (suffix == QLatin1String("mp3"))
    {
        return WPD_OBJECT_FORMAT_MP3;
    }

    if (suffix == QLatin1String("wav"))
    {
        return WPD_OBJECT_FORMAT_WAVE;
    }

    if (suffix == QLatin1String("avi"))
    {
        return WPD_OBJECT_FORMAT_AVI;
    }

    if (suffix == QLatin1String("wma"))
    {
        return WPD_OBJECT_FORMAT_WMA;
    }

    if (suffix == QLatin1String("wmv"))
    {
        return WPD_OBJECT_FORMAT_WMV;
    }

    return WPD_OBJECT_FORMAT_UNSPECIFIED;
}

} // namespace Digikam

#endif // Q_OS_WIN
