#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include "dacpclient.h"

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <QDebug>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSocketNotifier>
#include <QUrlQuery>
#include <QtEndian>

namespace {

constexpr quint32 kProtocolIPv4 = 0x01;

bool readTlv(const QByteArray &data, int &position, int end,
             QByteArray *tag, QByteArray *value)
{
    if (end - position < 8) {
        return false;
    }
    const char *bytes = data.constData() + position;
    const quint32 length = qFromBigEndian<quint32>(
        reinterpret_cast<const uchar *>(bytes + 4));
    if (length > quint32(end - position - 8)) {
        return false;
    }
    if (tag) {
        *tag = data.mid(position, 4);
    }
    if (value) {
        *value = data.mid(position + 8, int(length));
    }
    position += 8 + int(length);
    return true;
}

QString cleanDmapString(const QByteArray &value)
{
    QByteArray trimmed = value;
    while (trimmed.endsWith('\0')) {
        trimmed.chop(1);
    }
    return QString::fromUtf8(trimmed).trimmed();
}

} // namespace

DacpClient::DacpClient(QObject *parent)
    : QObject(parent),
      m_network(new QNetworkAccessManager(this)),
      m_pollTimer(new QTimer(this)),
      m_volumeTimer(new QTimer(this)),
      m_retryTimer(new QTimer(this))
{
    qRegisterMetaType<DacpPlayStatus>("DacpPlayStatus");

    m_pollTimer->setInterval(1000);
    connect(m_pollTimer, &QTimer::timeout, this, &DacpClient::pollStatus);

    m_volumeTimer->setInterval(4000);
    connect(m_volumeTimer, &QTimer::timeout, this, &DacpClient::pollVolume);

    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, [this]() {
        if (!m_ready && !m_dacpId.isEmpty() && !m_activeRemote.isEmpty()) {
            startResolve();
        }
    });
}

DacpClient::~DacpClient()
{
    m_dacpId.clear();
    m_activeRemote.clear();
    cancelRefs();
}

bool DacpClient::loadDnsSd()
{
    if (m_libraryLoaded) {
        return m_libraryOk;
    }
    m_libraryLoaded = true;

    const QStringList candidates = {
#ifdef _WIN32
        QStringLiteral("dnssd")
#else
        QStringLiteral("dns_sd"), QStringLiteral("dnssd")
#endif
    };
    for (const QString &name : candidates) {
        m_library.setFileName(name);
        if (m_library.load()) {
            break;
        }
    }
    if (!m_library.isLoaded()) {
        qWarning().noquote()
            << "[airplay] DNS-SD library not found; AirPlay remote controls are unavailable.";
        m_libraryOk = false;
        return false;
    }

    m_resolveFn = reinterpret_cast<DnsResolveFn>(m_library.resolve("DNSServiceResolve"));
    m_getAddrInfoFn = reinterpret_cast<DnsGetAddrInfoFn>(m_library.resolve("DNSServiceGetAddrInfo"));
    m_refSockFdFn = reinterpret_cast<DnsRefSockFdFn>(m_library.resolve("DNSServiceRefSockFD"));
    m_processResultFn = reinterpret_cast<DnsProcessResultFn>(m_library.resolve("DNSServiceProcessResult"));
    m_deallocateFn = reinterpret_cast<DnsDeallocateFn>(m_library.resolve("DNSServiceRefDeallocate"));

    m_libraryOk = m_resolveFn && m_getAddrInfoFn && m_refSockFdFn
        && m_processResultFn && m_deallocateFn;
    if (!m_libraryOk) {
        qWarning().noquote()
            << "[airplay] DNS-SD library is missing required functions; AirPlay remote controls are unavailable.";
    }
    return m_libraryOk;
}

void DacpClient::setCredentials(const QString &dacpId, const QString &activeRemote)
{
    const QString newId = dacpId.trimmed();
    const QString newRemote = activeRemote.trimmed();
    if (newId == m_dacpId && newRemote == m_activeRemote) {
        return;
    }

    m_dacpId = newId;
    m_activeRemote = newRemote;
    m_retryTimer->stop();
    m_pollTimer->stop();
    m_volumeTimer->stop();
    m_endpointHost.clear();
    m_endpointPort = 0;
    m_statusInFlight = false;
    m_volumeInFlight = false;
    m_consecutiveFailures = 0;
    const bool wasReady = m_ready;
    m_ready = false;
    cancelRefs();
    if (wasReady) {
        emit readyChanged(false);
    }

    if (m_dacpId.isEmpty() || m_activeRemote.isEmpty()) {
        return;
    }
    startResolve();
}

void DacpClient::clearCredentials()
{
    setCredentials(QString(), QString());
}

void DacpClient::attachNotifier(void *ref, QSocketNotifier **notifier)
{
    if (!notifier || !ref || !m_refSockFdFn) {
        return;
    }
    const qintptr descriptor = m_refSockFdFn(ref);
    if (descriptor < 0) {
        return;
    }
    auto *socketNotifier = new QSocketNotifier(descriptor, QSocketNotifier::Read, this);
    *notifier = socketNotifier;
    connect(socketNotifier, &QSocketNotifier::activated, this, [this, ref]() {
        if (ref == m_resolveRef || ref == m_addrRef) {
            if (m_processResultFn) {
                m_processResultFn(ref);
            }
        }
    });
}

void DacpClient::cancelResolveRef()
{
    if (m_resolveNotifier) {
        m_resolveNotifier->setEnabled(false);
        m_resolveNotifier->deleteLater();
        m_resolveNotifier = nullptr;
    }
    if (m_resolveRef) {
        void *ref = m_resolveRef;
        m_resolveRef = nullptr;
        if (m_deallocateFn) {
            m_deallocateFn(ref);
        }
    }
    m_resolveInFlight = false;
}

void DacpClient::cancelAddressRef()
{
    if (m_addrNotifier) {
        m_addrNotifier->setEnabled(false);
        m_addrNotifier->deleteLater();
        m_addrNotifier = nullptr;
    }
    if (m_addrRef) {
        void *ref = m_addrRef;
        m_addrRef = nullptr;
        if (m_deallocateFn) {
            m_deallocateFn(ref);
        }
    }
}

void DacpClient::cancelRefs()
{
    cancelResolveRef();
    cancelAddressRef();
    m_pendingHost.clear();
    m_pendingPort = 0;
}

void DacpClient::startResolve()
{
    if (m_dacpId.isEmpty() || m_activeRemote.isEmpty()) {
        return;
    }
    if (!loadDnsSd()) {
        scheduleRetry(10000);
        return;
    }
    if (m_resolveInFlight) {
        return;
    }

    cancelRefs();
    m_retryTimer->stop();
    m_resolveInFlight = true;

    const QString serviceName = QStringLiteral("iTunes_Ctrl_") + m_dacpId;
    const QByteArray serviceUtf8 = serviceName.toUtf8();
    void *ref = nullptr;
    const qint32 error = m_resolveFn(
        &ref, 0, 0,
        serviceUtf8.constData(),
        "_dacp._tcp.",
        "local.",
        &DacpClient::resolveCallback,
        this
    );
    if (error != 0 || !ref) {
        qWarning().noquote() << "[airplay] DACP lookup could not start, error" << error;
        m_resolveInFlight = false;
        scheduleRetry();
        return;
    }
    m_resolveRef = ref;
    attachNotifier(ref, &m_resolveNotifier);
    if (!m_resolveNotifier) {
        cancelResolveRef();
        scheduleRetry();
    }
}

void DacpClient::scheduleRetry(int delayMs)
{
    if (m_dacpId.isEmpty()) {
        return;
    }
    // Called from a DNS-SD callback or a reply handler. Defer ref cleanup so
    // the DNS-SD library has returned from ProcessResult before deallocation.
    QTimer::singleShot(0, this, [this, delayMs]() {
        if (m_dacpId.isEmpty() || m_ready) {
            return;
        }
        cancelRefs();
        m_pollTimer->stop();
        m_volumeTimer->stop();
        m_retryTimer->start(qMax(500, delayMs));
    });
}

void DacpClient::resolveCallback(void *ref, quint32, quint32, qint32 errorCode,
                                 const char *, const char *hosttarget,
                                 quint16 port, quint16, const unsigned char *,
                                 void *context)
{
    Q_UNUSED(ref);
    auto *self = static_cast<DacpClient *>(context);
    if (!self) {
        return;
    }
    if (errorCode != 0 || !hosttarget || port == 0 || self->m_dacpId.isEmpty()) {
        self->scheduleRetry();
        return;
    }
    const QString host = QString::fromUtf8(hosttarget);
    const quint16 hostPort = ntohs(port);
    QTimer::singleShot(0, self, [self, host, hostPort]() {
        self->beginAddressLookup(host, hostPort);
    });
}

void DacpClient::beginAddressLookup(const QString &host, quint16 port)
{
    cancelResolveRef();
    if (m_dacpId.isEmpty() || host.isEmpty() || !m_getAddrInfoFn) {
        scheduleRetry();
        return;
    }
    m_pendingHost = host;
    m_pendingPort = port;

    const QByteArray hostUtf8 = host.toUtf8();
    void *ref = nullptr;
    const qint32 error = m_getAddrInfoFn(
        &ref, 0, 0, kProtocolIPv4,
        hostUtf8.constData(),
        &DacpClient::addressCallback,
        this
    );
    if (error != 0 || !ref) {
        qWarning().noquote() << "[airplay] DACP address lookup failed, error" << error;
        scheduleRetry();
        return;
    }
    m_addrRef = ref;
    attachNotifier(ref, &m_addrNotifier);
    if (!m_addrNotifier) {
        cancelAddressRef();
        scheduleRetry();
    }
}

void DacpClient::addressCallback(void *ref, quint32 flags, quint32, qint32 errorCode,
                                 const char *, const void *address, quint32,
                                 void *context)
{
    Q_UNUSED(ref);
    Q_UNUSED(flags);
    auto *self = static_cast<DacpClient *>(context);
    if (!self || self->m_dacpId.isEmpty()) {
        return;
    }
    if (errorCode != 0 || !address) {
        if (!self->m_ready) {
            self->scheduleRetry();
        }
        return;
    }

    char buffer[INET6_ADDRSTRLEN] = {0};
    const auto *socketAddress = static_cast<const struct sockaddr *>(address);
    if (socketAddress->sa_family == AF_INET) {
        const auto *ipv4 = reinterpret_cast<const struct sockaddr_in *>(address);
        if (!inet_ntop(AF_INET, &ipv4->sin_addr, buffer, sizeof(buffer))) {
            return;
        }
    } else if (socketAddress->sa_family == AF_INET6) {
        const auto *ipv6 = reinterpret_cast<const struct sockaddr_in6 *>(address);
        if (!inet_ntop(AF_INET6, &ipv6->sin6_addr, buffer, sizeof(buffer))) {
            return;
        }
    } else {
        return;
    }

    const QString ip = QString::fromLatin1(buffer);
    const quint16 port = self->m_pendingPort;
    QTimer::singleShot(0, self, [self, ip, port]() {
        self->finishResolution(ip, port);
    });
}

void DacpClient::finishResolution(const QString &address, quint16 port)
{
    if (address.isEmpty() || port == 0 || m_ready || m_dacpId.isEmpty()) {
        return;
    }
    cancelAddressRef();
    m_pendingHost.clear();
    m_endpointHost = address;
    m_endpointPort = port;
    m_ready = true;
    m_consecutiveFailures = 0;
    qInfo().noquote() << "[airplay] DACP remote ready at" << address << "port" << port;
    emit readyChanged(true);
    startPolling();
    pollStatus();
    pollVolume();
}

void DacpClient::resetEndpoint(bool retry)
{
    const bool wasReady = m_ready;
    m_ready = false;
    m_endpointHost.clear();
    m_endpointPort = 0;
    m_statusInFlight = false;
    m_volumeInFlight = false;
    m_consecutiveFailures = 0;
    m_pollTimer->stop();
    m_volumeTimer->stop();
    cancelRefs();
    if (wasReady) {
        emit readyChanged(false);
    }
    if (retry && !m_dacpId.isEmpty()) {
        scheduleRetry(5000);
    }
}

void DacpClient::startPolling()
{
    m_retryTimer->stop();
    m_pollTimer->start();
    m_volumeTimer->start();
}

QUrl DacpClient::dacpUrl(const QString &command) const
{
    const int question = command.indexOf(QLatin1Char('?'));
    const QString pathPart = question >= 0 ? command.left(question) : command;
    const QString queryPart = question >= 0 ? command.mid(question + 1) : QString();

    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(m_endpointHost);
    url.setPort(m_endpointPort);
    url.setPath(QStringLiteral("/ctrl-int/1/") + pathPart);
    if (!queryPart.isEmpty()) {
        QUrlQuery query;
        const QStringList pairs = queryPart.split(QLatin1Char('&'), Qt::SkipEmptyParts);
        for (const QString &pair : pairs) {
            const int equals = pair.indexOf(QLatin1Char('='));
            if (equals < 0) {
                query.addQueryItem(pair, QString());
            } else {
                query.addQueryItem(pair.left(equals), pair.mid(equals + 1));
            }
        }
        url.setQuery(query);
    }
    return url;
}

void DacpClient::sendGet(const QString &command,
                         std::function<void(int, const QByteArray &, const QString &)> callback)
{
    if (!m_ready || m_endpointHost.isEmpty()) {
        if (callback) {
            callback(0, QByteArray(), QStringLiteral("AirPlay remote control is not ready."));
        }
        return;
    }
    QNetworkRequest request(dacpUrl(command));
    request.setRawHeader("Active-Remote", m_activeRemote.toUtf8());
    request.setRawHeader("Accept", "*/*");
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("uxplay-windows"));
    request.setTransferTimeout(4000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [reply, callback]() {
        const QVariant statusAttribute = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int status = statusAttribute.isValid() ? statusAttribute.toInt() : 0;
        const QByteArray body = reply->readAll();
        const QString error = reply->error() == QNetworkReply::NoError
            ? QString()
            : reply->errorString();
        reply->deleteLater();
        if (callback) {
            callback(status, body, error);
        }
    });
}

void DacpClient::pollStatus()
{
    if (!m_ready || m_statusInFlight) {
        return;
    }
    m_statusInFlight = true;
    sendGet(QStringLiteral("playstatusupdate?revision-number=1"),
            [this](int status, const QByteArray &body, const QString &) {
        m_statusInFlight = false;
        if (!m_ready) {
            return;
        }
        DacpPlayStatus parsed;
        if (status == 200 && parsePlayStatus(body, &parsed)) {
            m_consecutiveFailures = 0;
            emit playStatusReceived(parsed);
            return;
        }
        ++m_consecutiveFailures;
        if (m_consecutiveFailures >= 5) {
            qWarning().noquote() << "[airplay] DACP status stopped responding; retrying.";
            resetEndpoint(true);
        }
    });
}

void DacpClient::pollVolume()
{
    if (!m_ready || m_volumeInFlight) {
        return;
    }
    m_volumeInFlight = true;
    sendGet(QStringLiteral("getproperty?properties=dmcp.volume"),
            [this](int status, const QByteArray &body, const QString &) {
        m_volumeInFlight = false;
        if (!m_ready || status != 200) {
            return;
        }
        bool ok = false;
        const int volume = parseVolume(body, &ok);
        if (ok && volume >= 0) {
            emit volumeReceived(volume);
        }
    });
}

void DacpClient::sendCommand(const QString &command, std::function<void(bool)> done)
{
    if (!m_ready) {
        emit commandFailed(QStringLiteral("AirPlay controls are not available for this sender."));
        if (done) {
            done(false);
        }
        return;
    }
    sendGet(command, [this, command, done](int status, const QByteArray &, const QString &error) {
        if (!m_ready) {
            return;
        }
        const bool ok = status == 200 || status == 204;
        if (!ok) {
            qWarning().noquote() << "[airplay] DACP command failed:" << command
                                 << "status" << status << error;
            emit commandFailed(QStringLiteral("AirPlay did not accept that control command."));
            if (m_ready) {
                ++m_consecutiveFailures;
            }
        }
        if (done) {
            done(ok);
        }
    });
}

void DacpClient::playPause()
{
    sendCommand(QStringLiteral("playpause"));
}

void DacpClient::next()
{
    sendCommand(QStringLiteral("nextitem"));
}

void DacpClient::previous()
{
    sendCommand(QStringLiteral("previtem"));
}

void DacpClient::rewind()
{
    sendCommand(QStringLiteral("beginrew"), [this](bool ok) {
        if (!ok) {
            return;
        }
        QTimer::singleShot(500, this, [this]() {
            if (m_ready) {
                sendCommand(QStringLiteral("playresume"));
            }
        });
    });
}

void DacpClient::forward()
{
    sendCommand(QStringLiteral("beginff"), [this](bool ok) {
        if (!ok) {
            return;
        }
        QTimer::singleShot(500, this, [this]() {
            if (m_ready) {
                sendCommand(QStringLiteral("playresume"));
            }
        });
    });
}

void DacpClient::setVolume(int percent)
{
    const int target = qBound(0, percent, 100);
    sendCommand(QStringLiteral("setproperty?dmcp.volume=%1").arg(target),
                [this, target](bool ok) {
        if (ok) {
            emit volumeReceived(target);
        }
    });
}

bool DacpClient::parsePlayStatus(const QByteArray &payload, DacpPlayStatus *status)
{
    if (!status) {
        return false;
    }

    DacpPlayStatus parsed;
    bool foundAny = false;
    bool hasCast = false;
    qint64 remainingMs = -1;
    int position = 0;
    const int size = payload.size();
    if (size < 8) {
        return false;
    }

    auto parseFields = [&](const QByteArray &data, int start, int end) {
        int cursor = start;
        while (cursor < end) {
            QByteArray tag;
            QByteArray value;
            if (!readTlv(data, cursor, end, &tag, &value)) {
                break;
            }
            if (tag == "caps" && value.size() >= 1) {
                const int playState = static_cast<unsigned char>(value.at(0));
                parsed.hasPlayState = true;
                parsed.isPlaying = playState == 4;
                foundAny = true;
            } else if (tag == "cann") {
                const QString text = cleanDmapString(value);
                if (!text.isEmpty()) {
                    parsed.title = text;
                    foundAny = true;
                }
            } else if (tag == "cana") {
                const QString text = cleanDmapString(value);
                if (!text.isEmpty()) {
                    parsed.artist = text;
                    foundAny = true;
                }
            } else if (tag == "canl") {
                const QString text = cleanDmapString(value);
                if (!text.isEmpty()) {
                    parsed.album = text;
                    foundAny = true;
                }
            } else if (tag == "astm" && value.size() >= 4) {
                parsed.elapsedMs = qFromBigEndian<quint32>(
                    reinterpret_cast<const uchar *>(value.constData()));
                foundAny = true;
            } else if (tag == "cast" && value.size() >= 4) {
                parsed.durationMs = qMax<qint64>(0, qFromBigEndian<quint32>(
                    reinterpret_cast<const uchar *>(value.constData())));
                hasCast = true;
                foundAny = true;
            } else if (tag == "cant" && value.size() >= 4) {
                remainingMs = qFromBigEndian<quint32>(
                    reinterpret_cast<const uchar *>(value.constData()));
                foundAny = true;
            }
        }
    };

    QByteArray tag;
    QByteArray value;
    if (readTlv(payload, position, size, &tag, &value) && tag == "cmst") {
        parseFields(value, 0, value.size());
    } else {
        // Some senders return fields without a cmst wrapper. Parse top-level.
        parseFields(payload, 0, size);
    }

    if (!foundAny) {
        return false;
    }
    if (parsed.elapsedMs >= 0 && remainingMs >= 0 && !hasCast) {
        parsed.durationMs = parsed.elapsedMs + remainingMs;
    } else if (parsed.elapsedMs < 0 && remainingMs >= 0 && hasCast) {
        parsed.elapsedMs = qMax<qint64>(0, parsed.durationMs - remainingMs);
    }
    // With only astm (no cast or cant) the duration is unknown; leave it at
    // -1 so the UI does not show a track that is already 100% played.
    *status = parsed;
    return true;
}

int DacpClient::parseVolume(const QByteArray &payload, bool *ok)
{
    if (ok) {
        *ok = false;
    }
    auto parseContainer = [&](const QByteArray &data, int start, int end) -> int {
        int cursor = start;
        while (cursor < end) {
            QByteArray tag;
            QByteArray value;
            if (!readTlv(data, cursor, end, &tag, &value)) {
                break;
            }
            if (tag == "cmvo") {
                if (value.size() >= 4) {
                    return int(qFromBigEndian<quint32>(
                        reinterpret_cast<const uchar *>(value.constData())));
                }
                if (value.size() == 1) {
                    return static_cast<unsigned char>(value.at(0));
                }
            }
        }
        return -1;
    };

    int volume = -1;
    int position = 0;
    QByteArray tag;
    QByteArray value;
    const int size = payload.size();
    if (size >= 8 && readTlv(payload, position, size, &tag, &value) && tag == "cmgt") {
        volume = parseContainer(value, 0, value.size());
    } else {
        volume = parseContainer(payload, 0, size);
    }
    if (volume < 0) {
        return -1;
    }
    volume = qBound(0, volume, 100);
    if (ok) {
        *ok = true;
    }
    return volume;
}
