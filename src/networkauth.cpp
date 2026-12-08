// SPDX-FileCopyrightText: 2026 Jan Claußen <jan.claussen10@web.de>
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "networkauth.h"

#include <QAuthenticator>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>

namespace
{
QMutex s_mutex;
ServerConfig s_active;

constexpr const char *s_attempts = "tvhAuthAttempts";
constexpr const char *s_user = "tvhUser";
constexpr const char *s_password = "tvhPassword";
// Keeps explicit credentials bound to the origin that was originally requested.
constexpr const char *s_origin = "tvhCredentialOrigin";

// Credentials belong to one scheme, host and effective port.
bool sameOrigin(const QUrl &one, const QUrl &other)
{
    const auto port = [](const QUrl &url) {
        return url.port(url.scheme() == QLatin1String("https") ? 443 : 80);
    };

    return one.scheme() == other.scheme() && one.host() == other.host() && port(one) == port(other);
}
}

void NetworkAuth::setActiveServer(const ServerConfig &config)
{
    QMutexLocker const lock(&s_mutex);
    s_active = config;
}

ServerConfig NetworkAuth::activeServer()
{
    QMutexLocker const lock(&s_mutex);

    return s_active;
}

void NetworkAuth::setReplyCredentials(QNetworkReply *reply,
                                      const QString &user,
                                      const QString &password)
{
    reply->setProperty(s_user, user);
    reply->setProperty(s_password, password);
    reply->setProperty(s_origin, reply->url());
}

void NetworkAuth::install(const QNetworkAccessManager *networkManager)
{
    QObject::connect(networkManager,
                     &QNetworkAccessManager::authenticationRequired,
                     networkManager,
                     [](QNetworkReply *reply, QAuthenticator *auth) {
                         const int attempts = reply->property(s_attempts).toInt();
                         if (attempts > 0) {
                             return; // give up, the reply finishes with an authentication error
                         }

                         reply->setProperty(s_attempts, attempts + 1);

                         QString user;
                         QString password;
                         QUrl origin;
                         if (reply->property(s_user).isValid()) {
                             user = reply->property(s_user).toString();
                             password = reply->property(s_password).toString();
                             origin = reply->property(s_origin).toUrl();
                         } else {
                             const ServerConfig active = activeServer();
                             user = active.username;
                             password = active.password;
                             origin = active.baseUrl();
                         }

                         // Redirects must not carry credentials to another HTTP origin.
                         if (!sameOrigin(reply->url(), origin)) {
                             return;
                         }

                         if (user.isEmpty()) {
                             return;
                         }

                         auth->setUser(user);
                         auth->setPassword(password);
                     });
}
