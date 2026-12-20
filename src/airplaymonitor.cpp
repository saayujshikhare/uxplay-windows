#include "airplaymonitor.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QtEndian>

namespace {

constexpr qint64 kMaxMetadataBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxCoverBytes = 12 * 1024 * 1024;
constexpr qint64 kMaxLogChunk = 256 * 1024;

QString stripNulls(QString value)
{
    while (value.endsWith(QChar('\0'))) {
        value.chop(1);
    }
    return value.trimmed();
}

} // namespace

AirPlayMonitor::AirPlayMonitor(const QString &metadataPath, const QString &coverPath,
                               const QString &dacpPath, const QString &sessionLogPath,
                               QObject *parent)
    : QObject(parent),
      m_metadataPath(metadataPath),
      m_coverPath(coverPath),
      m_dacpPath(dacpPath),
      m_sessionLogPath(sessionLogPath),
      m_fileTimer(new QTimer(this)),
      m_dacp(new DacpClient(this))
{
    qRegisterMetaType<AirPlayState>("AirPlayState");

    m_fileTimer->setInterval(350);
    connect(m_fileTimer, &QTimer::timeout, this, &AirPlayMonitor::pollFiles);
    connect(m_dacp, &DacpClient::readyChanged, this, &AirPlayMonitor::onDacpReadyChanged);
    connect(m_dacp, &DacpClient::playStatusReceived, this, &AirPlayMonitor::onDacpStatus);
    connect(m_dacp, &DacpClient::volumeReceived, this, &AirPlayMonitor::onDacpVolume);
    connect(m_dacp, &DacpClient::commandFailed, this, &AirPlayMonitor::notice);
}

AirPlayMonitor::~AirPlayMonitor()
{
    stop();
}

void AirPlayMonitor::start()
{
    if (!m_logFile) {
        m_logFile = new QFile(m_sessionLogPath, this);
    }
    m_logPosition = QFileInfo(m_sessionLogPath).size();
    if (m_logFile->isOpen()) {
        m_logFile->seek(m_logPosition);
    } else if (m_logFile->open(QIODevice::ReadOnly)) {
        m_logPosition = qMin(m_logPosition, m_logFile->size());
        m_logFile->seek(m_logPosition);
    }
    if (!m_fileTimer->isActive()) {
        m_fileTimer->start();
    }
    pollFiles();
}

void AirPlayMonitor::stop()
{
    if (m_fileTimer) {
        m_fileTimer->stop();
    }
    if (m_dacp) {
        m_dacp->clearCredentials();
    }
    if (m_logFile && m_logFile->isOpen()) {
        m_logFile->close();
    }
}

bool AirPlayMonitor::dacpAvailable() const
{
    return m_dacpReady;
}

void AirPlayMonitor::resetSession()
{
    m_metadataBytes.clear();
    m_hasMetadataFile = false;
    m_metadataValid = false;
    m_metaTitle.clear();
    m_metaArtist.clear();
    m_metaAlbum.clear();
    m_hasCover = false;
    m_coverRevision = 0;
    m_coverLastSize = -1;
    m_coverLastModified = -1;
    m_dacpFilePresent = false;
    m_dacpId.clear();
    m_activeRemote.clear();
    m_dacpReady = false;
    m_hasDacpStatus = false;
    m_dacpStatus = DacpPlayStatus();
    m_volume = -1;
    m_sessionActive = false;
    m_deviceName.clear();
    m_deviceModel.clear();
    if (m_dacp) {
        m_dacp->clearCredentials();
    }
    m_state = AirPlayState();
    emit stateChanged(m_state);
}

void AirPlayMonitor::clearActiveTrack()
{
    m_metadataValid = false;
    m_metaTitle.clear();
    m_metaArtist.clear();
    m_metaAlbum.clear();
    m_hasDacpStatus = false;
    m_dacpStatus = DacpPlayStatus();
    m_volume = -1;
}

void AirPlayMonitor::pollFiles()
{
    pollLog();
    pollMetadata();
    pollCover();
    pollDacpFile();
}

void AirPlayMonitor::pollLog()
{
    if (!m_logFile) {
        return;
    }
    if (!m_logFile->isOpen()) {
        if (!m_logFile->open(QIODevice::ReadOnly)) {
            return;
        }
        if (m_logPosition > m_logFile->size()) {
            m_logPosition = 0;
        }
        m_logFile->seek(m_logPosition);
    }

    const qint64 size = m_logFile->size();
    if (size < m_logPosition) {
        m_logPosition = 0;
        m_logFile->seek(0);
    }
    if (size == m_logPosition) {
        return;
    }
    if (m_logFile->pos() != m_logPosition) {
        m_logFile->seek(m_logPosition);
    }
    const QByteArray chunk = m_logFile->read(kMaxLogChunk);
    if (chunk.isEmpty()) {
        return;
    }
    m_logPosition = m_logFile->pos();
    m_logPartial.append(chunk);
    if (m_logPartial.size() > 1024 * 1024) {
        m_logPartial = m_logPartial.right(64 * 1024);
    }

    static const QRegularExpression connectionPattern(
        QStringLiteral("connection request from (.+) \\(([^)]*)\\) with deviceID = (\\S+)"));
    int newline = -1;
    while ((newline = m_logPartial.indexOf('\n')) >= 0) {
        QByteArray line = m_logPartial.left(newline);
        m_logPartial.remove(0, newline + 1);
        if (line.endsWith('\r')) {
            line.chop(1);
        }
        const QString text = QString::fromUtf8(line);
        const QRegularExpressionMatch match = connectionPattern.match(text);
        if (match.hasMatch()) {
            handleConnectionLine(match.captured(1).trimmed(),
                                 match.captured(2).trimmed(),
                                 match.captured(3).trimmed());
        } else if (text.contains(QStringLiteral("lost connection with client"))) {
            if (m_sessionActive && !m_dacpFilePresent) {
                m_sessionActive = false;
                clearActiveTrack();
                publishState();
            }
        }
    }
}

void AirPlayMonitor::handleConnectionLine(const QString &name, const QString &model,
                                          const QString &deviceId)
{
    Q_UNUSED(deviceId);
    const bool changed = m_deviceName != name || m_deviceModel != model || !m_sessionActive;
    m_deviceName = name;
    m_deviceModel = model;
    m_sessionActive = true;

    // A new client may send the same metadata as the previous session. The
    // text file would not change, so restore the cached metadata here.
    if (!m_metadataValid && m_hasMetadataFile && !m_metadataBytes.isEmpty()) {
        if (m_metadataBytes.trimmed() != "no data") {
            applyMetadataText(m_metadataBytes);
        }
    }
    if (changed) {
        publishState();
    }
}

void AirPlayMonitor::pollMetadata()
{
    QFile file(m_metadataPath);
    if (!file.exists()) {
        if (m_hasMetadataFile) {
            m_hasMetadataFile = false;
            m_metadataBytes.clear();
            if (!m_dacpFilePresent) {
                m_metadataValid = false;
                publishState();
            }
        }
        return;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray bytes = file.read(kMaxMetadataBytes);
    file.close();
    if (bytes.isEmpty() || bytes == m_metadataBytes) {
        return;
    }
    applyMetadataText(bytes);
}

void AirPlayMonitor::applyMetadataText(const QByteArray &bytes)
{
    m_metadataBytes = bytes;
    m_hasMetadataFile = true;

    QString title;
    QString artist;
    QString album;
    const QString text = QString::fromUtf8(bytes);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = stripNulls(rawLine);
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0) {
            continue;
        }
        const QString key = line.left(colon).trimmed().toLower();
        const QString value = line.mid(colon + 1).trimmed();
        if (key == QLatin1String("title")) {
            title = value;
        } else if (key == QLatin1String("artist")) {
            artist = value;
        } else if (key == QLatin1String("album")) {
            album = value;
        }
    }

    const bool hasTrack = !title.isEmpty() || !artist.isEmpty();
    this->m_metaTitle = title;
    this->m_metaArtist = artist;
    this->m_metaAlbum = album;
    m_metadataValid = hasTrack;

    if (hasTrack) {
        m_sessionActive = true;
        if (!m_hasDacpStatus) {
            m_dacpStatus = DacpPlayStatus();
        }
    } else if (!m_dacpFilePresent) {
        clearActiveTrack();
    }
    publishState();
}

void AirPlayMonitor::pollCover()
{
    const QFileInfo info(m_coverPath);
    if (!info.exists() || !info.isFile() || info.size() <= 0 || info.size() > kMaxCoverBytes) {
        if (m_hasCover) {
            m_hasCover = false;
            m_coverRevision = 0;
            m_coverLastSize = -1;
            m_coverLastModified = -1;
            publishState();
        }
        return;
    }

    const qint64 size = info.size();
    const qint64 modified = info.lastModified().toMSecsSinceEpoch();
    if (size == m_coverLastSize && modified == m_coverLastModified) {
        return;
    }
    QFile file(m_coverPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray bytes = file.read(kMaxCoverBytes);
    file.close();
    if (bytes.isEmpty()) {
        return;
    }
    m_coverLastSize = size;
    m_coverLastModified = modified;

    const QByteArray digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha1);
    quint64 revision = qFromBigEndian<quint64>(
        reinterpret_cast<const uchar *>(digest.constData()));
    if (revision == 0) {
        revision = 1;
    }
    if (!m_hasCover || revision != m_coverRevision) {
        m_hasCover = true;
        m_coverRevision = revision;
        publishState();
    }
}

void AirPlayMonitor::pollDacpFile()
{
    QFile file(m_dacpPath);
    if (file.exists() && !file.open(QIODevice::ReadOnly)) {
        // The file is still being written or replaced; keep the session alive.
        return;
    }
    if (file.isOpen()) {
        QStringList lines;
        const QStringList rawLines = QString::fromUtf8(file.read(4096)).split(QLatin1Char('\n'));
        file.close();
        for (const QString &rawLine : rawLines) {
            const QString line = stripNulls(rawLine);
            if (!line.isEmpty()) {
                lines.append(line);
            }
        }
        if (lines.size() >= 2) {
            const QString id = lines.at(0);
            const QString remote = lines.at(1);
            if (!m_dacpFilePresent || id != m_dacpId || remote != m_activeRemote) {
                m_dacpFilePresent = true;
                m_dacpId = id;
                m_activeRemote = remote;
                m_sessionActive = true;
                if (m_dacp) {
                    m_dacp->setCredentials(id, remote);
                }
                publishState();
            }
            return;
        }
        // A partial write (fewer than two lines) is not a disconnect.
        return;
    }

    if (m_dacpFilePresent) {
        // UxPlay removes this file when all client connections are gone.
        m_dacpFilePresent = false;
        m_dacpId.clear();
        m_activeRemote.clear();
        m_dacpReady = false;
        m_sessionActive = false;
        if (m_dacp) {
            m_dacp->clearCredentials();
        }
        clearActiveTrack();
        publishState();
    }
}

void AirPlayMonitor::onDacpReadyChanged(bool ready)
{
    m_dacpReady = ready;
    if (!ready) {
        m_hasDacpStatus = false;
        m_dacpStatus = DacpPlayStatus();
        m_volume = -1;
    }
    publishState();
}

void AirPlayMonitor::onDacpStatus(const DacpPlayStatus &status)
{
    m_dacpStatus = status;
    m_hasDacpStatus = true;
    m_sessionActive = true;
    publishState();
}

void AirPlayMonitor::onDacpVolume(int percent)
{
    m_volume = qBound(0, percent, 100);
    if (m_sessionActive) {
        publishState();
    }
}

void AirPlayMonitor::publishState()
{
    AirPlayState next;
    next.sessionActive = m_sessionActive;
    next.deviceName = m_deviceName;
    next.deviceModel = m_deviceModel;
    next.controlsAvailable = m_dacpReady;
    next.volumeAvailable = m_dacpReady && m_volume >= 0;
    next.volume = m_volume;
    next.coverPath = m_coverPath;
    next.coverRevision = m_hasCover ? m_coverRevision : 0;

    if (m_sessionActive) {
        QString title;
        QString artist;
        QString album;
        bool playing = true;

        if (m_hasDacpStatus) {
            title = m_dacpStatus.title;
            artist = m_dacpStatus.artist;
            album = m_dacpStatus.album;
            if (m_dacpStatus.hasPlayState) {
                playing = m_dacpStatus.isPlaying;
            }
            if (m_dacpStatus.elapsedMs >= 0 && m_dacpStatus.durationMs > 0) {
                next.hasProgress = true;
                next.durationMs = m_dacpStatus.durationMs;
                next.progressMs = qBound<qint64>(0, m_dacpStatus.elapsedMs, next.durationMs);
            }
        }
        if (title.isEmpty() && m_metadataValid) {
            title = m_metaTitle;
        }
        if (artist.isEmpty() && m_metadataValid) {
            artist = m_metaArtist;
        }
        if (album.isEmpty() && m_metadataValid) {
            album = m_metaAlbum;
        }

        next.title = title;
        next.artist = artist;
        next.album = album;
        next.hasTrack = !title.isEmpty() || !artist.isEmpty();
        next.isPlaying = next.hasTrack ? playing : false;
    }

    m_state = next;
    emit stateChanged(m_state);
}

void AirPlayMonitor::playPause()
{
    if (m_dacpReady) {
        m_dacp->playPause();
    } else {
        emit notice(QStringLiteral("AirPlay controls need a DACP-capable sender."));
    }
}

void AirPlayMonitor::next()
{
    if (m_dacpReady) {
        m_dacp->next();
    } else {
        emit notice(QStringLiteral("AirPlay controls need a DACP-capable sender."));
    }
}

void AirPlayMonitor::previous()
{
    if (m_dacpReady) {
        m_dacp->previous();
    } else {
        emit notice(QStringLiteral("AirPlay controls need a DACP-capable sender."));
    }
}

void AirPlayMonitor::rewind()
{
    if (m_dacpReady) {
        m_dacp->rewind();
    } else {
        emit notice(QStringLiteral("AirPlay controls need a DACP-capable sender."));
    }
}

void AirPlayMonitor::forward()
{
    if (m_dacpReady) {
        m_dacp->forward();
    } else {
        emit notice(QStringLiteral("AirPlay controls need a DACP-capable sender."));
    }
}

void AirPlayMonitor::setVolume(int percent)
{
    if (m_dacpReady) {
        m_dacp->setVolume(qBound(0, percent, 100));
    } else {
        emit notice(QStringLiteral("AirPlay volume needs a DACP-capable sender."));
    }
}
