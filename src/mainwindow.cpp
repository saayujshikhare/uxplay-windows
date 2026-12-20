#include "mainwindow.h"
#include "airplayworker.h"
#include "artworkloader.h"
#include "dashboardpage.h"
#include "logviewer.h"
#include "mdns_responder.hpp"
#include "neumorphic.h"
#include "settingspage.h"
#include "theme.h"
#include "updatechecker.h"
#ifdef _WIN32
#include <windows.h>
#include <winsvc.h>
#include <io.h>
#endif

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#ifdef _WIN32
struct RenameData {
    DWORD pid;
    QString newTitle;
};

// Callback method that Windows calls for every opened window
BOOL CALLBACK EnumWindowsProcRename(HWND hwnd, LPARAM lParam) {
    RenameData *data = reinterpret_cast<RenameData*>(lParam);
    DWORD windowPid;
    GetWindowThreadProcessId(hwnd, &windowPid);

    if (windowPid == data->pid) {
        char windowTitle[512];
        if (GetWindowTextA(hwnd, windowTitle, sizeof(windowTitle))) {
            QString title = QString::fromLocal8Bit(windowTitle);

            if (title.contains("Direct") && title.contains("enderer")) {
                qInfo("Found renderer window; updating its title.");
                SetWindowTextW(hwnd, reinterpret_cast<const wchar_t*>(data->newTitle.utf16()));
                return FALSE;
            }
        }
    }
    return TRUE;
}
#endif

namespace {

constexpr int kPageDashboard = 0;
constexpr int kPageSettings = 1;

void removeOptionWithValue(QStringList &args, const QString &option, bool valueOptional)
{
    for (int i = 0; i < args.size();) {
        if (args.at(i) != option) {
            ++i;
            continue;
        }
        args.removeAt(i);
        if (i < args.size() && (!valueOptional || !args.at(i).startsWith(QLatin1Char('-')))) {
            args.removeAt(i);
        }
    }
}

QString deviceNameForId(const QVector<AudioOutputDevice> &devices, const QString &id)
{
    for (const AudioOutputDevice &device : devices) {
        if (device.id == id) {
            return device.name;
        }
    }
    return {};
}

bool deviceIsDefault(const QVector<AudioOutputDevice> &devices, const QString &id)
{
    for (const AudioOutputDevice &device : devices) {
        if (device.id == id) {
            return device.isDefault;
        }
    }
    return false;
}

} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    ensureSettingsFileExists();
    initTheme();
    createServices();
    setupTray();
    setupUI();
    setupUpdateChecker();
    wireSignals();

    QSettings settings;
    if (m_settingsPage) {
        m_settingsPage->setLightMode(Theme::mode() == ThemeMode::Light);
        m_settingsPage->setSpotifyClientId(m_spotify ? m_spotify->clientId() : QString());
        m_settingsPage->setBleEnabled(settings.value("ble_enabled", true).toBool());
        m_settingsPage->setAutostartEnabled(isAutostartEnabled());
        m_settingsPage->setForceFullscreenEnabled(settings.value("force_fs_enabled", false).toBool());
        m_settingsPage->setRendererMode(settings.value("renderer_mode", "auto").toString());
    }

    m_windowsAudioMode = settings.value(QStringLiteral("audio/windows_mode"), QStringLiteral("auto")).toString().trimmed();
    if (m_windowsAudioMode.isEmpty()) {
        m_windowsAudioMode = QStringLiteral("auto");
    }
    m_uxplayAudioMode = settings.value(QStringLiteral("audio/uxplay_mode"), QStringLiteral("auto")).toString().trimmed();
    if (m_uxplayAudioMode.isEmpty()) {
        m_uxplayAudioMode = QStringLiteral("auto");
    }

    showPage(kPageDashboard);
    updateStatus();
    refreshUpdateButton();
    refreshAudioDevices();
    updateSpotifySettingsUi();
    refreshDashboard();
    applyAudioSettings(m_windowsAudioMode, m_uxplayAudioMode, false);

    if (m_airplay) {
        m_airplay->start();
    }
    if (m_spotify) {
        m_spotify->start();
    }

    // Bonjour improves device discovery, but the server can also run without it.
    if (ensureBonjourServiceInstalled()) {
        startServer();
        QTimer::singleShot(3000, this, [this]() {
            if (!m_quitting && m_updateChecker) {
                m_updateChecker->checkForUpdates(false);
            }
        });
    } else {
        if (!m_quitting) {
            m_quitting = true;
            QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        }
    }
}

MainWindow::~MainWindow() {
    m_quitting = true;
    stopServer();
}

void MainWindow::initTheme() {
    QSettings settings;
    const QString saved = settings.value(QStringLiteral("theme"), QStringLiteral("dark")).toString();
    const ThemeMode mode = saved.compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0
        ? ThemeMode::Light
        : ThemeMode::Dark;
    Theme::apply(qApp, mode);
}

void MainWindow::createServices() {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    m_sessionDir = QDir(appData).filePath(QStringLiteral("session"));
    QDir().mkpath(m_sessionDir);
    m_metadataPath = QDir(m_sessionDir).filePath(QStringLiteral("airplay_metadata.txt"));
    m_coverPath = QDir(m_sessionDir).filePath(QStringLiteral("airplay_cover.img"));
    m_dacpPath = QDir(m_sessionDir).filePath(QStringLiteral("airplay.dacp"));

    m_artwork = new ArtworkLoader(this);
    m_spotify = new SpotifyClient(this);
    const QString logPath = qApp->property("sessionLogPath").toString();
    m_airplay = new AirPlayMonitor(m_metadataPath, m_coverPath, m_dacpPath, logPath, this);
}

QString MainWindow::userArgumentsPath() const {
    QString appDataPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return appDataPath + "/arguments.txt";
}

QString MainWindow::machineArgumentsPath() const {
    QString programDataPath =
        QProcessEnvironment::systemEnvironment().value("ProgramData");
    if (programDataPath.isEmpty()) {
        programDataPath = "C:/ProgramData";
    }
    return programDataPath + "/uxplay-windows/arguments.txt";
}

QString MainWindow::activeArgumentsPath() const {
    QString machinePath = machineArgumentsPath();
    if (QFile::exists(machinePath)) {
        return machinePath;
    }

    return userArgumentsPath();
}

QString MainWindow::expandEnvironmentVariables(const QString &content) const {
    QString expanded = content;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();

    for (const QString &key : env.keys()) {
        expanded.replace("%" + key + "%", env.value(key), Qt::CaseInsensitive);
    }

    return expanded;
}

void MainWindow::ensureSettingsFileExists() {
    if (QFile::exists(userArgumentsPath()) || QFile::exists(machineArgumentsPath())) {
        return;
    }

    QFileInfo info(userArgumentsPath());
    QDir().mkpath(info.absolutePath());

    QFile file(userArgumentsPath());
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&file);
        out << "-n uxplay-windows -nh";
        file.close();
    }
}

QStringList MainWindow::getArgumentsFromFile() {
    const QString userPath = userArgumentsPath();
    const QString machinePath = machineArgumentsPath();
    const QString selectedPath = activeArgumentsPath();

    qInfo().noquote() << "[arguments] Machine file:"
                      << QDir::toNativeSeparators(machinePath)
                      << (QFile::exists(machinePath) ? "(found)" : "(not found)");
    qInfo().noquote() << "[arguments] User file:"
                      << QDir::toNativeSeparators(userPath)
                      << (QFile::exists(userPath) ? "(found)" : "(not found)");
    qInfo().noquote() << "[arguments] Reading:"
                      << QDir::toNativeSeparators(selectedPath);

    QFile file(selectedPath);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QString content = expandEnvironmentVariables(QTextStream(&file).readAll().trimmed());
        file.close();
        return QProcess::splitCommand(content);
    }

    qWarning().noquote()
        << "[arguments] Unable to read the selected file; using built-in defaults.";
    return QStringList() << "-n" << "uxplay-windows" << "-nh";
}

void MainWindow::setupUI() {
    setWindowTitle("uxplay-windows");
    setWindowIcon(QApplication::windowIcon());
    setMinimumSize(1060, 740);
    resize(1220, 820);

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("appRoot"));
    setCentralWidget(central);

    auto *root = new QHBoxLayout(central);
    root->setContentsMargins(22, 22, 22, 22);
    root->setSpacing(22);

    // Sidebar
    auto *sidebar = new QFrame(central);
    sidebar->setObjectName(QStringLiteral("sidebar"));
    sidebar->setFixedWidth(214);
    Theme::addShadow(sidebar, QStringLiteral("card"));

    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(18, 26, 18, 22);
    sideLayout->setSpacing(6);

    auto *brandTitle = new QLabel(QStringLiteral("UxPlay"), sidebar);
    brandTitle->setObjectName(QStringLiteral("brandTitle"));
    sideLayout->addWidget(brandTitle);

    auto *brandTag = new QLabel(QStringLiteral("WINDOWS DASHBOARD"), sidebar);
    brandTag->setObjectName(QStringLiteral("brandTag"));
    sideLayout->addWidget(brandTag);

    auto *brandSubtitle = new QLabel(QStringLiteral("AirPlay receiver and Spotify player"), sidebar);
    brandSubtitle->setObjectName(QStringLiteral("brandSubtitle"));
    brandSubtitle->setWordWrap(true);
    sideLayout->addWidget(brandSubtitle);
    sideLayout->addSpacing(22);

    m_dashboardNav = new NeuButton(QStringLiteral("Dashboard"), NeuIcon::Dashboard,
                                   NeuButton::Kind::Nav, sidebar);
    m_dashboardNav->setCheckable(true);
    m_dashboardNav->setFixedHeight(46);
    m_dashboardNav->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_dashboardNav->setToolTip(QStringLiteral("Now playing, album browser, and search"));
    sideLayout->addWidget(m_dashboardNav);
    sideLayout->addSpacing(2);

    m_settingsNav = new NeuButton(QStringLiteral("Settings"), NeuIcon::Settings,
                                  NeuButton::Kind::Nav, sidebar);
    m_settingsNav->setCheckable(true);
    m_settingsNav->setFixedHeight(46);
    m_settingsNav->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_settingsNav->setToolTip(QStringLiteral("Appearance, speakers, Spotify, and receiver"));
    sideLayout->addWidget(m_settingsNav);
    sideLayout->addSpacing(22);

    auto *receiverOverline = new QLabel(QStringLiteral("AIRPLAY RECEIVER"), sidebar);
    receiverOverline->setObjectName(QStringLiteral("overline"));
    sideLayout->addWidget(receiverOverline);

    m_sidebarStatus = new QLabel(QStringLiteral("UxPlay server stopped"), sidebar);
    m_sidebarStatus->setObjectName(QStringLiteral("sidebarStatus"));
    m_sidebarStatus->setProperty("active", false);
    m_sidebarStatus->setWordWrap(true);
    sideLayout->addWidget(m_sidebarStatus);

    sideLayout->addStretch(1);

    auto *trayHint = new QLabel(QStringLiteral("Click the tray icon to hide or show this window."), sidebar);
    trayHint->setObjectName(QStringLiteral("smallMutedLabel"));
    trayHint->setWordWrap(true);
    sideLayout->addWidget(trayHint);
    sideLayout->addSpacing(4);

    m_versionLabel = new QLabel(
        QStringLiteral("Version %1").arg(UpdateChecker::currentVersion()), sidebar
    );
    m_versionLabel->setObjectName(QStringLiteral("versionLabel"));
    sideLayout->addWidget(m_versionLabel);

    // Main content
    auto *content = new QWidget(central);
    content->setObjectName(QStringLiteral("pageContent"));
    content->setAttribute(Qt::WA_TranslucentBackground, true);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(16);

    auto *header = new QHBoxLayout();
    header->setContentsMargins(4, 0, 4, 0);
    header->setSpacing(12);
    auto *titles = new QVBoxLayout();
    titles->setContentsMargins(0, 0, 0, 0);
    titles->setSpacing(3);
    m_pageTitle = new QLabel(QStringLiteral("Dashboard"), content);
    m_pageTitle->setObjectName(QStringLiteral("pageTitle"));
    m_pageSubtitle = new QLabel(QStringLiteral("Now playing, album browser, and Spotify search"), content);
    m_pageSubtitle->setObjectName(QStringLiteral("pageSubtitle"));
    titles->addWidget(m_pageTitle);
    titles->addWidget(m_pageSubtitle);
    header->addLayout(titles, 1);

    auto makePill = [content]() {
        auto *pill = new QLabel(content);
        pill->setObjectName(QStringLiteral("statusPill"));
        pill->setProperty("active", false);
        pill->setAlignment(Qt::AlignCenter);
        pill->setMinimumHeight(34);
        return pill;
    };
    m_airplayPill = makePill();
    m_spotifyPill = makePill();
    header->addWidget(m_airplayPill, 0, Qt::AlignVCenter);
    header->addWidget(m_spotifyPill, 0, Qt::AlignVCenter);
    contentLayout->addLayout(header);

    m_pages = new QStackedWidget(content);
    m_pages->setObjectName(QStringLiteral("pagesStack"));
    m_dashboardPage = new DashboardPage(m_pages);
    m_settingsPage = new SettingsPage(m_pages);
    m_pages->addWidget(m_dashboardPage);
    m_pages->addWidget(m_settingsPage);
    contentLayout->addWidget(m_pages, 1);

    root->addWidget(sidebar, 0);
    root->addWidget(content, 1);
}

void MainWindow::showPage(int index) {
    if (!m_pages) {
        return;
    }
    const int page = qBound(0, index, m_pages->count() - 1);
    m_pages->setCurrentIndex(page);
    if (m_dashboardNav) {
        m_dashboardNav->setChecked(page == kPageDashboard);
        m_dashboardNav->update();
    }
    if (m_settingsNav) {
        m_settingsNav->setChecked(page == kPageSettings);
        m_settingsNav->update();
    }
    if (m_pageTitle) {
        m_pageTitle->setText(page == kPageSettings ? QStringLiteral("Settings") : QStringLiteral("Dashboard"));
    }
    if (m_pageSubtitle) {
        m_pageSubtitle->setText(
            page == kPageSettings
                ? QStringLiteral("Appearance, speakers, Spotify, and receiver controls")
                : QStringLiteral("Now playing, album browser, and Spotify search")
        );
    }
}

void MainWindow::wireSignals() {
    connect(m_dashboardNav, &QPushButton::clicked, this, [this]() { showPage(kPageDashboard); });
    connect(m_settingsNav, &QPushButton::clicked, this, [this]() { showPage(kPageSettings); });

    // Settings page
    if (m_settingsPage) {
        connect(m_settingsPage, &SettingsPage::lightModeToggled, this, &MainWindow::onLightModeToggled);
        connect(m_settingsPage, &SettingsPage::applyAudioRequested, this, &MainWindow::onApplyAudioRequested);
        connect(m_settingsPage, &SettingsPage::spotifyClientIdChanged, this, [this](const QString &id) {
            if (m_spotify) {
                m_spotify->setClientId(id);
            }
        });
        connect(m_settingsPage, &SettingsPage::connectSpotifyRequested, this, [this](const QString &id) {
            if (!m_spotify) {
                return;
            }
            m_spotify->setClientId(id);
            m_settingsPage->setSpotifyClientId(id);
            updateSpotifySettingsUi();
            m_spotify->startAuth();
        });
        connect(m_settingsPage, &SettingsPage::cancelSpotifyAuthRequested, this, [this]() {
            if (m_spotify) {
                m_spotify->cancelAuth();
            }
        });
        connect(m_settingsPage, &SettingsPage::signOutSpotifyRequested, this, [this]() {
            if (m_spotify) {
                m_spotify->signOut();
            }
        });
        connect(m_settingsPage, &SettingsPage::openSpotifyDashboardRequested, this, [this]() {
            showPage(kPageDashboard);
            if (m_dashboardPage) {
                m_dashboardPage->focusSearch();
            }
        });
        connect(m_settingsPage, &SettingsPage::bleToggled, this, &MainWindow::toggleBle);
        connect(m_settingsPage, &SettingsPage::autostartToggled, this, &MainWindow::toggleAutostart);
        connect(m_settingsPage, &SettingsPage::forceFullscreenToggled, this, &MainWindow::toggleForceFullscreen);
        connect(m_settingsPage, &SettingsPage::rendererChanged, this, &MainWindow::onRendererChanged);
        connect(m_settingsPage, &SettingsPage::editArgumentsRequested, this, &MainWindow::openSettingsFile);
        connect(m_settingsPage, &SettingsPage::listArgumentsRequested, this, &MainWindow::openListArgsFile);
        connect(m_settingsPage, &SettingsPage::openLogRequested, this, &MainWindow::openCurrentLog);
        connect(m_settingsPage, &SettingsPage::checkUpdatesRequested, this, &MainWindow::checkForUpdates);
        connect(m_settingsPage, &SettingsPage::licenseRequested, this, &MainWindow::showLicense);
        connect(m_settingsPage, &SettingsPage::restartRequested, this, &MainWindow::restartApplication);
    }

    // Dashboard
    if (m_dashboardPage) {
        connect(m_dashboardPage, &DashboardPage::albumReloadRequested, this, [this]() {
            if (!m_spotify || !m_spotifySignedIn || m_lastSpotifyAlbumId.isEmpty()) {
                return;
            }
            const QString albumId = m_lastSpotifyAlbumId;
            m_requestedAlbumId = albumId;
            m_loadedAlbumId.clear();
            m_loadedAlbumName.clear();
            m_loadedAlbumUri.clear();
            m_loadedAlbumTracks.clear();
            m_appliedCurrentUri.clear();
            if (m_dashboardPage) {
                m_dashboardPage->setAlbumLoading(m_requestedAlbumName);
            }
            m_spotify->fetchAlbum(albumId, m_requestedAlbumName);
        });
        connect(m_dashboardPage, &DashboardPage::playPauseRequested, this, [this]() {
            const DashboardPage::Source source = DashboardPage::Source(dashboardSource());
            if (source == DashboardPage::Source::Spotify && m_spotify) {
                m_spotify->togglePlayPause();
            } else if (source == DashboardPage::Source::AirPlay && m_airplay) {
                m_airplay->playPause();
            }
        });
        connect(m_dashboardPage, &DashboardPage::nextRequested, this, [this]() {
            const DashboardPage::Source source = DashboardPage::Source(dashboardSource());
            if (source == DashboardPage::Source::Spotify && m_spotify) {
                m_spotify->next();
            } else if (source == DashboardPage::Source::AirPlay && m_airplay) {
                m_airplay->next();
            }
        });
        connect(m_dashboardPage, &DashboardPage::previousRequested, this, [this]() {
            const DashboardPage::Source source = DashboardPage::Source(dashboardSource());
            if (source == DashboardPage::Source::Spotify && m_spotify) {
                m_spotify->previous();
            } else if (source == DashboardPage::Source::AirPlay && m_airplay) {
                m_airplay->previous();
            }
        });
        connect(m_dashboardPage, &DashboardPage::rewindRequested, this, [this]() {
            const DashboardPage::Source source = DashboardPage::Source(dashboardSource());
            if (source == DashboardPage::Source::Spotify && m_spotify) {
                m_spotify->rewind();
            } else if (source == DashboardPage::Source::AirPlay && m_airplay) {
                m_airplay->rewind();
            }
        });
        connect(m_dashboardPage, &DashboardPage::forwardRequested, this, [this]() {
            const DashboardPage::Source source = DashboardPage::Source(dashboardSource());
            if (source == DashboardPage::Source::Spotify && m_spotify) {
                m_spotify->forward();
            } else if (source == DashboardPage::Source::AirPlay && m_airplay) {
                m_airplay->forward();
            }
        });
        connect(m_dashboardPage, &DashboardPage::seekRequested, this, [this](int permille) {
            if (dashboardSource() != int(DashboardPage::Source::Spotify) || !m_spotify) {
                return;
            }
            if (!m_spotifyPlayback.canSeek || m_spotifyPlayback.durationMs <= 0) {
                return;
            }
            const qint64 target = (m_spotifyPlayback.durationMs * qBound(0, permille, 1000)) / 1000;
            m_spotify->seek(target);
        });
        connect(m_dashboardPage, &DashboardPage::volumeChangeRequested, this, [this](int percent) {
            const DashboardPage::Source source = DashboardPage::Source(dashboardSource());
            if (source == DashboardPage::Source::Spotify && m_spotify) {
                m_spotify->setVolume(percent);
            } else if (source == DashboardPage::Source::AirPlay && m_airplay) {
                m_airplay->setVolume(percent);
            }
        });
        connect(m_dashboardPage, &DashboardPage::searchRequested, this, [this](const QString &query) {
            if (m_spotify && m_spotifySignedIn) {
                m_spotify->search(query);
            }
        });
        connect(m_dashboardPage, &DashboardPage::trackActivated, this,
                [this](const QString &uri, bool fromAlbum) {
            if (!m_spotifySignedIn || !m_spotify) {
                m_dashboardPage->showNotice(QStringLiteral("Connect Spotify in Settings first."), false);
                return;
            }
            const QString context = fromAlbum ? albumContextUri() : QString();
            m_spotify->playTrack(uri, context);
            m_dashboardPage->showNotice(QStringLiteral("Starting song on Spotify..."), true);
        });
        connect(m_dashboardPage, &DashboardPage::connectSpotifyRequested, this, [this]() {
            showPage(kPageSettings);
            if (m_settingsPage) {
                m_settingsPage->focusSpotify();
            }
        });
    }

    // Artwork
    if (m_artwork) {
        connect(m_artwork, &ArtworkLoader::artworkReady, this,
                [this](const QString &key, const QImage &image) {
            if (key == m_artworkKey && m_dashboardPage) {
                m_dashboardPage->setCover(image);
            }
        });
        connect(m_artwork, &ArtworkLoader::artworkFailed, this, [this](const QString &key) {
            if (key == m_artworkKey && m_dashboardPage) {
                m_dashboardPage->setCover(QImage());
            }
        });
    }

    // Spotify
    if (m_spotify) {
        connect(m_spotify, &SpotifyClient::signedInChanged, this, [this](bool signedIn) {
            m_spotifySignedIn = signedIn;
            if (!signedIn) {
                m_requestedAlbumId.clear();
                m_requestedAlbumName.clear();
                m_loadedAlbumId.clear();
                m_loadedAlbumName.clear();
                m_loadedAlbumUri.clear();
                m_loadedAlbumTracks.clear();
                m_lastSpotifyAlbumId.clear();
                m_lastSpotifyTrackUri.clear();
                m_appliedCurrentUri.clear();
                if (m_dashboardPage) {
                    m_dashboardPage->clearAlbum();
                    m_dashboardPage->setSpotifyConnected(false);
                }
            } else if (m_dashboardPage) {
                m_dashboardPage->setSpotifyConnected(true);
            }
            updateSpotifySettingsUi();
            refreshDashboard();
        });
        connect(m_spotify, &SpotifyClient::authStatusChanged, this,
                [this](const QString &message, bool busy) {
            m_authStatusMessage = message;
            m_authStatusError = !busy
                && !message.contains(QStringLiteral("Connected"), Qt::CaseInsensitive)
                && !message.startsWith(QStringLiteral("Not connected"), Qt::CaseInsensitive)
                && !message.startsWith(QStringLiteral("Sign-in cancelled"), Qt::CaseInsensitive);
            updateSpotifySettingsUi();
        });
        connect(m_spotify, &SpotifyClient::playbackChanged, this,
                [this](const SpotifyPlayback &playback) {
            m_spotifyPlayback = playback;
            handleSpotifyAlbumState();
            refreshDashboard();
        });
        connect(m_spotify, &SpotifyClient::devicesChanged, this,
                [this](const QVector<SpotifyDevice> &devices) {
            m_spotifyDevices = devices;
            updateHeaderPills();
        });
        connect(m_spotify, &SpotifyClient::albumTracksReady, this,
                [this](const QString &albumId, const QString &albumName,
                       const QVector<MediaTrack> &tracks) {
            if (!m_spotifySignedIn || albumId != m_requestedAlbumId) {
                return;
            }
            m_loadedAlbumId = albumId;
            QString name = albumName.trimmed();
            if (name.isEmpty() && m_spotifyPlayback.track.albumId == albumId) {
                name = m_spotifyPlayback.track.album.trimmed();
            }
            if (name.isEmpty()) {
                name = QStringLiteral("Album");
            }
            m_loadedAlbumName = name;
            m_loadedAlbumTracks = tracks;
            m_loadedAlbumUri.clear();
            if (!tracks.isEmpty() && !tracks.first().albumUri.isEmpty()) {
                m_loadedAlbumUri = tracks.first().albumUri;
            } else {
                m_loadedAlbumUri = QStringLiteral("spotify:album:") + albumId;
            }
            const QString currentUri = (m_lastSpotifyAlbumId == albumId)
                ? m_lastSpotifyTrackUri : QString();
            m_appliedCurrentUri = currentUri;
            if (m_dashboardPage) {
                m_dashboardPage->setAlbum(m_loadedAlbumName, tracks, currentUri);
            }
        });
        connect(m_spotify, &SpotifyClient::albumFetchFailed, this,
                [this](const QString &albumId, const QString &message) {
            if (albumId != m_requestedAlbumId) {
                return;
            }
            m_loadedAlbumId.clear();
            m_loadedAlbumName.clear();
            m_loadedAlbumUri.clear();
            m_loadedAlbumTracks.clear();
            m_appliedCurrentUri.clear();
            if (m_dashboardPage) {
                m_dashboardPage->clearAlbum(message, true);
            }
        });
        connect(m_spotify, &SpotifyClient::searchResultsReady, this,
                [this](const QString &query, const QVector<MediaTrack> &tracks) {
            if (m_dashboardPage) {
                m_dashboardPage->setSearchResults(query, tracks);
            }
        });
        connect(m_spotify, &SpotifyClient::searchFailed, this,
                [this](const QString &query, const QString &message) {
            if (m_dashboardPage) {
                m_dashboardPage->setSearchFailed(query, message);
            }
        });
        connect(m_spotify, &SpotifyClient::actionFailed, this, [this](const QString &message) {
            if (m_dashboardPage) {
                m_dashboardPage->showNotice(message, false);
            }
        });
        connect(m_spotify, &SpotifyClient::actionSucceeded, this, [this](const QString &message) {
            if (m_dashboardPage && !message.trimmed().isEmpty()) {
                m_dashboardPage->showNotice(message, true);
            }
        });
    }

    // AirPlay monitor
    if (m_airplay) {
        connect(m_airplay, &AirPlayMonitor::stateChanged, this,
                [this](const AirPlayState &state) {
            const bool wasActive = m_airplayState.sessionActive;
            m_airplayState = state;
            if (state.sessionActive && !wasActive && m_dashboardPage) {
                m_dashboardPage->showNotice(
                    state.deviceName.isEmpty()
                        ? QStringLiteral("AirPlay device connected.")
                        : QStringLiteral("AirPlay connected: %1").arg(state.deviceName),
                    true
                );
            }
            refreshDashboard();
        });
        connect(m_airplay, &AirPlayMonitor::notice, this, [this](const QString &message) {
            if (m_dashboardPage) {
                m_dashboardPage->showNotice(message, false);
            }
        });
    }
}

void MainWindow::setupTray() {
    m_tray = new QSystemTrayIcon(this);
    QIcon trayIcon;
    QString icoPath = QApplication::applicationDirPath() + "/resources/icon.ico";
    trayIcon = QIcon(icoPath);
    if (trayIcon.isNull()) {
        trayIcon = QApplication::style()->standardIcon(QStyle::SP_MediaPlay);
    }
    m_tray->setIcon(trayIcon);
    m_tray->setToolTip("uxplay-windows");

    m_trayMenu = new QMenu(this);
    m_trayMenu->addAction("Open dashboard", this, [this]() {
        showPage(kPageDashboard);
        showNormal();
        raise();
        activateWindow();
    });
    m_trayMenu->addAction("Settings", this, [this]() {
        showPage(kPageSettings);
        showNormal();
        raise();
        activateWindow();
    });
    m_trayMenu->addSeparator();
    m_trayMenu->addAction("Open current log", this, &MainWindow::openCurrentLog);
    m_trayMenu->addAction("Check for updates", this, &MainWindow::checkForUpdates);
    m_trayMenu->addAction("Quit", this, &MainWindow::quit);
    m_trayMenu->addAction("Restart", this, &MainWindow::restartApplication);

    m_tray->setContextMenu(m_trayMenu);

    connect(m_tray, &QSystemTrayIcon::activated, this, &MainWindow::onTrayActivated);
    m_tray->show();
}

void MainWindow::onTrayActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason == QSystemTrayIcon::Trigger) {
        isVisible() ? hide() : showNormal();
    } else if (reason == QSystemTrayIcon::DoubleClick) {
        showNormal();
        raise();
        activateWindow();
    }
}

void MainWindow::toggleBle(bool checked) {
    QSettings settings;

    if (settings.value("ble_enabled").toBool() == checked) {
        return;
    }

    settings.setValue("ble_enabled", checked);

    if (m_tray) {
        m_tray->showMessage("uxplay-windows", "Please restart the uxplay-windows to apply changes.\n(Right-click the Tray Icon)",
                            QSystemTrayIcon::Information, 3000);
    }
}

void MainWindow::toggleForceFullscreen(bool checked) {
    QSettings settings;
    if (settings.value("force_fs_enabled").toBool() == checked) {
        return;
    }

    settings.setValue("force_fs_enabled", checked);
    if (m_tray) {
        m_tray->showMessage("uxplay-windows", "Please restart the uxplay-windows to apply changes.\n(Right-click the Tray Icon)",
                            QSystemTrayIcon::Information, 3000);
    }
}

void MainWindow::onRendererChanged(const QString &mode) {
    QSettings settings;
    QString saved = settings.value("renderer_mode", "auto").toString();
    if (saved == mode) {
        return;
    }

    settings.setValue("renderer_mode", mode);
    if (m_tray) {
        m_tray->showMessage("uxplay-windows", "Please restart the uxplay-windows to apply changes.\n(Right-click the Tray Icon)",
                            QSystemTrayIcon::Information, 3000);
    }
}

void MainWindow::onLightModeToggled(bool light) {
    QSettings settings;
    settings.setValue(QStringLiteral("theme"), light ? QStringLiteral("light") : QStringLiteral("dark"));
    Theme::apply(qApp, light ? ThemeMode::Light : ThemeMode::Dark);
    if (m_settingsPage) {
        m_settingsPage->setLightMode(light);
    }
}

void MainWindow::onApplyAudioRequested(const QString &windowsMode, const QString &uxplayMode) {
    applyAudioSettings(windowsMode, uxplayMode, true);
}

void MainWindow::refreshAudioDevices() {
    m_audioEnumerationError.clear();
    if (AudioDevices::isSupported()) {
        m_audioDevices = AudioDevices::outputDevices(&m_audioEnumerationError);
    } else {
        m_audioDevices.clear();
        m_audioEnumerationError = QStringLiteral("Audio output routing is available on Windows only.");
    }
    if (m_settingsPage) {
        m_settingsPage->setAudioDevices(m_audioDevices, m_windowsAudioMode, m_uxplayAudioMode);
    }
}

void MainWindow::applyAudioSettings(const QString &windowsMode, const QString &uxplayMode,
                                    bool fromUser) {
    QString winMode = windowsMode.trimmed();
    if (winMode.isEmpty()) {
        winMode = QStringLiteral("auto");
    }
    QString uxMode = uxplayMode.trimmed();
    if (uxMode.isEmpty()) {
        uxMode = QStringLiteral("auto");
    }
    m_windowsAudioMode = winMode;
    m_uxplayAudioMode = uxMode;

    QSettings settings;
    settings.setValue(QStringLiteral("audio/windows_mode"), winMode);
    settings.setValue(QStringLiteral("audio/uxplay_mode"), uxMode);

    refreshAudioDevices();

    QStringList notes;
    QStringList errors;

    if (!AudioDevices::isSupported()) {
        errors << QStringLiteral("Speaker routing needs Windows audio.");
    } else if (m_audioDevices.isEmpty() && !m_audioEnumerationError.isEmpty()) {
        errors << m_audioEnumerationError;
    }

    // Windows default output
    bool windowsChanged = false;
    if (AudioDevices::isSupported()) {
        if (winMode == QLatin1String("none")) {
            notes << QStringLiteral("Windows default output was left unchanged.");
        } else {
            QString targetId;
            if (winMode == QLatin1String("auto")) {
                targetId = AudioDevices::pickHeadphonesDevice(m_audioDevices);
                if (targetId.isEmpty()) {
                    notes << QStringLiteral("No headphones or headset were found, so the Windows default was not changed.");
                }
            } else {
                targetId = winMode;
                if (deviceNameForId(m_audioDevices, targetId).isEmpty()) {
                    errors << QStringLiteral("The selected Windows output device is not connected.");
                    targetId.clear();
                }
            }
            if (!targetId.isEmpty()) {
                const QString targetName = deviceNameForId(m_audioDevices, targetId);
                if (deviceIsDefault(m_audioDevices, targetId)) {
                    notes << QStringLiteral("Windows default output is %1.").arg(targetName);
                } else {
                    QString error;
                    if (AudioDevices::setDefaultOutputDevice(targetId, &error)) {
                        windowsChanged = true;
                        notes << QStringLiteral("Windows default output set to %1.").arg(targetName);
                    } else {
                        errors << QStringLiteral("Windows default output: %1").arg(error);
                    }
                }
            }
        }
    }

    // UxPlay stream output
    QString newSinkArg;
    bool uxplayOk = true;
    if (uxMode == QLatin1String("default")) {
        newSinkArg.clear();
        notes << QStringLiteral("UxPlay uses the default playback output.");
    } else if (uxMode == QLatin1String("auto")) {
        const QString id = AudioDevices::pickMonitorSpeakerDevice(m_audioDevices);
        if (id.isEmpty()) {
            newSinkArg.clear();
            notes << QStringLiteral("No Monitor Speaker was found, so UxPlay uses the default playback output.");
        } else {
            newSinkArg = AudioDevices::uxplaySinkArgument(id);
            if (newSinkArg.isEmpty()) {
                uxplayOk = false;
                errors << QStringLiteral("Could not build the UxPlay output for the Monitor Speaker.");
            } else {
                notes << QStringLiteral("UxPlay stream output set to %1.").arg(deviceNameForId(m_audioDevices, id));
            }
        }
    } else {
        const QString name = deviceNameForId(m_audioDevices, uxMode);
        if (name.isEmpty()) {
            uxplayOk = false;
            errors << QStringLiteral("The selected UxPlay output device is not connected.");
        } else {
            newSinkArg = AudioDevices::uxplaySinkArgument(uxMode);
            if (newSinkArg.isEmpty()) {
                uxplayOk = false;
                errors << QStringLiteral("Could not build the UxPlay output for the selected device.");
            } else {
                notes << QStringLiteral("UxPlay stream output set to %1.").arg(name);
            }
        }
    }

    if (uxplayOk && newSinkArg != m_activeUxplaySink) {
        m_activeUxplaySink = newSinkArg;
        if (m_worker) {
            stopServer();
            startServer();
            if (fromUser) {
                notes << QStringLiteral("UxPlay restarted to use the new output.");
            }
        }
    }

    if (windowsChanged) {
        refreshAudioDevices();
    }

    if (m_settingsPage) {
        if (!errors.isEmpty()) {
            QString message = errors.join(QLatin1Char(' '));
            if (!notes.isEmpty()) {
                message += QLatin1Char(' ') + notes.join(QLatin1Char(' '));
            }
            m_settingsPage->setAudioStatus(message, true);
        } else {
            m_settingsPage->setAudioStatus(notes.join(QLatin1Char(' ')), false);
        }
    }
}

void MainWindow::applyRendererAndFullscreenArgs(QStringList &args) {
    while (true) {
        int idx = args.indexOf("-fs");
        if (idx < 0) break;
        args.removeAt(idx);
    }
    QSettings settings;
    if (settings.value("force_fs_enabled", false).toBool()) {
        args << "-fs";
    }

    QString mode = settings.value("renderer_mode", "auto").toString();
    if (mode == "auto" || mode.isEmpty()) {
        return;
    }

    // An explicitly selected GUI renderer overrides any -vs option from the
    // arguments file. In Auto mode, keep the file's -vs option unchanged.
    for (int i = 0; i < args.size();) {
        if (args[i] == "-vs") {
            args.removeAt(i);
            if (i < args.size()) {
                args.removeAt(i);
            }
            continue;
        }
        ++i;
    }

    if (mode == "d3d11") {
        args << "-vs" << "d3d11videosink";
    } else if (mode == "d3d12") {
        args << "-vs" << "d3d12videosink";
    } else if (mode == "audio-only") {
        args << "-vs" << "0";
    }
}

void MainWindow::startServer() {
    if (m_worker && m_worker->isRunning()) return;

    QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(appData);
    QDir().mkpath(m_sessionDir);

    // Start every receiver session with fresh dashboard files so stale
    // metadata from a previous UxPlay run is never shown.
    if (!m_metadataPath.isEmpty()) QFile::remove(m_metadataPath);
    if (!m_coverPath.isEmpty()) QFile::remove(m_coverPath);
    if (!m_dacpPath.isEmpty()) QFile::remove(m_dacpPath);
    if (m_airplay) {
        m_airplay->resetSession();
    }

    QStringList args = getArgumentsFromFile();

    int bleIdx = args.indexOf("-ble");
    if (bleIdx != -1) {
        args.removeAt(bleIdx);
        if (bleIdx < args.size() && !args[bleIdx].startsWith("-")) {
            args.removeAt(bleIdx);
        }
    }

    applyRendererAndFullscreenArgs(args);

    // The dashboard owns the stream output and receiver metadata files.
    removeOptionWithValue(args, QStringLiteral("-as"), false);
    removeOptionWithValue(args, QStringLiteral("-md"), false);
    removeOptionWithValue(args, QStringLiteral("-ca"), false);
    removeOptionWithValue(args, QStringLiteral("-dacp"), true);
    if (!m_activeUxplaySink.isEmpty()) {
        args << "-as" << m_activeUxplaySink;
    }
    if (!m_metadataPath.isEmpty()) {
        args << "-md" << m_metadataPath;
    }
    if (!m_coverPath.isEmpty()) {
        args << "-ca" << m_coverPath;
    }
    if (!m_dacpPath.isEmpty()) {
        args << "-dacp" << m_dacpPath;
    }

    QSettings settings;
    const bool bleEnabled = settings.value("ble_enabled", true).toBool();
    if (bleEnabled) {
        QString bleFilePath = QDir::toNativeSeparators(appData + "/uxplay_status.ble");
        args << "-ble" << bleFilePath;
        startBluetoothBeacon(bleFilePath);
    } else {
        stopBluetoothBeacon();
    }

    qInfo().noquote() << "[uxplay] Arguments:" << args.join(QLatin1Char(' '));

    m_worker = new AirPlayWorker(this);
    m_worker->setArgs(args);

    connect(m_worker, &AirPlayWorker::started, this, &MainWindow::onAirplayStarted);
    connect(m_worker, &AirPlayWorker::stopped, this, &MainWindow::onAirplayStopped);
    connect(m_worker, &AirPlayWorker::errorOccurred, this, &MainWindow::onAirplayError);
    connect(m_worker, &AirPlayWorker::finished, m_worker.data(), &QObject::deleteLater);

    m_worker->start();
}

void MainWindow::stopServer() {
    stopBluetoothBeacon();
    if (m_worker) {
        m_worker->disconnect();
        if (m_worker->isRunning()) {
            // Stop the run loop before asking UxPlay to shut down, otherwise the
            // worker would call start_uxplay() again as soon as it returns.
            m_worker->requestInterruption();
            // DirectConnection: the worker object lives in the GUI thread, so a
            // queued call would not run while this wait blocks the event loop.
            QMetaObject::invokeMethod(m_worker.data(), &AirPlayWorker::stopAirplay, Qt::DirectConnection);
            if (!m_worker->wait(3000)) {
                m_worker->terminate();
                m_worker->wait(500);
            }
        }
        m_worker = nullptr;
    }
    m_running = false;
    if (m_airplay) {
        m_airplay->resetSession();
    }
    updateStatus();
}

void MainWindow::onAirplayStarted() {
    m_running = true;
    updateStatus();

    qInfo("AirPlay server started.");

#ifdef _WIN32
    // Only explicitly selected Direct3D sinks are known to support Alt+Enter.
    // Leave automatically selected GStreamer sink windows unchanged.
    QSettings settings;
    const QString renderer = settings.value("renderer_mode", "auto").toString();
    if (renderer == "auto" || renderer.isEmpty()) {
        return;
    }

    // Rename the video window when it pops up.
    QTimer *monitorTimer = new QTimer(this);
    connect(monitorTimer, &QTimer::timeout, this, [this, monitorTimer]() {
        if (!m_running) {
            monitorTimer->stop();
            monitorTimer->deleteLater();
            return;
        }

        RenameData info;
        info.pid = GetCurrentProcessId();
        info.newTitle = "AirPlay Video Stream (ALT+ENTER for Fullscreen)";

        EnumWindows(EnumWindowsProcRename, reinterpret_cast<LPARAM>(&info));
    });
    monitorTimer->start(5000);
#endif
}

void MainWindow::onAirplayStopped() {
    m_running = false;
    if (m_airplay) {
        m_airplay->resetSession();
    }
    updateStatus();

    if (!m_quitting) {
        qDebug() << "Session ended, restarting server to stay ready...";
        QTimer::singleShot(1000, this, &MainWindow::startServer);
    }
}

void MainWindow::onAirplayError(const QString &message) {
    qCritical().noquote() << message;
    if (m_tray) {
        m_tray->showMessage("uxplay-windows", message, QSystemTrayIcon::Warning, 3000);
    }
}

void MainWindow::toggleAutostart(bool checked) {
    setAutostart(checked);
    updateStatus();
}

bool MainWindow::isAutostartEnabled() const {
#ifdef _WIN32
    QSettings reg("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    return reg.contains("uxplay-windows");
#else
    return false;
#endif
}

void MainWindow::setAutostart(bool enabled) {
#ifdef _WIN32
    QSettings reg("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (enabled) {
        QString path = QDir::toNativeSeparators(QApplication::applicationFilePath());
        reg.setValue("uxplay-windows", "\"" + path + "\"");
    } else {
        reg.remove("uxplay-windows");
    }
#else
    Q_UNUSED(enabled);
#endif
}

void MainWindow::startBluetoothBeacon(const QString &path) {
    if (m_beacon && m_beacon->state() != QProcess::NotRunning)
        return;

    QString exe = QApplication::applicationDirPath() + "/uxplay-bluetooth-beacon.exe";
    if (!QFile::exists(exe)) {
        qDebug() << "uxplay-bluetooth-beacon.exe not found";
        return;
    }

    m_beacon = new QProcess(this);
    m_beaconOutput.clear();
    m_beacon->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_beacon, &QProcess::readyRead, this, [this]() {
        forwardBluetoothOutput();
    });
    connect(m_beacon, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        forwardBluetoothOutput(true);
    });
    connect(m_beacon, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        qWarning().noquote() << "Bluetooth beacon:" << m_beacon->errorString();
    });

    // Pass the explicit path to the beacon file
    m_beacon->start(exe, {"--path", path});
    qDebug() << "Beacon process started watching:" << path;
}

void MainWindow::forwardBluetoothOutput(bool finished) {
    // Reads can split lines or UTF-8 characters. Reassemble each line before
    // writing so diagnostics from another source cannot land inside it.
    m_beaconOutput += m_beacon->readAll();
#ifdef _WIN32
    qsizetype newline;
    while ((newline = m_beaconOutput.indexOf('\n')) >= 0) {
        _write(_fileno(stdout), m_beaconOutput.constData(), unsigned(newline + 1));
        m_beaconOutput.remove(0, newline + 1);
    }
    if (finished && !m_beaconOutput.isEmpty()) {
        m_beaconOutput += '\n';
        _write(_fileno(stdout), m_beaconOutput.constData(), unsigned(m_beaconOutput.size()));
        m_beaconOutput.clear();
    }
#else
    Q_UNUSED(finished);
    m_beaconOutput.clear();
#endif
}

void MainWindow::stopBluetoothBeacon() {
    if (!m_beacon) return;

    qDebug() << "Stopping beacon process";
    if (m_beacon->state() != QProcess::NotRunning) {
        m_beacon->terminate();
        if (!m_beacon->waitForFinished(500)) {
            qDebug() << "Beacon didn't terminate, killing";
            m_beacon->kill();
            m_beacon->waitForFinished(100);
        }
    }

    delete m_beacon;
    m_beacon = nullptr;
    qDebug() << "Beacon stopped and cleaned up";
}

void MainWindow::showLicense() {
    QString path = QApplication::applicationDirPath() + "/LICENSE.rtf";
    if (QFile::exists(path)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    } else qDebug() << "License file not found:" << path;
}

void MainWindow::openSettingsFile() {
    QString filePath = activeArgumentsPath();
    QDesktopServices::openUrl(QUrl::fromLocalFile(filePath));

    if (m_tray) {
        m_tray->showMessage("Settings", "Restart the app to apply new arguments.",
                            QSystemTrayIcon::Information, 3000);
    }
}

void MainWindow::openListArgsFile() {
    QString filePath = QApplication::applicationDirPath() + "/resources/uxplay_arguments_list.txt";
    QFile::setPermissions(filePath, QFile::ReadOwner | QFile::ReadGroup | QFile::ReadOther);
    QDesktopServices::openUrl(QUrl::fromLocalFile(filePath));
}

void MainWindow::openCurrentLog() {
    const QString path = qApp->property("sessionLogPath").toString();
    if (path.isEmpty()) {
        QMessageBox::warning(this, "Logging unavailable", "No session log is available.");
        return;
    }
    if (!m_logViewer) {
        m_logViewer = new LogViewer(path, this);
        m_logViewer->setAttribute(Qt::WA_DeleteOnClose);
    }
    m_logViewer->showNormal();
    m_logViewer->raise();
    m_logViewer->activateWindow();
}

void MainWindow::setupUpdateChecker() {
    m_updateChecker = new UpdateChecker(this);

    connect(m_updateChecker, &UpdateChecker::checkingStarted, this, [this]() {
        if (m_settingsPage) {
            m_settingsPage->setUpdateState(
                true,
                QStringLiteral("Checking for updates..."),
                QStringLiteral("Current version: %1").arg(UpdateChecker::currentVersion()),
                false
            );
        }
    });
    connect(m_updateChecker, &UpdateChecker::updateAvailable,
            this, &MainWindow::onUpdateAvailable);
    connect(m_updateChecker, &UpdateChecker::upToDate,
            this, &MainWindow::onUpdateUpToDate);
    connect(m_updateChecker, &UpdateChecker::checkFailed,
            this, &MainWindow::onUpdateCheckFailed);
}

void MainWindow::checkForUpdates() {
    if (m_updateChecker) {
        m_updateChecker->checkForUpdates(true);
    }
}

void MainWindow::handleUpdateAction() {
    if (!m_updateUrl.isEmpty()) {
        QDesktopServices::openUrl(QUrl(m_updateUrl));
        return;
    }
    checkForUpdates();
}

void MainWindow::refreshUpdateButton() {
    if (!m_settingsPage) {
        return;
    }

    if (!m_updateUrl.isEmpty()) {
        m_settingsPage->setUpdateState(
            false,
            QStringLiteral("Download update (v%1)").arg(m_updateVersion),
            QStringLiteral("Current version: %1. Available version: %2")
                .arg(UpdateChecker::currentVersion(), m_updateVersion),
            true
        );
    } else {
        m_settingsPage->setUpdateState(
            false,
            QStringLiteral("Check for updates"),
            QStringLiteral("Current version: %1").arg(UpdateChecker::currentVersion()),
            true
        );
    }
}

void MainWindow::showUpdatePrompt() {
    if (!isVisible()) {
        showNormal();
    }
    raise();
    activateWindow();
}

void MainWindow::onUpdateAvailable(const QString &version,
                                   const QString &releaseUrl,
                                   bool userInitiated) {
    m_updateUrl = releaseUrl;
    m_updateVersion = version;
    refreshUpdateButton();

    if (userInitiated) {
        showUpdatePrompt();
        QMessageBox box(this);
        box.setIcon(QMessageBox::Information);
        box.setWindowTitle("Update available");
        box.setText(
            QStringLiteral("uxplay-windows %1 is available.").arg(version)
        );
        box.setInformativeText(
            QStringLiteral("You are using version %1.\n\n"
                           "Open the release page to download the update?")
                .arg(UpdateChecker::currentVersion())
        );
        QPushButton *openButton = box.addButton(
            QStringLiteral("Open release page"), QMessageBox::AcceptRole
        );
        QPushButton *cancelButton = box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(openButton);
        box.setEscapeButton(cancelButton);
        box.exec();
        if (box.clickedButton() == openButton) {
            QDesktopServices::openUrl(QUrl(releaseUrl));
        }
        return;
    }

    if (m_tray) {
        m_tray->showMessage(
            "Update available",
            QStringLiteral("uxplay-windows %1 is available. You have version "
                           "%2. Click 'Download update' in the app window.")
                .arg(version, UpdateChecker::currentVersion()),
            QSystemTrayIcon::Information,
            8000
        );
    }
}

void MainWindow::onUpdateUpToDate(const QString &currentVersion,
                                  bool userInitiated) {
    m_updateUrl.clear();
    m_updateVersion.clear();
    refreshUpdateButton();
    if (m_settingsPage) {
        m_settingsPage->setUpdateState(
            false,
            QStringLiteral("Check for updates"),
            QStringLiteral("You are using the latest version (%1).").arg(currentVersion),
            true
        );
    }

    if (userInitiated) {
        showUpdatePrompt();
        QMessageBox::information(
            this,
            "No updates",
            QStringLiteral("You are using the latest version (%1).")
                .arg(currentVersion)
        );
    }
}

void MainWindow::onUpdateCheckFailed(const QString &message,
                                     bool userInitiated) {
    refreshUpdateButton();
    if (m_settingsPage && m_updateUrl.isEmpty()) {
        m_settingsPage->setUpdateState(
            false,
            QStringLiteral("Check for updates"),
            QStringLiteral("Last update check failed: %1").arg(message),
            true
        );
    }

    if (userInitiated) {
        showUpdatePrompt();
        QMessageBox::warning(
            this,
            "Update check failed",
            QStringLiteral("Could not check for updates.\n\n%1").arg(message)
        );
    }
}

void MainWindow::quit() {
    m_quitting = true;
    stopServer();
    QApplication::quit();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (!m_quitting) {
        hide();
        event->ignore();
    } else {
        event->accept();
    }
}

void MainWindow::updateStatus() {
    if (m_sidebarStatus) {
        m_sidebarStatus->setText(m_running ? QStringLiteral("UxPlay server running")
                                           : QStringLiteral("UxPlay server stopped"));
        m_sidebarStatus->setProperty("active", m_running);
        Theme::repolish(m_sidebarStatus);
    }
    if (m_settingsPage) {
        m_settingsPage->setReceiverStatus(m_running);
        m_settingsPage->setAutostartEnabled(isAutostartEnabled());
    }
}

int MainWindow::dashboardSource() const {
    const bool spotifyPlaying = m_spotifySignedIn
        && m_spotifyPlayback.hasPlayback && m_spotifyPlayback.isPlaying;
    if (spotifyPlaying) {
        return int(DashboardPage::Source::Spotify);
    }
    if (m_airplayState.sessionActive) {
        return int(DashboardPage::Source::AirPlay);
    }
    if (m_spotifySignedIn && m_spotifyPlayback.hasPlayback) {
        return int(DashboardPage::Source::Spotify);
    }
    return int(DashboardPage::Source::None);
}

void MainWindow::updateHeaderPills() {
    auto updatePill = [](QLabel *pill, const QString &text, bool active) {
        if (!pill) {
            return;
        }
        const bool changed = pill->text() != text
            || pill->property("active").toBool() != active
            || pill->property("fullText").toString() != text;
        if (!changed) {
            return;
        }
        pill->setProperty("active", active);
        pill->setProperty("fullText", text);
        pill->setText(pill->fontMetrics().elidedText(text, Qt::ElideRight, 200));
        pill->setToolTip(text);
        Theme::repolish(pill);
    };

    QString airPlayText = QStringLiteral("AirPlay · Waiting");
    bool airPlayActive = false;
    if (m_airplayState.sessionActive) {
        airPlayActive = true;
        airPlayText = m_airplayState.deviceName.trimmed().isEmpty()
            ? QStringLiteral("AirPlay · Connected")
            : QStringLiteral("AirPlay · %1").arg(m_airplayState.deviceName.trimmed());
    }
    updatePill(m_airplayPill, airPlayText, airPlayActive);

    QString spotifyText = QStringLiteral("Spotify · Not connected");
    bool spotifyActive = false;
    if (m_spotifySignedIn) {
        spotifyActive = true;
        QString deviceName = m_spotifyPlayback.deviceName.trimmed();
        if (deviceName.isEmpty()) {
            for (const SpotifyDevice &device : m_spotifyDevices) {
                if (device.isActive && !device.name.isEmpty()) {
                    deviceName = device.name;
                    break;
                }
            }
        }
        spotifyText = deviceName.isEmpty()
            ? QStringLiteral("Spotify · Connected")
            : QStringLiteral("Spotify · %1").arg(deviceName);
    }
    updatePill(m_spotifyPill, spotifyText, spotifyActive);
}

void MainWindow::refreshDashboard() {
    if (!m_dashboardPage) {
        return;
    }

    const DashboardPage::Source source = DashboardPage::Source(dashboardSource());
    m_dashboardPage->setSource(source);
    m_dashboardPage->setSpotifyConnected(m_spotifySignedIn);

    auto requestCover = [this](const QString &key, const QString &localPath,
                               const QString &imageUrl, const QString &title,
                               const QString &artist) {
        if (key == m_artworkKey) {
            return;
        }
        m_artworkKey = key;
        m_dashboardPage->setCover(QImage());
        if (!key.isEmpty() && m_artwork) {
            m_artwork->requestArtwork(key, localPath, imageUrl, title, artist);
        }
    };

    if (source == DashboardPage::Source::Spotify) {
        const SpotifyPlayback &playback = m_spotifyPlayback;
        const MediaTrack &track = playback.track;
        const QString title = track.title.trimmed().isEmpty()
            ? QStringLiteral("Unknown track") : track.title.trimmed();
        QStringList details;
        if (!track.artist.trimmed().isEmpty()) {
            details << track.artist.trimmed();
        }
        if (!track.album.trimmed().isEmpty()) {
            details << track.album.trimmed();
        }
        QString subtitle = details.join(QStringLiteral(" · "));
        if (subtitle.isEmpty()) {
            subtitle = playback.deviceName.trimmed().isEmpty()
                ? QStringLiteral("Spotify")
                : QStringLiteral("Playing on %1").arg(playback.deviceName.trimmed());
        }
        m_dashboardPage->setTrackText(title, subtitle, playback.hasPlayback);
        m_dashboardPage->setPlaying(playback.isPlaying);
        m_dashboardPage->setProgress(playback.progressMs, playback.durationMs,
                                     playback.hasPlayback,
                                     playback.canSeek && playback.durationMs > 0);
        const bool volumeAvailable = playback.hasVolume && playback.volumePercent >= 0;
        m_dashboardPage->setVolume(volumeAvailable ? playback.volumePercent : 0, volumeAvailable);
        const bool restricted = playback.deviceRestricted;
        const bool canSeek = playback.canSeek && playback.durationMs > 0;
        m_dashboardPage->setControlAvailability(
            playback.hasPlayback && !restricted,
            playback.hasPlayback && playback.canPrev,
            playback.hasPlayback && playback.canNext,
            canSeek,
            canSeek,
            volumeAvailable && !restricted
        );

        QString key;
        if (!track.coverUrl.trimmed().isEmpty()) {
            key = QStringLiteral("spotify:") + track.coverUrl.trimmed();
        } else if (!track.title.trimmed().isEmpty() || !track.artist.trimmed().isEmpty()) {
            key = QStringLiteral("track:") + track.title.trimmed()
                + QLatin1Char('|') + track.artist.trimmed();
        } else {
            key = QStringLiteral("spotify:current");
        }
        requestCover(key, QString(), track.coverUrl.trimmed(), track.title.trimmed(),
                     track.artist.trimmed());
    } else if (source == DashboardPage::Source::AirPlay) {
        const AirPlayState &state = m_airplayState;
        const bool hasTrack = state.hasTrack;
        const QString rawTitle = state.title.trimmed();
        const QString title = hasTrack
            ? (rawTitle.isEmpty() ? QStringLiteral("AirPlay audio") : rawTitle)
            : QStringLiteral("AirPlay connected");
        QString subtitle;
        if (hasTrack) {
            QStringList details;
            if (!state.artist.trimmed().isEmpty()) {
                details << state.artist.trimmed();
            }
            if (!state.album.trimmed().isEmpty()) {
                details << state.album.trimmed();
            }
            subtitle = details.join(QStringLiteral(" · "));
            if (subtitle.isEmpty()) {
                subtitle = state.deviceName.trimmed().isEmpty()
                    ? QStringLiteral("AirPlay audio")
                    : state.deviceName.trimmed();
            }
        } else {
            subtitle = state.deviceName.trimmed().isEmpty()
                ? QStringLiteral("Ready for music from your device")
                : QStringLiteral("Connected: %1").arg(state.deviceName.trimmed());
        }
        m_dashboardPage->setTrackText(title, subtitle, hasTrack);
        m_dashboardPage->setPlaying(state.isPlaying);
        m_dashboardPage->setProgress(state.progressMs, state.durationMs,
                                     hasTrack && state.hasProgress, false);
        const bool volumeAvailable = state.volumeAvailable && state.volume >= 0;
        m_dashboardPage->setVolume(volumeAvailable ? state.volume : 0, volumeAvailable);
        const bool controls = state.controlsAvailable;
        m_dashboardPage->setControlAvailability(
            controls, controls, controls, controls, controls, state.volumeAvailable
        );

        QString key;
        QString localPath;
        if (hasTrack) {
            if (!rawTitle.isEmpty() || !state.artist.trimmed().isEmpty()
                || state.coverRevision > 0) {
                key = QStringLiteral("airplay:") + rawTitle + QLatin1Char('|')
                    + state.artist.trimmed() + QLatin1Char('|')
                    + QString::number(state.coverRevision);
                if (state.coverRevision > 0) {
                    localPath = state.coverPath;
                }
            } else {
                key = QStringLiteral("airplay:unknown");
            }
        } else {
            key = QStringLiteral("airplay:idle");
        }
        requestCover(key, localPath, QString(), rawTitle, state.artist.trimmed());
    } else {
        m_dashboardPage->setTrackText(
            QStringLiteral("Nothing playing"),
            m_spotifySignedIn
                ? QStringLiteral("Pick a song from the album browser or start Spotify on another device")
                : QStringLiteral("Connect Spotify in Settings or play music from AirPlay"),
            false
        );
        m_dashboardPage->setPlaying(false);
        m_dashboardPage->setProgress(0, 0, false, false);
        m_dashboardPage->setVolume(0, false);
        m_dashboardPage->setControlAvailability(false, false, false, false, false, false);
        requestCover(QString(), QString(), QString(), QString(), QString());
    }

    updateHeaderPills();
}

void MainWindow::handleSpotifyAlbumState() {
    if (!m_spotifySignedIn) {
        return;
    }
    const SpotifyPlayback &playback = m_spotifyPlayback;
    const bool hasTrackInfo = playback.hasPlayback
        && !playback.track.title.trimmed().isEmpty();
    const QString trackUri = hasTrackInfo ? playback.track.uri : QString();

    if (!hasTrackInfo) {
        // No active playback: keep the current album list so songs can still
        // be chosen directly from the dashboard.
        m_lastSpotifyTrackUri = trackUri;
        return;
    }

    if (playback.track.isEpisode) {
        if (m_lastSpotifyTrackUri != trackUri) {
            m_lastSpotifyTrackUri = trackUri;
            m_lastSpotifyAlbumId.clear();
            m_requestedAlbumId.clear();
            m_requestedAlbumName.clear();
            m_loadedAlbumId.clear();
            m_loadedAlbumName.clear();
            m_loadedAlbumUri.clear();
            m_loadedAlbumTracks.clear();
            m_appliedCurrentUri.clear();
            if (m_dashboardPage) {
                m_dashboardPage->clearAlbum(
                    QStringLiteral("Podcasts and episodes do not have an album track list.")
                );
            }
        }
        return;
    }

    const QString albumId = playback.track.albumId.trimmed();
    if (albumId.isEmpty()) {
        if (m_lastSpotifyTrackUri != trackUri) {
            m_lastSpotifyTrackUri = trackUri;
            m_lastSpotifyAlbumId.clear();
            m_requestedAlbumId.clear();
            m_requestedAlbumName.clear();
            m_loadedAlbumId.clear();
            m_loadedAlbumName.clear();
            m_loadedAlbumUri.clear();
            m_loadedAlbumTracks.clear();
            m_appliedCurrentUri.clear();
            if (m_dashboardPage) {
                m_dashboardPage->clearAlbum(
                    QStringLiteral("This track does not belong to an album.")
                );
            }
        }
        return;
    }

    m_lastSpotifyTrackUri = trackUri;
    if (albumId != m_requestedAlbumId) {
        m_requestedAlbumId = albumId;
        m_requestedAlbumName = playback.track.album;
        m_lastSpotifyAlbumId = albumId;
        m_loadedAlbumId.clear();
        m_loadedAlbumName.clear();
        m_loadedAlbumUri.clear();
        m_loadedAlbumTracks.clear();
        m_appliedCurrentUri.clear();
        if (m_dashboardPage) {
            m_dashboardPage->setAlbumLoading(playback.track.album);
        }
        if (m_spotify) {
            m_spotify->fetchAlbum(albumId, playback.track.album);
        }
    } else if (m_loadedAlbumId == albumId) {
        if (m_appliedCurrentUri != trackUri) {
            m_appliedCurrentUri = trackUri;
            if (m_dashboardPage) {
                m_dashboardPage->setAlbum(m_loadedAlbumName, m_loadedAlbumTracks, trackUri);
            }
        }
    }
}

QString MainWindow::albumContextUri() const {
    if (m_loadedAlbumId.isEmpty() || m_loadedAlbumId != m_requestedAlbumId) {
        return {};
    }
    if (!m_loadedAlbumUri.isEmpty()) {
        return m_loadedAlbumUri;
    }
    return QStringLiteral("spotify:album:") + m_loadedAlbumId;
}

void MainWindow::updateSpotifySettingsUi() {
    if (!m_settingsPage || !m_spotify) {
        return;
    }
    const bool signedIn = m_spotify->isSignedIn();
    const bool busy = m_spotify->isAuthBusy() && !signedIn;
    QString message = m_authStatusMessage;
    if (message.trimmed().isEmpty()) {
        message = signedIn
            ? QStringLiteral("Connected to Spotify.")
            : (m_spotify->clientId().trimmed().isEmpty()
                   ? QStringLiteral("Not connected. Add your Spotify Client ID and connect.")
                   : QStringLiteral("Not connected. Select Connect Spotify."));
    }
    const bool error = !signedIn && !busy && m_authStatusError;
    m_settingsPage->setSpotifyState(signedIn, busy, message, error,
                                    m_spotify->isAwaitingBrowser());
}

bool MainWindow::isWindowsServicePresent(const std::wstring& serviceName) const {
#ifdef _WIN32
    SC_HANDLE hSCM = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!hSCM) return false;

    SC_HANDLE hSvc = OpenServiceW(hSCM, serviceName.c_str(), SERVICE_QUERY_STATUS);
    if (!hSvc) {
        DWORD err = GetLastError();
        CloseServiceHandle(hSCM);
        return err != ERROR_SERVICE_DOES_NOT_EXIST;
    }

    CloseServiceHandle(hSvc);
    CloseServiceHandle(hSCM);
    return true;
#else
    Q_UNUSED(serviceName);
    return false;
#endif
}

bool MainWindow::ensureBonjourServiceInstalled() {
    const std::wstring serviceName = L"Bonjour Service";

    if (isWindowsServicePresent(serviceName)) {
        return true;
    }

    int choice = QMessageBox::question(
        this,
        "Bonjour Service Not Installed",
        "Bonjour Service is not installed. Installing it is recommended for "
        "reliable AirPlay device discovery (mDNS).\n\n"
        "Do you want to install it now?",
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::Yes
    );

    if (choice != QMessageBox::Yes) {
        QMessageBox::warning(
            this,
            "Continuing Without Bonjour",
            "You can continue without Bonjour, but the following conditions "
            "must be met:\n\n"
            "1. Both devices must be connected to the same local network.\n"
            "2. Bluetooth must be enabled on both devices.\n"
            "3. Bluetooth Discovery must remain enabled in uxplay-windows.\n\n"
            "Without Bonjour, your devices may still be unable to find each other."
        );
        return true;
    }

    QMessageBox::information(
        this,
        "Installing Bonjour Service",
        "Starting installation of 'Bonjour Service'. Follow any UAC prompt."
    );

    int rc = mdns::MdnsResponder::install();

    // Re-check after install to be safe.
    if (rc == 0 && isWindowsServicePresent(serviceName)) {
        QMessageBox::information(
            this,
            "Installation Complete",
            "Bonjour Service installed successfully.\nThe application will restart."
        );
        restartApplication();
        return false; // do not start server in this instance
    }

    QMessageBox::critical(
        this,
        "Installation Failed",
        "Failed to install 'Bonjour Service'.\n\n"
        "The application will now exit."
    );
    return false;
}

void MainWindow::restartApplication() {
    m_quitting = true;
    stopServer();

    // Let main() release the single-instance pipe before starting the
    // replacement process. Starting it here would make it mistake this
    // still-running process for the instance it should activate.
    QTimer::singleShot(0, qApp, []() {
        QCoreApplication::exit(MainWindow::RestartExitCode);
    });
}
