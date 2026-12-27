// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "streamrecorder.h"

#include "fakeserver.h"
#include "streamproxy.h"

#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTest>

namespace
{
// Packets of a live stream, which the server never ends.
QByteArray stream()
{
    QByteArray data;

    for (int i = 0; i < 50; ++i) {
        QByteArray packet(188, char('a' + (i % 26)));
        packet[0] = 0x47;
        data += packet;
    }

    return data;
}

void unauthorized(QTcpSocket *socket)
{
    socket->write(
        "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"x\"\r\nContent-Length: "
        "0\r\n\r\n");
}

// What the player does when it plays the recording: reads it from the recorder's address.
class Reader
{
public:
    explicit Reader(const QUrl &url)
    {
        m_socket.connectToHost(url.host(), quint16(url.port()));
        QObject::connect(&m_socket, &QTcpSocket::connected, &m_socket, [this, url]() {
            m_socket.write("GET " + url.path().toLatin1() + " HTTP/1.1\r\n\r\n");
        });
        QObject::connect(&m_socket, &QTcpSocket::readyRead, &m_socket, [this]() {
            m_response += m_socket.readAll();
        });
    }

    [[nodiscard]] QByteArray body() const
    {
        const qsizetype end = m_response.indexOf("\r\n\r\n");

        return end < 0 ? QByteArray() : m_response.mid(end + 4);
    }

private:
    QTcpSocket m_socket;
    QByteArray m_response;
};
}

class StreamRecorderTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    static void initTestCase()
    {
        // The recordings go to a test directory instead of the user's videos.
        QStandardPaths::setTestModeEnabled(true);
    }

    // Pausing a stream that needs a login: the player plays it from the relay, which
    // answers the challenge, and the recorder records the relay's address.
    static void recordsRelayedStreamWithLogin()
    {
        const QByteArray data = stream();
        FakeServer server([&](QTcpSocket *socket, const QByteArray &request, int) {
            if (FakeServer::header(request, "Authorization") != "Basic dXNlcjpzZWNyZXQ=") {
                unauthorized(socket);

                return;
            }

            socket->write("HTTP/1.1 200 OK\r\nContent-Type: video/mp2t\r\n\r\n" + data);
        });
        StreamProxy proxy;
        const QUrl relayed =
            proxy.relay(server.url(), QStringLiteral("user"), QStringLiteral("secret"), 0);

        StreamRecorder recorder;
        QSignalSpy failed(&recorder, &StreamRecorder::failed);
        recorder.start(relayed, QStringLiteral("Das Erste"));

        QVERIFY(recorder.recording());
        QVERIFY(recorder.url().isValid());
        QVERIFY(!recorder.url().toString().contains(QLatin1String("secret")));

        Reader reader(recorder.url());
        QTRY_COMPARE(reader.body().size(), data.size());
        QCOMPARE(reader.body(), data);
        QVERIFY(failed.isEmpty());

        recorder.stop();
        QVERIFY(!recorder.recording());
        QVERIFY(recorder.url().isEmpty());
    }

    // The recorder has no credentials of its own; a stream that needs a login has to
    // come from the relay.
    static void neverAnswersChallenge()
    {
        FakeServer server([](QTcpSocket *socket, const QByteArray &, int) {
            unauthorized(socket);
        });

        StreamRecorder recorder;
        QSignalSpy failed(&recorder, &StreamRecorder::failed);
        recorder.start(server.url(), QStringLiteral("Das Erste"));

        QTRY_COMPARE(failed.size(), 1);
        QVERIFY(!server.requests().isEmpty());

        for (const QByteArray &request : server.requests()) {
            QVERIFY(FakeServer::header(request, "Authorization").isEmpty());
        }
    }

    static void failsWithoutAddress()
    {
        StreamRecorder recorder;
        QSignalSpy failed(&recorder, &StreamRecorder::failed);
        recorder.start(QUrl(), QStringLiteral("Das Erste"));

        QCOMPARE(failed.size(), 1);
        QVERIFY(!recorder.recording());
        QVERIFY(recorder.url().isEmpty());
    }
};

QTEST_GUILESS_MAIN(StreamRecorderTest)

#include "test_streamrecorder.moc"
