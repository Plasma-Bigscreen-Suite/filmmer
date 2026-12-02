// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/m3usource.h"

#include "livetvheadend.h"

#include <QSignalSpy>
#include <QTest>

namespace
{
SourceConfig config(const QString &password = {})
{
    return SourceConfig::fromServer(LiveTvheadend::m3u(password));
}
}

// M3uSource against the playlist and XMLTV guide of a real TVHeadend, which both
// need its digest login, like a provider's playlist behind a login.
class LiveM3uSourceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    static void initTestCase()
    {
        SKIP_WITHOUT_TVHEADEND()
    }

    static void loadsPlaylistAndGuide()
    {
        M3uSource source(config());
        QSignalSpy channels(&source, &Source::channelsReady);
        QSignalSpy guide(&source, &Source::guideReady);
        QSignalSpy guideFailed(&source, &Source::guideFailed);

        source.refresh(1);

        QTRY_COMPARE_WITH_TIMEOUT(guide.size(), 1, 60000);
        QVERIFY(guideFailed.isEmpty());

        QStringList names;
        QSet<QString> ids;

        for (const Channel &channel : channels.first().first().value<QVector<Channel>>()) {
            names.append(channel.name);
            ids.insert(channel.uuid);
        }

        names.sort();
        QStringList expected = LiveTvheadend::channelNames();
        expected.sort();
        QCOMPARE(names, expected);

        const auto events = guide.first().first().value<QVector<EpgEvent>>();
        QVERIFY(!events.isEmpty());

        for (const EpgEvent &event : events) {
            QVERIFY(ids.contains(event.channel));
        }
    }

    static void failsWithWrongPassword()
    {
        M3uSource source(config(QStringLiteral("wrong")));
        QSignalSpy failed(&source, &Source::failed);
        QSignalSpy channels(&source, &Source::channelsReady);

        source.refresh(1);

        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 15000);
        QVERIFY(channels.isEmpty());
    }

    // The streams are on the playlist's server, so they get its login and play
    // through the relay.
    static void relaysStreamWithLogin()
    {
        M3uSource source(config());
        QSignalSpy channels(&source, &Source::channelsReady);
        source.refresh(1);
        QTRY_COMPARE_WITH_TIMEOUT(channels.size(), 1, 15000);
        const auto loaded = channels.first().first().value<QVector<Channel>>();
        QVERIFY(!loaded.isEmpty());

        QSignalSpy ready(&source, &Source::streamReady);
        source.requestStream(loaded.first().uuid);
        QCOMPARE(ready.size(), 1);

        const auto target = ready.first().at(1).value<Source::StreamTarget>();
        QCOMPARE(target.username, LiveTvheadend::address().userName());
        QVERIFY(target.needsRelay());
        LiveTvheadend::checkStreamPlays(target.url, target.username, target.password);
    }
};

QTEST_GUILESS_MAIN(LiveM3uSourceTest)

#include "test_live_m3usource.moc"
