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
QList<NetworkAuth::OriginCredentials> s_credentials;

constexpr const char *s_attempts = "tvhAuthAttempts";
constexpr const char *s_user = "tvhUser";
constexpr const char *s_password = "tvhPassword";
// Keeps explicit credentials bound to the origin that was originally requested.
constexpr const char *s_origin = "tvhCredentialOrigin";
}

bool NetworkAuth::sameOrigin(const QUrl &one, const QUrl &other)
{
    const auto port = [](const QUrl &url) {
        return url.port(url.scheme() == QLatin1String("https") ? 443 : 80);
    };

    return one.scheme() == other.scheme() && one.host() == other.host() && port(one) == port(other);
}

void NetworkAuth::setCredentials(const QList<OriginCredentials> &credentials)
{
    QMutexLocker const lock(&s_mutex);
    s_credentials = credentials;
}

QList<NetworkAuth::OriginCredentials> NetworkAuth::credentials()
{
    QMutexLocker const lock(&s_mutex);

    return s_credentials;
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
                         if (reply->property(s_user).isValid()) {
                             // Redirects must not carry credentials to another HTTP origin.
                             if (!sameOrigin(reply->url(), reply->property(s_origin).toUrl())) {
                                 return;
                             }

                             user = reply->property(s_user).toString();
                             password = reply->property(s_password).toString();
                         } else {
                             // Never leak credentials to an origin other than their source's.
                             for (const OriginCredentials &entry : credentials()) {
                                 if (sameOrigin(reply->url(), entry.origin)) {
                                     user = entry.username;
                                     password = entry.password;
                                     break;
                                 }
                             }
                         }

                         if (user.isEmpty()) {
                             return;
                         }

                         auth->setUser(user);
                         auth->setPassword(password);
                     });
}
