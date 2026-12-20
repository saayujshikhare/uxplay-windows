#include "settingspage.h"
#include "neumorphic.h"
#include "theme.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

namespace {

const char *kRedirectUri = "http://127.0.0.1:8000/callback";

void setStatusLabel(QLabel *label, const QString &message, bool error)
{
    if (!label) {
        return;
    }
    if (message.trimmed().isEmpty()) {
        label->clear();
        label->hide();
        return;
    }
    label->setText(message);
    label->setProperty("info", !error);
    Theme::repolish(label);
    label->show();
}

QFrame *createCard(QWidget *parent, const QString &title, const QString &subtitle,
                   QVBoxLayout **layoutOut)
{
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("neumoCard"));
    Theme::addShadow(card, QStringLiteral("card"));

    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(14);

    auto *titleLabel = new QLabel(title, card);
    titleLabel->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(titleLabel);

    if (!subtitle.isEmpty()) {
        auto *subtitleLabel = new QLabel(subtitle, card);
        subtitleLabel->setObjectName(QStringLiteral("mutedLabel"));
        subtitleLabel->setWordWrap(true);
        layout->addWidget(subtitleLabel);
    }
    *layoutOut = layout;
    return card;
}

NeuButton *makeActionButton(const QString &text, QWidget *parent)
{
    auto *button = new NeuButton(text, NeuIcon::None, NeuButton::Kind::Raised, parent);
    button->setHorizontalPadding(16);
    button->setMinimumHeight(42);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return button;
}

} // namespace

SettingsPage::SettingsPage(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("settingsPage"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *content = new QWidget(m_scroll);
    content->setObjectName(QStringLiteral("pageContent"));
    content->setAttribute(Qt::WA_TranslucentBackground, true);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 10, 12);
    layout->setSpacing(20);
    layout->addWidget(buildAppearanceCard(content));
    layout->addWidget(buildSpeakersCard(content));
    layout->addWidget(buildSpotifyCard(content));
    layout->addWidget(buildReceiverCard(content));
    layout->addWidget(buildMaintenanceCard(content));
    layout->addStretch(1);

    m_scroll->setWidget(content);
    root->addWidget(m_scroll);
}

QString SettingsPage::redirectUri()
{
    return QString::fromLatin1(kRedirectUri);
}

QWidget *SettingsPage::buildToggleRow(QWidget *parent, const QString &title,
                                      const QString &description, ToggleSwitch **toggleOut)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 2, 0, 2);
    layout->setSpacing(16);

    auto *textColumn = new QVBoxLayout();
    textColumn->setContentsMargins(0, 0, 0, 0);
    textColumn->setSpacing(2);
    auto *titleLabel = new QLabel(title, row);
    titleLabel->setObjectName(QStringLiteral("trackRowTitle"));
    auto *descriptionLabel = new QLabel(description, row);
    descriptionLabel->setObjectName(QStringLiteral("mutedLabel"));
    descriptionLabel->setWordWrap(true);
    textColumn->addWidget(titleLabel);
    textColumn->addWidget(descriptionLabel);
    layout->addLayout(textColumn, 1);

    auto *toggle = new ToggleSwitch(row);
    toggle->setAccessibleName(title);
    layout->addWidget(toggle, 0, Qt::AlignVCenter);
    if (toggleOut) {
        *toggleOut = toggle;
    }
    return row;
}

QFrame *SettingsPage::buildAppearanceCard(QWidget *parent)
{
    QVBoxLayout *layout = nullptr;
    auto *card = createCard(
        parent,
        QStringLiteral("Appearance"),
        QStringLiteral("The dashboard uses a soft neumorphic style. Dark mode is the default."),
        &layout
    );
    layout->addWidget(buildToggleRow(
        card,
        QStringLiteral("Light mode"),
        QStringLiteral("Off uses the dark palette. On switches the whole app to the pale lavender light palette."),
        &m_lightToggle
    ));
    connect(m_lightToggle, &QAbstractButton::toggled, this, &SettingsPage::lightModeToggled);
    return card;
}

QFrame *SettingsPage::buildSpeakersCard(QWidget *parent)
{
    QVBoxLayout *layout = nullptr;
    auto *card = createCard(
        parent,
        QStringLiteral("Speakers"),
        QStringLiteral("Choose where Windows and the AirPlay receiver send sound. "
                       "Automatic uses headphones for Windows and a Monitor Speaker for UxPlay when those devices exist."),
        &layout
    );

    auto *columns = new QHBoxLayout();
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(18);

    auto *windowsColumn = new QVBoxLayout();
    windowsColumn->setSpacing(7);
    auto *windowsOverline = new QLabel(QStringLiteral("WINDOWS DEFAULT OUTPUT"), card);
    windowsOverline->setObjectName(QStringLiteral("overline"));
    m_windowsCombo = new QComboBox(card);
    m_windowsCombo->setAccessibleName(QStringLiteral("Windows default output"));
    m_windowsCombo->addItem(QStringLiteral("Automatic (Headphones)"), QStringLiteral("auto"));
    m_windowsCombo->addItem(QStringLiteral("Do not change Windows default"), QStringLiteral("none"));
    auto *windowsHint = new QLabel(
        QStringLiteral("Sets the Windows default playback device to your headphones or headset."),
        card
    );
    windowsHint->setObjectName(QStringLiteral("mutedLabel"));
    windowsHint->setWordWrap(true);
    windowsColumn->addWidget(windowsOverline);
    windowsColumn->addWidget(m_windowsCombo);
    windowsColumn->addWidget(windowsHint);
    columns->addLayout(windowsColumn, 1);

    auto *uxplayColumn = new QVBoxLayout();
    uxplayColumn->setSpacing(7);
    auto *uxplayOverline = new QLabel(QStringLiteral("UXPLAY STREAM OUTPUT"), card);
    uxplayOverline->setObjectName(QStringLiteral("overline"));
    m_uxplayCombo = new QComboBox(card);
    m_uxplayCombo->setAccessibleName(QStringLiteral("UxPlay stream output"));
    m_uxplayCombo->addItem(QStringLiteral("Automatic (Monitor Speaker)"), QStringLiteral("auto"));
    m_uxplayCombo->addItem(QStringLiteral("Default output"), QStringLiteral("default"));
    auto *uxplayHint = new QLabel(
        QStringLiteral("Routes the AirPlay audio stream through a dedicated output device."),
        card
    );
    uxplayHint->setObjectName(QStringLiteral("mutedLabel"));
    uxplayHint->setWordWrap(true);
    uxplayColumn->addWidget(uxplayOverline);
    uxplayColumn->addWidget(m_uxplayCombo);
    uxplayColumn->addWidget(uxplayHint);
    columns->addLayout(uxplayColumn, 1);
    layout->addLayout(columns);

    auto *applyRow = new QHBoxLayout();
    applyRow->setContentsMargins(0, 2, 0, 0);
    applyRow->setSpacing(14);
    m_audioStatus = new QLabel(card);
    m_audioStatus->setObjectName(QStringLiteral("notice"));
    m_audioStatus->setWordWrap(true);
    m_audioStatus->hide();
    applyRow->addWidget(m_audioStatus, 1);

    auto *applyBtn = new NeuButton(QStringLiteral("Apply speakers"), NeuIcon::Check,
                                   NeuButton::Kind::Accent, card);
    applyBtn->setHorizontalPadding(20);
    applyBtn->setMinimumHeight(42);
    applyRow->addWidget(applyBtn, 0, Qt::AlignRight | Qt::AlignVCenter);
    layout->addLayout(applyRow);

    connect(applyBtn, &QPushButton::clicked, this, [this]() {
        emit applyAudioRequested(m_windowsCombo->currentData().toString(),
                                 m_uxplayCombo->currentData().toString());
    });
    return card;
}

QFrame *SettingsPage::buildSpotifyCard(QWidget *parent)
{
    QVBoxLayout *layout = nullptr;
    auto *card = createCard(
        parent,
        QStringLiteral("Spotify"),
        QStringLiteral("Connect Spotify so you can search songs, open full albums, and control playback from the dashboard. "
                       "No client secret is stored; sign-in uses OAuth with PKCE."),
        &layout
    );
    m_spotifyCard = card;

    auto *idOverline = new QLabel(QStringLiteral("CLIENT ID"), card);
    idOverline->setObjectName(QStringLiteral("overline"));
    layout->addWidget(idOverline);

    m_clientIdEdit = new QLineEdit(card);
    m_clientIdEdit->setPlaceholderText(QStringLiteral("Paste your Spotify app Client ID"));
    m_clientIdEdit->setAccessibleName(QStringLiteral("Spotify Client ID"));
    m_clientIdEdit->setClearButtonEnabled(true);
    layout->addWidget(m_clientIdEdit);

    auto *buttonRow = new QHBoxLayout();
    buttonRow->setContentsMargins(0, 0, 0, 0);
    buttonRow->setSpacing(10);

    m_connectBtn = new NeuButton(QStringLiteral("Connect Spotify"), NeuIcon::Spotify,
                                 NeuButton::Kind::Accent, card);
    m_connectBtn->setHorizontalPadding(20);
    m_connectBtn->setMinimumHeight(42);
    buttonRow->addWidget(m_connectBtn);

    m_cancelBtn = new NeuButton(QStringLiteral("Cancel"), NeuIcon::None,
                                NeuButton::Kind::Raised, card);
    m_cancelBtn->setHorizontalPadding(18);
    m_cancelBtn->setMinimumHeight(42);
    buttonRow->addWidget(m_cancelBtn);

    m_signOutBtn = new NeuButton(QStringLiteral("Sign out"), NeuIcon::None,
                                 NeuButton::Kind::Raised, card);
    m_signOutBtn->setHorizontalPadding(18);
    m_signOutBtn->setMinimumHeight(42);
    buttonRow->addWidget(m_signOutBtn);

    auto *openDashboardBtn = new NeuButton(QStringLiteral("Open dashboard"), NeuIcon::Dashboard,
                                           NeuButton::Kind::Ghost, card);
    openDashboardBtn->setHorizontalPadding(16);
    openDashboardBtn->setMinimumHeight(42);
    buttonRow->addWidget(openDashboardBtn);
    buttonRow->addStretch(1);
    layout->addLayout(buttonRow);

    m_spotifyStatus = new QLabel(card);
    m_spotifyStatus->setObjectName(QStringLiteral("notice"));
    m_spotifyStatus->setWordWrap(true);
    m_spotifyStatus->hide();
    layout->addWidget(m_spotifyStatus);

    auto *hintCard = new QFrame(card);
    hintCard->setObjectName(QStringLiteral("spotifyHintCard"));
    auto *hintLayout = new QVBoxLayout(hintCard);
    hintLayout->setContentsMargins(16, 14, 16, 14);
    hintLayout->setSpacing(8);

    auto *redirectOverline = new QLabel(QStringLiteral("REDIRECT URI"), hintCard);
    redirectOverline->setObjectName(QStringLiteral("overline"));
    hintLayout->addWidget(redirectOverline);

    auto *redirectRow = new QHBoxLayout();
    redirectRow->setContentsMargins(0, 0, 0, 0);
    redirectRow->setSpacing(8);
    m_redirectEdit = new QLineEdit(redirectUri(), hintCard);
    m_redirectEdit->setReadOnly(true);
    m_redirectEdit->setAccessibleName(QStringLiteral("Spotify redirect URI"));
    m_redirectEdit->setCursorPosition(0);
    redirectRow->addWidget(m_redirectEdit, 1);

    m_copyRedirectBtn = new NeuButton(QStringLiteral("Copy"), NeuIcon::None,
                                      NeuButton::Kind::Ghost, hintCard);
    m_copyRedirectBtn->setHorizontalPadding(14);
    m_copyRedirectBtn->setMinimumHeight(40);
    redirectRow->addWidget(m_copyRedirectBtn);
    hintLayout->addLayout(redirectRow);

    auto *hintText = new QLabel(
        QStringLiteral("Add this exact Redirect URI in your Spotify app settings (Edit Settings > Redirect URIs), then save. "
                       "Spotify Premium is required to pause, skip, seek, or change volume. In development mode, the app owner "
                       "needs Spotify Premium, add your Spotify account under User Management, and expect a small user limit "
                       "and refresh tokens that expire after about 6 months. Your refresh token is stored in Windows settings on this PC."),
        hintCard
    );
    hintText->setObjectName(QStringLiteral("mutedLabel"));
    hintText->setWordWrap(true);
    hintLayout->addWidget(hintText);
    layout->addWidget(hintCard);

    connect(m_clientIdEdit, &QLineEdit::editingFinished, this, [this]() {
        const QString id = m_clientIdEdit->text().trimmed();
        if (!id.isEmpty()) {
            emit spotifyClientIdChanged(id);
        }
    });
    connect(m_connectBtn, &QPushButton::clicked, this, [this]() {
        const QString id = m_clientIdEdit->text().trimmed();
        if (id.isEmpty()) {
            setStatusLabel(m_spotifyStatus,
                           QStringLiteral("Enter your Spotify Client ID first."), true);
            m_clientIdEdit->setFocus(Qt::OtherFocusReason);
            return;
        }
        emit spotifyClientIdChanged(id);
        emit connectSpotifyRequested(id);
    });
    connect(m_cancelBtn, &QPushButton::clicked, this, &SettingsPage::cancelSpotifyAuthRequested);
    connect(m_signOutBtn, &QPushButton::clicked, this, &SettingsPage::signOutSpotifyRequested);
    connect(openDashboardBtn, &QPushButton::clicked, this, &SettingsPage::openSpotifyDashboardRequested);
    connect(m_copyRedirectBtn, &QPushButton::clicked, this, [this]() {
        if (QClipboard *clipboard = QApplication::clipboard()) {
            clipboard->setText(redirectUri());
        }
        m_copyRedirectBtn->setText(QStringLiteral("Copied"));
        m_copyRedirectBtn->update();
        QTimer::singleShot(1600, this, [this]() {
            if (m_copyRedirectBtn) {
                m_copyRedirectBtn->setText(QStringLiteral("Copy"));
                m_copyRedirectBtn->update();
            }
        });
    });

    setSpotifyState(false, false, QString(), false);
    return card;
}

QFrame *SettingsPage::buildReceiverCard(QWidget *parent)
{
    QVBoxLayout *layout = nullptr;
    auto *card = createCard(
        parent,
        QStringLiteral("AirPlay Receiver"),
        QStringLiteral("Receiver discovery and video options for the UxPlay engine."),
        &layout
    );

    auto *statusRow = new QHBoxLayout();
    statusRow->setContentsMargins(0, 0, 0, 0);
    auto *statusOverline = new QLabel(QStringLiteral("RECEIVER STATUS"), card);
    statusOverline->setObjectName(QStringLiteral("overline"));
    statusRow->addWidget(statusOverline);
    statusRow->addStretch();
    m_receiverStatus = new QLabel(QStringLiteral("Starting..."), card);
    m_receiverStatus->setObjectName(QStringLiteral("sidebarStatus"));
    m_receiverStatus->setProperty("active", false);
    statusRow->addWidget(m_receiverStatus);
    layout->addLayout(statusRow);

    layout->addWidget(buildToggleRow(
        card,
        QStringLiteral("Bluetooth discovery"),
        QStringLiteral("Advertise the receiver over Bluetooth when Bonjour is unavailable."),
        &m_bleToggle
    ));
    layout->addWidget(buildToggleRow(
        card,
        QStringLiteral("Open at login"),
        QStringLiteral("Start uxplay-windows automatically when you sign in to Windows."),
        &m_autostartToggle
    ));
    layout->addWidget(buildToggleRow(
        card,
        QStringLiteral("Force fullscreen video"),
        QStringLiteral("Open mirrored video in fullscreen. Select a video renderer first."),
        &m_fullscreenToggle
    ));

    auto *rendererOverline = new QLabel(QStringLiteral("VIDEO RENDERER"), card);
    rendererOverline->setObjectName(QStringLiteral("overline"));
    layout->addSpacing(4);
    layout->addWidget(rendererOverline);
    m_rendererCombo = new QComboBox(card);
    m_rendererCombo->setAccessibleName(QStringLiteral("Video renderer"));
    m_rendererCombo->addItem(QStringLiteral("Video Renderer (Auto)"), QStringLiteral("auto"));
    m_rendererCombo->addItem(QStringLiteral("D3D11"), QStringLiteral("d3d11"));
    m_rendererCombo->addItem(QStringLiteral("D3D12"), QStringLiteral("d3d12"));
    m_rendererCombo->addItem(QStringLiteral("Audio Only"), QStringLiteral("audio-only"));
    layout->addWidget(m_rendererCombo);

    auto *restartHint = new QLabel(
        QStringLiteral("Bluetooth discovery, fullscreen, and video renderer changes are stored now and take effect after a restart. "
                       "The app also shows a tray reminder."),
        card
    );
    restartHint->setObjectName(QStringLiteral("smallMutedLabel"));
    restartHint->setWordWrap(true);
    layout->addWidget(restartHint);

    connect(m_bleToggle, &QAbstractButton::toggled, this, &SettingsPage::bleToggled);
    connect(m_autostartToggle, &QAbstractButton::toggled, this, &SettingsPage::autostartToggled);
    connect(m_fullscreenToggle, &QAbstractButton::toggled, this, &SettingsPage::forceFullscreenToggled);
    connect(m_rendererCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        emit rendererChanged(m_rendererCombo->currentData().toString());
    });
    return card;
}

QFrame *SettingsPage::buildMaintenanceCard(QWidget *parent)
{
    QVBoxLayout *layout = nullptr;
    auto *card = createCard(
        parent,
        QStringLiteral("Maintenance"),
        QStringLiteral("Arguments, logs, updates, and license information."),
        &layout
    );

    auto *grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);

    auto *editArgsBtn = makeActionButton(QStringLiteral("Edit UxPlay arguments"), card);
    auto *listArgsBtn = makeActionButton(QStringLiteral("List UxPlay arguments"), card);
    auto *openLogBtn = makeActionButton(QStringLiteral("Open current log"), card);
    m_updateButton = makeActionButton(QStringLiteral("Check for updates"), card);
    auto *licenseBtn = makeActionButton(QStringLiteral("License information"), card);
    auto *restartBtn = makeActionButton(QStringLiteral("Restart app"), card);

    grid->addWidget(editArgsBtn, 0, 0);
    grid->addWidget(listArgsBtn, 0, 1);
    grid->addWidget(openLogBtn, 1, 0);
    grid->addWidget(m_updateButton, 1, 1);
    grid->addWidget(licenseBtn, 2, 0);
    grid->addWidget(restartBtn, 2, 1);
    layout->addLayout(grid);

    connect(editArgsBtn, &QPushButton::clicked, this, &SettingsPage::editArgumentsRequested);
    connect(listArgsBtn, &QPushButton::clicked, this, &SettingsPage::listArgumentsRequested);
    connect(openLogBtn, &QPushButton::clicked, this, &SettingsPage::openLogRequested);
    connect(m_updateButton, &QPushButton::clicked, this, &SettingsPage::checkUpdatesRequested);
    connect(licenseBtn, &QPushButton::clicked, this, &SettingsPage::licenseRequested);
    connect(restartBtn, &QPushButton::clicked, this, &SettingsPage::restartRequested);
    return card;
}

void SettingsPage::setLightMode(bool light)
{
    if (!m_lightToggle) {
        return;
    }
    const QSignalBlocker blocker(m_lightToggle);
    m_lightToggle->setChecked(light);
}

void SettingsPage::setAudioDevices(const QVector<AudioOutputDevice> &devices,
                                   const QString &windowsMode, const QString &uxplayMode)
{
    if (!m_windowsCombo || !m_uxplayCombo) {
        return;
    }
    const QString win = windowsMode.trimmed().isEmpty() ? QStringLiteral("auto") : windowsMode.trimmed();
    const QString ux = uxplayMode.trimmed().isEmpty() ? QStringLiteral("auto") : uxplayMode.trimmed();

    const QSignalBlocker winBlocker(m_windowsCombo);
    const QSignalBlocker uxBlocker(m_uxplayCombo);

    m_windowsCombo->clear();
    m_windowsCombo->addItem(QStringLiteral("Automatic (Headphones)"), QStringLiteral("auto"));
    m_windowsCombo->addItem(QStringLiteral("Do not change Windows default"), QStringLiteral("none"));
    for (const AudioOutputDevice &device : devices) {
        QString label = device.name;
        if (device.isHeadphones) {
            label += QStringLiteral(" (Headphones)");
        }
        if (device.isDefault) {
            label += QStringLiteral(" · current default");
        }
        m_windowsCombo->addItem(label, device.id);
    }
    int winIndex = m_windowsCombo->findData(win);
    if (winIndex < 0 && win != QLatin1String("auto") && win != QLatin1String("none")) {
        m_windowsCombo->addItem(QStringLiteral("Saved device (not connected)"), win);
        winIndex = m_windowsCombo->findData(win);
    }
    m_windowsCombo->setCurrentIndex(qMax(0, winIndex));

    m_uxplayCombo->clear();
    m_uxplayCombo->addItem(QStringLiteral("Automatic (Monitor Speaker)"), QStringLiteral("auto"));
    m_uxplayCombo->addItem(QStringLiteral("Default output"), QStringLiteral("default"));
    for (const AudioOutputDevice &device : devices) {
        QString label = device.name;
        if (device.isMonitorSpeaker) {
            label += QStringLiteral(" (Monitor Speaker)");
        }
        m_uxplayCombo->addItem(label, device.id);
    }
    int uxIndex = m_uxplayCombo->findData(ux);
    if (uxIndex < 0 && ux != QLatin1String("auto") && ux != QLatin1String("default")) {
        m_uxplayCombo->addItem(QStringLiteral("Saved device (not connected)"), ux);
        uxIndex = m_uxplayCombo->findData(ux);
    }
    m_uxplayCombo->setCurrentIndex(qMax(0, uxIndex));
}

void SettingsPage::setAudioStatus(const QString &message, bool error)
{
    setStatusLabel(m_audioStatus, message, error);
}

void SettingsPage::setSpotifyClientId(const QString &clientId)
{
    if (!m_clientIdEdit) {
        return;
    }
    if (m_clientIdEdit->text() != clientId) {
        m_clientIdEdit->setText(clientId);
    }
}

QString SettingsPage::spotifyClientId() const
{
    return m_clientIdEdit ? m_clientIdEdit->text().trimmed() : QString();
}

void SettingsPage::setSpotifyState(bool signedIn, bool busy, const QString &message,
                                   bool error, bool canCancel)
{
    if (!m_connectBtn) {
        return;
    }
    const bool authBusy = busy && !signedIn;
    m_connectBtn->setVisible(!signedIn);
    m_connectBtn->setEnabled(!authBusy);
    m_connectBtn->setText(authBusy ? QStringLiteral("Connecting...")
                                   : QStringLiteral("Connect Spotify"));
    m_connectBtn->update();
    m_cancelBtn->setVisible(authBusy && canCancel);
    m_signOutBtn->setVisible(signedIn);
    m_signOutBtn->setEnabled(signedIn);
    m_clientIdEdit->setEnabled(!signedIn && !authBusy);
    setStatusLabel(m_spotifyStatus, message, error);
}

void SettingsPage::setReceiverStatus(bool running)
{
    if (!m_receiverStatus) {
        return;
    }
    m_receiverStatus->setText(running ? QStringLiteral("UxPlay server running")
                                      : QStringLiteral("UxPlay server stopped"));
    m_receiverStatus->setProperty("active", running);
    Theme::repolish(m_receiverStatus);
}

void SettingsPage::setBleEnabled(bool enabled)
{
    if (!m_bleToggle) {
        return;
    }
    const QSignalBlocker blocker(m_bleToggle);
    m_bleToggle->setChecked(enabled);
}

void SettingsPage::setAutostartEnabled(bool enabled)
{
    if (!m_autostartToggle) {
        return;
    }
    const QSignalBlocker blocker(m_autostartToggle);
    m_autostartToggle->setChecked(enabled);
}

void SettingsPage::setForceFullscreenEnabled(bool enabled)
{
    if (!m_fullscreenToggle) {
        return;
    }
    const QSignalBlocker blocker(m_fullscreenToggle);
    m_fullscreenToggle->setChecked(enabled);
}

void SettingsPage::setRendererMode(const QString &mode)
{
    if (!m_rendererCombo) {
        return;
    }
    const QSignalBlocker blocker(m_rendererCombo);
    const int index = m_rendererCombo->findData(mode);
    if (index >= 0) {
        m_rendererCombo->setCurrentIndex(index);
    }
}

void SettingsPage::setUpdateState(bool checking, const QString &buttonText,
                                  const QString &tooltip, bool enabled)
{
    if (!m_updateButton) {
        return;
    }
    m_updateButton->setEnabled(enabled && !checking);
    m_updateButton->setText(buttonText);
    m_updateButton->setToolTip(tooltip);
    m_updateButton->update();
}

void SettingsPage::focusSpotify()
{
    if (m_scroll && m_spotifyCard) {
        m_scroll->ensureWidgetVisible(m_spotifyCard, 0, 24);
    }
    if (m_clientIdEdit && m_clientIdEdit->isEnabled()) {
        m_clientIdEdit->setFocus(Qt::OtherFocusReason);
        m_clientIdEdit->selectAll();
    }
}
