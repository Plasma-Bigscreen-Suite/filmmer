// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/tvheadendsource.h"

#include "fakeserver.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTest>

#include <functional>

namespace
{
// Events the source asks for per page; a full page means there may be more.
constexpr int s_pageSize = 2000;

QByteArray json(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject channel(const QString &uuid, int number, const QString &name, bool enabled = true)
{
    return {{QStringLiteral("uuid"), uuid},
            {QStringLiteral("number"), number},
            {QStringLiteral("name"), name},
            {QStringLiteral("enabled"), enabled}};
}

QJsonObject guideEvent(qint64 id, qint64 start, qint64 stop)
{
    return {{QStringLiteral("eventId"), id},
            {QStringLiteral("channelUuid"), QStringLiteral("c1")},
            {QStringLiteral("start"), start},
            {QStringLiteral("stop"), stop},
            {QStringLiteral("title"), QStringLiteral("Show %1").arg(id)}};
}

// 'count' events of one minute each, starting now, numbered from 'first'.
QJsonArray events(int first, int count)
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QJsonArray entries;

    for (int i = first; i < first + count; ++i) {
        entries.append(guideEvent(i, now + (i * 60), now + (i * 60) + 60));
    }

    return entries;
}

QByteArray page(const QJsonArray &entries, int total = -1)
{
    QJsonObject object{{QStringLiteral("entries"), entries}};

    if (total >= 0) {
        object.insert(QStringLiteral("totalCount"), total);
    }

    return json(object);
}

// Answers the guide requests; gets the offset the source asked for.
using GuideHandler = std::function<QByteArray(int offset)>;

// A TVHeadend server with the given channels and guide.
class Server
{
public:
    explicit Server(QJsonArray channels, GuideHandler guide)
        : m_server([this](QTcpSocket *socket, const QByteArray &request, int) {
            answer(socket, request);
        })
        , m_channels(std::move(channels))
        , m_guide(std::move(guide))
    {
    }

    [[nodiscard]] SourceConfig config() const
    {
        ServerConfig server;
        server.host = QStringLiteral("127.0.0.1");
        server.port = m_server.port();
        server.username = QStringLiteral("me");
        server.password = QStringLiteral("secret");

        SourceConfig config = SourceConfig::fromServer(server);
        config.fields.insert(TvheadendSource::StreamProfile, QStringLiteral("pass"));

        return config;
    }

    // Offsets of the guide pages that were asked for.
    [[nodiscard]] QList<int> guideOffsets() const
    {
        QList<int> offsets;

        for (const QByteArray &request : m_server.requests()) {
            if (FakeServer::path(request) == QLatin1String("/api/epg/events/grid")) {
                offsets.append(form(request).queryItemValue(QStringLiteral("start")).toInt());
            }
        }

        return offsets;
    }

    [[nodiscard]] QStringList paths() const
    {
        QStringList paths;

        for (const QByteArray &request : m_server.requests()) {
            paths.append(FakeServer::path(request));
        }

        return paths;
    }

    [[nodiscard]] QList<QByteArray> requests() const
    {
        return m_server.requests();
    }

    static QUrlQuery form(const QByteArray &request)
    {
        return QUrlQuery(QString::fromUtf8(FakeServer::body(request)));
    }

    QByteArray dvrReply = R"({"uuid":["dvr-1"]})";
    int dvrStatus = 200;
    // Paths answered with this status and no body instead of their reply.
    QHash<QString, int> failing;
    // The guide page at this offset fails with 500; -1 for none.
    int failingGuideOffset = -1;
    QByteArray serverInfoReply = json({{QStringLiteral("name"), QStringLiteral("Tvheadend")},
                                       {QStringLiteral("sw_version"), QStringLiteral("4.3")},
                                       {QStringLiteral("api_version"), 19}});

private:
    void answer(QTcpSocket *socket, const QByteArray &request)
    {
        const QString path = FakeServer::path(request);

        if (failing.contains(path)) {
            FakeServer::reply(socket, {}, "text/plain", failing.value(path));

            return;
        }

        if (path == QLatin1String("/api/serverinfo")) {
            FakeServer::reply(socket, serverInfoReply);
        } else if (path == QLatin1String("/api/channel/grid")) {
            FakeServer::reply(socket, page(m_channels));
        } else if (path == QLatin1String("/api/epg/events/grid")) {
            const int offset = form(request).queryItemValue(QStringLiteral("start")).toInt();

            if (offset == failingGuideOffset) {
                FakeServer::reply(socket, {}, "text/plain", 500);

                return;
            }

            FakeServer::reply(socket, m_guide(offset));
        } else if (path.startsWith(QLatin1String("/api/dvr/entry/"))) {
            FakeServer::reply(socket, dvrReply, "application/json", dvrStatus);
        } else {
            FakeServer::reply(socket, {}, "text/plain", 404);
        }
    }

    FakeServer m_server;
    QJsonArray m_channels;
    GuideHandler m_guide;
};

QJsonArray oneChannel()
{
    return {channel(QStringLiteral("c1"), 1, QStringLiteral("One"))};
}

GuideHandler emptyGuide()
{
    return [](int) {
        return page({}, 0);
    };
}

EpgEvent recordable(qint64 id, const QString &dvrUuid = {}, const QString &dvrState = {})
{
    EpgEvent event;
    event.id = id;
    event.title = QStringLiteral("Show");
    event.dvrUuid = dvrUuid;
    event.dvrState = dvrState;

    return event;
}
}

class TvheadendSourceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    static void sortsAndFiltersChannels()
    {
        Server server({channel(QStringLiteral("z"), 0, QStringLiteral("Zebra")),
                       channel(QStringLiteral("b"), 2, QStringLiteral("Two")),
                       channel(QStringLiteral("off"), 3, QStringLiteral("Disabled"), false),
                       channel(QStringLiteral("a"), 0, QStringLiteral("Alpha")),
                       channel(QStringLiteral("x"), 1, QStringLiteral("One"))},
                      emptyGuide());
        TvheadendSource source(server.config());
        QSignalSpy info(&source, &Source::serverInfo);
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QCOMPARE(info.size(), 1);
        QCOMPARE(info.first().at(0).toString(), QStringLiteral("Tvheadend"));
        QCOMPARE(info.first().at(1).toString(), QStringLiteral("4.3"));

        // Numbered channels first, then the unnumbered ones alphabetically; no disabled ones.
        QCOMPARE(channels.size(), 1);
        QStringList uuids;

        for (const Channel &c : channels.first().first().value<QVector<Channel>>()) {
            uuids.append(c.uuid);
        }

        QCOMPARE(uuids,
                 QStringList({QStringLiteral("x"),
                              QStringLiteral("b"),
                              QStringLiteral("a"),
                              QStringLiteral("z")}));
    }

    static void fetchesGuideInPages()
    {
        Server server(oneChannel(), [](int offset) {
            return page(events(offset, offset == 0 ? s_pageSize : 500), s_pageSize + 500);
        });
        TvheadendSource source(server.config());
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QCOMPARE(guide.first().first().value<QVector<EpgEvent>>().size(), s_pageSize + 500);
        QCOMPARE(server.guideOffsets(), QList<int>({0, s_pageSize}));
    }

    static void stopsAtTotalCount()
    {
        Server server(oneChannel(), [](int offset) {
            return page(events(offset, s_pageSize), s_pageSize);
        });
        TvheadendSource source(server.config());
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QCOMPARE(server.guideOffsets(), QList<int>({0}));
    }

    static void pagesWithoutTotalCount()
    {
        // Without a total, a full page means there may be more, and an empty one ends it.
        Server server(oneChannel(), [](int offset) {
            return page(offset < 2 * s_pageSize ? events(offset, s_pageSize) : QJsonArray());
        });
        TvheadendSource source(server.config());
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QCOMPARE(guide.first().first().value<QVector<EpgEvent>>().size(), 2 * s_pageSize);
        QCOMPARE(server.guideOffsets(), QList<int>({0, s_pageSize, 2 * s_pageSize}));
    }

    static void stopsPagingAtLimit()
    {
        // A server that never reports the end is asked for 200000 events at most.
        const QByteArray full = page(events(0, s_pageSize));
        Server server(oneChannel(), [&full](int) {
            return full;
        });
        TvheadendSource source(server.config());
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE_WITH_TIMEOUT(guide.size(), 1, 60000);
        QCOMPARE(server.guideOffsets().size(), 200000 / s_pageSize);
    }

    static void filtersGuideByTime()
    {
        // The server may ignore the filter; events outside the window are dropped anyway.
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const qint64 day = 24 * 3600;
        Server server(oneChannel(), [now, day](int) {
            return page({guideEvent(1, now - 7200, now - 3600), // over
                         guideEvent(2, now - 600, now + 600), // running
                         guideEvent(3, now + day, now + day + 600), // tomorrow
                         guideEvent(4, now + (3 * day) + 60, now + (3 * day) + 600)}, // too late
                        4);
        });
        TvheadendSource source(server.config());
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QList<qint64> ids;

        for (const EpgEvent &e : guide.first().first().value<QVector<EpgEvent>>()) {
            ids.append(e.id);
        }

        QCOMPARE(ids, QList<qint64>({2, 3}));
    }

    static void dropsRepliesOfOlderRefresh()
    {
        Server server(oneChannel(), emptyGuide());
        TvheadendSource source(server.config());
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);
        source.refresh(3);

        QTRY_COMPARE(guide.size(), 1);
        QCOMPARE(channels.size(), 1);
        QCOMPARE(server.paths().count(QStringLiteral("/api/serverinfo")), 2);
        QCOMPARE(server.paths().count(QStringLiteral("/api/channel/grid")), 1);
    }

    static void failsWhenServerIsDown()
    {
        ServerConfig config;
        config.host = QStringLiteral("127.0.0.1");
        config.port = 1;
        TvheadendSource source(SourceConfig::fromServer(config));
        QSignalSpy failed(&source, &Source::failed);

        source.refresh(3);

        QTRY_COMPARE(failed.size(), 1);
    }

    // A refresh that fails reports why and no channels, so the cached ones stay.
    static void failsWhenRequestFails_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("message");

        QTest::newRow("wrong login")
            << QStringLiteral("/api/serverinfo") << 401 << QStringLiteral("Authentication failed");
        QTest::newRow("no permission")
            << QStringLiteral("/api/serverinfo") << 403 << QStringLiteral("Access denied");
        QTest::newRow("channels need login") << QStringLiteral("/api/channel/grid") << 401
                                             << QStringLiteral("Loading channels failed");
        QTest::newRow("channels fail") << QStringLiteral("/api/channel/grid") << 500
                                       << QStringLiteral("Loading channels failed");
    }

    static void failsWhenRequestFails()
    {
        QFETCH(QString, path);
        QFETCH(int, status);
        QFETCH(QString, message);

        Server server(oneChannel(), emptyGuide());
        server.failing.insert(path, status);
        TvheadendSource source(server.config());
        QSignalSpy failed(&source, &Source::failed);
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);

        source.refresh(3);

        QTRY_COMPARE(failed.size(), 1);
        QVERIFY2(failed.first().first().toString().contains(message),
                 qPrintable(failed.first().first().toString()));
        QVERIFY(channels.isEmpty());
        QVERIFY(guide.isEmpty());
        QVERIFY(!server.paths().contains(QStringLiteral("/api/epg/events/grid")));
    }

    // The channels are still good when the guide fails; no part of the guide is reported.
    static void reportsFailedGuidePage()
    {
        Server server(oneChannel(), [](int offset) {
            return page(events(offset, s_pageSize), 3 * s_pageSize);
        });
        server.failingGuideOffset = s_pageSize;
        TvheadendSource source(server.config());
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);
        QSignalSpy guideFailed(&source, &Source::guideFailed);
        QSignalSpy failed(&source, &Source::failed);

        source.refresh(3);

        QTRY_COMPARE(guideFailed.size(), 1);
        QCOMPARE(channels.size(), 1);
        QVERIFY(guide.isEmpty());
        QVERIFY(failed.isEmpty());
        // No pages after the failed one.
        QCOMPARE(server.guideOffsets(), QList<int>({0, s_pageSize}));
    }

    static void streamsWithLogin()
    {
        Server server(oneChannel(), emptyGuide());
        TvheadendSource source(server.config());
        QSignalSpy ready(&source, &Source::streamReady);

        source.requestStream(QStringLiteral("c1"));

        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first().at(0).toString(), QStringLiteral("c1"));
        const auto target = ready.first().at(1).value<Source::StreamTarget>();
        QCOMPARE(target.url.path(), QStringLiteral("/stream/channel/c1"));
        QCOMPARE(target.url.query(), QStringLiteral("profile=pass"));
        QCOMPARE(target.username, QStringLiteral("me"));
        QCOMPARE(target.password, QStringLiteral("secret"));
        QVERIFY(target.url.userInfo().isEmpty());
    }

    static void recordsEvent()
    {
        Server server(oneChannel(), emptyGuide());
        TvheadendSource source(server.config());
        QSignalSpy scheduled(&source, &Source::recordingScheduled);
        QSignalSpy notification(&source, &Source::notification);

        source.record(recordable(42));

        QTRY_COMPARE(scheduled.size(), 1);
        QCOMPARE(scheduled.first().at(0).toLongLong(), 42);
        QCOMPARE(scheduled.first().at(1).toString(), QStringLiteral("dvr-1"));
        QCOMPARE(notification.size(), 1);

        const QByteArray request = server.requests().constLast();
        QCOMPARE(FakeServer::path(request), QStringLiteral("/api/dvr/entry/create_by_event"));
        // TVHeadend rejects "config_uuid" without a value with 400 Bad Request; empty
        // means its default recording profile.
        QCOMPARE(FakeServer::body(request), QByteArray("event_id=42&config_uuid="));
    }

    static void reportsFailedRecording()
    {
        Server server(oneChannel(), emptyGuide());
        server.dvrStatus = 500;
        TvheadendSource source(server.config());
        QSignalSpy scheduled(&source, &Source::recordingScheduled);
        QSignalSpy notification(&source, &Source::notification);

        source.record(recordable(42));

        QTRY_COMPARE(notification.size(), 1);
        QVERIFY(scheduled.isEmpty());
    }

    static void cancelsRecording_data()
    {
        QTest::addColumn<QString>("state");
        QTest::addColumn<QString>("path");

        QTest::newRow("scheduled")
            << QStringLiteral("scheduled") << QStringLiteral("/api/dvr/entry/cancel");
        // A running recording is stopped, so what was recorded so far is kept.
        QTest::newRow("recording")
            << QStringLiteral("recording") << QStringLiteral("/api/dvr/entry/stop");
    }

    static void cancelsRecording()
    {
        QFETCH(QString, state);
        QFETCH(QString, path);

        Server server(oneChannel(), emptyGuide());
        TvheadendSource source(server.config());
        QSignalSpy removed(&source, &Source::recordingRemoved);

        source.cancelRecording(recordable(42, QStringLiteral("dvr-1"), state));

        QTRY_COMPARE(removed.size(), 1);
        QCOMPARE(removed.first().at(0).toLongLong(), 42);
        const QByteArray request = server.requests().constLast();
        QCOMPARE(FakeServer::path(request), path);
        QCOMPARE(Server::form(request).queryItemValue(QStringLiteral("uuid")),
                 QStringLiteral("dvr-1"));
    }

    static void testsConnection()
    {
        Server server(oneChannel(), emptyGuide());
        TvheadendSource source(server.config());
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(finished.first().at(0).toBool());
    }

    // The recording stays when the server refuses to remove it.
    static void reportsFailedCancel_data()
    {
        cancelsRecording_data();
    }

    static void reportsFailedCancel()
    {
        QFETCH(QString, state);

        Server server(oneChannel(), emptyGuide());
        server.dvrStatus = 500;
        TvheadendSource source(server.config());
        QSignalSpy removed(&source, &Source::recordingRemoved);
        QSignalSpy notification(&source, &Source::notification);

        source.cancelRecording(recordable(42, QStringLiteral("dvr-1"), state));

        QTRY_COMPARE(notification.size(), 1);
        QVERIFY(notification.first().first().toString().contains(
            QLatin1String("Could not cancel recording")));
        QVERIFY(removed.isEmpty());
    }

    static void testFails_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("serverInfo");
        QTest::addColumn<QString>("message");

        QTest::newRow("wrong login")
            << 401 << QByteArray() << QStringLiteral("Authentication failed");
        QTest::newRow("no permission") << 403 << QByteArray() << QStringLiteral("Access denied");
        QTest::newRow("not TVHeadend") << 200 << QByteArray(R"({"name":"nginx"})")
                                       << QStringLiteral("does not look like TVHeadend");
    }

    static void testFails()
    {
        QFETCH(int, status);
        QFETCH(QByteArray, serverInfo);
        QFETCH(QString, message);

        Server server(oneChannel(), emptyGuide());

        if (status != 200) {
            server.failing.insert(QStringLiteral("/api/serverinfo"), status);
        }

        server.serverInfoReply = serverInfo;
        TvheadendSource source(server.config());
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
        QVERIFY2(finished.first().at(1).toString().contains(message),
                 qPrintable(finished.first().at(1).toString()));
    }

    static void testFailsWithoutAddress()
    {
        TvheadendSource source(SourceConfig::fromServer(ServerConfig()));
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
        QCOMPARE(finished.first().at(1).toString(),
                 QStringLiteral("Please enter a server address"));
    }

    static void testFailsWhenServerIsDown()
    {
        ServerConfig config;
        config.host = QStringLiteral("127.0.0.1");
        config.port = 1;
        TvheadendSource source(SourceConfig::fromServer(config));
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
    }
};

QTEST_GUILESS_MAIN(TvheadendSourceTest)

#include "test_tvheadendsource.moc"
