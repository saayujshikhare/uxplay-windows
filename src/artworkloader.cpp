#include "artworkloader.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

namespace {

constexpr qint64 kMaxImageBytes = 12 * 1024 * 1024;
constexpr int kNetworkTimeoutMs = 15000;

QImage decodeImage(const QByteArray &bytes, bool requireRealCover)
{
    if (bytes.isEmpty() || bytes.size() > kMaxImageBytes) {
        return {};
    }
    QImage image;
    if (!image.loadFromData(bytes)) {
        return {};
    }
    if (image.isNull()) {
        return {};
    }
    if (requireRealCover && (image.width() < 8 || image.height() < 8)) {
        // UxPlay writes a 1x1 placeholder until real cover art arrives.
        return {};
    }
    if (image.width() > 8192 || image.height() > 8192) {
        return {};
    }
    return image;
}

} // namespace

ArtworkLoader::ArtworkLoader(QObject *parent)
    : QObject(parent),
      m_network(new QNetworkAccessManager(this))
{
}

bool ArtworkLoader::isAcceptableImageUrl(const QString &url)
{
    const QUrl parsed(url.trimmed());
    return parsed.isValid()
        && (parsed.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0
            || parsed.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0)
        && !parsed.host().isEmpty();
}

QString ArtworkLoader::normalizeItunesArtworkUrl(const QString &url)
{
    const QUrl parsed(url.trimmed());
    if (!isAcceptableImageUrl(url)) {
        return {};
    }
    QString result = parsed.toString();
    QRegularExpression sizePattern(QStringLiteral("\\d+x\\d+bb"));
    if (result.contains(sizePattern)) {
        result.replace(sizePattern, QStringLiteral("600x600bb"));
    }
    return result;
}

QString ArtworkLoader::cacheFilePath(const QString &key) const
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    }
    if (base.isEmpty()) {
        base = QDir::tempPath();
    }
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QDir(base).filePath(QStringLiteral("covers/") + QString::fromLatin1(hash) + QStringLiteral(".img"));
}

bool ArtworkLoader::loadCached(const QString &key, QImage *image) const
{
    if (!image) {
        return false;
    }
    QFile file(cacheFilePath(key));
    if (!file.exists() || file.size() <= 0 || file.size() > kMaxImageBytes) {
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QImage cached = decodeImage(file.read(kMaxImageBytes), true);
    if (cached.isNull()) {
        return false;
    }
    *image = cached;
    return true;
}

void ArtworkLoader::storeCached(const QString &key, const QByteArray &bytes, const QImage &image)
{
    Q_UNUSED(image);
    if (bytes.isEmpty() || bytes.size() > kMaxImageBytes) {
        return;
    }
    const QString path = cacheFilePath(key);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file.write(bytes);
    }
}

bool ArtworkLoader::loadLocalImage(const QString &localPath, QImage *image) const
{
    if (localPath.trimmed().isEmpty() || !image) {
        return false;
    }
    const QFileInfo info(localPath);
    if (!info.exists() || !info.isFile() || info.size() <= 0 || info.size() > kMaxImageBytes) {
        return false;
    }
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QImage loaded = decodeImage(file.read(kMaxImageBytes), true);
    if (loaded.isNull()) {
        return false;
    }
    *image = loaded;
    return true;
}

void ArtworkLoader::requestArtwork(const QString &key, const QString &localPath,
                                   const QString &imageUrl, const QString &title,
                                   const QString &artist)
{
    if (key.isEmpty()) {
        return;
    }
    if (m_memoryCache.contains(key)) {
        emit artworkReady(key, m_memoryCache.value(key));
        return;
    }
    if (m_pending.contains(key)) {
        return;
    }

    QImage image;
    if (loadCached(key, &image)) {
        m_memoryCache.insert(key, image);
        emit artworkReady(key, image);
        return;
    }
    if (loadLocalImage(localPath, &image)) {
        m_memoryCache.insert(key, image);
        emit artworkReady(key, image);
        return;
    }

    if (isAcceptableImageUrl(imageUrl)) {
        m_pending.insert(key);
        fetchImage(key, QUrl(imageUrl.trimmed()), title, artist, true);
        return;
    }
    if (title.trimmed().isEmpty() && artist.trimmed().isEmpty()) {
        emit artworkFailed(key);
        return;
    }
    m_pending.insert(key);
    lookupOnline(key, title, artist);
}

void ArtworkLoader::fetchImage(const QString &key, const QUrl &url, const QString &title,
                               const QString &artist, bool allowOnlineFallback)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("uxplay-windows"));
    request.setRawHeader("Accept", "image/*,*/*;q=0.8");
    request.setTransferTimeout(kNetworkTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, key, title, artist, allowOnlineFallback, url]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray bytes = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        const QString errorText = reply->errorString();
        reply->deleteLater();

        if (status == 200 && error == QNetworkReply::NoError) {
            const QImage image = decodeImage(bytes, true);
            if (!image.isNull()) {
                m_memoryCache.insert(key, image);
                storeCached(key, bytes, image);
                m_pending.remove(key);
                emit artworkReady(key, image);
                return;
            }
        }

        if (allowOnlineFallback && (!title.trimmed().isEmpty() || !artist.trimmed().isEmpty())) {
            qInfo().noquote() << "[artwork] Cover download failed for" << url.toString()
                              << "- trying an online lookup.";
            lookupOnline(key, title, artist);
            return;
        }
        qWarning().noquote() << "[artwork] Cover download failed:" << url.toString()
                             << status << errorText;
        finishFailure(key);
    });
}

void ArtworkLoader::lookupOnline(const QString &key, const QString &title, const QString &artist)
{
    QUrl url(QStringLiteral("https://itunes.apple.com/search"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("term"), (title + QLatin1Char(' ') + artist).trimmed());
    query.addQueryItem(QStringLiteral("media"), QStringLiteral("music"));
    query.addQueryItem(QStringLiteral("entity"), QStringLiteral("song"));
    query.addQueryItem(QStringLiteral("limit"), QStringLiteral("5"));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("uxplay-windows"));
    request.setRawHeader("Accept", "application/json");
    request.setTransferTimeout(kNetworkTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, title, artist]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray bytes = reply->readAll();
        const QNetworkReply::NetworkError error = reply->error();
        reply->deleteLater();

        if (status == 200 && error == QNetworkReply::NoError) {
            const QJsonDocument document = QJsonDocument::fromJson(bytes);
            const QJsonArray results = document.object()
                .value(QStringLiteral("results")).toArray();
            for (const QJsonValue &value : results) {
                const QString artwork = value.toObject()
                    .value(QStringLiteral("artworkUrl100")).toString();
                const QString normalized = normalizeItunesArtworkUrl(artwork);
                if (!normalized.isEmpty()) {
                    fetchImage(key, QUrl(normalized), title, artist, false);
                    return;
                }
            }
        }
        qInfo().noquote() << "[artwork] No online cover found for"
                          << (title + QLatin1Char(' ') + artist).trimmed();
        finishFailure(key);
    });
}

void ArtworkLoader::finishFailure(const QString &key)
{
    m_pending.remove(key);
    emit artworkFailed(key);
}
