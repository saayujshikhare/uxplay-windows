#include "audiodevices.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <propidl.h>
#endif

#include <QDebug>

#include <cstring>
#include <string>

namespace {

int headphoneScore(const QString &name)
{
    const QString lower = name.toLower();
    if (lower.contains(QStringLiteral("headphone"))) {
        return lower.startsWith(QStringLiteral("headphone")) ? 4 : 3;
    }
    if (lower.contains(QStringLiteral("headset"))) {
        return 2;
    }
    if (lower.contains(QStringLiteral("earbud")) || lower.contains(QStringLiteral("earphone"))
        || lower.contains(QStringLiteral("airpods"))) {
        return 2;
    }
    return 0;
}

int monitorScore(const QString &name)
{
    const QString lower = name.toLower();
    if (lower.contains(QStringLiteral("monitor speaker"))) {
        return 4;
    }
    if (lower.startsWith(QStringLiteral("monitor"))) {
        return 3;
    }
    if (lower.contains(QStringLiteral("monitor"))) {
        return 2;
    }
    return 0;
}

bool isHeadphoneName(const QString &name)
{
    return headphoneScore(name) > 0;
}

bool isMonitorName(const QString &name)
{
    return monitorScore(name) > 0;
}

#ifdef _WIN32

const GUID kClsidMMDeviceEnumerator = {
    0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}
};
const GUID kIidIMMDeviceEnumerator = {
    0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}
};
const GUID kClsidPolicyConfigClient = {
    0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}
};
const GUID kIidPolicyConfig = {
    0xf8679f50, 0x850a, 0x41cf, {0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8}
};
const PROPERTYKEY kDeviceFriendlyName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
    14
};

// Undocumented COM interface used by the Windows sound control panel.
// IID {f8679f50-850a-41cf-9c72-430f290290c8}, SetDefaultEndpoint is slot 13
// after IUnknown. Stable on Windows 7 through Windows 11.
struct DeviceShareMode;
struct IPolicyConfig : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX **) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX **) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX *, WAVEFORMATEX *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, struct DeviceShareMode *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, struct DeviceShareMode *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

class ComScope {
public:
    ComScope()
    {
        const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(result)) {
            m_ok = true;
            m_uninitialize = true;
        } else if (result == RPC_E_CHANGED_MODE) {
            // Another part of the app already initialized COM in this thread.
            m_ok = true;
        }
    }
    ~ComScope()
    {
        if (m_uninitialize) {
            CoUninitialize();
        }
    }
    bool ok() const { return m_ok; }

private:
    bool m_ok = false;
    bool m_uninitialize = false;
};

QString hresultText(const QString &context, HRESULT result)
{
    return QStringLiteral("%1 (0x%2)")
        .arg(context)
        .arg(static_cast<quint32>(result), 8, 16, QLatin1Char('0'));
}

QString wideToQString(const wchar_t *value)
{
    if (!value) {
        return {};
    }
    return QString::fromWCharArray(value);
}

#endif // _WIN32

} // namespace

namespace AudioDevices {

bool isSupported()
{
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

QString pickHeadphonesDevice(const QVector<AudioOutputDevice> &devices)
{
    QString bestId;
    int bestScore = 0;
    for (const AudioOutputDevice &device : devices) {
        const int score = headphoneScore(device.name);
        if (score > bestScore) {
            bestScore = score;
            bestId = device.id;
        }
    }
    return bestId;
}

QString pickMonitorSpeakerDevice(const QVector<AudioOutputDevice> &devices)
{
    QString bestId;
    int bestScore = 0;
    for (const AudioOutputDevice &device : devices) {
        const int score = monitorScore(device.name);
        if (score > bestScore) {
            bestScore = score;
            bestId = device.id;
        }
    }
    return bestId;
}

QString uxplaySinkArgument(const QString &deviceId)
{
    const QString id = deviceId.trimmed();
    if (id.isEmpty() || id.contains(QLatin1Char('"')) || id.contains(QLatin1Char('\n'))
        || id.contains(QLatin1Char('\r'))) {
        return {};
    }
    return QStringLiteral("wasapisink device=\"%1\"").arg(id);
}

#ifdef _WIN32

QVector<AudioOutputDevice> outputDevices(QString *error)
{
    QVector<AudioOutputDevice> devices;
    ComScope com;
    if (!com.ok()) {
        if (error) {
            *error = QStringLiteral("Could not initialize Windows audio (COM).");
        }
        return devices;
    }

    IMMDeviceEnumerator *enumerator = nullptr;
    HRESULT result = CoCreateInstance(
        kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL,
        kIidIMMDeviceEnumerator, reinterpret_cast<void **>(&enumerator)
    );
    if (FAILED(result) || !enumerator) {
        if (error) {
            *error = hresultText(QStringLiteral("Could not open the Windows audio device list"), result);
        }
        return devices;
    }

    QString defaultId;
    IMMDevice *defaultDevice = nullptr;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &defaultDevice))
        && defaultDevice) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(defaultDevice->GetId(&id)) && id) {
            defaultId = QString::fromWCharArray(id);
            CoTaskMemFree(id);
        }
        defaultDevice->Release();
    }

    IMMDeviceCollection *collection = nullptr;
    result = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(result) || !collection) {
        if (error) {
            *error = hresultText(QStringLiteral("Could not list Windows playback devices"), result);
        }
        enumerator->Release();
        return devices;
    }

    UINT count = 0;
    if (SUCCEEDED(collection->GetCount(&count))) {
        for (UINT index = 0; index < count; ++index) {
            IMMDevice *device = nullptr;
            if (FAILED(collection->Item(index, &device)) || !device) {
                continue;
            }
            LPWSTR wideId = nullptr;
            if (FAILED(device->GetId(&wideId)) || !wideId) {
                device->Release();
                continue;
            }
            const QString id = QString::fromWCharArray(wideId);
            CoTaskMemFree(wideId);

            QString name = id;
            IPropertyStore *store = nullptr;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)) && store) {
                PROPVARIANT value;
                memset(&value, 0, sizeof(value));
                if (SUCCEEDED(store->GetValue(kDeviceFriendlyName, &value))) {
                    if (value.vt == VT_LPWSTR && value.pwszVal) {
                        const QString friendly = wideToQString(value.pwszVal);
                        if (!friendly.trimmed().isEmpty()) {
                            name = friendly;
                        }
                    }
                    if (value.vt == VT_LPWSTR && value.pwszVal) {
                        CoTaskMemFree(value.pwszVal);
                    } else if (value.vt == VT_BSTR && value.bstrVal) {
                        SysFreeString(value.bstrVal);
                    } else if ((value.vt & VT_ARRAY) == 0 && value.vt == VT_UNKNOWN && value.punkVal) {
                        value.punkVal->Release();
                    }
                }
                store->Release();
            }
            device->Release();

            AudioOutputDevice output;
            output.id = id;
            output.name = name;
            output.isDefault = !defaultId.isEmpty() && id == defaultId;
            output.isHeadphones = isHeadphoneName(name);
            output.isMonitorSpeaker = isMonitorName(name);
            devices.append(output);
        }
    }
    collection->Release();
    enumerator->Release();
    return devices;
}

QString defaultOutputDeviceId()
{
    ComScope com;
    if (!com.ok()) {
        return {};
    }
    IMMDeviceEnumerator *enumerator = nullptr;
    if (FAILED(CoCreateInstance(kClsidMMDeviceEnumerator, nullptr, CLSCTX_ALL,
                                kIidIMMDeviceEnumerator,
                                reinterpret_cast<void **>(&enumerator)))
        || !enumerator) {
        return {};
    }
    QString resultId;
    IMMDevice *device = nullptr;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device))
        && device) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(device->GetId(&id)) && id) {
            resultId = QString::fromWCharArray(id);
            CoTaskMemFree(id);
        }
        device->Release();
    }
    enumerator->Release();
    return resultId;
}

bool setDefaultOutputDevice(const QString &deviceId, QString *error)
{
    const QString trimmed = deviceId.trimmed();
    if (trimmed.isEmpty()) {
        if (error) {
            *error = QStringLiteral("No playback device was selected.");
        }
        return false;
    }
    ComScope com;
    if (!com.ok()) {
        if (error) {
            *error = QStringLiteral("Could not initialize Windows audio (COM).");
        }
        return false;
    }

    const std::wstring wideId = trimmed.toStdWString();
    IPolicyConfig *policy = nullptr;
    HRESULT result = CoCreateInstance(
        kClsidPolicyConfigClient, nullptr, CLSCTX_ALL,
        kIidPolicyConfig, reinterpret_cast<void **>(&policy)
    );
    if (FAILED(result) || !policy) {
        if (error) {
            *error = hresultText(QStringLiteral("Windows audio policy is not available"), result);
        }
        return false;
    }

    const HRESULT consoleResult = policy->SetDefaultEndpoint(wideId.c_str(), eConsole);
    const HRESULT multimediaResult = policy->SetDefaultEndpoint(wideId.c_str(), eMultimedia);
    // Windows normally links Console and Multimedia, but Communications is a
    // separate role. Route it too when the device accepts it.
    policy->SetDefaultEndpoint(wideId.c_str(), eCommunications);
    policy->Release();

    if (FAILED(consoleResult) || FAILED(multimediaResult)) {
        if (error) {
            *error = hresultText(
                QStringLiteral("Windows refused to change the default playback device"),
                FAILED(consoleResult) ? consoleResult : multimediaResult
            );
        }
        return false;
    }
    return true;
}

#else // _WIN32

QVector<AudioOutputDevice> outputDevices(QString *error)
{
    if (error) {
        *error = QStringLiteral("Audio output routing is available on Windows only.");
    }
    return {};
}

QString defaultOutputDeviceId()
{
    return {};
}

bool setDefaultOutputDevice(const QString &, QString *error)
{
    if (error) {
        *error = QStringLiteral("Audio output routing is available on Windows only.");
    }
    return false;
}

#endif // _WIN32

} // namespace AudioDevices
