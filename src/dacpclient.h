#pragma once

#include <QByteArray>
#include <QLibrary>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
class QSocketNotifier;

struct DacpPlayStatus {
    bool hasPlayState = false;
    bool isPlaying = false;
    QString title;
    QString artist;
    QString album;
    qint64 elapsedMs = -1;
    qint64 durationMs = -1;
};

Q_DECLARE_METATYPE(DacpPlayStatus)

// Sends AirPlay 1 / DACP remote commands to the sender that is streaming to
// UxPlay. UxPlay writes the sender's DACP-ID and Active-Remote token to a
// transient file (-dacp). This class resolves iTunes_Ctrl_<DACP-ID>._dacp._tcp
// through the bundled DNS-SD library, then talks HTTP to the sender directly.
class DacpClient : public QObject {
    Q_OBJECT

public:
    explicit DacpClient(QObject *parent = nullptr);
    ~DacpClient() override;

    void setCredentials(const QString &dacpId, const QString &activeRemote);
    void clearCredentials();
    bool isReady() const { return m_ready; }
    QString dacpId() const { return m_dacpId; }

    void playPause();
    void next();
    void previous();
    void rewind();
    void forward();
    void setVolume(int percent);

    // Pure DMAP parsers, exposed for tests.
    static bool parsePlayStatus(const QByteArray &payload, DacpPlayStatus *status);
    static int parseVolume(const QByteArray &payload, bool *ok = nullptr);

signals:
    void readyChanged(bool ready);
    void playStatusReceived(const DacpPlayStatus &status);
    void volumeReceived(int percent);
    void commandFailed(const QString &message);

private:
    void startResolve();
    void scheduleRetry(int delayMs = 4000);
    void cancelRefs();
    void cancelResolveRef();
    void cancelAddressRef();
    void beginAddressLookup(const QString &host, quint16 port);
    void finishResolution(const QString &address, quint16 port);
    void resetEndpoint(bool retry);
    void startPolling();
    void pollStatus();
    void pollVolume();
    void sendGet(const QString &command,
                 std::function<void(int status, const QByteArray &body,
                                    const QString &error)> callback);
    void sendCommand(const QString &command,
                     std::function<void(bool ok)> done = {});
    QUrl dacpUrl(const QString &command) const;

    static void resolveCallback(void *ref, quint32 flags, quint32 interfaceIndex,
                                qint32 errorCode, const char *fullname,
                                const char *hosttarget, quint16 port,
                                quint16 txtLen, const unsigned char *txtRecord,
                                void *context);
    static void addressCallback(void *ref, quint32 flags, quint32 interfaceIndex,
                                qint32 errorCode, const char *hostname,
                                const void *address, quint32 ttl, void *context);

    using DnsResolveCallback = void (*)(void *, quint32, quint32, qint32,
                                        const char *, const char *, quint16,
                                        quint16, const unsigned char *, void *);
    using DnsAddressCallback = void (*)(void *, quint32, quint32, qint32,
                                        const char *, const void *, quint32, void *);
    using DnsResolveFn = qint32 (*)(void **, quint32, quint32, const char *,
                                    const char *, const char *,
                                    DnsResolveCallback, void *);
    using DnsGetAddrInfoFn = qint32 (*)(void **, quint32, quint32, quint32,
                                        const char *, DnsAddressCallback, void *);
    using DnsRefSockFdFn = qintptr (*)(void *);
    using DnsProcessResultFn = qint32 (*)(void *);
    using DnsDeallocateFn = void (*)(void *);

    bool loadDnsSd();
    void attachNotifier(void *ref, QSocketNotifier **notifier);

    QLibrary m_library;
    bool m_libraryLoaded = false;
    bool m_libraryOk = false;

    DnsResolveFn m_resolveFn = nullptr;
    DnsGetAddrInfoFn m_getAddrInfoFn = nullptr;
    DnsRefSockFdFn m_refSockFdFn = nullptr;
    DnsProcessResultFn m_processResultFn = nullptr;
    DnsDeallocateFn m_deallocateFn = nullptr;

    QNetworkAccessManager *m_network = nullptr;
    QTimer *m_pollTimer = nullptr;
    QTimer *m_volumeTimer = nullptr;
    QTimer *m_retryTimer = nullptr;
    void *m_resolveRef = nullptr;
    void *m_addrRef = nullptr;
    QSocketNotifier *m_resolveNotifier = nullptr;
    QSocketNotifier *m_addrNotifier = nullptr;

    QString m_dacpId;
    QString m_activeRemote;
    QString m_pendingHost;
    quint16 m_pendingPort = 0;
    QString m_endpointHost;
    quint16 m_endpointPort = 0;
    bool m_ready = false;
    bool m_statusInFlight = false;
    bool m_volumeInFlight = false;
    bool m_resolveInFlight = false;
    int m_consecutiveFailures = 0;
    int m_volumeTick = 0;
};
