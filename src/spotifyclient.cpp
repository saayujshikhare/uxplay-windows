#include "spotifyclient.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

namespace {

constexpr auto kAuthorizeEndpoint = "https://accounts.spotify.com/authorize";
constexpr auto kTokenEndpoint = "https://accounts.spotify.com/api/token";
constexpr auto kApiBase = "https://api.spotify.com/v1";
constexpr int kPollIntervalMs = 1000;
constexpr int kDevicePollIntervalMs = 8000;
constexpr int kNetworkTimeoutMs = 15000;
constexpr int kAuthTimeoutMs = 5 * 60 * 1000;

QString fromUtf8(const QByteArray &bytes)
{
    return QString::fromUtf8(bytes);
}

QString firstArtist(const QJsonObject &object)
{
    const QJsonArray artists = object.value(QStringLiteral("artists")).toArray();
    QStringList names;
    for (const QJsonValue &value : artists) {
        const QString name = value.toObject().value(QStringLiteral("name")).toString().trimmed();
        if (!name.isEmpty()) {
            names.append(name);
        }
    }
    return names.join(QStringLiteral(", "));
}

QString coverUrlForImages(const QJsonArray &images)
{
    const int index = SpotifyClient::pickImageIndex(images);
    if (index < 0) {
        return {};
    }
    return images.at(index).toObject().value(QStringLiteral("url")).toString().trimmed();
}

QString errorTextFromJson(const QJsonDocument &document)
{
    if (!document.isObject()) {
        return {};
    }
    const QJsonValue error = document.object().value(QStringLiteral("error"));
    if (error.isObject()) {
        const QJsonObject object = error.toObject();
        QString message = object.value(QStringLiteral("message")).toString().trimmed();
        const QString reason = object.value(QStringLiteral("reason")).toString().trimmed();
        if (message.isEmpty()) {
            message = reason;
        }
        if (!message.isEmpty()) {
            return message;
        }
    } else if (error.isString()) {
        return error.toString();
    }
    return document.object().value(QStringLiteral("error_description")).toString().trimmed();
}

QString defaultApiErrorMessage(int status)
{
    switch (status) {
    case 400:
        return QStringLiteral("Spotify could not complete that request.");
    case 401:
        return QStringLiteral("Spotify authorization failed. Connect your account again.");
    case 403:
        return QStringLiteral("Spotify Premium is required to control playback, or this app is not allowed to control it.");
    case 404:
        return QStringLiteral("No active Spotify device was found. Open Spotify on a phone or computer, then try again.");
    case 429:
        return QStringLiteral("Spotify is rate limiting requests. Try again in a moment.");
    default:
        if (status >= 500) {
            return QStringLiteral("Spotify is having a problem right now. Try again later.");
        }
        return {};
    }
}

} // namespace

SpotifyClient::SpotifyClient(QObject *parent)
    : QObject(parent),
      m_network(new QNetworkAccessManager(this)),
      m_pollTimer(new QTimer(this)),
      m_pollSoonTimer(new QTimer(this)),
      m_authTimeout(new QTimer(this)),
      m_deviceTimer(new QTimer(this)),
      m_restoreTimer(new QTimer(this))
{
    qRegisterMetaType<SpotifyPlayback>("SpotifyPlayback");
    qRegisterMetaType<SpotifyDevice>("SpotifyDevice");
    qRegisterMetaType<QVector<SpotifyDevice>>("QVector<SpotifyDevice>");
    qRegisterMetaType<MediaTrack>("MediaTrack");
    qRegisterMetaType<QVector<MediaTrack>>("QVector<MediaTrack>");

    QSettings settings;
    m_clientId = settings.value(QStringLiteral("spotify/client_id")).toString().trimmed();
    m_refreshToken = settings.value(QStringLiteral("spotify/refresh_token")).toString();
    const QString tokenClientId = settings.value(QStringLiteral("spotify/token_client_id")).toString().trimmed();
    if (!m_refreshToken.isEmpty() && !tokenClientId.isEmpty() && tokenClientId != m_clientId) {
        // A saved refresh token only works with the Client ID that created it.
        m_refreshToken.clear();
    }

    m_pollTimer->setInterval(kPollIntervalMs);
    connect(m_pollTimer, &QTimer::timeout, this, &SpotifyClient::pollPlayback);

    m_pollSoonTimer->setSingleShot(true);
    connect(m_pollSoonTimer, &QTimer::timeout, this, &SpotifyClient::pollPlayback);

    m_authTimeout->setSingleShot(true);
    m_authTimeout->setInterval(kAuthTimeoutMs);
    connect(m_authTimeout, &QTimer::timeout, this, [this]() {
        finishAuthWithError(QStringLiteral("Spotify sign-in timed out. Try again."));
    });

    m_deviceTimer->setInterval(kDevicePollIntervalMs);
    connect(m_deviceTimer, &QTimer::timeout, this, [this]() {
        if (m_signedIn && (!m_playback.hasPlayback || m_playback.deviceName.isEmpty())) {
            pollDevices();
        }
    });

    m_restoreTimer->setSingleShot(true);
    m_restoreTimer->setInterval(12000);
    connect(m_restoreTimer, &QTimer::timeout, this, [this]() {
        if (!m_signedIn && !m_tokenRequestInFlight && !m_refreshToken.isEmpty()) {
            emit authStatusChanged(QStringLiteral("Restoring Spotify session..."), true);
            refreshAccessToken(true);
        }
    });
}

SpotifyClient::~SpotifyClient()
{
    closeAuthServer();
}

QStringList SpotifyClient::scopes()
{
    return {
        QStringLiteral("user-read-playback-state"),
        QStringLiteral("user-modify-playback-state"),
        QStringLiteral("user-read-currently-playing")
    };
}

QByteArray SpotifyClient::generateCodeVerifier()
{
    QByteArray randomBytes(64, Qt::Uninitialized);
    QRandomGenerator *generator = QRandomGenerator::system();
    for (int i = 0; i < randomBytes.size(); ++i) {
        randomBytes[i] = static_cast<char>(generator->bounded(256));
    }
    return randomBytes.toBase64(QByteArray::Base64UrlEncoding
                                | QByteArray::OmitTrailingEquals);
}

QString SpotifyClient::codeChallenge(const QByteArray &verifier)
{
    const QByteArray digest = QCryptographicHash::hash(verifier, QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toBase64(QByteArray::Base64UrlEncoding
                                               | QByteArray::OmitTrailingEquals));
}

QByteArray SpotifyClient::formEncode(const QList<QPair<QString, QString>> &items)
{
    QByteArray output;
    for (const auto &item : items) {
        if (!output.isEmpty()) {
            output.append('&');
        }
        output.append(QUrl::toPercentEncoding(item.first));
        output.append('=');
        output.append(QUrl::toPercentEncoding(item.second));
    }
    return output;
}

int SpotifyClient::pickImageIndex(const QJsonArray &images)
{
    int bestIndex = -1;
    int bestWidth = -1;
    for (int i = 0; i < images.size(); ++i) {
        const QJsonObject image = images.at(i).toObject();
        const QString url = image.value(QStringLiteral("url")).toString().trimmed();
        if (url.isEmpty()) {
            continue;
        }
        const int width = image.value(QStringLiteral("width")).toInt(0);
        // Prefer the largest image up to 1000 px; fall back to the first image.
        if (width <= 0) {
            if (bestIndex < 0) {
                bestIndex = i;
            }
            continue;
        }
        if (width <= 1000 && width > bestWidth) {
            bestWidth = width;
            bestIndex = i;
        } else if (bestIndex < 0) {
            bestIndex = i;
            bestWidth = width;
        }
    }
    return bestIndex;
}

MediaTrack SpotifyClient::parseTrack(const QJsonObject &object)
{
    MediaTrack track;
    if (object.isEmpty()) {
        return track;
    }

    const QString type = object.value(QStringLiteral("type")).toString();
    track.isEpisode = type == QLatin1String("episode")
        || object.contains(QStringLiteral("show"));
    track.id = object.value(QStringLiteral("id")).toString();
    track.uri = object.value(QStringLiteral("uri")).toString();
    track.title = object.value(QStringLiteral("name")).toString().trimmed();
    track.durationMs = qMax<qint64>(0, object.value(QStringLiteral("duration_ms")).toVariant().toLongLong());

    if (track.isEpisode) {
        const QJsonObject show = object.value(QStringLiteral("show")).toObject();
        track.album = show.value(QStringLiteral("name")).toString().trimmed();
        track.albumId = show.value(QStringLiteral("id")).toString();
        track.albumUri = show.value(QStringLiteral("uri")).toString();
        track.artist = show.value(QStringLiteral("publisher")).toString().trimmed();
        if (track.artist.isEmpty()) {
            track.artist = track.album;
        }
        track.coverUrl = coverUrlForImages(object.value(QStringLiteral("images")).toArray());
        if (track.coverUrl.isEmpty()) {
            track.coverUrl = coverUrlForImages(show.value(QStringLiteral("images")).toArray());
        }
    } else {
        track.artist = firstArtist(object);
        const QJsonObject album = object.value(QStringLiteral("album")).toObject();
        track.album = album.value(QStringLiteral("name")).toString().trimmed();
        track.albumId = album.value(QStringLiteral("id")).toString();
        track.albumUri = album.value(QStringLiteral("uri")).toString();
        track.coverUrl = coverUrlForImages(album.value(QStringLiteral("images")).toArray());
        track.trackNumber = object.value(QStringLiteral("track_number")).toInt(0);
    }

    if (track.album.isEmpty()) {
        track.album = object.value(QStringLiteral("album_name")).toString().trimmed();
    }
    if (track.artist.isEmpty()) {
        track.artist = QStringLiteral("Unknown artist");
    }
    if (track.title.isEmpty()) {
        track.title = QStringLiteral("Unknown title");
    }
    return track;
}

SpotifyPlayback SpotifyClient::parsePlayback(const QJsonObject &object)
{
    SpotifyPlayback playback;

    const QJsonObject device = object.value(QStringLiteral("device")).toObject();
    if (!device.isEmpty()) {
        playback.deviceId = device.value(QStringLiteral("id")).toString();
        playback.deviceName = device.value(QStringLiteral("name")).toString().trimmed();
        playback.deviceType = device.value(QStringLiteral("type")).toString();
        playback.deviceRestricted = device.value(QStringLiteral("is_restricted")).toBool(false);
        const QJsonValue volume = device.value(QStringLiteral("volume_percent"));
        if (volume.isDouble()) {
            playback.volumePercent = qBound(0, volume.toInt(), 100);
            playback.hasVolume = true;
        }
    }

    playback.isPlaying = object.value(QStringLiteral("is_playing")).toBool(false);
    if (object.value(QStringLiteral("progress_ms")).isDouble()) {
        playback.progressMs = qMax<qint64>(0, object.value(QStringLiteral("progress_ms")).toVariant().toLongLong());
    }
    playback.contextUri = object.value(QStringLiteral("context")).toObject()
        .value(QStringLiteral("uri")).toString();

    bool canPause = !playback.deviceRestricted;
    bool canNext = !playback.deviceRestricted;
    bool canPrev = !playback.deviceRestricted;
    bool canSeek = !playback.deviceRestricted;
    const QJsonObject actions = object.value(QStringLiteral("actions")).toObject();
    const QJsonObject disallows = actions.value(QStringLiteral("disallows")).toObject();
    if (!actions.isEmpty()) {
        const bool pauseDisallowed = playback.isPlaying
            ? disallows.value(QStringLiteral("pausing")).toBool(false)
            : disallows.value(QStringLiteral("resuming")).toBool(false);
        canPause = canPause && !pauseDisallowed;
        canNext = canNext && !disallows.value(QStringLiteral("skipping_next")).toBool(false);
        canPrev = canPrev && !disallows.value(QStringLiteral("skipping_prev")).toBool(false);
        canSeek = canSeek && !disallows.value(QStringLiteral("seeking")).toBool(false);
    }

    const QJsonObject item = object.value(QStringLiteral("item")).toObject();
    const QString currentType = object.value(QStringLiteral("currently_playing_type")).toString();
    if (!item.isEmpty()) {
        playback.track = parseTrack(item);
        playback.durationMs = playback.track.durationMs;
        playback.hasPlayback = true;
        if (playback.contextUri.isEmpty() && !playback.track.albumUri.isEmpty()) {
            playback.contextUri = playback.track.albumUri;
        }
        if (playback.track.isEpisode) {
            playback.contextUri.clear();
        }
    } else if (currentType == QLatin1String("ad")) {
        playback.hasPlayback = true;
        playback.track.title = QStringLiteral("Advertisement");
        playback.track.artist = QStringLiteral("Spotify");
        playback.track.isEpisode = true;
        playback.durationMs = 0;
        canPause = false;
        canNext = false;
        canPrev = false;
        canSeek = false;
        playback.volumePercent = -1;
        playback.hasVolume = false;
    }

    if (!playback.hasPlayback) {
        canPause = false;
        canNext = false;
        canPrev = false;
        canSeek = false;
    }
    playback.canPause = canPause;
    playback.canNext = canNext;
    playback.canPrev = canPrev;
    playback.canSeek = canSeek && playback.durationMs > 0;
    return playback;
}

QVector<MediaTrack> SpotifyClient::parseTrackArray(const QJsonArray &items)
{
    QVector<MediaTrack> tracks;
    tracks.reserve(items.size());
    for (const QJsonValue &value : items) {
        if (!value.isObject()) {
            continue;
        }
        MediaTrack track = parseTrack(value.toObject());
        if (!track.title.isEmpty() && !track.uri.isEmpty()) {
            tracks.append(track);
        }
    }
    return tracks;
}

QVector<SpotifyDevice> SpotifyClient::parseDevices(const QJsonObject &object)
{
    QVector<SpotifyDevice> devices;
    const QJsonArray array = object.value(QStringLiteral("devices")).toArray();
    devices.reserve(array.size());
    for (const QJsonValue &value : array) {
        const QJsonObject item = value.toObject();
        SpotifyDevice device;
        device.id = item.value(QStringLiteral("id")).toString();
        device.name = item.value(QStringLiteral("name")).toString().trimmed();
        device.type = item.value(QStringLiteral("type")).toString();
        device.isActive = item.value(QStringLiteral("is_active")).toBool(false);
        device.isRestricted = item.value(QStringLiteral("is_restricted")).toBool(false);
        if (item.value(QStringLiteral("volume_percent")).isDouble()) {
            device.volumePercent = qBound(0, item.value(QStringLiteral("volume_percent")).toInt(), 100);
        }
        if (!device.id.isEmpty()) {
            devices.append(device);
        }
    }
    return devices;
}

QVector<MediaTrack> SpotifyClient::parseAlbumTracks(const QJsonObject &object)
{
    return parseTrackArray(object.value(QStringLiteral("items")).toArray());
}

QVector<MediaTrack> SpotifyClient::parseSearchResults(const QJsonObject &object)
{
    return parseTrackArray(object.value(QStringLiteral("tracks")).toObject()
                               .value(QStringLiteral("items")).toArray());
}

void SpotifyClient::setClientId(const QString &clientId)
{
    const QString trimmed = clientId.trimmed();
    if (trimmed == m_clientId) {
        return;
    }
    const bool hadSession = !m_refreshToken.isEmpty() || m_signedIn;
    m_clientId = trimmed;
    QSettings settings;
    settings.setValue(QStringLiteral("spotify/client_id"), m_clientId);
    if (hadSession) {
        // A refresh token is tied to the Client ID that created it.
        signOut();
        emit authStatusChanged(QStringLiteral("Client ID changed. Connect Spotify again."), false);
    } else {
        ++m_sessionGeneration;
        m_tokenRequestInFlight = false;
        m_authExchangeInFlight = false;
        m_pollInFlight = false;
        m_devicePollInFlight = false;
        m_restoreTimer->stop();
    }
}

void SpotifyClient::start()
{
    if (m_refreshToken.isEmpty()) {
        emit signedInChanged(false);
        emit authStatusChanged(
            m_clientId.isEmpty()
                ? QStringLiteral("Not connected. Add your Spotify Client ID and connect.")
                : QStringLiteral("Not connected. Select Connect Spotify."),
            false
        );
        return;
    }

    emit authStatusChanged(QStringLiteral("Restoring Spotify session..."), true);
    refreshAccessToken(true);
}

void SpotifyClient::startAuth()
{
    if (m_clientId.trimmed().isEmpty()) {
        emit authStatusChanged(QStringLiteral("Enter your Spotify Client ID first."), false);
        return;
    }

    closeAuthServer();
    m_restoreTimer->stop();
    ++m_sessionGeneration;
    m_tokenRequestInFlight = false;
    m_authExchangeInFlight = false;
    m_authServer = new QTcpServer(this);
    connect(m_authServer, &QTcpServer::newConnection, this, &SpotifyClient::handleIncomingCallback);
    if (!m_authServer->listen(QHostAddress::LocalHost, 0)) {
        const QString error = m_authServer->errorString();
        closeAuthServer();
        emit authStatusChanged(QStringLiteral("Could not start the local sign-in listener: %1").arg(error), false);
        return;
    }

    const quint16 port = m_authServer->serverPort();
    m_redirectUri = QStringLiteral("http://127.0.0.1:%1/callback").arg(port);
    m_codeVerifier = QString::fromLatin1(generateCodeVerifier());
    const QString challenge = codeChallenge(m_codeVerifier.toLatin1());
    QByteArray stateBytes(18, Qt::Uninitialized);
    for (int i = 0; i < stateBytes.size(); ++i) {
        stateBytes[i] = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    m_authState = QString::fromLatin1(stateBytes.toBase64(
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));

    QUrl url(QString::fromLatin1(kAuthorizeEndpoint));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), m_clientId);
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("redirect_uri"), m_redirectUri);
    query.addQueryItem(QStringLiteral("state"), m_authState);
    query.addQueryItem(QStringLiteral("scope"), scopes().join(QLatin1Char(' ')));
    query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    query.addQueryItem(QStringLiteral("code_challenge"), challenge);
    url.setQuery(query);

    if (!QDesktopServices::openUrl(url)) {
        closeAuthServer();
        emit authStatusChanged(QStringLiteral("Could not open your web browser for Spotify sign-in."), false);
        return;
    }

    m_authTimeout->start();
    emit authStatusChanged(QStringLiteral("Waiting for Spotify sign-in in your browser..."), true);
}

void SpotifyClient::cancelAuth()
{
    if (!m_authServer && m_authState.isEmpty()) {
        return;
    }
    finishAuthWithError(QStringLiteral("Spotify sign-in cancelled."));
}

void SpotifyClient::closeAuthServer()
{
    if (m_authTimeout) {
        m_authTimeout->stop();
    }
    if (m_authServer) {
        m_authServer->close();
        m_authServer->deleteLater();
        m_authServer = nullptr;
    }
    m_redirectUri.clear();
    m_authState.clear();
    m_codeVerifier.clear();
    m_callbackBuffer.clear();
}

void SpotifyClient::finishAuthWithError(const QString &message)
{
    closeAuthServer();
    ++m_sessionGeneration;
    m_tokenRequestInFlight = false;
    m_authExchangeInFlight = false;
    emit authStatusChanged(message, false);
}

void SpotifyClient::handleIncomingCallback()
{
    if (!m_authServer) {
        return;
    }
    while (m_authServer && m_authServer->hasPendingConnections()) {
        QTcpSocket *socket = m_authServer->nextPendingConnection();
        if (!socket) {
            continue;
        }
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
            if (!socket) {
                return;
            }
            m_callbackBuffer.append(socket->readAll());
            if (m_callbackBuffer.size() > 16384) {
                socket->disconnectFromHost();
                socket->deleteLater();
                return;
            }
            if (!m_callbackBuffer.contains("\r\n\r\n")) {
                return;
            }
            handleCallbackRequest(socket, &m_callbackBuffer);
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void SpotifyClient::handleCallbackRequest(QTcpSocket *socket, QByteArray *buffer)
{
    if (!socket || !buffer) {
        return;
    }
    const int headerEnd = buffer->indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        return;
    }
    const QByteArray request = buffer->left(headerEnd);
    buffer->clear();

    const QByteArray firstLine = request.left(request.indexOf("\r\n"));
    const QList<QByteArray> parts = firstLine.split(' ');
    const QByteArray target = parts.size() >= 2 ? parts.at(1) : QByteArray();
    const QUrl url(QStringLiteral("http://127.0.0.1") + QString::fromLatin1(target));
    const QUrlQuery query(url);

    auto respond = [socket](int status, const QString &title, const QString &message) {
        const QString html = QStringLiteral(
            "<!doctype html><html><head><meta charset=\"utf-8\">"
            "<title>uxplay-windows</title></head>"
            "<body style=\"margin:0;font-family:Segoe UI,Arial,sans-serif;"
            "background:#e2eaf8;color:#3b4561;display:flex;align-items:center;"
            "justify-content:center;min-height:100vh;\">"
            "<div style=\"max-width:440px;padding:36px;border-radius:28px;"
            "background:#eef3fd;box-shadow:12px 12px 30px #a6b5d3,-12px -12px 30px #ffffff;\">"
            "<h1 style=\"margin:0 0 12px;font-size:24px;\">%1</h1>"
            "<p style=\"margin:0;line-height:1.5;\">%2</p></div></body></html>")
            .arg(title.toHtmlEscaped(), message.toHtmlEscaped());
        const QByteArray body = html.toUtf8();
        const QByteArray response =
            "HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK" : " Bad Request") + "\r\n"
            "Content-Type: text/html; charset=utf-8\r\n"
            "Cache-Control: no-store\r\n"
            "Connection: close\r\n"
            "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
        socket->write(response);
        socket->flush();
        socket->disconnectFromHost();
    };

    if (url.path() != QLatin1String("/callback")) {
        respond(404, QStringLiteral("Not found"), QStringLiteral("This local page is only used for Spotify sign-in."));
        return;
    }

    if (query.hasQueryItem(QStringLiteral("error"))) {
        respond(200, QStringLiteral("Spotify sign-in cancelled"),
                QStringLiteral("You can close this tab and return to uxplay-windows."));
        finishAuthWithError(QStringLiteral("Spotify sign-in was cancelled or denied."));
        return;
    }

    const QString returnedState = query.queryItemValue(QStringLiteral("state"));
    if (m_authState.isEmpty() || returnedState != m_authState) {
        respond(400, QStringLiteral("Sign-in could not be verified"),
                QStringLiteral("Close this tab and start Connect Spotify again."));
        finishAuthWithError(QStringLiteral("Spotify sign-in could not be verified. Try again."));
        return;
    }

    const QString code = query.queryItemValue(QStringLiteral("code"));
    if (code.isEmpty()) {
        respond(400, QStringLiteral("Sign-in failed"),
                QStringLiteral("Spotify did not return an authorization code."));
        finishAuthWithError(QStringLiteral("Spotify did not return an authorization code."));
        return;
    }

    respond(200, QStringLiteral("Spotify is connected"),
            QStringLiteral("You can close this tab and return to uxplay-windows. Playback will appear on the dashboard."));

    const QString redirectUri = m_redirectUri;
    const QString verifier = m_codeVerifier;
    if (m_authTimeout) {
        m_authTimeout->stop();
    }
    if (m_authServer) {
        m_authServer->close();
        m_authServer->deleteLater();
        m_authServer = nullptr;
    }
    m_authState.clear();
    m_redirectUri.clear();

    // exchangeCode() needs the verifier only to build the token request.
    m_codeVerifier = verifier;
    m_authExchangeInFlight = true;
    emit authStatusChanged(QStringLiteral("Finishing Spotify sign-in..."), true);

    QNetworkRequest tokenRequest{QUrl(QString::fromLatin1(kTokenEndpoint))};
    tokenRequest.setHeader(QNetworkRequest::ContentTypeHeader,
                           QStringLiteral("application/x-www-form-urlencoded"));
    tokenRequest.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("uxplay-windows"));
    tokenRequest.setTransferTimeout(kNetworkTimeoutMs);
    tokenRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                              QNetworkRequest::NoLessSafeRedirectPolicy);
    const QByteArray body = formEncode({
        {QStringLiteral("client_id"), m_clientId},
        {QStringLiteral("grant_type"), QStringLiteral("authorization_code")},
        {QStringLiteral("code"), code},
        {QStringLiteral("redirect_uri"), redirectUri},
        {QStringLiteral("code_verifier"), verifier}
    });
    m_codeVerifier.clear();
    const quint64 generation = m_sessionGeneration;
    QNetworkReply *reply = m_network->post(tokenRequest, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation]() {
        if (generation != m_sessionGeneration) {
            reply->deleteLater();
            return;
        }
        handleTokenResponse(reply, true);
    });
}

void SpotifyClient::handleTokenResponse(QNetworkReply *reply, bool initialAuth)
{
    if (!reply) {
        m_tokenRequestInFlight = false;
        m_authExchangeInFlight = false;
        return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    reply->deleteLater();

    m_tokenRequestInFlight = false;
    m_authExchangeInFlight = false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
    const QJsonObject object = document.isObject() ? document.object() : QJsonObject();

    if (status == 200 && object.value(QStringLiteral("access_token")).isString()) {
        m_restoreTimer->stop();
        m_accessToken = object.value(QStringLiteral("access_token")).toString();
        const qint64 expiresIn = qMax<qint64>(60, object.value(QStringLiteral("expires_in")).toVariant().toLongLong());
        m_accessTokenExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + expiresIn * 1000 - 30000;
        const QString newRefresh = object.value(QStringLiteral("refresh_token")).toString();
        if (!newRefresh.isEmpty()) {
            m_refreshToken = newRefresh;
            QSettings settings;
            settings.setValue(QStringLiteral("spotify/refresh_token"), m_refreshToken);
            settings.setValue(QStringLiteral("spotify/token_client_id"), m_clientId);
        }
        m_pollFailures = 0;

        if (initialAuth) {
            const bool wasSignedIn = m_signedIn;
            m_signedIn = true;
            if (!wasSignedIn) {
                emit signedInChanged(true);
            }
            emit authStatusChanged(QStringLiteral("Connected to Spotify."), false);
            m_deviceTimer->start();
            m_pollTimer->start();
            schedulePoll(0);
            pollDevices();
        } else {
            if (!m_signedIn) {
                m_signedIn = true;
                emit signedInChanged(true);
                m_deviceTimer->start();
                m_pollTimer->start();
            }
            emit authStatusChanged(QStringLiteral("Connected to Spotify."), false);
            schedulePoll(0);
            if (!m_pollTimer->isActive()) {
                m_pollTimer->start();
            }
        }

        const QVector<PendingApiCall> pending = m_pendingAfterRefresh;
        m_pendingAfterRefresh.clear();
        for (const PendingApiCall &call : pending) {
            if (call.run) {
                call.run();
            }
        }
        return;
    }

    // Error response. A 4xx invalid_grant means the refresh token is dead.
    QString message = errorTextFromJson(document);
    if (message.isEmpty() && networkError != QNetworkReply::NoError) {
        message = networkErrorText;
    }
    if (message.isEmpty() && parseError.error != QJsonParseError::NoError) {
        message = QStringLiteral("Spotify returned an invalid token response.");
    }

    const bool transportFailure = status == 0 || status >= 500;
    if (!initialAuth && transportFailure) {
        m_pendingAfterRefresh.clear();
        // Pending callbacks were dropped with the failed refresh, so release
        // their in-flight guards or polling would stall permanently.
        m_pollInFlight = false;
        m_devicePollInFlight = false;
        if (m_signedIn) {
            emit authStatusChanged(
                QStringLiteral("Could not reach Spotify to refresh the session. It will try again."),
                false
            );
            if (m_pollTimer->isActive()) {
                schedulePoll(12000);
            }
        } else if (!m_refreshToken.isEmpty()) {
            emit authStatusChanged(QStringLiteral("Could not reach Spotify. Retrying session..."), true);
            m_restoreTimer->start();
        } else {
            emit authStatusChanged(QStringLiteral("Could not reach Spotify."), false);
        }
        return;
    }

    const bool hadSession = m_signedIn;
    m_tokenRequestInFlight = false;
    handleAuthFailure(
        initialAuth
            ? QStringLiteral("Spotify sign-in failed: %1").arg(message.isEmpty() ? QStringLiteral("unknown error") : message)
            : QStringLiteral("Spotify session expired. Connect Spotify again in Settings.")
    );
    Q_UNUSED(hadSession);
}

void SpotifyClient::handleAuthFailure(const QString &message)
{
    const bool wasSignedIn = m_signedIn;
    m_signedIn = false;
    m_accessToken.clear();
    m_accessTokenExpiresAtMs = 0;
    m_refreshToken.clear();
    m_pendingAfterRefresh.clear();
    m_tokenRequestInFlight = false;
    m_authExchangeInFlight = false;
    m_pollInFlight = false;
    m_devicePollInFlight = false;
    m_pollFailures = 0;
    m_rateLimitedUntilMs = 0;
    if (m_restoreTimer) {
        m_restoreTimer->stop();
    }
    if (m_pollTimer) {
        m_pollTimer->stop();
    }
    if (m_pollSoonTimer) {
        m_pollSoonTimer->stop();
    }
    if (m_deviceTimer) {
        m_deviceTimer->stop();
    }
    {
        QSettings settings;
        settings.remove(QStringLiteral("spotify/refresh_token"));
        settings.remove(QStringLiteral("spotify/token_client_id"));
    }
    if (wasSignedIn) {
        emit signedInChanged(false);
    }
    emit authStatusChanged(message, false);
    if (wasSignedIn || m_playback.hasPlayback || !m_devices.isEmpty()) {
        m_playback = SpotifyPlayback();
        m_devices.clear();
        emit playbackChanged(m_playback);
        emit devicesChanged(m_devices);
    }
}

void SpotifyClient::signOut()
{
    closeAuthServer();
    ++m_sessionGeneration;
    const bool wasSignedIn = m_signedIn;
    m_signedIn = false;
    m_accessToken.clear();
    m_accessTokenExpiresAtMs = 0;
    m_refreshToken.clear();
    m_pendingAfterRefresh.clear();
    m_tokenRequestInFlight = false;
    m_authExchangeInFlight = false;
    m_pollInFlight = false;
    m_devicePollInFlight = false;
    m_pollFailures = 0;
    m_rateLimitedUntilMs = 0;
    m_restoreTimer->stop();
    m_pollTimer->stop();
    m_pollSoonTimer->stop();
    m_deviceTimer->stop();
    {
        QSettings settings;
        settings.remove(QStringLiteral("spotify/refresh_token"));
        settings.remove(QStringLiteral("spotify/token_client_id"));
    }
    if (wasSignedIn) {
        emit signedInChanged(false);
    }
    emit authStatusChanged(
        m_clientId.isEmpty()
            ? QStringLiteral("Not connected. Add your Spotify Client ID and connect.")
            : QStringLiteral("Not connected. Select Connect Spotify."),
        false
    );
    m_playback = SpotifyPlayback();
    m_devices.clear();
    emit playbackChanged(m_playback);
    emit devicesChanged(m_devices);
}

void SpotifyClient::refreshAccessToken(bool force)
{
    if (m_clientId.isEmpty() || m_refreshToken.isEmpty()) {
        return;
    }
    Q_UNUSED(force);
    if (m_tokenRequestInFlight) {
        return;
    }
    m_tokenRequestInFlight = true;

    QNetworkRequest request{QUrl(QString::fromLatin1(kTokenEndpoint))};
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/x-www-form-urlencoded"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("uxplay-windows"));
    request.setTransferTimeout(kNetworkTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    const QByteArray body = formEncode({
        {QStringLiteral("client_id"), m_clientId},
        {QStringLiteral("grant_type"), QStringLiteral("refresh_token")},
        {QStringLiteral("refresh_token"), m_refreshToken}
    });
    const quint64 generation = m_sessionGeneration;
    QNetworkReply *reply = m_network->post(request, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation]() {
        if (generation != m_sessionGeneration) {
            reply->deleteLater();
            return;
        }
        handleTokenResponse(reply, false);
    });
}

void SpotifyClient::runWhenAuthorized(std::function<void()> call)
{
    if (!m_signedIn && m_refreshToken.isEmpty()) {
        emit actionFailed(QStringLiteral("Connect Spotify in Settings first."));
        return;
    }
    if (m_accessToken.isEmpty()
        || QDateTime::currentMSecsSinceEpoch() >= m_accessTokenExpiresAtMs) {
        if (call) {
            m_pendingAfterRefresh.append(PendingApiCall{call});
        }
        if (m_refreshToken.isEmpty()) {
            handleAuthFailure(QStringLiteral("Spotify session expired. Connect Spotify again in Settings."));
            return;
        }
        refreshAccessToken(false);
        return;
    }
    if (call) {
        call();
    }
}

QUrl SpotifyClient::apiUrl(const QString &path,
                           const QList<QPair<QString, QString>> &query) const
{
    QUrl url(QString::fromLatin1(kApiBase) + path);
    if (!query.isEmpty()) {
        QUrlQuery urlQuery;
        for (const auto &item : query) {
            urlQuery.addQueryItem(item.first, item.second);
        }
        url.setQuery(urlQuery);
    }
    return url;
}

QNetworkRequest SpotifyClient::authorizedRequest(const QUrl &url) const
{
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("Bearer ") + m_accessToken.toUtf8());
    request.setRawHeader("Accept", "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("uxplay-windows"));
    request.setTransferTimeout(kNetworkTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    return request;
}

void SpotifyClient::sendAuthorized(const QByteArray &method, const QUrl &url,
                                   const QByteArray &body, ApiCallback callback,
                                   bool allowRetry)
{
    runWhenAuthorized([this, method, url, body, callback, allowRetry]() {
        QNetworkRequest request = authorizedRequest(url);
        if (!body.isEmpty()) {
            request.setHeader(QNetworkRequest::ContentTypeHeader,
                              QStringLiteral("application/json"));
        }
        QNetworkReply *reply = nullptr;
        if (method == "GET") {
            reply = m_network->get(request);
        } else if (method == "POST") {
            reply = m_network->post(request, body);
        } else if (method == "PUT") {
            reply = m_network->put(request, body);
        } else {
            reply = m_network->sendCustomRequest(request, method, body);
        }

        connect(reply, &QNetworkReply::finished, this,
                [this, reply, method, url, body, callback, allowRetry]() {
            const QVariant statusValue = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
            const int status = statusValue.isValid() ? statusValue.toInt() : 0;
            const QByteArray raw = reply->readAll();
            const QNetworkReply::NetworkError networkError = reply->error();
            const QString networkErrorText = reply->errorString();
            const int retryAfter = reply->rawHeader("Retry-After").toInt();
            reply->deleteLater();

            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
            QString errorText;
            if (status >= 400) {
                errorText = errorTextFromJson(document);
            }
            if (errorText.isEmpty() && networkError != QNetworkReply::NoError) {
                errorText = networkErrorText;
            }

            if (status == 401 && allowRetry) {
                m_accessToken.clear();
                m_accessTokenExpiresAtMs = 0;
                if (callback) {
                    m_pendingAfterRefresh.append(PendingApiCall{
                        [this, method, url, body, callback]() {
                            sendAuthorized(method, url, body, callback, false);
                        }
                    });
                }
                refreshAccessToken(true);
                return;
            }

            if (callback) {
                callback(status, document, raw, errorText, retryAfter);
            }
        });
    });
}

void SpotifyClient::sendApi(const QByteArray &method, const QString &path,
                            const QList<QPair<QString, QString>> &query,
                            const QByteArray &jsonBody, ApiCallback callback)
{
    sendAuthorized(method, apiUrl(path, query), jsonBody, std::move(callback));
}

void SpotifyClient::schedulePoll(int delayMs)
{
    if (m_signedIn && m_pollSoonTimer) {
        m_pollSoonTimer->start(qMax(0, delayMs));
    }
}

void SpotifyClient::refreshNow()
{
    if (m_signedIn) {
        schedulePoll(0);
        if (!m_deviceTimer->isActive()) {
            m_deviceTimer->start();
        }
    }
}

void SpotifyClient::pollPlayback()
{
    if (!m_signedIn || m_pollInFlight) {
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now < m_rateLimitedUntilMs) {
        schedulePoll(int(m_rateLimitedUntilMs - now));
        return;
    }
    m_pollInFlight = true;
    sendApi("GET", QStringLiteral("/me/player"), {}, {}, [this](int status, const QJsonDocument &document,
                                                              const QByteArray &, const QString &error,
                                                              int retryAfter) {
        m_pollInFlight = false;
        if (!m_signedIn) {
            return;
        }
        if (status == 204) {
            const bool hadPlayback = m_playback.hasPlayback || !m_playback.deviceName.isEmpty();
            m_pollFailures = 0;
            handlePlaybackCleared();
            if (hadPlayback) {
                pollDevices();
            }
            return;
        }
        if (status == 200 && document.isObject()) {
            m_pollFailures = 0;
            handlePlaybackResponse(document.object());
            return;
        }
        if (status == 429) {
            const int waitSeconds = qMax(1, retryAfter);
            m_rateLimitedUntilMs = int(QDateTime::currentMSecsSinceEpoch()) + waitSeconds * 1000;
            return;
        }
        ++m_pollFailures;
        if (status == 403 && m_pollFailures == 1) {
            emit actionFailed(QStringLiteral("Spotify refused playback access. Check your account and app settings."));
        } else if (status == 0 && m_pollFailures == 2) {
            Q_UNUSED(error);
            emit authStatusChanged(QStringLiteral("Waiting for Spotify connection..."), false);
        }
        if (m_pollFailures >= 2) {
            pollDevices();
        }
    });
}

void SpotifyClient::pollDevices()
{
    if (!m_signedIn || m_devicePollInFlight) {
        return;
    }
    m_devicePollInFlight = true;
    sendApi("GET", QStringLiteral("/me/player/devices"), {}, {},
            [this](int status, const QJsonDocument &document, const QByteArray &,
                   const QString &, int retryAfter) {
        m_devicePollInFlight = false;
        if (!m_signedIn) {
            return;
        }
        if (status == 200 && document.isObject()) {
            m_devices = parseDevices(document.object());
            emit devicesChanged(m_devices);
        } else if (status == 429) {
            const int waitSeconds = qMax(1, retryAfter);
            m_rateLimitedUntilMs = int(QDateTime::currentMSecsSinceEpoch()) + waitSeconds * 1000;
        }
    });
}

void SpotifyClient::handlePlaybackResponse(const QJsonObject &object)
{
    const SpotifyPlayback playback = parsePlayback(object);
    m_playback = playback;
    emit playbackChanged(m_playback);
}

void SpotifyClient::handlePlaybackCleared()
{
    SpotifyPlayback cleared;
    m_playback = cleared;
    emit playbackChanged(m_playback);
}

void SpotifyClient::handleApiFailure(int status, const QString &error,
                                     int retryAfter, const QString &fallback)
{
    QString message;
    if (status == 403) {
        message = QStringLiteral("Spotify Premium is required to control playback, or this app is not allowed to control it.");
    } else if (status == 404) {
        message = QStringLiteral("No active Spotify device was found. Open Spotify on a phone or computer, then try again.");
    } else if (status == 429) {
        message = QStringLiteral("Spotify is rate limiting requests. Try again in %1 seconds.")
                      .arg(qMax(1, retryAfter));
    } else if (status == 0) {
        message = QStringLiteral("Could not reach Spotify. Check your internet connection.");
    } else if (!fallback.isEmpty()) {
        message = fallback;
    } else if (!error.isEmpty()) {
        message = error;
    } else {
        message = defaultApiErrorMessage(status);
    }
    if (message.isEmpty()) {
        message = QStringLiteral("Spotify could not complete that request.");
    }
    qWarning().noquote() << "[spotify] Request failed:" << status << message;
    emit actionFailed(message);
}

void SpotifyClient::applyPlaybackCommand(const QByteArray &method, const QString &path,
                                         const QList<QPair<QString, QString>> &query,
                                         const QByteArray &body, const QString &successMessage)
{
    sendApi(method, path, query, body,
            [this, successMessage](int status, const QJsonDocument &, const QByteArray &,
                                   const QString &error, int retryAfter) {
        if (status == 200 || status == 204) {
            if (!successMessage.isEmpty()) {
                emit actionSucceeded(successMessage);
            }
            schedulePoll(320);
            return;
        }
        handleApiFailure(status, error, retryAfter);
    });
}

void SpotifyClient::togglePlayPause()
{
    if (!m_signedIn) {
        emit actionFailed(QStringLiteral("Connect Spotify in Settings first."));
        return;
    }
    const bool wasPlaying = m_playback.isPlaying;
    const QString path = wasPlaying ? QStringLiteral("/me/player/pause")
                                    : QStringLiteral("/me/player/play");
    sendApi("PUT", path, {}, {},
            [this, wasPlaying](int status, const QJsonDocument &, const QByteArray &,
                               const QString &error, int retryAfter) {
        if (status == 200 || status == 204) {
            if (m_playback.hasPlayback) {
                m_playback.isPlaying = !wasPlaying;
                emit playbackChanged(m_playback);
            }
            schedulePoll(320);
            return;
        }
        handleApiFailure(status, error, retryAfter);
    });
}

void SpotifyClient::next()
{
    applyPlaybackCommand("POST", QStringLiteral("/me/player/next"), {}, {}, {});
}

void SpotifyClient::previous()
{
    applyPlaybackCommand("POST", QStringLiteral("/me/player/previous"), {}, {}, {});
}

void SpotifyClient::seek(qint64 positionMs)
{
    qint64 target = qMax<qint64>(0, positionMs);
    if (m_playback.durationMs > 0) {
        target = qMin(target, m_playback.durationMs);
    }
    sendApi("PUT", QStringLiteral("/me/player/seek"),
            {{QStringLiteral("position_ms"), QString::number(target)}}, {},
            [this, target](int status, const QJsonDocument &, const QByteArray &,
                           const QString &error, int retryAfter) {
        if (status == 200 || status == 204) {
            m_playback.progressMs = target;
            emit playbackChanged(m_playback);
            schedulePoll(320);
            return;
        }
        handleApiFailure(status, error, retryAfter);
    });
}

void SpotifyClient::rewind(qint64 amountMs)
{
    if (!m_playback.canSeek) {
        emit actionFailed(QStringLiteral("Seeking is not available for this item."));
        return;
    }
    seek(m_playback.progressMs - qMax<qint64>(1000, amountMs));
}

void SpotifyClient::forward(qint64 amountMs)
{
    if (!m_playback.canSeek) {
        emit actionFailed(QStringLiteral("Seeking is not available for this item."));
        return;
    }
    seek(m_playback.progressMs + qMax<qint64>(1000, amountMs));
}

void SpotifyClient::setVolume(int percent)
{
    const int target = qBound(0, percent, 100);
    sendApi("PUT", QStringLiteral("/me/player/volume"),
            {{QStringLiteral("volume_percent"), QString::number(target)}}, {},
            [this, target](int status, const QJsonDocument &, const QByteArray &,
                           const QString &error, int retryAfter) {
        if (status == 200 || status == 204) {
            m_playback.volumePercent = target;
            m_playback.hasVolume = true;
            emit playbackChanged(m_playback);
            schedulePoll(500);
            return;
        }
        handleApiFailure(status, error, retryAfter);
    });
}

void SpotifyClient::sendPlayRequest(const QByteArray &jsonBody, const QString &deviceId,
                                    bool allowFallback, const QString &uri,
                                    const QString &contextUri)
{
    Q_UNUSED(uri);
    Q_UNUSED(contextUri);
    QList<QPair<QString, QString>> query;
    if (!deviceId.isEmpty()) {
        query.append({QStringLiteral("device_id"), deviceId});
    }
    sendApi("PUT", QStringLiteral("/me/player/play"), query, jsonBody,
            [this, jsonBody, allowFallback](int status, const QJsonDocument &,
                                            const QByteArray &, const QString &error,
                                            int retryAfter) {
        if (status == 200 || status == 204) {
            schedulePoll(320);
            return;
        }
        const bool noActiveDevice = status == 404
            || error.contains(QStringLiteral("NO_ACTIVE_DEVICE"), Qt::CaseInsensitive)
            || error.contains(QStringLiteral("No active device"), Qt::CaseInsensitive);
        if (allowFallback && noActiveDevice) {
            playOnFirstAvailableDevice(jsonBody);
            return;
        }
        handleApiFailure(status, error, retryAfter,
                         QStringLiteral("Spotify could not start that song."));
    });
}

void SpotifyClient::playOnFirstAvailableDevice(const QByteArray &jsonBody)
{
    sendApi("GET", QStringLiteral("/me/player/devices"), {}, {},
            [this, jsonBody](int status, const QJsonDocument &document, const QByteArray &,
                             const QString &error, int retryAfter) {
        if (status != 200 || !document.isObject()) {
            handleApiFailure(status, error, retryAfter,
                             QStringLiteral("Open Spotify on a phone or computer, then try again."));
            return;
        }
        m_devices = parseDevices(document.object());
        emit devicesChanged(m_devices);
        QString targetId;
        for (const SpotifyDevice &device : m_devices) {
            if (!device.id.isEmpty() && !device.isRestricted) {
                targetId = device.id;
                break;
            }
        }
        if (targetId.isEmpty()) {
            emit actionFailed(QStringLiteral("Open Spotify on a phone or computer, then choose the song again."));
            return;
        }
        sendPlayRequest(jsonBody, targetId, false, {}, {});
    });
}

void SpotifyClient::playTrack(const QString &uri, const QString &contextUri)
{
    if (!m_signedIn) {
        emit actionFailed(QStringLiteral("Connect Spotify in Settings first."));
        return;
    }
    if (!uri.startsWith(QStringLiteral("spotify:track:"))
        && !uri.startsWith(QStringLiteral("spotify:episode:"))) {
        emit actionFailed(QStringLiteral("That item cannot be played."));
        return;
    }

    QJsonObject body;
    const bool hasContext = contextUri.startsWith(QStringLiteral("spotify:album:"))
        || contextUri.startsWith(QStringLiteral("spotify:playlist:"))
        || contextUri.startsWith(QStringLiteral("spotify:artist:"));
    if (hasContext) {
        body.insert(QStringLiteral("context_uri"), contextUri);
        QJsonObject offset;
        offset.insert(QStringLiteral("uri"), uri);
        body.insert(QStringLiteral("offset"), offset);
    } else {
        QJsonArray uris;
        uris.append(uri);
        body.insert(QStringLiteral("uris"), uris);
    }
    const QByteArray json = QJsonDocument(body).toJson(QJsonDocument::Compact);
    sendPlayRequest(json, QString(), true, uri, contextUri);
}

void SpotifyClient::fetchAlbum(const QString &albumId, const QString &albumName)
{
    if (albumId.trimmed().isEmpty()) {
        return;
    }
    bool valid = true;
    for (const QChar &character : albumId) {
        if (!character.isLetterOrNumber()) {
            valid = false;
            break;
        }
    }
    if (!valid) {
        emit albumFetchFailed(albumId, QStringLiteral("That album cannot be loaded."));
        return;
    }
    // Spotify returns at most 50 album tracks per request. Follow the next
    // offsets so long albums are fetched in full for the dashboard list.
    fetchAlbumPage(albumId, albumName, 0, QSharedPointer<QVector<MediaTrack>>::create());
}

void SpotifyClient::fetchAlbumPage(const QString &albumId, const QString &albumName,
                                   int offset,
                                   const QSharedPointer<QVector<MediaTrack>> &tracks)
{
    sendApi("GET", QStringLiteral("/albums/%1/tracks").arg(albumId),
            {{QStringLiteral("limit"), QStringLiteral("50")},
             {QStringLiteral("offset"), QString::number(offset)}}, {},
            [this, albumId, albumName, tracks, offset](
                int status, const QJsonDocument &document, const QByteArray &,
                const QString &error, int retryAfter) {
        if (status == 200 && document.isObject()) {
            const QJsonObject object = document.object();
            const QVector<MediaTrack> page = parseAlbumTracks(object);
            tracks->append(page);
            const bool hasNext = object.value(QStringLiteral("next")).isString()
                && !object.value(QStringLiteral("next")).toString().isEmpty();
            if (hasNext && !page.isEmpty() && tracks->size() < 5000) {
                fetchAlbumPage(albumId, albumName, offset + page.size(), tracks);
                return;
            }
            emit albumTracksReady(albumId, albumName, *tracks);
            return;
        }
        QString message = error;
        if (message.isEmpty()) {
            message = defaultApiErrorMessage(status);
        }
        if (message.isEmpty() || status == 429) {
            message = QStringLiteral("Could not load the album from Spotify.");
            if (status == 429) {
                message = QStringLiteral("Spotify is rate limiting requests. Try again in %1 seconds.")
                              .arg(qMax(1, retryAfter));
            }
        }
        emit albumFetchFailed(albumId, message);
    });
}

void SpotifyClient::search(const QString &query)
{
    const QString trimmed = query.trimmed();
    m_lastSearchQuery = trimmed;
    if (trimmed.isEmpty()) {
        emit searchResultsReady(QString(), {});
        return;
    }
    sendApi("GET", QStringLiteral("/search"),
            {{QStringLiteral("q"), trimmed},
             {QStringLiteral("type"), QStringLiteral("track")},
             {QStringLiteral("limit"), QStringLiteral("12")}}, {},
            [this, trimmed](int status, const QJsonDocument &document, const QByteArray &,
                            const QString &error, int retryAfter) {
        if (trimmed != m_lastSearchQuery) {
            return;
        }
        if (status == 200 && document.isObject()) {
            emit searchResultsReady(trimmed, parseSearchResults(document.object()));
            return;
        }
        QString message = error;
        if (message.isEmpty()) {
            message = defaultApiErrorMessage(status);
        }
        if (status == 429) {
            message = QStringLiteral("Spotify is rate limiting requests. Try again in %1 seconds.")
                          .arg(qMax(1, retryAfter));
        }
        if (message.isEmpty()) {
            message = QStringLiteral("Search failed.");
        }
        emit searchFailed(trimmed, message);
    });
}
