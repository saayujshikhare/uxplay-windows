#pragma once

#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class UpdateChecker : public QObject {
    Q_OBJECT

public:
    explicit UpdateChecker(QObject *parent = nullptr);
    ~UpdateChecker() override;

    static QString currentVersion();

    // Starts a GitHub release check. A silent check (userInitiated == false)
    // never shows a prompt by itself; the caller decides how to report it.
    void checkForUpdates(bool userInitiated = false);
    bool isChecking() const;

signals:
    void checkingStarted();
    void updateAvailable(const QString &version, const QString &releaseUrl,
                         bool userInitiated);
    void upToDate(const QString &currentVersion, bool userInitiated);
    void checkFailed(const QString &message, bool userInitiated);

private slots:
    void onReplyFinished();

private:
    void finishWithError(const QString &message, bool userInitiated);

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timeoutTimer = nullptr;
    bool m_userInitiated = false;
};
