// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "networkauth.h"

#include "fakeserver.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTest>

// Checks which HTTP origins may receive the sources' credentials.
class NetworkAuthTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void sourceCredentialsStayOnTheirOrigin_data()
    {
        QTest::addColumn<bool>("sameOrigin");
        QTest::newRow("configured origin") << true;
        QTest::newRow("another port") << false;
    }

    void sourceCredentialsStayOnTheirOrigin()
    {
        QFETCH(bool, sameOrigin);

        FakeServer configured([](QTcpSocket *, const QByteArray &, int) { });
        FakeServer challenged([](QTcpSocket *socket, const QByteArray &request, int) {
            if (request.toLower().contains("authorization:")) {
                FakeServer::reply(socket, "ok", "text/plain");

                return;
            }

            socket->write(
                "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic "
                "realm=\"test\"\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
        });
        NetworkAuth::setCredentials({{.origin = sameOrigin ? challenged.url() : configured.url(),
                                      .username = QStringLiteral("test-user"),
                                      .password = QStringLiteral("test-password")}});
        QNetworkAccessManager network;
        NetworkAuth::install(&network);
        QNetworkReply *reply = network.get(QNetworkRequest(challenged.url()));

        QVERIFY(QTest::qWaitFor([reply] {
            return reply->isFinished();
        }));
        QVERIFY(!challenged.requests().isEmpty());

        bool sentCredentials = false;

        for (const QByteArray &request : challenged.requests()) {
            sentCredentials |= request.toLower().contains("authorization:");
        }

        QCOMPARE(sentCredentials, sameOrigin);
        reply->deleteLater();
        NetworkAuth::setCredentials({});
    }

    void explicitCredentialsStayOnTheirOriginAfterRedirect()
    {
        FakeServer other([](QTcpSocket *socket, const QByteArray &request, int) {
            if (request.toLower().contains("authorization:")) {
                FakeServer::reply(socket, "ok", "text/plain");

                return;
            }

            socket->write(
                "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic "
                "realm=\"other\"\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
        });
        FakeServer origin([&](QTcpSocket *socket, const QByteArray &, int) {
            socket->write("HTTP/1.1 302 Found\r\nLocation: " + other.url().toEncoded()
                          + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            socket->disconnectFromHost();
        });
        QNetworkAccessManager network;
        NetworkAuth::install(&network);
        QNetworkReply *reply = network.get(QNetworkRequest(origin.url()));
        NetworkAuth::setReplyCredentials(reply,
                                         QStringLiteral("test-user"),
                                         QStringLiteral("test-password"));

        QVERIFY(QTest::qWaitFor([reply] {
            return reply->isFinished();
        }));
        QVERIFY(!other.requests().isEmpty());

        for (const QByteArray &request : other.requests()) {
            QVERIFY(!request.toLower().contains("authorization:"));
        }

        reply->deleteLater();
    }
};

QTEST_GUILESS_MAIN(NetworkAuthTest)
#include "test_networkauth.moc"
