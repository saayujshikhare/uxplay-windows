#pragma once

#include <QString>
#include <QVector>

struct AudioOutputDevice {
    QString id;
    QString name;
    bool isDefault = false;
    bool isHeadphones = false;
    bool isMonitorSpeaker = false;
};

// Windows playback endpoint discovery and default-device routing.
// On non-Windows builds these functions return empty results.
namespace AudioDevices {

bool isSupported();

QVector<AudioOutputDevice> outputDevices(QString *error = nullptr);
QString defaultOutputDeviceId();
bool setDefaultOutputDevice(const QString &deviceId, QString *error = nullptr);

// Automatic choices used by the dashboard defaults:
//   Windows default -> a headphones/headset endpoint
//   UxPlay output   -> a "Monitor Speaker" endpoint
QString pickHeadphonesDevice(const QVector<AudioOutputDevice> &devices);
QString pickMonitorSpeakerDevice(const QVector<AudioOutputDevice> &devices);

// GStreamer element description passed to UxPlay's -as option, for example:
//   wasapisink device="{0.0.0.00000000}.{98e35b2b-...}"
QString uxplaySinkArgument(const QString &deviceId);

} // namespace AudioDevices
