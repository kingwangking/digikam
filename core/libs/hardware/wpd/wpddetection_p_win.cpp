/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Windows Portable Devices camera detection implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "wpddetection_p.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QMetaObject>
#include <QString>
#include <QTimer>

// Windows includes

#include <windows.h>
#include <dbt.h>
#include <objbase.h>                // COM base interfaces, CoInitializeEx
#include <wtypes.h>                 // PROPERTYKEY expected by propkeydef.h through portabledevice.h
#include <initguid.h>               // the WPD property and command GUIDs are defined locally
#include <portabledevice.h>
#include <portabledeviceapi.h>

namespace Digikam
{

namespace
{

/**
 * @brief A COM apartment scope for one call.
 *
 * The WPD interfaces are apartment threaded, and the enumeration can
 * be called from any thread. The apartment is released only when this
 * call has initialized it.
 */
class Q_DECL_HIDDEN ComApartment
{
public:

    ComApartment()
    {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

        m_failed        = FAILED(hr);
        m_uninitializes = (hr == S_OK);
    }

    ~ComApartment()
    {
        if (m_uninitializes)
        {
            CoUninitialize();
        }
    }

    bool isFailed() const
    {
        return m_failed;
    }

private:

    bool m_failed        = true;
    bool m_uninitializes = false;
};

/**
 * @return The user visible name of the WPD device type.
 */
QString s_deviceTypeName(const DWORD deviceType)
{
    switch (deviceType)
    {
        case WPD_DEVICE_TYPE_CAMERA:
        {
            return QLatin1String("camera");
        }

        case WPD_DEVICE_TYPE_VIDEO:
        {
            return QLatin1String("video camera");
        }

        case WPD_DEVICE_TYPE_MEDIA_PLAYER:
        {
            return QLatin1String("media player");
        }

        case WPD_DEVICE_TYPE_PHONE:
        {
            return QLatin1String("phone");
        }

        case WPD_DEVICE_TYPE_PERSONAL_INFORMATION_MANAGER:
        {
            return QLatin1String("personal information manager");
        }

        case WPD_DEVICE_TYPE_AUDIO_RECORDER:
        {
            return QLatin1String("audio recorder");
        }

        default:
        {
            return QLatin1String("portable device");
        }
    }
}

/**
 * @brief Read the user visible device properties of an opened portable
 * device: the friendly name, the manufacturer, the model, and the
 * device type.
 */
void s_readDeviceProperties(IPortableDevice* const device, WpdDetection::Device& info)
{
    IPortableDeviceContent* content = nullptr;

    if (FAILED(device->Content(&content)) || !content)
    {
        return;
    }

    IPortableDeviceProperties* properties = nullptr;

    HRESULT hr = content->Properties(&properties);

    content->Release();

    if (FAILED(hr) || !properties)
    {
        return;
    }

    IPortableDeviceKeyCollection* keys = nullptr;

    hr = CoCreateInstance(CLSID_PortableDeviceKeyCollection,
                          nullptr,
                          CLSCTX_INPROC_SERVER,
                          IID_IPortableDeviceKeyCollection,
                          (void**)&keys);

    if (FAILED(hr) || !keys)
    {
        properties->Release();

        return;
    }

    keys->Add(WPD_OBJECT_NAME);
    keys->Add(WPD_DEVICE_MANUFACTURER);
    keys->Add(WPD_DEVICE_MODEL);
    keys->Add(WPD_DEVICE_TYPE);

    IPortableDeviceValues* values = nullptr;

    hr = properties->GetValues(WPD_DEVICE_OBJECT_ID, keys, &values);

    keys->Release();
    properties->Release();

    if (FAILED(hr) || !values)
    {
        return;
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

    const QString name = readString(WPD_OBJECT_NAME);
    const QString manufacturer = readString(WPD_DEVICE_MANUFACTURER);
    const QString model = readString(WPD_DEVICE_MODEL);

    DWORD deviceType = 0;

    if (SUCCEEDED(values->GetUnsignedIntegerValue(WPD_DEVICE_TYPE, &deviceType)))
    {
        info.type = s_deviceTypeName(deviceType);
    }

    values->Release();

    // The friendly name is what the desktop shows for the device: the
    // manufacturer and the model are the fallback, as the MTP phones
    // do not always report a friendly name.

    if (!name.isEmpty())
    {
        info.name = name;
    }
    else if (!manufacturer.isEmpty() || !model.isEmpty())
    {
        info.name = QString(manufacturer + QLatin1Char(' ') + model).simplified();
    }
}

} // namespace

WpdDetection::Private::Private(WpdDetection* const q)
    : q(q)
{
    // A single plug event reports several device node change
    // broadcasts while the device drivers settle. The refresh is
    // debounced: the single shot timer is restarted by every
    // broadcast, and the device list is enumerated again once, when
    // the broadcasts settle. The half second delay keeps the hotplug
    // responsive while the device enumeration and the menu rebuilds
    // run once per plug event.

    hotplugDebounce = new QTimer(q);
    hotplugDebounce->setSingleShot(true);
    hotplugDebounce->setInterval(500);

    QObject::connect(hotplugDebounce, &QTimer::timeout, q, [q]()
    {
        q->devicesChanged();
    });
}

WpdDetection::Private::~Private()
{
}

bool WpdDetection::Private::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
    Q_UNUSED(result);

    // The device node change broadcasts are delivered without any
    // device detail: the portable device list is enumerated again when
    // any device node changes on the computer.

    if (eventType != QByteArrayLiteral("windows_generic_MSG"))
    {
        return false;
    }

    const MSG* const msg = static_cast<const MSG*>(message);

    if ((msg->message != WM_DEVICECHANGE) || (msg->wParam != DBT_DEVNODES_CHANGED))
    {
        return false;
    }

    // The refresh runs on the main thread, outside the window procedure
    // which must return quickly. The debounce timer is restarted by
    // every broadcast, so the bursts sent while the device drivers
    // settle collapse into one refresh: the device diff is computed
    // once, and the added and the removed devices are reported only
    // once.

    QMetaObject::invokeMethod(q, [this]()
    {
        hotplugDebounce->start();
    }, Qt::QueuedConnection);

    return false;
}

bool WpdDetection::Private::enumerateDevices(WpdDetection::DeviceList& devices)
{
    devices.clear();

    ComApartment apartment;

    if (apartment.isFailed())
    {
        return false;
    }

    IPortableDeviceManager* manager = nullptr;

    HRESULT hr = CoCreateInstance(CLSID_PortableDeviceManager,
                                  nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_IPortableDeviceManager,
                                  (void**)&manager);

    if (FAILED(hr) || !manager)
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdDetection: the portable device manager is not available";

        return false;
    }

    DWORD count = 0;

    manager->GetDevices(nullptr, &count);

    if (count == 0)
    {
        manager->Release();

        return true;
    }

    LPWSTR* const deviceIds = new LPWSTR[count];

    hr = manager->GetDevices(deviceIds, &count);

    if (SUCCEEDED(hr))
    {
        for (DWORD i = 0 ; i < count ; ++i)
        {
            WpdDetection::Device info;
            info.uuid = QString::fromWCharArray(deviceIds[i]);

            // The device friendly name and the device type are read
            // through a temporary device session.

            IPortableDevice* device = nullptr;

            if (SUCCEEDED(CoCreateInstance(CLSID_PortableDevice,
                                           nullptr,
                                           CLSCTX_INPROC_SERVER,
                                           IID_IPortableDevice,
                                           (void**)&device)) && device)
            {
                IPortableDeviceValues* clientInfo = nullptr;

                if (SUCCEEDED(CoCreateInstance(CLSID_PortableDeviceValues,
                                               nullptr,
                                               CLSCTX_INPROC_SERVER,
                                               IID_IPortableDeviceValues,
                                               (void**)&clientInfo)) && clientInfo)
                {
                    clientInfo->SetStringValue(WPD_CLIENT_NAME, L"digiKam");
                    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 9);
                    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 3);
                    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0);
                    clientInfo->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE,
                                                        SECURITY_IMPERSONATION);

                    if (SUCCEEDED(device->Open(deviceIds[i], clientInfo)))
                    {
                        s_readDeviceProperties(device, info);
                    }

                    clientInfo->Release();
                }

                device->Close();
                device->Release();
            }

            if (info.name.isEmpty())
            {
                info.name = QLatin1String("Portable Device");
            }

            qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdDetection: device" << info.name
                                          << "type" << info.type
                                          << "uuid" << info.uuid;

            devices << info;

            CoTaskMemFree(deviceIds[i]);
        }
    }
    else
    {
        qCDebug(DIGIKAM_IMPORTUI_LOG) << "WpdDetection: the portable device enumeration failed";
    }

    delete [] deviceIds;

    manager->Release();

    return !devices.isEmpty();
}

} // namespace Digikam

#endif // Q_OS_WIN
