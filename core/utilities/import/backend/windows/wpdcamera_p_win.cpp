/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera interface implementation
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

void* WpdCameraBridge::open(const QString& devicePath, WpdDeviceInfo& info)
{
    ComApartment apartment;

    if (apartment.isFailed())
    {
        return nullptr;
    }

    IPortableDevice* device = nullptr;

    HRESULT hr = CoCreateInstance(CLSID_PortableDevice,
                                  nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_IPortableDevice,
                                  (void**)&device);

    if (FAILED(hr) || !device)
    {
        return nullptr;
    }

    IPortableDeviceValues* clientInfo = nullptr;

    hr = CoCreateInstance(CLSID_PortableDeviceValues,
                         nullptr,
                         CLSCTX_INPROC_SERVER,
                         IID_IPortableDeviceValues,
                         (void**)&clientInfo);

    if (FAILED(hr) || !clientInfo)
    {
        device->Release();

        return nullptr;
    }

    clientInfo->SetStringValue(WPD_CLIENT_NAME, L"digiKam");
    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 9);
    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 3);
    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0);
    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE,
                                        SECURITY_IMPERSONATION);

    hr = device->Open((LPCWSTR)devicePath.utf16(), clientInfo);

    clientInfo->Release();

    if (FAILED(hr))
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge::open: the device" << devicePath
                                        << "is not opened with" << s_hresultLabel(hr);

        device->Release();

        return nullptr;
    }

    // Read the device properties: the friendly name, the manufacturer,
    // the model, the serial number, the firmware version, and the
    // device type.

    IPortableDeviceContent* content = nullptr;

    if (SUCCEEDED(device->Content(&content)) && content)
    {
        IPortableDeviceProperties* properties = nullptr;

        if (SUCCEEDED(content->Properties(&properties)) && properties)
        {
            IPortableDeviceKeyCollection* keys = nullptr;

            if (SUCCEEDED(CoCreateInstance(CLSID_PortableDeviceKeyCollection,
                                           nullptr,
                                           CLSCTX_INPROC_SERVER,
                                           IID_IPortableDeviceKeyCollection,
                                           (void**)&keys)) && keys)
            {
                keys->Add(WPD_OBJECT_NAME);
                keys->Add(WPD_DEVICE_MANUFACTURER);
                keys->Add(WPD_DEVICE_MODEL);
                keys->Add(WPD_DEVICE_SERIAL_NUMBER);
                keys->Add(WPD_DEVICE_FIRMWARE_VERSION);
                keys->Add(WPD_DEVICE_TYPE);

                IPortableDeviceValues* values = nullptr;

                if (SUCCEEDED(properties->GetValues(WPD_DEVICE_OBJECT_ID, keys, &values)) && values)
                {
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

                    info.deviceName    = readString(WPD_OBJECT_NAME);
                    info.manufacturer  = readString(WPD_DEVICE_MANUFACTURER);
                    info.model         = readString(WPD_DEVICE_MODEL);
                    info.serialNumber  = readString(WPD_DEVICE_SERIAL_NUMBER);
                    info.firmwareVersion = readString(WPD_DEVICE_FIRMWARE_VERSION);

                    DWORD deviceType = 0;

                    if (SUCCEEDED(values->GetUnsignedIntegerValue(WPD_DEVICE_TYPE, &deviceType)))
                    {
                        switch (deviceType)
                        {
                            case WPD_DEVICE_TYPE_CAMERA:
                            {
                                info.deviceType = QLatin1String("camera");

                                break;
                            }

                            case WPD_DEVICE_TYPE_VIDEO:
                            {
                                info.deviceType = QLatin1String("video camera");

                                break;
                            }

                            case WPD_DEVICE_TYPE_MEDIA_PLAYER:
                            {
                                info.deviceType = QLatin1String("media player");

                                break;
                            }

                            case WPD_DEVICE_TYPE_PHONE:
                            {
                                info.deviceType = QLatin1String("phone");

                                break;
                            }

                            default:
                            {
                                info.deviceType = QLatin1String("portable device");

                                break;
                            }
                        }
                    }

                    values->Release();
                }

                keys->Release();
            }

            properties->Release();
        }

        content->Release();
    }

    if (info.deviceName.isEmpty())
    {
        info.deviceName = QString(info.manufacturer + QLatin1Char(' ') + info.model).simplified();

        if (info.deviceName.isEmpty())
        {
            info.deviceName = QLatin1String("Portable Device");
        }
    }

    // The capability switches follow the WPD commands supported by the
    // device: the deletions and the uploads are optional in the MTP
    // device profiles.

    IPortableDeviceCapabilities* capabilities = nullptr;

    if (SUCCEEDED(device->Capabilities(&capabilities)) && capabilities)
    {
        IPortableDeviceKeyCollection* commands = nullptr;

        if (SUCCEEDED(capabilities->GetSupportedCommands(&commands)) && commands)
        {
            DWORD count = 0;

            if (SUCCEEDED(commands->GetCount(&count)))
            {
                for (DWORD i = 0 ; i < count ; ++i)
                {
                    PROPERTYKEY key;

                    if (SUCCEEDED(commands->GetAt(i, &key)))
                    {
                        if (IsEqualPropertyKey(key, WPD_COMMAND_OBJECT_MANAGEMENT_DELETE_OBJECTS))
                        {
                            info.canDeleteOneFile = true;
                        }

                        if (IsEqualPropertyKey(key, WPD_COMMAND_OBJECT_MANAGEMENT_CREATE_OBJECT_WITH_PROPERTIES_AND_DATA))
                        {
                            info.canReceiveFile = true;
                        }
                    }
                }
            }

            commands->Release();
        }

        // The storages of the device drive the free space report.

        IPortableDevicePropVariantCollection* storages = nullptr;

        HRESULT storageHr = capabilities->GetFunctionalObjects(WPD_FUNCTIONAL_CATEGORY_STORAGE, &storages);

        if (FAILED(storageHr) || !storages)
        {
            qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge::open: the storage functional"
                                            << "objects of the device are not reported with"
                                            << s_hresultLabel(storageHr);
        }
        else
        {
            DWORD count = 0;

            storages->GetCount(&count);

            info.storagesFound = (count > 0);

            qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge::open: the device reports" << count
                                            << "storage functional objects";

            storages->Release();
        }

        capabilities->Release();
    }

    WpdSession* const session = new WpdSession();

    session->deviceId = devicePath;
    session->device   = device;

    return session;
}

void WpdCameraBridge::close(void* session)
{
    if (!session)
    {
        return;
    }

    delete static_cast<WpdSession*>(session);
}

void WpdCameraBridge::cancel(void* session)
{
    if (!session)
    {
        return;
    }

    static_cast<WpdSession*>(session)->cancelled = true;
}

bool WpdCameraBridge::adviseEvents(void* session, WpdCamera* camera)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device || !camera)
    {
        return false;
    }

    ComApartment apartment;

    if (apartment.isFailed())
    {
        return false;
    }

    // The constructor reference of the callback is transferred to the
    // session: the callback is released with the session, after the
    // registration is released with Unadvise.

    WpdEventCallback* const callback = new WpdEventCallback(camera);

    LPWSTR cookie = nullptr;

    const HRESULT hr = s->device->Advise(0, callback, nullptr, &cookie);

    if (FAILED(hr) || !cookie)
    {
        callback->Release();

        return false;
    }

    s->eventCallback = callback;
    s->eventCookie  = QString::fromWCharArray(cookie);

    CoTaskMemFree(cookie);

    return true;
}

bool WpdCameraBridge::freeSpace(void* session, qint64& bytesSize, qint64& bytesAvail)
{
    WpdSession* const s = static_cast<WpdSession*>(session);

    if (!s || !s->device)
    {
        return false;
    }

    ComApartment apartment;

    if (apartment.isFailed())
    {
        return false;
    }

    IPortableDeviceCapabilities* capabilities = nullptr;

    const HRESULT capabilitiesHr = s->device->Capabilities(&capabilities);

    if (FAILED(capabilitiesHr) || !capabilities)
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge::freeSpace: the device capabilities"
                                        << "are not reported with"
                                        << s_hresultLabel(capabilitiesHr);

        return false;
    }

    IPortableDevicePropVariantCollection* storages = nullptr;

    HRESULT hr = capabilities->GetFunctionalObjects(WPD_FUNCTIONAL_CATEGORY_STORAGE, &storages);

    capabilities->Release();

    if (FAILED(hr) || !storages)
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge::freeSpace: the storage functional"
                                        << "objects of the device are not reported with"
                                        << s_hresultLabel(hr);

        return false;
    }

    IPortableDeviceContent* content = nullptr;

    if (FAILED(s->device->Content(&content)))
    {
        storages->Release();

        return false;
    }

    IPortableDeviceProperties* properties = nullptr;

    if (FAILED(content->Properties(&properties)))
    {
        content->Release();
        storages->Release();

        return false;
    }

    IPortableDeviceKeyCollection* keys = nullptr;

    hr = CoCreateInstance(CLSID_PortableDeviceKeyCollection,
                          nullptr,
                          CLSCTX_INPROC_SERVER,
                          IID_IPortableDeviceKeyCollection,
                          (void**)&keys);

    quint64 totalSize  = 0;
    quint64 totalAvail = 0;
    bool found         = false;

    if (SUCCEEDED(hr) && keys)
    {
        keys->Add(WPD_STORAGE_CAPACITY);
        keys->Add(WPD_STORAGE_FREE_SPACE_IN_BYTES);

        DWORD count = 0;

        if (SUCCEEDED(storages->GetCount(&count)))
        {
            for (DWORD i = 0 ; i < count ; ++i)
            {
                PROPVARIANT variant;

                PropVariantInit(&variant);

                if (SUCCEEDED(storages->GetAt(i, &variant)) && (variant.vt == VT_LPWSTR) && variant.pwszVal)
                {
                    const QString storageId = QString::fromWCharArray(variant.pwszVal);

                    IPortableDeviceValues* values = nullptr;

                    if (SUCCEEDED(properties->GetValues((LPCWSTR)storageId.utf16(), keys, &values)) && values)
                    {
                        ULONGLONG capacity    = 0;
                        ULONGLONG freeSpace64 = 0;

                        if (SUCCEEDED(values->GetUnsignedLargeIntegerValue(WPD_STORAGE_CAPACITY, &capacity)))
                        {
                            totalSize += (quint64)capacity;
                            found      = true;
                        }

                        if (SUCCEEDED(values->GetUnsignedLargeIntegerValue(WPD_STORAGE_FREE_SPACE_IN_BYTES,
                                                                           &freeSpace64)))
                        {
                            totalAvail += (quint64)freeSpace64;
                        }

                        values->Release();
                    }
                }

                PropVariantClear(&variant);
            }
        }

        keys->Release();
    }

    properties->Release();
    content->Release();
    storages->Release();

    if (!found)
    {
        qCWarning(DIGIKAM_IMPORTUI_LOG) << "WpdCameraBridge::freeSpace: no storage capacity"
                                        << "of the device is reported";

        return false;
    }

    bytesSize  = (qint64)totalSize;
    bytesAvail = (qint64)totalAvail;

    return true;
}


} // namespace Digikam

#endif // Q_OS_WIN
