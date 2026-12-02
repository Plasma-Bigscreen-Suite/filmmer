// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/m3usource.h"

#include "fakeserver.h"

#include <QDateTime>
#include <QSignalSpy>
#include <QTest>

namespace
{
SourceConfig playlistOn(const QString &playlistUrl, const QString &username = {})
{
    ServerConfig server;
    server.backend = ServerConfig::Backend::M3u;
    server.playlistUrl = playlistUrl;
    server.username = username;
    server.password = username.isEmpty() ? QString() : QStringLiteral("secret");

    return SourceConfig::fromServer(server);
}

Channel channel(const QString &uuid, const QString &stream)
{
    Channel channel;
    channel.uuid = uuid;
    channel.name = uuid;
    channel.stream = stream;

    return channel;
}

Source::StreamTarget targetOf(const QSignalSpy &ready)
{
    return ready.first().at(1).value<Source::StreamTarget>();
}

// An XMLTV time 'minutes' from now.
QByteArray xmltvTime(int minutes)
{
    return QDateTime::currentDateTimeUtc()
        .addSecs(minutes * 60LL)
        .toString(QStringLiteral("yyyyMMddhhmmss +0000"))
        .toLatin1();
}
}

class M3uSourceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The player can't answer a login challenge, so streams on the playlist's server
    // get its login and go through the relay.
    static void streamOnPlaylistHostGetsLogin()
    {
        M3uSource source(
            playlistOn(QStringLiteral("http://iptv.local/playlist.m3u"), QStringLiteral("me")));
        source.restoreChannels(
            {channel(QStringLiteral("one"), QStringLiteral("http://iptv.local/live/1.ts"))});
        QSignalSpy ready(&source, &Source::streamReady);

        source.requestStream(QStringLiteral("one"));

        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first().at(0).toString(), QStringLiteral("one"));
        const Source::StreamTarget target = targetOf(ready);
        QCOMPARE(target.url, QUrl(QStringLiteral("http://iptv.local/live/1.ts")));
        QCOMPARE(target.username, QStringLiteral("me"));
        QCOMPARE(target.password, QStringLiteral("secret"));
    }

    // Like the guide, a stream on another host never gets the playlist's credentials.
    static void streamOnForeignHostGetsNoLogin()
    {
        M3uSource source(
            playlistOn(QStringLiteral("http://iptv.local/playlist.m3u"), QStringLiteral("me")));
        source.restoreChannels(
            {channel(QStringLiteral("one"), QStringLiteral("http://cdn.example/live/1.m3u8"))});
        QSignalSpy ready(&source, &Source::streamReady);

        source.requestStream(QStringLiteral("one"));

        QCOMPARE(ready.size(), 1);
        const Source::StreamTarget target = targetOf(ready);
        QVERIFY(target.username.isEmpty());
        QVERIFY(target.password.isEmpty());
        QVERIFY(target.playsDirectly());
    }

    // A login in the stream address is the stream's own; the relay uses it.
    static void loginInStreamUrlIsKept()
    {
        M3uSource source(
            playlistOn(QStringLiteral("http://iptv.local/playlist.m3u"), QStringLiteral("me")));
        source.restoreChannels({channel(QStringLiteral("one"),
                                        QStringLiteral("http://tv:pw@iptv.local/live/1.m3u8"))});
        QSignalSpy ready(&source, &Source::streamReady);

        source.requestStream(QStringLiteral("one"));

        QCOMPARE(ready.size(), 1);
        const Source::StreamTarget target = targetOf(ready);
        QCOMPARE(target.url.userName(), QStringLiteral("tv"));
        QVERIFY(target.username.isEmpty());
        QVERIFY(target.needsRelay());
    }

    static void noLoginWithoutUser()
    {
        M3uSource source(playlistOn(QStringLiteral("http://iptv.local/playlist.m3u")));
        source.restoreChannels(
            {channel(QStringLiteral("one"), QStringLiteral("http://iptv.local/live/1.m3u8"))});
        QSignalSpy ready(&source, &Source::streamReady);

        source.requestStream(QStringLiteral("one"));

        QCOMPARE(ready.size(), 1);
        QVERIFY(!targetOf(ready).needsRelay());
    }

    static void unknownChannelFails()
    {
        M3uSource source(playlistOn(QStringLiteral("http://iptv.local/playlist.m3u")));
        source.restoreChannels(
            {channel(QStringLiteral("one"), QStringLiteral("http://iptv.local/live/1.ts"))});
        QSignalSpy ready(&source, &Source::streamReady);
        QSignalSpy failed(&source, &Source::streamFailed);

        source.requestStream(QStringLiteral("two"));

        QVERIFY(ready.isEmpty());
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first().at(0).toString(), QStringLiteral("two"));
    }

    static void loadsPlaylistAndGuide()
    {
        FakeServer server([](QTcpSocket *socket, const QByteArray &request, int) {
            if (FakeServer::path(request) == QLatin1String("/playlist.m3u")) {
                FakeServer::reply(socket,
                                  "#EXTM3U url-tvg=\"/epg.xml\"\n"
                                  "#EXTINF:-1 tvg-id=\"erste\" tvg-chno=\"1\",Das Erste\n"
                                  "/live/1.ts\n",
                                  "audio/x-mpegurl");

                return;
            }

            FakeServer::reply(socket,
                              "<tv><programme start=\"" + xmltvTime(-10) + "\" stop=\""
                                  + xmltvTime(20)
                                  + "\" channel=\"erste\"><title>News</title></programme></tv>",
                              "application/xml");
        });
        M3uSource source(playlistOn(server.url(QStringLiteral("/playlist.m3u")).toString()));
        QSignalSpy info(&source, &Source::serverInfo);
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);
        QSignalSpy ready(&source, &Source::streamReady);

        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QCOMPARE(info.size(), 1);
        QCOMPARE(channels.size(), 1);
        const auto list = channels.first().first().value<QVector<Channel>>();
        QCOMPARE(list.size(), 1);
        QCOMPARE(list.first().uuid, QStringLiteral("erste"));

        const auto events = guide.first().first().value<QVector<EpgEvent>>();
        QCOMPARE(events.size(), 1);
        QCOMPARE(events.first().title, QStringLiteral("News"));
        QCOMPARE(events.first().channel, QStringLiteral("erste"));

        // The streams of the new playlist are known now.
        source.requestStream(QStringLiteral("erste"));
        QCOMPARE(ready.size(), 1);
        QCOMPARE(targetOf(ready).url, server.url(QStringLiteral("/live/1.ts")));
    }

    static void playlistWithoutGuide()
    {
        FakeServer server([](QTcpSocket *socket, const QByteArray &, int) {
            FakeServer::reply(socket,
                              "#EXTM3U\n#EXTINF:-1,One\nhttp://a/1.ts\n",
                              "audio/x-mpegurl");
        });
        M3uSource source(playlistOn(server.url(QStringLiteral("/playlist.m3u")).toString()));
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QCOMPARE(channels.size(), 1);
        QVERIFY(guide.first().first().value<QVector<EpgEvent>>().isEmpty());
        QCOMPARE(server.requests().size(), 1);
    }

    static void failsOnWrongReply_data()
    {
        QTest::addColumn<QByteArray>("body");

        QTest::newRow("empty playlist") << QByteArray("#EXTM3U\n");
        QTest::newRow("not a playlist") << QByteArray("<html>Login</html>");
    }

    static void failsOnWrongReply()
    {
        QFETCH(QByteArray, body);

        FakeServer server([&](QTcpSocket *socket, const QByteArray &, int) {
            FakeServer::reply(socket, body, "text/plain");
        });
        M3uSource source(playlistOn(server.url(QStringLiteral("/playlist.m3u")).toString()));
        QSignalSpy failed(&source, &Source::failed);
        QSignalSpy channels(&source, &Source::channelsReady);

        source.refresh(3);

        QTRY_COMPARE(failed.size(), 1);
        QVERIFY(channels.isEmpty());
    }

    static void reportsBrokenGuide()
    {
        FakeServer server([](QTcpSocket *socket, const QByteArray &request, int) {
            if (FakeServer::path(request) == QLatin1String("/playlist.m3u")) {
                FakeServer::reply(socket,
                                  "#EXTM3U url-tvg=\"/epg.xml\"\n#EXTINF:-1,One\n/1.ts\n",
                                  "audio/x-mpegurl");

                return;
            }

            FakeServer::reply(socket, "<html>Login</html>", "text/html");
        });
        M3uSource source(playlistOn(server.url(QStringLiteral("/playlist.m3u")).toString()));
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guideFailed(&source, &Source::guideFailed);

        source.refresh(3);

        QTRY_COMPARE(guideFailed.size(), 1);
        QCOMPARE(channels.size(), 1);
    }

    // An error page is never taken for a playlist, and the cached channels stay.
    static void failsOnHttpError_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("message");

        QTest::newRow("wrong login") << 401 << QStringLiteral("Authentication failed");
        QTest::newRow("no permission") << 403 << QStringLiteral("Access denied");
        QTest::newRow("not found") << 404 << QStringLiteral("Not found");
        QTest::newRow("server error") << 500 << QStringLiteral("Loading the playlist failed");
    }

    static void failsOnHttpError()
    {
        QFETCH(int, status);
        QFETCH(QString, message);

        // The body is a valid playlist, so only the status tells that it failed.
        FakeServer server([status](QTcpSocket *socket, const QByteArray &, int) {
            FakeServer::reply(socket,
                              "#EXTM3U\n#EXTINF:-1,One\n/1.ts\n",
                              "audio/x-mpegurl",
                              status);
        });
        M3uSource source(playlistOn(server.url(QStringLiteral("/playlist.m3u")).toString()));
        QSignalSpy failed(&source, &Source::failed);
        QSignalSpy channels(&source, &Source::channelsReady);

        source.refresh(3);

        QTRY_COMPARE(failed.size(), 1);
        QVERIFY2(failed.first().first().toString().contains(message),
                 qPrintable(failed.first().first().toString()));
        QVERIFY(channels.isEmpty());
    }

    static void failsWhenServerIsDown()
    {
        M3uSource source(playlistOn(QStringLiteral("http://127.0.0.1:1/playlist.m3u")));
        QSignalSpy failed(&source, &Source::failed);

        source.refresh(3);

        QTRY_COMPARE(failed.size(), 1);
        QVERIFY2(failed.first().first().toString().contains(QLatin1String("Connection refused")),
                 qPrintable(failed.first().first().toString()));
    }

    // The channels play without a guide; an error page is never parsed as one.
    static void reportsGuideHttpError()
    {
        FakeServer server([](QTcpSocket *socket, const QByteArray &request, int) {
            if (FakeServer::path(request) == QLatin1String("/playlist.m3u")) {
                FakeServer::reply(socket,
                                  "#EXTM3U url-tvg=\"/epg.xml\"\n#EXTINF:-1,One\n/1.ts\n",
                                  "audio/x-mpegurl");

                return;
            }

            FakeServer::reply(socket, "<tv></tv>", "application/xml", 404);
        });
        M3uSource source(playlistOn(server.url(QStringLiteral("/playlist.m3u")).toString()));
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);
        QSignalSpy guideFailed(&source, &Source::guideFailed);

        source.refresh(3);

        QTRY_COMPARE(guideFailed.size(), 1);
        QVERIFY(guideFailed.first().first().toString().contains(QLatin1String("Not found")));
        QCOMPARE(channels.size(), 1);
        QVERIFY(guide.isEmpty());
    }

    static void testChecksAddresses_data()
    {
        QTest::addColumn<QString>("playlist");
        QTest::addColumn<QString>("guide");
        QTest::addColumn<QString>("message");

        QTest::newRow("no playlist")
            << QString() << QString() << QStringLiteral("Please enter a playlist address");
        QTest::newRow("playlist not http")
            << QStringLiteral("ftp://iptv.local/list.m3u") << QString()
            << QStringLiteral("Please enter a playlist address");
        QTest::newRow("guide not http") << QStringLiteral("http://iptv.local/list.m3u")
                                        << QStringLiteral("ftp://iptv.local/epg.xml")
                                        << QStringLiteral("The guide address is not valid");
    }

    // Wrong addresses are reported without asking any server.
    static void testChecksAddresses()
    {
        QFETCH(QString, playlist);
        QFETCH(QString, guide);
        QFETCH(QString, message);

        SourceConfig config = playlistOn(playlist);
        config.fields.insert(QStringLiteral("xmltvUrl"), guide);
        M3uSource source(config);
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
        QCOMPARE(finished.first().at(1).toString(), message);
    }

    static void testChecksPlaylist_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<bool>("ok");
        QTest::addColumn<QString>("message");

        QTest::newRow("wrong login")
            << 401 << QByteArray() << false << QStringLiteral("Authentication failed");
        QTest::newRow("not found") << 404 << QByteArray() << false << QStringLiteral("Not found");
        QTest::newRow("not a playlist") << 200 << QByteArray("<html>Login</html>") << false
                                        << QStringLiteral("did not send an M3U playlist");
        QTest::newRow("no channels")
            << 200 << QByteArray("#EXTM3U\n") << false << QStringLiteral("contains no channels");
        QTest::newRow("no guide") << 200 << QByteArray("#EXTM3U\n#EXTINF:-1,One\n/1.ts\n") << true
                                  << QStringLiteral("1 channels, but no guide address");
        QTest::newRow("with guide")
            << 200 << QByteArray("#EXTM3U url-tvg=\"/epg.xml\"\n#EXTINF:-1,One\n/1.ts\n") << true
            << QStringLiteral("Playlist found: 1 channels");
    }

    static void testChecksPlaylist()
    {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(bool, ok);
        QFETCH(QString, message);

        FakeServer server([&](QTcpSocket *socket, const QByteArray &, int) {
            FakeServer::reply(socket, body, "audio/x-mpegurl", status);
        });
        M3uSource source(playlistOn(server.url(QStringLiteral("/playlist.m3u")).toString()));
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.first().at(0).toBool(), ok);
        QVERIFY2(finished.first().at(1).toString().contains(message),
                 qPrintable(finished.first().at(1).toString()));
    }
};

QTEST_GUILESS_MAIN(M3uSourceTest)

#include "test_m3usource.moc"
