#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>

class QNetworkAccessManager;

// Loads cover art from a provided local file or image URL. When neither is
// valid, it looks up the song on the public iTunes Search API and downloads
// the artwork. Finished images are cached in memory and on disk.
class ArtworkLoader : public QObject {
    Q_OBJECT

public:
    explicit ArtworkLoader(QObject *parent = nullptr);

    void requestArtwork(const QString &key, const QString &localPath,
                        const QString &imageUrl, const QString &title,
                        const QString &artist);

    static QString normalizeItunesArtworkUrl(const QString &url);
    static bool isAcceptableImageUrl(const QString &url);

signals:
    void artworkReady(const QString &key, const QImage &image);
    void artworkFailed(const QString &key);

private:
    void fetchImage(const QString &key, const QUrl &url, const QString &title,
                    const QString &artist, bool allowOnlineFallback);
    void lookupOnline(const QString &key, const QString &title, const QString &artist);
    void finishFailure(const QString &key);
    bool loadLocalImage(const QString &localPath, QImage *image) const;
    bool loadCached(const QString &key, QImage *image) const;
    void storeCached(const QString &key, const QByteArray &bytes, const QImage &image);
    QString cacheFilePath(const QString &key) const;

    QNetworkAccessManager *m_network = nullptr;
    QHash<QString, QImage> m_memoryCache;
    QSet<QString> m_pending;
};
