#pragma once

#include "airplaymonitor.h"
#include "audiodevices.h"
#include "spotifyclient.h"

#include <string>

#include <QLabel>
#include <QMainWindow>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QVector>

class QAction;
class QMenu;
class QProcess;
class QStackedWidget;
class AirPlayWorker;
class ArtworkLoader;
class DashboardPage;
class LogViewer;
class NeuButton;
class SettingsPage;
class UpdateChecker;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    static constexpr int RestartExitCode = 100;

    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);
    void toggleAutostart(bool checked);
    void showLicense();
    void openSettingsFile();
    void openListArgsFile();
    void openCurrentLog();
    void checkForUpdates();
    void handleUpdateAction();
    void onUpdateAvailable(const QString &version, const QString &releaseUrl,
                           bool userInitiated);
    void onUpdateUpToDate(const QString &currentVersion, bool userInitiated);
    void onUpdateCheckFailed(const QString &message, bool userInitiated);
    void quit();
    void onAirplayStarted();
    void onAirplayStopped();
    void onAirplayError(const QString &message);
    void toggleBle(bool checked);
    void toggleForceFullscreen(bool checked);
    void onRendererChanged(const QString &mode);
    void onLightModeToggled(bool light);
    void onApplyAudioRequested(const QString &windowsMode, const QString &uxplayMode);
    void restartApplication();

private:
    void initTheme();
    void createServices();
    void setupTray();
    void setupUI();
    void wireSignals();
    void setupUpdateChecker();
    void refreshUpdateButton();
    void showUpdatePrompt();
    void updateStatus();
    void startServer();
    void stopServer();
    void showPage(int index);
    void updateHeaderPills();
    void refreshDashboard();
    void refreshAudioDevices();
    void applyAudioSettings(const QString &windowsMode, const QString &uxplayMode,
                            bool fromUser);
    void handleSpotifyAlbumState();
    void updateSpotifySettingsUi();
    QString albumContextUri() const;
    int dashboardSource() const;

    void startBluetoothBeacon(const QString &path);
    void stopBluetoothBeacon();
    void forwardBluetoothOutput(bool finished = false);
    void applyRendererAndFullscreenArgs(QStringList &args);

    QProcess *m_beacon = nullptr;
    QByteArray m_beaconOutput;

    QStringList getArgumentsFromFile();
    void ensureSettingsFileExists();
    QString userArgumentsPath() const;
    QString machineArgumentsPath() const;
    QString activeArgumentsPath() const;
    QString expandEnvironmentVariables(const QString &content) const;
    bool ensureBonjourServiceInstalled();
    bool isWindowsServicePresent(const std::wstring &serviceName) const;

    bool isAutostartEnabled() const;
    void setAutostart(bool enabled);

    // Shell widgets
    QStackedWidget *m_pages = nullptr;
    NeuButton *m_dashboardNav = nullptr;
    NeuButton *m_settingsNav = nullptr;
    QLabel *m_pageTitle = nullptr;
    QLabel *m_pageSubtitle = nullptr;
    QLabel *m_airplayPill = nullptr;
    QLabel *m_spotifyPill = nullptr;
    QLabel *m_sidebarStatus = nullptr;
    QLabel *m_versionLabel = nullptr;

    DashboardPage *m_dashboardPage = nullptr;
    SettingsPage *m_settingsPage = nullptr;

    // Services and dashboard state
    ArtworkLoader *m_artwork = nullptr;
    SpotifyClient *m_spotify = nullptr;
    AirPlayMonitor *m_airplay = nullptr;

    QString m_sessionDir;
    QString m_metadataPath;
    QString m_coverPath;
    QString m_dacpPath;
    QString m_artworkKey;

    bool m_spotifySignedIn = false;
    SpotifyPlayback m_spotifyPlayback;
    QVector<SpotifyDevice> m_spotifyDevices;
    AirPlayState m_airplayState;

    QString m_authStatusMessage;
    bool m_authStatusError = false;

    QString m_requestedAlbumId;
    QString m_requestedAlbumName;
    QString m_loadedAlbumId;
    QString m_loadedAlbumName;
    QString m_loadedAlbumUri;
    QVector<MediaTrack> m_loadedAlbumTracks;
    QString m_lastSpotifyAlbumId;
    QString m_lastSpotifyTrackUri;
    QString m_appliedCurrentUri;

    QVector<AudioOutputDevice> m_audioDevices;
    QString m_audioEnumerationError;
    QString m_windowsAudioMode = QStringLiteral("auto");
    QString m_uxplayAudioMode = QStringLiteral("auto");
    QString m_activeUxplaySink;

    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;

    QPointer<AirPlayWorker> m_worker;
    QPointer<LogViewer> m_logViewer;
    UpdateChecker *m_updateChecker = nullptr;
    QString m_updateUrl;
    QString m_updateVersion;

    bool m_running = false;
    bool m_quitting = false;
};
