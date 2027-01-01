// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/m3usource.h"

#include "fakeserver.h"
#include "sources/headers.h"

#include <QDateTime>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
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

    // Guide downloads are cached on disk; keep them out of the user's data.
    QTemporaryDir m_cacheDirectory;

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_cacheDirectory.isValid());
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_cacheDirectory.path()));
    }

    void parsesHeaders()
    {
        const Headers headers = HttpHeaders::parse(
            QStringLiteral(" VLC/3.0 "),
            QStringLiteral("X-Token: abc | Referer: http://a/b\nbroken line\n : x"));
        QCOMPARE(headers.size(), 3);
        QCOMPARE(headers.at(0), (QPair<QByteArray, QByteArray>("User-Agent", "VLC/3.0")));
        QCOMPARE(headers.at(1), (QPair<QByteArray, QByteArray>("X-Token", "abc")));
        // A value may contain colons.
        QCOMPARE(headers.at(2), (QPair<QByteArray, QByteArray>("Referer", "http://a/b")));
        QVERIFY(HttpHeaders::parse({}, {}).isEmpty());
    }

    void sendsHeaders()
    {
        FakeServer server([](QTcpSocket *socket, const QByteArray &, int) {
            FakeServer::reply(
                socket,
                "#EXTM3U\n#EXTINF:-1 tvg-id=\"one\",One\nhttp://streams.example/one.ts\n",
                "audio/x-mpegurl");
        });

        SourceConfig config;
        config.id = QStringLiteral("src-1");
        config.type = SourceConfig::M3u;
        config.fields.insert(QStringLiteral("playlistUrl"),
                             server.url(QStringLiteral("/list.m3u")).toString());
        config.fields.insert(QStringLiteral("userAgent"), QStringLiteral("VLC/3.0"));
        config.fields.insert(QStringLiteral("headers"), QStringLiteral("X-Token: abc"));
        M3uSource source(config);

        QSignalSpy channels(&source, &Source::channelsReady);
        source.refresh(1);
        QVERIFY(channels.wait(5000));

        // The playlist is asked for with the headers …
        const QByteArray request = server.requests().constFirst();
        QCOMPARE(FakeServer::header(request, "User-Agent"), "VLC/3.0");
        QCOMPARE(FakeServer::header(request, "X-Token"), "abc");

        // … and the stream gets them from the relay, as the player can't send them.
        QSignalSpy stream(&source, &Source::streamReady);
        source.requestStream(QStringLiteral("one"));
        QCOMPARE(stream.count(), 1);
        const auto target = stream.first().at(1).value<Source::StreamTarget>();
        QCOMPARE(target.headers.size(), 2);
        QVERIFY(target.needsRelay());
    }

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

    // The login belongs to the playlist's scheme, host and port, not to every service on its
    // host: another port could be another program, and plain HTTP would send it unencrypted.
    static void streamOnAnotherOriginGetsNoLogin_data()
    {
        QTest::addColumn<QString>("playlist");
        QTest::addColumn<QString>("stream");
        QTest::addColumn<bool>("login");

        QTest::newRow("same origin") << QStringLiteral("http://iptv.local/playlist.m3u")
                                     << QStringLiteral("http://iptv.local/live/1.ts") << true;
        QTest::newRow("explicit default port")
            << QStringLiteral("http://iptv.local/playlist.m3u")
            << QStringLiteral("http://iptv.local:80/live/1.ts") << true;
        QTest::newRow("host case") << QStringLiteral("http://iptv.local/playlist.m3u")
                                   << QStringLiteral("http://IPTV.local/live/1.ts") << true;
        QTest::newRow("another port")
            << QStringLiteral("http://iptv.local/playlist.m3u")
            << QStringLiteral("http://iptv.local:8080/live/1.ts") << false;
        QTest::newRow("https to http") << QStringLiteral("https://iptv.local/playlist.m3u")
                                       << QStringLiteral("http://iptv.local/live/1.ts") << false;
    }

    static void streamOnAnotherOriginGetsNoLogin()
    {
        QFETCH(QString, playlist);
        QFETCH(QString, stream);
        QFETCH(bool, login);

        M3uSource source(playlistOn(playlist, QStringLiteral("me")));
        source.restoreChannels({channel(QStringLiteral("one"), stream)});
        QSignalSpy ready(&source, &Source::streamReady);

        source.requestStream(QStringLiteral("one"));

        QCOMPARE(ready.size(), 1);
        const Source::StreamTarget target = targetOf(ready);
        QCOMPARE(target.username.isEmpty(), !login);
        QCOMPARE(target.password.isEmpty(), !login);
    }

    // A guide address in the playlist may point to another port of the playlist's host; it
    // must not get the playlist's login when it asks for one.
    static void guideOnAnotherPortGetsNoLogin()
    {
        FakeServer guide([](QTcpSocket *socket, const QByteArray &request, int) {
            if (!FakeServer::header(request, "Authorization").isEmpty()) {
                FakeServer::reply(socket, "<tv></tv>", "application/xml");

                return;
            }

            socket->write(
                "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic "
                "realm=\"guide\"\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
        });
        const QByteArray guideUrl = guide.url(QStringLiteral("/epg.xml")).toEncoded();
        FakeServer playlist([&](QTcpSocket *socket, const QByteArray &request, int) {
            if (FakeServer::header(request, "Authorization").isEmpty()) {
                socket->write(
                    "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic "
                    "realm=\"playlist\"\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();

                return;
            }

            FakeServer::reply(socket,
                              "#EXTM3U url-tvg=\"" + guideUrl + "\"\n#EXTINF:-1,One\n/1.ts\n",
                              "audio/x-mpegurl");
        });
        M3uSource source(playlistOn(playlist.url(QStringLiteral("/playlist.m3u")).toString(),
                                    QStringLiteral("me")));
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guideFailed(&source, &Source::guideFailed);
        QSignalSpy guideReady(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(guideFailed.size() + guideReady.size(), 1);
        QCOMPARE(channels.size(), 1);
        QVERIFY(!guide.requests().isEmpty());

        for (const QByteArray &request : guide.requests()) {
            QVERIFY(FakeServer::header(request, "Authorization").isEmpty());
        }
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
};

QTEST_GUILESS_MAIN(M3uSourceTest)

#include "test_m3usource.moc"
