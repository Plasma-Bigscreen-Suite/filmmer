// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/sourceconfig.h"

#include <QTest>

class SourceConfigTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void roundTripsTvheadend()
    {
        ServerConfig server;
        server.host = QStringLiteral("tv.local");
        server.port = 9982;
        server.https = true;
        server.username = QStringLiteral("me");
        server.password = QStringLiteral("secret");

        const SourceConfig config = SourceConfig::fromServer(server);
        QCOMPARE(config.type, SourceConfig::Tvheadend);
        QCOMPARE(config.name, QStringLiteral("tv.local"));
        QCOMPARE(config.secret(QStringLiteral("password")), QStringLiteral("secret"));
        QVERIFY(!config.fields.contains(QStringLiteral("password")));
        QCOMPARE(config.serverConfig(), server);
        QVERIFY(config.isValid());
    }

    void roundTripsM3u()
    {
        ServerConfig server;
        server.backend = ServerConfig::Backend::M3u;
        server.playlistUrl = QStringLiteral("http://iptv.local/playlist.m3u");
        server.xmltvUrl = QStringLiteral("http://iptv.local/epg.xml");
        server.username = QStringLiteral("me");
        server.password = QStringLiteral("secret");

        const SourceConfig config = SourceConfig::fromServer(server);
        QCOMPARE(config.type, SourceConfig::M3u);
        QCOMPARE(config.name, QStringLiteral("M3U playlist"));
        QCOMPARE(config.secret(QStringLiteral("password")), QStringLiteral("secret"));
        QCOMPARE(config.serverConfig(), server);
        QVERIFY(config.isValid());
    }

    void noPasswordIsNoSecret()
    {
        ServerConfig server;
        server.host = QStringLiteral("tv.local");

        const SourceConfig config = SourceConfig::fromServer(server);
        QVERIFY(config.secrets.isEmpty());
        QCOMPARE(config.serverConfig(), server);
    }

    void namesServerWithoutHost()
    {
        // Not valid, but "Test connection" builds a source from whatever was entered.
        const SourceConfig config = SourceConfig::fromServer(ServerConfig());
        QCOMPARE(config.type, SourceConfig::Tvheadend);
        QCOMPARE(config.name, QStringLiteral("TVHeadend"));
        QVERIFY(!config.isValid());
    }

    void unknownTypeIsInvalid()
    {
        ServerConfig server;
        server.host = QStringLiteral("tv.local");

        SourceConfig config = SourceConfig::fromServer(server);
        QVERIFY(config.isValid());

        config.type = QStringLiteral("satellite");
        QVERIFY(!config.isValid());

        config.type.clear();
        QVERIFY(!config.isValid());
    }

    void invalidSettingsAreInvalid()
    {
        ServerConfig m3u;
        m3u.backend = ServerConfig::Backend::M3u;
        m3u.playlistUrl = QStringLiteral("not a url");
        QVERIFY(!SourceConfig::fromServer(m3u).isValid());
    }
};

QTEST_GUILESS_MAIN(SourceConfigTest)

#include "test_sourceconfig.moc"
