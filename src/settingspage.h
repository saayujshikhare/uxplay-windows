#pragma once

#include "audiodevices.h"

#include <QVector>
#include <QWidget>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class NeuButton;
class ToggleSwitch;

// Scrollable neumorphic settings page. All changes are reported through
// signals; MainWindow owns persistence and the receiver lifecycle.
class SettingsPage : public QWidget {
    Q_OBJECT

public:
    explicit SettingsPage(QWidget *parent = nullptr);

    void setLightMode(bool light);
    void setAudioDevices(const QVector<AudioOutputDevice> &devices,
                         const QString &windowsMode, const QString &uxplayMode);
    void setAudioStatus(const QString &message, bool error = false);

    void setSpotifyClientId(const QString &clientId);
    QString spotifyClientId() const;
    void setSpotifyState(bool signedIn, bool busy, const QString &message,
                         bool error = false, bool canCancel = true);

    void setReceiverStatus(bool running);
    void setBleEnabled(bool enabled);
    void setAutostartEnabled(bool enabled);
    void setForceFullscreenEnabled(bool enabled);
    void setRendererMode(const QString &mode);

    void setUpdateState(bool checking, const QString &buttonText,
                        const QString &tooltip, bool enabled);

    void focusSpotify();

    static QString redirectUri();

signals:
    void lightModeToggled(bool light);
    void applyAudioRequested(const QString &windowsMode, const QString &uxplayMode);
    void spotifyClientIdChanged(const QString &clientId);
    void connectSpotifyRequested(const QString &clientId);
    void cancelSpotifyAuthRequested();
    void signOutSpotifyRequested();
    void openSpotifyDashboardRequested();

    void bleToggled(bool enabled);
    void autostartToggled(bool enabled);
    void forceFullscreenToggled(bool enabled);
    void rendererChanged(const QString &mode);

    void editArgumentsRequested();
    void listArgumentsRequested();
    void openLogRequested();
    void checkUpdatesRequested();
    void licenseRequested();
    void restartRequested();

private:
    QFrame *buildAppearanceCard(QWidget *parent);
    QFrame *buildSpeakersCard(QWidget *parent);
    QFrame *buildSpotifyCard(QWidget *parent);
    QFrame *buildReceiverCard(QWidget *parent);
    QFrame *buildMaintenanceCard(QWidget *parent);
    QWidget *buildToggleRow(QWidget *parent, const QString &title,
                            const QString &description, ToggleSwitch **toggleOut);

    QScrollArea *m_scroll = nullptr;
    QFrame *m_spotifyCard = nullptr;

    ToggleSwitch *m_lightToggle = nullptr;
    ToggleSwitch *m_bleToggle = nullptr;
    ToggleSwitch *m_autostartToggle = nullptr;
    ToggleSwitch *m_fullscreenToggle = nullptr;

    QComboBox *m_windowsCombo = nullptr;
    QComboBox *m_uxplayCombo = nullptr;
    QLabel *m_audioStatus = nullptr;

    QLineEdit *m_clientIdEdit = nullptr;
    QLineEdit *m_redirectEdit = nullptr;
    QLabel *m_spotifyStatus = nullptr;
    NeuButton *m_connectBtn = nullptr;
    NeuButton *m_cancelBtn = nullptr;
    NeuButton *m_signOutBtn = nullptr;
    NeuButton *m_copyRedirectBtn = nullptr;

    QLabel *m_receiverStatus = nullptr;
    QComboBox *m_rendererCombo = nullptr;
    NeuButton *m_updateButton = nullptr;
};
