// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sources/source.h"

#include "sources/m3usource.h"
#include "sources/tvheadendsource.h"

#include <QTest>

#include <memory>

class SourceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    static void playsDirectly_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("username");
        QTest::addColumn<bool>("relay");
        QTest::addColumn<bool>("direct");

        QTest::newRow("hls") << QStringLiteral("http://tv.local/live/1.m3u8") << QString() << false
                             << true;
        QTest::newRow("hls with query")
            << QStringLiteral("http://tv.local/live/1.m3u8?token=x") << QString() << false << true;
        // The player can't answer a login challenge.
        QTest::newRow("hls with login") << QStringLiteral("http://tv.local/live/1.m3u8")
                                        << QStringLiteral("me") << true << false;
        QTest::newRow("hls with login in url")
            << QStringLiteral("http://me:secret@tv.local/live/1.m3u8") << QString() << true
            << false;
        // Everything else is buffered by the relay, with or without a login.
        QTest::newRow("ts") << QStringLiteral("http://tv.local/stream/channel/1") << QString()
                            << false << false;
        QTest::newRow("ts with login") << QStringLiteral("http://tv.local/stream/channel/1")
                                       << QStringLiteral("me") << true << false;
    }

    static void playsDirectly()
    {
        QFETCH(QString, url);
        QFETCH(QString, username);
        QFETCH(bool, relay);
        QFETCH(bool, direct);

        const Source::StreamTarget target{.url = QUrl(url), .username = username, .password = {}};
        QCOMPARE(target.needsRelay(), relay);
        QCOMPARE(target.playsDirectly(), direct);
    }

    static void createsSourceOfType()
    {
        ServerConfig server;
        server.host = QStringLiteral("tv.local");
        SourceConfig config = SourceConfig::fromServer(server);

        std::unique_ptr<Source> source(Source::create(config));
        QVERIFY(qobject_cast<TvheadendSource *>(source.get()));
        QCOMPARE(source->config(), config);
        QVERIFY(source->capabilities().record);

        config.type = SourceConfig::M3u;
        source.reset(Source::create(config));
        QVERIFY(qobject_cast<M3uSource *>(source.get()));
        QVERIFY(!source->capabilities().record);

        config.type = QStringLiteral("satellite");
        QVERIFY(!Source::create(config));
    }
};

QTEST_GUILESS_MAIN(SourceTest)

#include "test_source.moc"
