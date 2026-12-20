#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>

// One song or episode shown in the player and in album/search lists.
struct MediaTrack {
    QString id;
    QString uri;
    QString title;
    QString artist;
    QString album;
    QString albumId;
    QString albumUri;
    QString coverUrl;
    qint64 durationMs = 0;
    int trackNumber = 0;
    bool isEpisode = false;
};

Q_DECLARE_METATYPE(MediaTrack)
Q_DECLARE_METATYPE(QVector<MediaTrack>)
