#include "dashboardpage.h"
#include "neumorphic.h"
#include "theme.h"

#include <QDateTime>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

namespace {

class VolumeGlyph : public QWidget {
public:
    explicit VolumeGlyph(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedSize(20, 20);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        drawNeuIcon(painter, NeuIcon::Volume, QRectF(rect()),
                    Theme::palette().muted);
    }
};

void makeMouseTransparent(QLabel *label)
{
    if (label) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }
}

} // namespace

DashboardPage::DashboardPage(QWidget *parent)
    : QWidget(parent),
      m_progressTimer(new QTimer(this)),
      m_volumeDebounce(new QTimer(this)),
      m_searchDebounce(new QTimer(this)),
      m_noticeTimer(new QTimer(this))
{
    setObjectName(QStringLiteral("dashboardPage"));
    setAttribute(Qt::WA_StyledBackground, false);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(22);
    root->addWidget(buildPlayerCard(), 0);
    root->addWidget(buildLibraryCard(), 1);

    m_progressTimer->setInterval(250);
    connect(m_progressTimer, &QTimer::timeout, this, &DashboardPage::tickProgress);
    m_progressTimer->start();

    m_volumeDebounce->setSingleShot(true);
    m_volumeDebounce->setInterval(230);
    connect(m_volumeDebounce, &QTimer::timeout, this, &DashboardPage::emitVolumeChange);

    m_searchDebounce->setSingleShot(true);
    m_searchDebounce->setInterval(350);
    connect(m_searchDebounce, &QTimer::timeout, this, &DashboardPage::onSearchDebounce);

    m_noticeTimer->setSingleShot(true);
    m_noticeTimer->setInterval(7000);
    connect(m_noticeTimer, &QTimer::timeout, this, [this]() {
        m_noticeLabel->clear();
        m_noticeLabel->hide();
    });

    rebuildList();
}

QString DashboardPage::formatTime(qint64 milliseconds)
{
    if (milliseconds < 0) {
        return QStringLiteral("--:--");
    }
    const qint64 totalSeconds = milliseconds / 1000;
    const qint64 hours = totalSeconds / 3600;
    const qint64 minutes = (totalSeconds % 3600) / 60;
    const qint64 seconds = totalSeconds % 60;
    if (hours > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(minutes)
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

QWidget *DashboardPage::buildPlayerCard()
{
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("neumoCard"));
    card->setMinimumWidth(400);
    card->setMaximumWidth(440);
    card->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    Theme::addShadow(card, QStringLiteral("card"));

    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(30, 26, 30, 24);
    layout->setSpacing(10);

    auto *topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 0, 0, 0);
    auto *overline = new QLabel(QStringLiteral("PLAYING NOW"), card);
    overline->setObjectName(QStringLiteral("overline"));
    topRow->addWidget(overline);
    topRow->addStretch();
    m_sourceBadge = new QLabel(QStringLiteral("WAITING"), card);
    m_sourceBadge->setObjectName(QStringLiteral("sourceBadge"));
    m_sourceBadge->setAlignment(Qt::AlignCenter);
    topRow->addWidget(m_sourceBadge);
    layout->addLayout(topRow);

    auto *coverRow = new QHBoxLayout();
    coverRow->addStretch();
    m_cover = new CoverArtWidget(card);
    m_cover->setDiameter(252);
    coverRow->addWidget(m_cover);
    coverRow->addStretch();
    layout->addSpacing(2);
    layout->addLayout(coverRow);
    layout->addSpacing(4);

    m_titleLabel = new QLabel(QStringLiteral("Nothing playing"), card);
    m_titleLabel->setObjectName(QStringLiteral("trackTitle"));
    m_titleLabel->setAlignment(Qt::AlignCenter);
    m_titleLabel->setWordWrap(true);
    m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_titleLabel->setMinimumHeight(34);
    layout->addWidget(m_titleLabel);

    m_subtitleLabel = new QLabel(QStringLiteral("Connect Spotify or play music from AirPlay"), card);
    m_subtitleLabel->setObjectName(QStringLiteral("trackSubtitle"));
    m_subtitleLabel->setAlignment(Qt::AlignCenter);
    m_subtitleLabel->setWordWrap(true);
    m_subtitleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_subtitleLabel);
    layout->addSpacing(4);

    m_progressSlider = new ClickSlider(Qt::Horizontal, card);
    m_progressSlider->setRange(0, 1000);
    m_progressSlider->setSingleStep(10);
    m_progressSlider->setPageStep(50);
    m_progressSlider->setEnabled(false);
    m_progressSlider->setToolTip(QStringLiteral("Song progress"));
    layout->addWidget(m_progressSlider);

    auto *timeRow = new QHBoxLayout();
    timeRow->setContentsMargins(2, 0, 2, 0);
    m_elapsedLabel = new QLabel(QStringLiteral("--:--"), card);
    m_elapsedLabel->setObjectName(QStringLiteral("timeLabel"));
    m_durationLabel = new QLabel(QStringLiteral("--:--"), card);
    m_durationLabel->setObjectName(QStringLiteral("timeLabel"));
    timeRow->addWidget(m_elapsedLabel);
    timeRow->addStretch();
    timeRow->addWidget(m_durationLabel);
    layout->addLayout(timeRow);

    auto *volumeRow = new QHBoxLayout();
    volumeRow->setContentsMargins(0, 6, 0, 0);
    volumeRow->setSpacing(10);
    auto *volumeGlyph = new VolumeGlyph(card);
    volumeRow->addWidget(volumeGlyph);
    m_volumeSlider = new ClickSlider(Qt::Horizontal, card);
    m_volumeSlider->setRange(0, 100);
    m_volumeSlider->setSingleStep(2);
    m_volumeSlider->setPageStep(10);
    m_volumeSlider->setEnabled(false);
    m_volumeSlider->setToolTip(QStringLiteral("Volume"));
    volumeRow->addWidget(m_volumeSlider, 1);
    m_volumeLabel = new QLabel(QStringLiteral("--"), card);
    m_volumeLabel->setObjectName(QStringLiteral("percentLabel"));
    m_volumeLabel->setFixedWidth(38);
    m_volumeLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    volumeRow->addWidget(m_volumeLabel);
    layout->addLayout(volumeRow);

    auto *controlsRow = new QHBoxLayout();
    controlsRow->setContentsMargins(0, 12, 0, 6);
    controlsRow->setSpacing(12);
    controlsRow->addStretch();

    auto makeControl = [card](NeuIcon icon, NeuButton::Kind kind, const QString &name,
                              const QString &tooltip, int side) {
        auto *button = new NeuButton(QString(), icon, kind, card);
        button->setCircular(true);
        button->setFixedSize(side, side);
        button->setIconSize(side >= 64 ? 27 : 20);
        button->setToolTip(tooltip);
        button->setAccessibleName(name);
        button->setEnabled(false);
        return button;
    };

    m_rewindBtn = makeControl(NeuIcon::Rewind, NeuButton::Kind::Raised,
                              QStringLiteral("Rewind"), QStringLiteral("Rewind"), 48);
    m_previousBtn = makeControl(NeuIcon::Previous, NeuButton::Kind::Raised,
                                QStringLiteral("Previous song"), QStringLiteral("Previous song"), 48);
    m_playBtn = makeControl(NeuIcon::Play, NeuButton::Kind::Accent,
                            QStringLiteral("Play or pause"), QStringLiteral("Play"), 68);
    m_nextBtn = makeControl(NeuIcon::Next, NeuButton::Kind::Raised,
                            QStringLiteral("Next song"), QStringLiteral("Next song"), 48);
    m_forwardBtn = makeControl(NeuIcon::Forward, NeuButton::Kind::Raised,
                               QStringLiteral("Fast forward"), QStringLiteral("Fast forward"), 48);

    controlsRow->addWidget(m_rewindBtn);
    controlsRow->addWidget(m_previousBtn);
    controlsRow->addWidget(m_playBtn);
    controlsRow->addWidget(m_nextBtn);
    controlsRow->addWidget(m_forwardBtn);
    controlsRow->addStretch();
    layout->addStretch(1);
    layout->addLayout(controlsRow);

    m_noticeLabel = new QLabel(card);
    m_noticeLabel->setObjectName(QStringLiteral("notice"));
    m_noticeLabel->setAlignment(Qt::AlignCenter);
    m_noticeLabel->setWordWrap(true);
    m_noticeLabel->setMinimumHeight(18);
    m_noticeLabel->hide();
    layout->addWidget(m_noticeLabel);

    connect(m_playBtn, &QPushButton::clicked, this, &DashboardPage::playPauseRequested);
    connect(m_nextBtn, &QPushButton::clicked, this, &DashboardPage::nextRequested);
    connect(m_previousBtn, &QPushButton::clicked, this, &DashboardPage::previousRequested);
    connect(m_rewindBtn, &QPushButton::clicked, this, &DashboardPage::rewindRequested);
    connect(m_forwardBtn, &QPushButton::clicked, this, &DashboardPage::forwardRequested);

    connect(m_progressSlider, &QSlider::sliderPressed, this, [this]() {
        if (m_seekable) {
            m_seeking = true;
        }
    });
    connect(m_progressSlider, &QSlider::sliderMoved, this, [this](int value) {
        if (m_seeking && m_durationMs > 0) {
            m_elapsedLabel->setText(formatTime(permilleToMs(value)));
        }
    });
    connect(m_progressSlider, &QSlider::sliderReleased, this, [this]() {
        if (!m_seeking) {
            return;
        }
        m_seeking = false;
        if (!m_seekable || m_durationMs <= 0) {
            updateProgressUi();
            return;
        }
        const int permille = m_progressSlider->value();
        m_positionBaseMs = permilleToMs(permille);
        m_baseTimestampMs = QDateTime::currentMSecsSinceEpoch();
        updateProgressUi();
        emit seekRequested(permille);
    });
    connect(m_progressSlider, &ClickSlider::clickedValue, this, [this](int permille) {
        if (!m_seekable || m_durationMs <= 0 || m_updatingProgress) {
            return;
        }
        m_seeking = false;
        m_positionBaseMs = permilleToMs(permille);
        m_baseTimestampMs = QDateTime::currentMSecsSinceEpoch();
        updateProgressUi();
        emit seekRequested(permille);
    });

    connect(m_volumeSlider, &QSlider::valueChanged, this, [this](int value) {
        if (m_updatingVolume) {
            return;
        }
        m_volumePercent = qBound(0, value, 100);
        updateVolumeUi();
        if (m_volumeAvailable && m_volumeAllowed) {
            m_volumeDebounce->start();
        }
    });

    return card;
}

QWidget *DashboardPage::buildLibraryCard()
{
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("neumoCard"));
    card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    Theme::addShadow(card, QStringLiteral("card"));

    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(28, 26, 28, 22);
    layout->setSpacing(12);

    auto *headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(12);
    auto *titles = new QVBoxLayout();
    titles->setContentsMargins(0, 0, 0, 0);
    titles->setSpacing(3);
    m_libraryOverline = new QLabel(QStringLiteral("ALBUM"), card);
    m_libraryOverline->setObjectName(QStringLiteral("overline"));
    m_libraryTitle = new QLabel(QStringLiteral("Choose a song"), card);
    m_libraryTitle->setObjectName(QStringLiteral("cardTitle"));
    m_libraryTitle->setWordWrap(true);
    titles->addWidget(m_libraryOverline);
    titles->addWidget(m_libraryTitle);
    headerRow->addLayout(titles, 1);
    m_libraryMeta = new QLabel(card);
    m_libraryMeta->setObjectName(QStringLiteral("mutedLabel"));
    m_libraryMeta->setAlignment(Qt::AlignRight | Qt::AlignBottom);
    headerRow->addWidget(m_libraryMeta, 0, Qt::AlignBottom);
    layout->addLayout(headerRow);

    m_searchEdit = new QLineEdit(card);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search Spotify for a song..."));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setEnabled(false);
    m_searchEdit->setAccessibleName(QStringLiteral("Search Spotify for a song"));
    layout->addWidget(m_searchEdit);

    m_listScroll = new QScrollArea(card);
    m_listScroll->setWidgetResizable(true);
    m_listScroll->setFrameShape(QFrame::NoFrame);
    m_listScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listScroll->setMinimumHeight(260);
    m_listContainer = new QWidget(m_listScroll);
    m_listContainer->setObjectName(QStringLiteral("pageContent"));
    m_listContainer->setAttribute(Qt::WA_TranslucentBackground, true);
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(4);
    m_listScroll->setWidget(m_listContainer);
    layout->addWidget(m_listScroll, 1);

    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (m_settingSearchText) {
            return;
        }
        if (text.trimmed().isEmpty()) {
            m_searchDebounce->stop();
            exitSearchMode();
            return;
        }
        m_searchDebounce->start();
    });
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() {
        if (!m_searchDebounce) {
            return;
        }
        m_searchDebounce->stop();
        onSearchDebounce();
    });

    return card;
}

QWidget *DashboardPage::createTrackRow(const MediaTrack &track, int index,
                                       bool fromAlbum, bool isCurrent)
{
    auto *row = new QPushButton(m_listContainer);
    row->setProperty("trackRow", true);
    row->setProperty("current", isCurrent);
    row->setCursor(Qt::PointingHandCursor);
    row->setFixedHeight(62);
    row->setMinimumWidth(0);
    row->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    row->setToolTip(track.title + QStringLiteral(" — ") + track.artist);
    row->setAccessibleName(track.title + QStringLiteral(" by ") + track.artist);

    auto *rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(12, 6, 12, 6);
    rowLayout->setSpacing(12);

    auto *indexLabel = new QLabel(
        isCurrent ? QStringLiteral("▶")
                  : (track.trackNumber > 0 ? QString::number(track.trackNumber)
                                           : QString::number(index + 1)),
        row
    );
    indexLabel->setObjectName(isCurrent ? QStringLiteral("trackRowPlay")
                                        : QStringLiteral("trackRowIndex"));
    indexLabel->setFixedWidth(24);
    indexLabel->setAlignment(Qt::AlignCenter);
    makeMouseTransparent(indexLabel);
    rowLayout->addWidget(indexLabel);

    auto *textColumn = new QVBoxLayout();
    textColumn->setContentsMargins(0, 0, 0, 0);
    textColumn->setSpacing(2);
    auto *titleLabel = new QLabel(track.title, row);
    titleLabel->setObjectName(QStringLiteral("trackRowTitle"));
    titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titleLabel->setMinimumWidth(0);
    titleLabel->setToolTip(track.title);
    makeMouseTransparent(titleLabel);
    textColumn->addWidget(titleLabel);

    QString subtitle = track.artist;
    if (!fromAlbum && !track.album.isEmpty()) {
        subtitle = subtitle.isEmpty() ? track.album
                                      : subtitle + QStringLiteral(" · ") + track.album;
    }
    auto *subtitleLabel = new QLabel(subtitle, row);
    subtitleLabel->setObjectName(QStringLiteral("trackRowSub"));
    subtitleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    subtitleLabel->setMinimumWidth(0);
    subtitleLabel->setToolTip(subtitle);
    makeMouseTransparent(subtitleLabel);
    textColumn->addWidget(subtitleLabel);
    rowLayout->addLayout(textColumn, 1);

    auto *durationLabel = new QLabel(formatTime(track.durationMs), row);
    durationLabel->setObjectName(QStringLiteral("trackRowDuration"));
    durationLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    makeMouseTransparent(durationLabel);
    rowLayout->addWidget(durationLabel);

    const QString uri = track.uri;
    connect(row, &QPushButton::clicked, this, [this, uri, fromAlbum]() {
        if (uri.isEmpty()) {
            return;
        }
        if (m_searchMode) {
            exitSearchMode();
        }
        emit trackActivated(uri, fromAlbum);
    });
    return row;
}

void DashboardPage::addEmptyState(const QString &title, const QString &text,
                                  const QString &buttonText, int action)
{
    auto *container = new QWidget(m_listContainer);
    container->setObjectName(QStringLiteral("pageContent"));
    container->setAttribute(Qt::WA_TranslucentBackground, true);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(24, 16, 24, 16);
    layout->setSpacing(8);
    layout->addStretch(1);

    auto *titleLabel = new QLabel(title, container);
    titleLabel->setObjectName(QStringLiteral("emptyStateTitle"));
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setWordWrap(true);
    layout->addWidget(titleLabel);

    if (!text.isEmpty()) {
        auto *textLabel = new QLabel(text, container);
        textLabel->setObjectName(QStringLiteral("emptyStateText"));
        textLabel->setAlignment(Qt::AlignCenter);
        textLabel->setWordWrap(true);
        textLabel->setMaximumWidth(390);
        layout->addWidget(textLabel, 0, Qt::AlignHCenter);
    }

    if (!buttonText.isEmpty()) {
        auto *button = new NeuButton(buttonText,
                                      action == 2 ? NeuIcon::None : NeuIcon::Spotify,
                                      NeuButton::Kind::Accent, container);
        button->setMinimumHeight(42);
        if (action == 1) {
            connect(button, &QPushButton::clicked, this, &DashboardPage::connectSpotifyRequested);
        } else if (action == 2) {
            connect(button, &QPushButton::clicked, this, &DashboardPage::albumReloadRequested);
        }
        layout->addSpacing(4);
        layout->addWidget(button, 0, Qt::AlignHCenter);
    }
    layout->addStretch(1);
    m_listLayout->addWidget(container, 1);
}

void DashboardPage::rebuildList()
{
    while (QLayoutItem *item = m_listLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }

    if (!m_spotifyConnected) {
        m_libraryOverline->setText(QStringLiteral("SPOTIFY"));
        m_libraryTitle->setText(QStringLiteral("Connect to choose songs"));
        m_libraryMeta->clear();
        addEmptyState(
            QStringLiteral("Bring Spotify into the dashboard"),
            QStringLiteral("Connect your Spotify account in Settings to browse albums, choose songs, and control playback here. AirPlay music still appears on the left."),
            QStringLiteral("Connect Spotify"),
            1
        );
        return;
    }

    if (m_searchMode && !m_searchQuery.isEmpty()) {
        m_libraryOverline->setText(QStringLiteral("SEARCH RESULTS"));
        m_libraryTitle->setText(QStringLiteral("“%1”").arg(m_searchQuery));
        m_libraryMeta->setText(QStringLiteral("SPOTIFY"));
        if (!m_searchError.isEmpty()) {
            addEmptyState(QStringLiteral("Search failed"), m_searchError);
            return;
        }
        if (m_searchTracks.isEmpty()) {
            if (m_searchPending) {
                addEmptyState(QStringLiteral("Searching Spotify..."),
                              QStringLiteral("Looking for songs that match your search."));
            } else {
                addEmptyState(QStringLiteral("No songs found"),
                              QStringLiteral("Try a different song title or artist."));
            }
            return;
        }
        int index = 0;
        for (const MediaTrack &track : m_searchTracks) {
            m_listLayout->addWidget(createTrackRow(track, index++, false, false));
        }
        m_listLayout->addStretch(1);
        return;
    }

    m_libraryOverline->setText(QStringLiteral("ALBUM"));
    m_libraryMeta->setText(m_hasAlbum
        ? QStringLiteral("%1 tracks").arg(m_albumTracks.size())
        : QString());

    if (m_albumLoading) {
        m_libraryTitle->setText(QStringLiteral("Loading album..."));
        addEmptyState(QStringLiteral("Loading album..."),
                      QStringLiteral("Fetching the full track list from Spotify."));
        return;
    }

    if (m_hasAlbum) {
        m_libraryTitle->setText(m_albumName.isEmpty() ? QStringLiteral("Album") : m_albumName);
        if (m_albumTracks.isEmpty()) {
            addEmptyState(QStringLiteral("No playable tracks"),
                          QStringLiteral("Spotify did not return any tracks for this album."));
            return;
        }
        int index = 0;
        for (const MediaTrack &track : m_albumTracks) {
            const bool current = !m_currentUri.isEmpty() && track.uri == m_currentUri;
            m_listLayout->addWidget(createTrackRow(track, index++, true, current));
        }
        m_listLayout->addStretch(1);
        return;
    }

    if (m_albumRetryable && !m_emptyAlbumMessage.isEmpty()) {
        m_libraryTitle->setText(QStringLiteral("Album unavailable"));
        addEmptyState(QStringLiteral("Could not load album"), m_emptyAlbumMessage,
                      QStringLiteral("Reload album"), 2);
        return;
    }

    m_libraryTitle->setText(QStringLiteral("Choose a song"));
    addEmptyState(
        QStringLiteral("Pick the next song"),
        m_emptyAlbumMessage.isEmpty()
            ? QStringLiteral("Search Spotify above or start a song in the Spotify app. Its full album will appear here.")
            : m_emptyAlbumMessage
    );
}

void DashboardPage::exitSearchMode()
{
    m_searchDebounce->stop();
    if (!m_searchEdit->text().isEmpty()) {
        m_settingSearchText = true;
        m_searchEdit->clear();
        m_settingSearchText = false;
    }
    if (!m_searchMode && m_searchQuery.isEmpty() && m_searchTracks.isEmpty()
        && m_searchError.isEmpty()) {
        return;
    }
    m_searchMode = false;
    m_searchPending = false;
    m_searchQuery.clear();
    m_searchTracks.clear();
    m_searchError.clear();
    rebuildList();
}

void DashboardPage::clearSearch()
{
    exitSearchMode();
}

void DashboardPage::focusSearch()
{
    if (m_searchEdit->isEnabled()) {
        m_searchEdit->setFocus(Qt::ShortcutFocusReason);
        m_searchEdit->selectAll();
    }
}

void DashboardPage::onSearchDebounce()
{
    if (!m_spotifyConnected) {
        return;
    }
    const QString query = m_searchEdit->text().trimmed();
    if (query.isEmpty()) {
        exitSearchMode();
        return;
    }
    m_searchMode = true;
    m_searchPending = true;
    m_searchQuery = query;
    m_searchTracks.clear();
    m_searchError.clear();
    rebuildList();
    emit searchRequested(query);
}

void DashboardPage::setSpotifyConnected(bool connected)
{
    if (m_spotifyConnected == connected) {
        return;
    }
    m_spotifyConnected = connected;
    m_searchEdit->setEnabled(connected);
    if (!connected) {
        m_searchDebounce->stop();
        m_searchMode = false;
        m_searchPending = false;
        m_searchQuery.clear();
        m_searchTracks.clear();
        m_searchError.clear();
        if (!m_searchEdit->text().isEmpty()) {
            m_settingSearchText = true;
            m_searchEdit->clear();
            m_settingSearchText = false;
        }
    } else {
        m_emptyAlbumMessage.clear();
    }
    rebuildList();
}

void DashboardPage::setSource(Source source)
{
    m_source = source;
    updateSourceBadge();
}

void DashboardPage::updateSourceBadge()
{
    switch (m_source) {
    case Source::Spotify:
        m_sourceBadge->setText(QStringLiteral("SPOTIFY"));
        break;
    case Source::AirPlay:
        m_sourceBadge->setText(QStringLiteral("AIRPLAY"));
        break;
    case Source::None:
    default:
        m_sourceBadge->setText(QStringLiteral("WAITING"));
        break;
    }
}

void DashboardPage::setTrackText(const QString &title, const QString &subtitle, bool hasTrack)
{
    m_hasTrack = hasTrack;
    m_titleLabel->setText(title);
    m_subtitleLabel->setText(subtitle);
}

void DashboardPage::setCover(const QImage &cover)
{
    if (cover.isNull()) {
        m_cover->clearImage();
    } else {
        m_cover->setImage(cover);
    }
}

void DashboardPage::setPlaying(bool playing)
{
    if (m_isPlaying == playing) {
        // The button text/icon still needs to match the first update.
        m_playBtn->setIcon(playing ? NeuIcon::Pause : NeuIcon::Play);
        m_playBtn->setToolTip(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
        m_playBtn->setAccessibleName(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
        return;
    }
    m_isPlaying = playing;
    m_playBtn->setIcon(playing ? NeuIcon::Pause : NeuIcon::Play);
    m_playBtn->setToolTip(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
    m_playBtn->setAccessibleName(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
    if (!m_seeking) {
        m_baseTimestampMs = QDateTime::currentMSecsSinceEpoch();
        updateProgressUi();
    }
}

void DashboardPage::setProgress(qint64 positionMs, qint64 durationMs,
                                bool hasProgress, bool seekable)
{
    m_hasProgress = hasProgress;
    m_durationMs = qMax<qint64>(0, durationMs);
    m_positionBaseMs = qMax<qint64>(0, positionMs);
    if (m_durationMs > 0) {
        m_positionBaseMs = qMin(m_positionBaseMs, m_durationMs);
    }
    m_seekable = seekable && m_hasProgress && m_durationMs > 0;
    m_baseTimestampMs = QDateTime::currentMSecsSinceEpoch();
    m_progressSlider->setEnabled(m_seekable);
    if (!m_seeking) {
        updateProgressUi();
    }
}

int DashboardPage::sliderToPermille(int value) const
{
    return qBound(0, value, 1000);
}

qint64 DashboardPage::permilleToMs(int permille) const
{
    if (m_durationMs <= 0) {
        return 0;
    }
    return qint64((m_durationMs * qBound(0, permille, 1000)) / 1000);
}

qint64 DashboardPage::displayedPositionMs() const
{
    if (!m_hasProgress) {
        return 0;
    }
    qint64 position = m_positionBaseMs;
    if (m_isPlaying) {
        position += qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - m_baseTimestampMs);
    }
    if (m_durationMs > 0) {
        position = qMin(position, m_durationMs);
    }
    return qMax<qint64>(0, position);
}

void DashboardPage::updateProgressUi()
{
    const qint64 position = displayedPositionMs();
    int permille = 0;
    if (m_hasProgress && m_durationMs > 0) {
        permille = int(qBound<qint64>(0, (position * 1000 + m_durationMs / 2) / m_durationMs, qint64(1000)));
    }
    m_updatingProgress = true;
    m_progressSlider->setValue(permille);
    m_updatingProgress = false;

    if (!m_hasProgress) {
        m_elapsedLabel->setText(QStringLiteral("--:--"));
        m_durationLabel->setText(QStringLiteral("--:--"));
    } else {
        m_elapsedLabel->setText(formatTime(position));
        m_durationLabel->setText(formatTime(m_durationMs > 0 ? m_durationMs : -1));
    }
}

void DashboardPage::tickProgress()
{
    if (m_isPlaying && m_hasProgress && !m_seeking) {
        updateProgressUi();
    }
}

void DashboardPage::setVolume(int percent, bool available)
{
    m_volumeAvailable = available;
    m_volumePercent = qBound(0, percent, 100);
    updateVolumeUi();
}

void DashboardPage::updateVolumeUi()
{
    const bool enabled = m_volumeAvailable && m_volumeAllowed;
    {
        const QSignalBlocker blocker(m_volumeSlider);
        m_volumeSlider->setEnabled(enabled);
        if (!m_volumeSlider->isSliderDown()) {
            m_volumeSlider->setValue(m_volumePercent);
        }
    }
    m_volumeLabel->setText(enabled ? QStringLiteral("%1%").arg(m_volumePercent)
                                   : QStringLiteral("--"));
}

void DashboardPage::emitVolumeChange()
{
    if (m_volumeAvailable && m_volumeAllowed) {
        emit volumeChangeRequested(m_volumeSlider->value());
    }
}

void DashboardPage::setControlAvailability(bool playPause, bool previous, bool next,
                                           bool rewind, bool forward, bool volume)
{
    m_playBtn->setEnabled(playPause);
    m_previousBtn->setEnabled(previous);
    m_nextBtn->setEnabled(next);
    m_rewindBtn->setEnabled(rewind);
    m_forwardBtn->setEnabled(forward);
    m_volumeAllowed = volume;
    updateVolumeUi();
}

void DashboardPage::setAlbum(const QString &albumName, const QVector<MediaTrack> &tracks,
                             const QString &currentUri)
{
    m_albumLoading = false;
    m_hasAlbum = true;
    m_albumName = albumName;
    m_albumTracks = tracks;
    m_currentUri = currentUri;
    m_emptyAlbumMessage.clear();
    m_albumRetryable = false;
    if (!m_searchMode) {
        rebuildList();
    }
}

void DashboardPage::setAlbumLoading(const QString &albumName)
{
    m_albumLoading = true;
    m_hasAlbum = false;
    m_albumName = albumName;
    m_albumTracks.clear();
    m_currentUri.clear();
    m_emptyAlbumMessage.clear();
    m_albumRetryable = false;
    if (!m_searchMode) {
        rebuildList();
    }
}

void DashboardPage::clearAlbum(const QString &message, bool retryable)
{
    m_albumLoading = false;
    m_hasAlbum = false;
    m_albumName.clear();
    m_albumTracks.clear();
    m_currentUri.clear();
    m_emptyAlbumMessage = message;
    m_albumRetryable = retryable && !message.isEmpty();
    if (!m_searchMode) {
        rebuildList();
    }
}

void DashboardPage::setSearchResults(const QString &query, const QVector<MediaTrack> &tracks)
{
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        exitSearchMode();
        return;
    }
    if (m_searchEdit->text().trimmed() != trimmed) {
        return;
    }
    m_searchMode = true;
    m_searchPending = false;
    m_searchQuery = trimmed;
    m_searchTracks = tracks;
    m_searchError.clear();
    rebuildList();
}

void DashboardPage::setSearchFailed(const QString &query, const QString &message)
{
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty() || m_searchEdit->text().trimmed() != trimmed) {
        return;
    }
    m_searchMode = true;
    m_searchPending = false;
    m_searchQuery = trimmed;
    m_searchTracks.clear();
    m_searchError = message;
    rebuildList();
}

void DashboardPage::showNotice(const QString &message, bool info)
{
    if (message.trimmed().isEmpty()) {
        m_noticeLabel->clear();
        m_noticeLabel->hide();
        return;
    }
    m_noticeLabel->setText(message);
    m_noticeLabel->setProperty("info", info);
    Theme::repolish(m_noticeLabel);
    m_noticeLabel->show();
    m_noticeTimer->start();
}
