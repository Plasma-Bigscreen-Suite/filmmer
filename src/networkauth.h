/*
 * SPDX-FileCopyrightText: 2026 Jan Claußen <jan.claussen10@web.de>
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef NETWORKAUTH_H
#define NETWORKAUTH_H

#include <QList>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace NetworkAuth
{
struct OriginCredentials {
    QUrl origin; // only its scheme, host and port count
    QString username;
    QString password;
};

// Thread-safe list of the sources' credentials, one entry per HTTP origin. Used by
// network access managers living on other threads (e.g. the QML image loader).
void setCredentials(const QList<OriginCredentials> &credentials);
QList<OriginCredentials> credentials();

// Answers HTTP Basic/Digest challenges from TVHeadend. Credentials can be
// overridden per reply with setReplyCredentials(), scoped to its original HTTP origin; otherwise
// those of the source with the reply's HTTP origin are used. Each reply gets exactly one attempt
// so wrong credentials fail fast instead of looping.
void install(const QNetworkAccessManager *networkManager);
void setReplyCredentials(QNetworkReply *reply, const QString &user, const QString &password);

// True when both addresses have the same scheme, host and effective port, the scope that
// credentials belong to.
bool sameOrigin(const QUrl &one, const QUrl &other);
}

#endif // NETWORKAUTH_H
