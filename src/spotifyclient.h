#pragma once

#include "playbacktypes.h"

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QNetworkRequest>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QSharedPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVector>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTcpServer;
class QTcpSocket;

struct SpotifyDevice {
    QString id;
    QString name;
    QString type;
    int volumePercent = -1;
    bool isActive = false;
    bool isRestricted = false;
};

struct SpotifyPlayback {
    bool hasPlayback = false;
    bool isPlaying = false;
    qint64 progressMs = 0;
    qint64 durationMs = 0;
    int volumePercent = -1;
    bool hasVolume = false;
    bool canPause = false;
    bool canNext = false;
    bool canPrev = false;
    bool canSeek = false;
    MediaTrack track;
    QString deviceId;
    QString deviceName;
    QString deviceType;
    bool deviceRestricted = false;
    QString contextUri;
};

Q_DECLARE_METATYPE(SpotifyPlayback)
Q_DECLARE_METATYPE(SpotifyDevice)
Q_DECLARE_METATYPE(QVector<SpotifyDevice>)

// Spotify Web API client for the desktop app.
//
// Authentication uses OAuth 2.0 Authorization Code with PKCE and a loopback
// redirect on 127.0.0.1. No client secret is stored in the app. The user
// creates a free Spotify developer app, registers a loopback redirect URI
// such as http://127.0.0.1:8000/callback, and pastes its Client ID.
class SpotifyClient : public QObject {
    Q_OBJECT

public:
    explicit SpotifyClient(QObject *parent = nullptr);
    ~SpotifyClient() override;

    // Loads saved credentials and starts the playback polling loop when a
    // refresh token is available.
    void start();

    QString clientId() const { return m_clientId; }
    void setClientId(const QString &clientId);
    bool isSignedIn() const { return m_signedIn; }
    bool isAuthBusy() const { return m_authServer != nullptr || m_tokenRequestInFlight || m_authExchangeInFlight; }
    bool isAwaitingBrowser() const { return m_authServer != nullptr; }
    bool hasRefreshToken() const { return !m_refreshToken.isEmpty(); }
    SpotifyPlayback playback() const { return m_playback; }
    QVector<SpotifyDevice> devices() const { return m_devices; }

    // Starts the browser sign-in flow. The Client ID must be set first.
    void startAuth();
    void cancelAuth();
    void signOut();

    // Player actions. All are asynchronous and emit actionFailed() on error.
    void togglePlayPause();
    void next();
    void previous();
    void seek(qint64 positionMs);
    void rewind(qint64 amountMs = 10000);
    void forward(qint64 amountMs = 10000);
    void setVolume(int percent);
    void playTrack(const QString &uri, const QString &contextUri = QString());
    void fetchAlbum(const QString &albumId, const QString &albumName = QString());
    void search(const QString &query);
    void refreshNow();

    static QByteArray generateCodeVerifier();
    static QString codeChallenge(const QByteArray &verifier);
    static QStringList scopes();
    static int pickImageIndex(const QJsonArray &images);

    // Pure parsing helpers, exposed for tests.
    static MediaTrack parseTrack(const QJsonObject &object);
    static SpotifyPlayback parsePlayback(const QJsonObject &object);
    static QVector<MediaTrack> parseTrackArray(const QJsonArray &items);
    static QVector<SpotifyDevice> parseDevices(const QJsonObject &object);
    static QVector<MediaTrack> parseAlbumTracks(const QJsonObject &object);
    static QVector<MediaTrack> parseSearchResults(const QJsonObject &object);

signals:
    void signedInChanged(bool signedIn);
    void authStatusChanged(const QString &message, bool busy);
    void playbackChanged(const SpotifyPlayback &playback);
    void devicesChanged(const QVector<SpotifyDevice> &devices);
    void albumTracksReady(const QString &albumId, const QString &albumName,
                          const QVector<MediaTrack> &tracks);
    void albumFetchFailed(const QString &albumId, const QString &message);
    void searchResultsReady(const QString &query, const QVector<MediaTrack> &tracks);
    void searchFailed(const QString &query, const QString &message);
    void actionFailed(const QString &message);
    void actionSucceeded(const QString &message);

private:
    using ApiCallback = std::function<void(int status, const QJsonDocument &json,
                                           const QByteArray &raw,
                                           const QString &error,
                                           int retryAfterSeconds)>;

    struct PendingApiCall {
        std::function<void()> run;
    };

    static QByteArray formEncode(const QList<QPair<QString, QString>> &items);

    void handleIncomingCallback();
    void handleCallbackRequest(QTcpSocket *socket, QByteArray *buffer);
    void finishAuthWithError(const QString &message);
    void closeAuthServer();
    void refreshAccessToken(bool force = false);
    void handleTokenResponse(QNetworkReply *reply, bool initialAuth);
    void handleAuthFailure(const QString &message);
    void runWhenAuthorized(std::function<void()> call);
    void sendAuthorized(const QByteArray &method, const QUrl &url,
                        const QByteArray &body, ApiCallback callback,
                        bool allowRetry = true);
    void sendApi(const QByteArray &method, const QString &path,
                 const QList<QPair<QString, QString>> &query,
                 const QByteArray &jsonBody, ApiCallback callback);
    void pollPlayback();
    void pollDevices();
    void schedulePoll(int delayMs = 350);
    void handlePlaybackResponse(const QJsonObject &object);
    void handlePlaybackCleared();
    void handleApiFailure(int status, const QString &error, int retryAfter,
                          const QString &fallback = QString());
    void fetchAlbumPage(const QString &albumId, const QString &albumName, int offset,
                        const QSharedPointer<QVector<MediaTrack>> &tracks);
    void playOnFirstAvailableDevice(const QByteArray &jsonBody);
    void sendPlayRequest(const QByteArray &jsonBody, const QString &deviceId,
                         bool allowFallback, const QString &uri,
                         const QString &contextUri);
    void applyPlaybackCommand(const QByteArray &method, const QString &path,
                              const QList<QPair<QString, QString>> &query,
                              const QByteArray &body, const QString &successMessage);
    QNetworkRequest authorizedRequest(const QUrl &url) const;
    QUrl apiUrl(const QString &path,
                const QList<QPair<QString, QString>> &query = {}) const;

    QNetworkAccessManager *m_network = nullptr;
    QTimer *m_pollTimer = nullptr;
    QTimer *m_pollSoonTimer = nullptr;
    QTimer *m_authTimeout = nullptr;
    QTimer *m_deviceTimer = nullptr;
    QTimer *m_restoreTimer = nullptr;
    QTcpServer *m_authServer = nullptr;
    QByteArray m_callbackBuffer;

    QString m_clientId;
    QString m_refreshToken;
    QString m_accessToken;
    qint64 m_accessTokenExpiresAtMs = 0;
    QString m_redirectUri;
    QString m_authState;
    QString m_codeVerifier;
    bool m_signedIn = false;
    bool m_pollInFlight = false;
    bool m_devicePollInFlight = false;
    bool m_tokenRequestInFlight = false;
    bool m_pollDevicesRequested = true;
    bool m_authExchangeInFlight = false;
    QString m_lastSearchQuery;
    int m_pollFailures = 0;
    int m_rateLimitedUntilMs = 0;
    quint64 m_sessionGeneration = 0;
    QVector<PendingApiCall> m_pendingAfterRefresh;
    SpotifyPlayback m_playback;
    QVector<SpotifyDevice> m_devices;
};
