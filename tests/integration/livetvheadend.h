/*
 * SPDX-FileCopyrightText: 2026 shreyasajj
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef LIVETVHEADEND_H
#define LIVETVHEADEND_H

#include "serverconfig.h"
#include "streamproxy.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTest>
#include <QUrl>

#include <memory>

// The TVHeadend of tests/integration/tvheadend, which the integration tests talk to.
// Its address and login come from FLIMMER_TEST_TVHEADEND, for example
// "http://flimmer:flimmer-test@127.0.0.1:9981"; without it the tests are skipped.
namespace LiveTvheadend
{
// The channels the server is set up with, in the order Flimmer shows them; "Test Off"
// is disabled.
inline QStringList channelNames()
{
    return {QStringLiteral("Test One"), QStringLiteral("Test Two"), QStringLiteral("Test Zero")};
}

inline QUrl address()
{
    return QUrl(qEnvironmentVariable("FLIMMER_TEST_TVHEADEND"));
}

// The server's address without the login, plus 'path'.
inline QUrl url(const QString &path)
{
    QUrl url = address().adjusted(QUrl::RemoveUserInfo | QUrl::RemovePath);
    url.setPath(path);

    return url;
}

// The server as a TVHeadend source; 'password' replaces the right one.
inline ServerConfig tvheadend(const QString &password = {})
{
    const QUrl url = address();
    ServerConfig server;
    server.host = url.host();
    server.port = url.port(9981);
    server.username = url.userName();
    server.password = password.isEmpty() ? url.password() : password;

    return server;
}

// The playlist and guide the server makes of its channels, as an M3U source.
inline ServerConfig m3u(const QString &password = {})
{
    ServerConfig server = tvheadend(password);
    server.backend = ServerConfig::Backend::M3u;
    server.playlistUrl = url(QStringLiteral("/playlist/channels.m3u")).toString();
    server.xmltvUrl = url(QStringLiteral("/xmltv/channels")).toString();

    return server;
}

// Reads a stream like the player does, from where the relay serves it.
class Reader
{
public:
    explicit Reader(const QUrl &url)
        : m_reply(m_manager.get(QNetworkRequest(url)))
    {
        QObject::connect(m_reply.get(), &QNetworkReply::readyRead, m_reply.get(), [this]() {
            m_data += m_reply->readAll();
        });
    }

    [[nodiscard]] QByteArray data() const
    {
        return m_data;
    }

private:
    QNetworkAccessManager m_manager;
    std::unique_ptr<QNetworkReply> m_reply;
    QByteArray m_data;
};

// Plays 'upstream' through the relay with the login and checks that MPEG-TS
// packets arrive.
inline void checkStreamPlays(const QUrl &upstream, const QString &username, const QString &password)
{
    StreamProxy proxy;
    const QUrl relayed = proxy.relay(upstream, username, password, 0);
    QVERIFY(relayed.isValid());
    QVERIFY(!relayed.toString().contains(password));

    // A second of the test picture is far more than this.
    constexpr int packets = 100;
    Reader reader(relayed);
    QTRY_VERIFY_WITH_TIMEOUT(reader.data().size() >= 188 * packets, 30000);

    const QByteArray data = reader.data();
    const qsizetype first = data.indexOf(char(0x47));
    QVERIFY(first >= 0 && first < 188);

    for (int i = 0; i < packets - 1; ++i) {
        QCOMPARE(int(data.at(first + (i * 188))), 0x47);
    }
}
}

#define SKIP_WITHOUT_TVHEADEND()                                                                   \
    if (!LiveTvheadend::address().isValid()) {                                                     \
        QSKIP(                                                                                     \
            "Set FLIMMER_TEST_TVHEADEND to run against the TVHeadend of "                          \
            "tests/integration/tvheadend");                                                        \
    }

#endif // LIVETVHEADEND_H
