#pragma once

#include "dacpclient.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QTimer>

class QFile;

struct AirPlayState {
    bool sessionActive = false;
    bool hasTrack = false;
    bool isPlaying = false;
    bool controlsAvailable = false;
    bool hasProgress = false;
    bool volumeAvailable = false;
    int volume = -1;
    qint64 progressMs = 0;
    qint64 durationMs = 0;
    QString deviceName;
    QString deviceModel;
    QString title;
    QString artist;
    QString album;
    QString coverPath;
    quint64 coverRevision = 0;
};

Q_DECLARE_METATYPE(AirPlayState)

// Watches the files UxPlay writes for an active AirPlay client:
//   -md  metadata text, -ca cover art image, -dacp DACP remote credentials.
// It also tails the session log for the connecting device name. Controls use
// DACP when the sender offers it; metadata-only sessions stay read-only.
class AirPlayMonitor : public QObject {
    Q_OBJECT

public:
    AirPlayMonitor(const QString &metadataPath, const QString &coverPath,
                   const QString &dacpPath, const QString &sessionLogPath,
                   QObject *parent = nullptr);
    ~AirPlayMonitor() override;

    void start();
    void stop();
    void resetSession();
    AirPlayState state() const { return m_state; }
    bool dacpAvailable() const;

public slots:
    void playPause();
    void next();
    void previous();
    void rewind();
    void forward();
    void setVolume(int percent);

signals:
    void stateChanged(const AirPlayState &state);
    void notice(const QString &message);

private slots:
    void pollFiles();

private:
    void pollLog();
    void pollMetadata();
    void pollCover();
    void pollDacpFile();
    void handleConnectionLine(const QString &name, const QString &model, const QString &deviceId);
    void onDacpReadyChanged(bool ready);
    void onDacpStatus(const DacpPlayStatus &status);
    void onDacpVolume(int percent);
    void applyMetadataText(const QByteArray &bytes);
    void clearActiveTrack();
    void publishState();

    QString m_metadataPath;
    QString m_coverPath;
    QString m_dacpPath;
    QString m_sessionLogPath;

    QTimer *m_fileTimer = nullptr;
    DacpClient *m_dacp = nullptr;
    QFile *m_logFile = nullptr;
    qint64 m_logPosition = 0;
    QByteArray m_logPartial;

    QByteArray m_metadataBytes;
    bool m_hasMetadataFile = false;
    bool m_metadataValid = false;
    QString m_metaTitle;
    QString m_metaArtist;
    QString m_metaAlbum;

    bool m_hasCover = false;
    quint64 m_coverRevision = 0;
    qint64 m_coverLastSize = -1;
    qint64 m_coverLastModified = -1;

    bool m_dacpFilePresent = false;
    QString m_dacpId;
    QString m_activeRemote;
    bool m_dacpReady = false;
    bool m_hasDacpStatus = false;
    DacpPlayStatus m_dacpStatus;
    int m_volume = -1;

    bool m_sessionActive = false;
    QString m_deviceName;
    QString m_deviceModel;
    AirPlayState m_state;
};
