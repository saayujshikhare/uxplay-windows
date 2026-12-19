#include "updatechecker.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QVector>

#ifndef UXPLAY_WINDOWS_VERSION
#define UXPLAY_WINDOWS_VERSION "0.0.0"
#endif

namespace {
constexpr auto kLatestReleaseApi =
    "https://api.github.com/repos/leapbtw/uxplay-windows/releases/latest";
constexpr auto kReleasesPage =
    "https://github.com/leapbtw/uxplay-windows/releases";
constexpr int kRequestTimeoutMs = 15000;
constexpr int kMaxVersionParts = 8;
constexpr qlonglong kMaxVersionPart = 999999999LL;

// Compares only the numeric part of a release tag. Tags such as "v2.1.0",
// "2.1.0.1736" and "2.1.0-rc1" are accepted. Names without a leading number,
// such as "beta3", are rejected so they cannot be mistaken for an update.
QVector<int> parseVersion(const QString &text)
{
    QString value = text.trimmed();
    if (value.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) {
        value.remove(0, 1);
    }
    if (value.isEmpty()) {
        return {};
    }

    QVector<int> parts;
    int index = 0;
    while (index < value.size()) {
        const int start = index;
        while (index < value.size() && value.at(index).isDigit()) {
            ++index;
        }
        if (start == index || parts.size() >= kMaxVersionParts) {
            return {};
        }

        bool ok = false;
        const qlonglong number =
            value.mid(start, index - start).toLongLong(&ok);
        if (!ok || number > kMaxVersionPart) {
            return {};
        }
        parts.append(static_cast<int>(number));

        if (index >= value.size()) {
            break;
        }

        const QChar next = value.at(index);
        if (next == QLatin1Char('.')) {
            if (index + 1 >= value.size() || !value.at(index + 1).isDigit()) {
                return {};
            }
            ++index;
            continue;
        }
        if (next == QLatin1Char('-') || next == QLatin1Char('+') ||
            next == QLatin1Char('_') || next.isSpace()) {
            break;
        }
        return {};
    }

    return parts;
}

int compareParsedVersions(const QVector<int> &left, const QVector<int> &right)
{
    const int count = qMax(left.size(), right.size());
    for (int i = 0; i < count; ++i) {
        const int leftPart = i < left.size() ? left.at(i) : 0;
        const int rightPart = i < right.size() ? right.at(i) : 0;
        if (leftPart < rightPart) {
            return -1;
        }
        if (leftPart > rightPart) {
            return 1;
        }
    }
    return 0;
}

QString displayVersion(const QString &tag)
{
    if (tag.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) {
        return tag.mid(1);
    }
    return tag;
}

QString fallbackReleaseUrl(const QString &tag)
{
    const QString encodedTag = QString::fromLatin1(QUrl::toPercentEncoding(tag));
    if (encodedTag.isEmpty()) {
        return QString::fromLatin1(kReleasesPage);
    }
    return QStringLiteral("https://github.com/leapbtw/uxplay-windows/releases/tag/")
        + encodedTag;
}

QString trustedReleaseUrl(const QJsonObject &release, const QString &tag)
{
    const QUrl url(
        release.value(QStringLiteral("html_url")).toString().trimmed()
    );
    if (url.isValid()
        && url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0
        && url.host().compare(QStringLiteral("github.com"), Qt::CaseInsensitive) == 0
        && url.path().startsWith(
               QStringLiteral("/leapbtw/uxplay-windows/releases/"),
               Qt::CaseInsensitive)) {
        return url.toString();
    }
    return fallbackReleaseUrl(tag);
}
} // namespace

UpdateChecker::UpdateChecker(QObject *parent)
    : QObject(parent),
      m_network(new QNetworkAccessManager(this)),
      m_timeoutTimer(new QTimer(this))
{
    m_timeoutTimer->setSingleShot(true);
    m_timeoutTimer->setInterval(kRequestTimeoutMs);

    connect(m_timeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_reply) {
            return;
        }
        m_reply->setProperty("updateCheckTimedOut", true);
        m_reply->abort();
    });
}

UpdateChecker::~UpdateChecker()
{
    if (!m_reply) {
        return;
    }
    m_timeoutTimer->stop();
    disconnect(m_reply, &QNetworkReply::finished,
               this, &UpdateChecker::onReplyFinished);
    m_reply->abort();
    m_reply = nullptr;
}

QString UpdateChecker::currentVersion()
{
    return QString::fromLatin1(UXPLAY_WINDOWS_VERSION);
}

bool UpdateChecker::isChecking() const
{
    return m_reply != nullptr;
}

void UpdateChecker::checkForUpdates(bool userInitiated)
{
    if (m_reply) {
        // A manual request can arrive while the silent startup check is
        // running. Keep the active request and report its result as manual.
        if (userInitiated) {
            m_userInitiated = true;
            emit checkingStarted();
        }
        return;
    }

    m_userInitiated = userInitiated;
    emit checkingStarted();

    QNetworkRequest request{QUrl(QString::fromLatin1(kLatestReleaseApi))};
    request.setHeader(
        QNetworkRequest::UserAgentHeader,
        QStringLiteral("uxplay-windows/") + currentVersion()
    );
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute,
        QNetworkRequest::NoLessSafeRedirectPolicy
    );

    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::finished,
            this, &UpdateChecker::onReplyFinished);
    m_timeoutTimer->start();

    qInfo().noquote() << "[update] Checking for updates...";
}

void UpdateChecker::finishWithError(const QString &message, bool userInitiated)
{
    qWarning().noquote() << "[update] Check failed:" << message;
    emit checkFailed(message, userInitiated);
}

void UpdateChecker::onReplyFinished()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply || reply != m_reply) {
        if (reply) {
            reply->deleteLater();
        }
        return;
    }

    m_timeoutTimer->stop();

    const bool userInitiated = m_userInitiated;
    const bool timedOut =
        reply->property("updateCheckTimedOut").toBool();
    const QVariant statusAttribute =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int status =
        statusAttribute.isValid() ? statusAttribute.toInt() : 0;
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    const QByteArray payload = reply->readAll();

    m_reply = nullptr;
    reply->deleteLater();

    if (timedOut) {
        finishWithError(QStringLiteral("The update check timed out."),
                        userInitiated);
        return;
    }

    if (status != 0 && status != 200) {
        if (status == 404) {
            finishWithError(
                QStringLiteral("No published stable release was found."),
                userInitiated
            );
        } else if (status == 403 || status == 429) {
            finishWithError(
                QStringLiteral("GitHub refused the request or the rate limit "
                               "was reached (HTTP %1). Try again later.")
                    .arg(status),
                userInitiated
            );
        } else {
            finishWithError(
                QStringLiteral("GitHub returned HTTP %1.").arg(status),
                userInitiated
            );
        }
        return;
    }

    if (networkError != QNetworkReply::NoError) {
        finishWithError(
            networkErrorText.isEmpty()
                ? QStringLiteral("The network request failed.")
                : networkErrorText,
            userInitiated
        );
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError
        || !document.isObject()) {
        finishWithError(
            QStringLiteral("GitHub returned an invalid response."),
            userInitiated
        );
        return;
    }

    const QJsonObject release = document.object();
    if (release.value(QStringLiteral("draft")).toBool()
        || release.value(QStringLiteral("prerelease")).toBool()) {
        emit upToDate(currentVersion(), userInitiated);
        return;
    }

    const QString tag =
        release.value(QStringLiteral("tag_name")).toString().trimmed();
    const QVector<int> latest = parseVersion(tag);
    const QVector<int> installed = parseVersion(currentVersion());

    if (installed.isEmpty()) {
        finishWithError(
            QStringLiteral("The installed version cannot be compared with "
                           "release tags."),
            userInitiated
        );
        return;
    }

    if (latest.isEmpty()) {
        qWarning().noquote()
            << "[update] Ignoring release tag without a version number:" << tag;
        emit upToDate(currentVersion(), userInitiated);
        return;
    }

    if (compareParsedVersions(latest, installed) > 0) {
        const QString version = displayVersion(tag);
        const QString releaseUrl = trustedReleaseUrl(release, tag);
        qInfo().noquote()
            << "[update] Update available:" << version << releaseUrl;
        emit updateAvailable(version, releaseUrl, userInitiated);
        return;
    }

    qInfo().noquote()
        << "[update] Up to date. Installed:" << currentVersion()
        << "latest release:" << tag;
    emit upToDate(currentVersion(), userInitiated);
}
