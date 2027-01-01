// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/sourceconfig.h"

#include "epgstore.h"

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

    void appliesValues()
    {
        SourceConfig config;
        config.type = SourceConfig::Stalker;
        config.apply({{QStringLiteral("name"), QStringLiteral(" Portal ")},
                      {QStringLiteral("portal"), QStringLiteral(" http://portal.local/c/ ")},
                      {QStringLiteral("mac"), QStringLiteral("00:1A:79:00:00:01")},
                      {QStringLiteral("stbModel"), QStringLiteral("MAG254")},
                      {QStringLiteral("enabled"), false}});

        QCOMPARE(config.name, QStringLiteral("Portal"));
        QCOMPARE(config.field(QStringLiteral("portal")), QStringLiteral("http://portal.local/c/"));
        // The MAC address is a secret, never a plain field.
        QCOMPARE(config.secret(QStringLiteral("mac")), QStringLiteral("00:1A:79:00:00:01"));
        QVERIFY(!config.fields.contains(QStringLiteral("mac")));
        QVERIFY(!config.enabled);
        QVERIFY(config.isValid());

        // An emptied secret is removed.
        config.apply({{QStringLiteral("mac"), QString()}});
        QVERIFY(!config.secrets.contains(QStringLiteral("mac")));
        QVERIFY(!config.isValid());
    }

    void noPasswordWithoutUser()
    {
        SourceConfig config;
        config.type = SourceConfig::Xtream;
        config.apply({{QStringLiteral("server"), QStringLiteral("http://panel.local:8080")},
                      {QStringLiteral("username"), QString()},
                      {QStringLiteral("password"), QStringLiteral("x")}});

        QVERIFY(config.secrets.isEmpty());
    }

    void shiftsOnlyTheConfiguredSource()
    {
        SourceConfig corrected;
        corrected.apply({{QStringLiteral("guideOffsetMinutes"), -330}});
        SourceConfig unchanged;
        EpgEvent event;
        event.id = 12;
        event.channel = QStringLiteral("410");
        event.start = 200000;
        event.stop = 203600;
        const QVector<EpgEvent> original{event};
        const auto shifted = corrected.adjustedGuide(original);
        QCOMPARE(shifted.first().start, 180200);
        QCOMPARE(shifted.first().stop, 183800);
        QCOMPARE(shifted.first().id, event.id);
        QCOMPARE(shifted.first().channel, event.channel);
        QCOMPARE(original.first().start, 200000);
        QCOMPARE(unchanged.adjustedGuide(original).first().start, 200000);
        // Rebuilding the displayed guide from cached provider events never compounds the shift.
        QCOMPARE(corrected.adjustedGuide(original).first().start, shifted.first().start);
        QCOMPARE(corrected.providerTime(shifted.first().start), event.start);
    }

    void boundsOffsetsAndFetchesTheInverseWindow()
    {
        SourceConfig config;
        QCOMPARE(config.guideOffsetMinutes(), 0);
        config.apply({{QStringLiteral("guideOffsetMinutes"), 90}});
        QCOMPARE(config.providerTime(20000), 14600);
        config.apply({{QStringLiteral("guideOffsetMinutes"), 99999}});
        QCOMPARE(config.guideOffsetMinutes(), 1440);
        config.apply({{QStringLiteral("guideOffsetMinutes"), -99999}});
        QCOMPARE(config.guideOffsetMinutes(), -1440);
        config.apply({{QStringLiteral("guideOffsetMinutes"), QStringLiteral("invalid")}});
        QCOMPARE(config.guideOffsetMinutes(), 0);
    }

    void newIdsLookRight()
    {
        const QString id = SourceConfig::newId();
        QVERIFY(id.startsWith(QLatin1String("src-")));
        QCOMPARE(id.size(), 8);
    }
};

QTEST_GUILESS_MAIN(SourceConfigTest)

#include "test_sourceconfig.moc"
