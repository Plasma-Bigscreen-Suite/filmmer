/*
 * SPDX-FileCopyrightText: 2026 Jan Claußen <jan.claussen10@web.de>
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef NETWORKAUTH_H
#define NETWORKAUTH_H

#include "serverconfig.h"

class QNetworkAccessManager;
class QNetworkReply;

namespace NetworkAuth
{
// Thread-safe snapshot of the active server credentials. Used by network
// access managers living on other threads (e.g. the QML image loader).
void setActiveServer(const ServerConfig &config);
ServerConfig activeServer();

// Answers HTTP Basic/Digest challenges from TVHeadend. Credentials can be
// overridden per reply with setReplyCredentials(), scoped to its original HTTP origin; otherwise
// the active server credentials are used only for that server's HTTP origin. Each reply gets
// exactly one attempt so wrong credentials fail fast instead of looping.
void install(const QNetworkAccessManager *networkManager);
void setReplyCredentials(QNetworkReply *reply, const QString &user, const QString &password);

// True when both addresses have the same scheme, host and effective port, the scope that
// credentials belong to.
bool sameOrigin(const QUrl &one, const QUrl &other);
}

#endif // NETWORKAUTH_H
