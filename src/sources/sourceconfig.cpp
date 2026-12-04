// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sourceconfig.h"

#include <QObject>
#include <QUrl>

bool SourceConfig::isValid() const
{
    if (type == Tvheadend || type == M3u) {
        return serverConfig().isValid();
    }

    return false;
}

ServerConfig SourceConfig::serverConfig() const
{
    ServerConfig server;
    server.backend = type == M3u ? ServerConfig::Backend::M3u : ServerConfig::Backend::Tvheadend;
    server.host = field(QStringLiteral("host"));
    server.port = fields.value(QStringLiteral("port"), 9981).toInt();
    server.https = fields.value(QStringLiteral("https")).toBool();
    server.username = field(QStringLiteral("username"));
    server.password = secret(QStringLiteral("password"));
    server.playlistUrl = field(QStringLiteral("playlistUrl"));
    server.xmltvUrl = field(QStringLiteral("xmltvUrl"));

    return server;
}

SourceConfig SourceConfig::fromServer(const ServerConfig &server)
{
    SourceConfig config;
    const bool m3u = server.backend == ServerConfig::Backend::M3u;
    config.type = m3u ? M3u : Tvheadend;

    if (m3u) {
        config.fields.insert(QStringLiteral("playlistUrl"), server.playlistUrl);
        config.fields.insert(QStringLiteral("xmltvUrl"), server.xmltvUrl);
    } else {
        config.fields.insert(QStringLiteral("host"), server.host);
        config.fields.insert(QStringLiteral("port"), server.port);
        config.fields.insert(QStringLiteral("https"), server.https);
    }

    config.fields.insert(QStringLiteral("username"), server.username);

    if (!server.password.isEmpty()) {
        config.secrets.insert(QStringLiteral("password"), server.password);
    }

    const QUrl base = server.baseUrl();
    config.name = m3u ? QObject::tr("M3U playlist") : base.host();

    if (config.name.isEmpty()) {
        config.name = QStringLiteral("TVHeadend");
    }

    return config;
}
