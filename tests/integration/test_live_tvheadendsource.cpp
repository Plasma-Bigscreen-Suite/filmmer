// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/tvheadendsource.h"

#include "livetvheadend.h"
#include "tvhapi.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTest>

namespace
{
// Events Flimmer asks for per guide page.
constexpr int s_pageSize = 2000;

SourceConfig config(const QString &password = {})
{
    SourceConfig config = SourceConfig::fromServer(LiveTvheadend::tvheadend(password));
    config.fields.insert(TvheadendSource::StreamProfile, QStringLiteral("pass"));

    return config;
}

struct Loaded {
    QVector<Channel> channels;
    QVector<EpgEvent> guide;
};

// Channels and guide of the next 'days' days, as the app loads them.
Loaded load(int days)
{
    TvheadendSource source(config());
    QSignalSpy channels(&source, &Source::channelsReady);
    QSignalSpy guide(&source, &Source::guideReady);
    source.refresh(days);

    if (!QTest::qWaitFor(
            [&]() {
                return !guide.isEmpty();
            },
            60000)) {
        return {};
    }

    return {.channels = channels.first().first().value<QVector<Channel>>(),
            .guide = guide.first().first().value<QVector<EpgEvent>>()};
}

// The upcoming recordings the server knows of.
QStringList upcomingRecordings()
{
    TvhApi api;
    api.setServer(LiveTvheadend::tvheadend());
    QStringList uuids;
    bool done = false;
    api.get(QStringLiteral("api/dvr/entry/grid_upcoming"), {}, [&](const ApiResult &result) {
        const QJsonArray entries = result.json().object().value(QLatin1String("entries")).toArray();

        for (const QJsonValue &entry : entries) {
            uuids.append(entry.toObject().value(QLatin1String("uuid")).toString());
        }

        done = true;
    });

    if (!QTest::qWaitFor(
            [&]() {
                return done;
            },
            10000)) {
        qWarning("The server did not list its recordings");
    }

    return uuids;
}
}

// TvheadendSource against a real TVHeadend that asks for a digest login.
class LiveTvheadendSourceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    static void initTestCase()
    {
        SKIP_WITHOUT_TVHEADEND()
    }

    static void testsConnection()
    {
        TvheadendSource source(config());
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QVERIFY(finished.first().at(1).toString().contains(QLatin1String("4.3")));
    }

    static void testFailsWithWrongPassword()
    {
        TvheadendSource source(config(QStringLiteral("wrong")));
        QSignalSpy finished(&source, &Source::testFinished);

        source.test();

        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
        QVERIFY(!finished.first().at(0).toBool());
    }

    static void refreshFailsWithWrongPassword()
    {
        TvheadendSource source(config(QStringLiteral("wrong")));
        QSignalSpy failed(&source, &Source::failed);
        QSignalSpy channels(&source, &Source::channelsReady);

        source.refresh(1);

        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 15000);
        QVERIFY(channels.isEmpty());
    }

    static void reportsServer()
    {
        TvheadendSource source(config());
        QSignalSpy info(&source, &Source::serverInfo);

        source.refresh(1);

        QTRY_COMPARE_WITH_TIMEOUT(info.size(), 1, 15000);
        QCOMPARE(info.first().at(0).toString(), QStringLiteral("Tvheadend"));
        QVERIFY(info.first().at(1).toString().startsWith(QLatin1String("4.3")));
    }

    // Numbered channels first, then the unnumbered ones; no disabled ones.
    static void loadsChannels()
    {
        const Loaded loaded = load(1);
        QStringList names;

        for (const Channel &channel : loaded.channels) {
            names.append(channel.name);
        }

        QCOMPARE(names, LiveTvheadend::channelNames());
    }

    // The server has more events than one page holds, so they come in pages.
    static void loadsGuideInPages()
    {
        const Loaded loaded = load(2);
        QVERIFY(loaded.guide.size() > s_pageSize);

        QSet<QString> channels;

        for (const Channel &channel : loaded.channels) {
            channels.insert(channel.uuid);
        }

        QSet<qint64> ids;
        const qint64 now = QDateTime::currentSecsSinceEpoch();

        for (const EpgEvent &event : loaded.guide) {
            QVERIFY(channels.contains(event.channel));
            QVERIFY(event.stop > now);
            QVERIFY(!event.title.isEmpty());
            ids.insert(event.id);
        }

        // No event twice, which would happen if the pages overlapped.
        QCOMPARE(ids.size(), loaded.guide.size());
    }

    // The player can't answer the digest challenge; the relay does.
    static void relaysStreamWithLogin()
    {
        const Loaded loaded = load(1);
        QVERIFY(!loaded.channels.isEmpty());

        TvheadendSource source(config());
        QSignalSpy ready(&source, &Source::streamReady);
        source.requestStream(loaded.channels.first().uuid);
        QCOMPARE(ready.size(), 1);

        const auto target = ready.first().at(1).value<Source::StreamTarget>();
        QVERIFY(target.needsRelay());
        QVERIFY(!target.playsDirectly());
        LiveTvheadend::checkStreamPlays(target.url, target.username, target.password);
    }

    static void streamNeedsLogin()
    {
        const Loaded loaded = load(1);
        QVERIFY(!loaded.channels.isEmpty());

        TvheadendSource source(config());
        QSignalSpy ready(&source, &Source::streamReady);
        source.requestStream(loaded.channels.first().uuid);
        QCOMPARE(ready.size(), 1);

        const auto target = ready.first().at(1).value<Source::StreamTarget>();
        StreamProxy proxy;
        LiveTvheadend::Reader reader(proxy.relay(target.url, {}, {}, 0));
        QTest::qWait(3000);
        QVERIFY(reader.data().size() < 188 * 10);
    }

    // A show later today: the server schedules it, and cancelling removes it again.
    static void schedulesAndCancelsRecording()
    {
        const Loaded loaded = load(1);
        const qint64 later = QDateTime::currentSecsSinceEpoch() + 3600;
        EpgEvent show;

        for (const EpgEvent &event : loaded.guide) {
            if (event.start > later) {
                show = event;

                break;
            }
        }

        QVERIFY(show.id != 0);

        TvheadendSource source(config());
        QSignalSpy scheduled(&source, &Source::recordingScheduled);
        QSignalSpy removed(&source, &Source::recordingRemoved);

        source.record(show);

        QTRY_COMPARE_WITH_TIMEOUT(scheduled.size(), 1, 15000);
        QCOMPARE(scheduled.first().at(0).toLongLong(), show.id);
        const QString dvrUuid = scheduled.first().at(1).toString();
        QVERIFY(!dvrUuid.isEmpty());
        QVERIFY(upcomingRecordings().contains(dvrUuid));

        show.dvrUuid = dvrUuid;
        show.dvrState = QStringLiteral("scheduled");
        source.cancelRecording(show);

        QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 15000);
        QCOMPARE(removed.first().at(0).toLongLong(), show.id);
        QVERIFY(!upcomingRecordings().contains(dvrUuid));
    }
};

QTEST_GUILESS_MAIN(LiveTvheadendSourceTest)

#include "test_live_tvheadendsource.moc"
