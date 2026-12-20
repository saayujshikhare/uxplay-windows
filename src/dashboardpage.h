#pragma once

#include "playbacktypes.h"

#include <QImage>
#include <QVector>
#include <QWidget>

class QLabel;
class QLineEdit;
class QScrollArea;
class QTimer;
class QVBoxLayout;
class NeuButton;
class CoverArtWidget;
class ClickSlider;

// The neumorphic player dashboard. It is a pure view: data comes in through
// setters, and user actions leave through signals.
class DashboardPage : public QWidget {
    Q_OBJECT

public:
    enum class Source {
        None,
        Spotify,
        AirPlay
    };

    explicit DashboardPage(QWidget *parent = nullptr);

    void setSource(Source source);
    void setTrackText(const QString &title, const QString &subtitle, bool hasTrack);
    void setCover(const QImage &cover);
    void setPlaying(bool playing);
    void setProgress(qint64 positionMs, qint64 durationMs, bool hasProgress, bool seekable);
    void setVolume(int percent, bool available);
    void setControlAvailability(bool playPause, bool previous, bool next,
                                bool rewind, bool forward, bool volume);

    void setSpotifyConnected(bool connected);
    void setAlbum(const QString &albumName, const QVector<MediaTrack> &tracks,
                  const QString &currentUri);
    void setAlbumLoading(const QString &albumName);
    void clearAlbum(const QString &message = QString(), bool retryable = false);
    void setSearchResults(const QString &query, const QVector<MediaTrack> &tracks);
    void setSearchFailed(const QString &query, const QString &message);

    void showNotice(const QString &message, bool info = false);
    void clearSearch();
    void focusSearch();

    static QString formatTime(qint64 milliseconds);

signals:
    void playPauseRequested();
    void nextRequested();
    void previousRequested();
    void rewindRequested();
    void forwardRequested();
    void seekRequested(int permille);
    void volumeChangeRequested(int percent);
    void searchRequested(const QString &query);
    void trackActivated(const QString &uri, bool fromAlbum);
    void connectSpotifyRequested();
    void albumReloadRequested();

private slots:
    void tickProgress();
    void onSearchDebounce();
    void emitVolumeChange();

private:
    QWidget *buildPlayerCard();
    QWidget *buildLibraryCard();
    void rebuildList();
    QWidget *createTrackRow(const MediaTrack &track, int index, bool fromAlbum,
                            bool isCurrent);
    void addEmptyState(const QString &title, const QString &text,
                       const QString &buttonText = QString(), int action = 0);
    void exitSearchMode();
    void updateProgressUi();
    void updateVolumeUi();
    void updateSourceBadge();
    qint64 displayedPositionMs() const;
    int sliderToPermille(int value) const;
    qint64 permilleToMs(int permille) const;

    Source m_source = Source::None;
    bool m_spotifyConnected = false;
    bool m_hasTrack = false;
    bool m_isPlaying = false;
    bool m_hasProgress = false;
    bool m_seekable = false;
    bool m_seeking = false;
    bool m_updatingProgress = false;
    bool m_volumeAvailable = false;
    bool m_volumeAllowed = true;
    bool m_updatingVolume = false;
    bool m_settingSearchText = false;
    bool m_searchMode = false;
    bool m_searchPending = false;
    bool m_hasAlbum = false;
    bool m_albumLoading = false;
    bool m_albumRetryable = false;

    qint64 m_positionBaseMs = 0;
    qint64 m_durationMs = 0;
    qint64 m_baseTimestampMs = 0;
    int m_volumePercent = 0;

    QString m_albumName;
    QVector<MediaTrack> m_albumTracks;
    QString m_currentUri;
    QString m_emptyAlbumMessage;
    QString m_searchQuery;
    QVector<MediaTrack> m_searchTracks;
    QString m_searchError;

    CoverArtWidget *m_cover = nullptr;
    QLabel *m_sourceBadge = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_subtitleLabel = nullptr;
    QLabel *m_elapsedLabel = nullptr;
    QLabel *m_durationLabel = nullptr;
    QLabel *m_volumeLabel = nullptr;
    QLabel *m_noticeLabel = nullptr;
    ClickSlider *m_progressSlider = nullptr;
    ClickSlider *m_volumeSlider = nullptr;
    NeuButton *m_rewindBtn = nullptr;
    NeuButton *m_previousBtn = nullptr;
    NeuButton *m_playBtn = nullptr;
    NeuButton *m_nextBtn = nullptr;
    NeuButton *m_forwardBtn = nullptr;

    QLabel *m_libraryOverline = nullptr;
    QLabel *m_libraryTitle = nullptr;
    QLabel *m_libraryMeta = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QScrollArea *m_listScroll = nullptr;
    QWidget *m_listContainer = nullptr;
    QVBoxLayout *m_listLayout = nullptr;

    QTimer *m_progressTimer = nullptr;
    QTimer *m_volumeDebounce = nullptr;
    QTimer *m_searchDebounce = nullptr;
    QTimer *m_noticeTimer = nullptr;
};
