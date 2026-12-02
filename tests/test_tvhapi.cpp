// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "tvhapi.h"

#include "fakeserver.h"

#include <QCryptographicHash>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTest>

namespace
{
const QByteArray s_realm = "tvheadend";
const QByteArray s_nonce = "dcd98b7102dd2f0e8b11d0f600bfb0c0";

QByteArray md5(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex();
}

QByteArray header(const QByteArray &request, const QByteArray &name)
{
    for (const QByteArray &line : request.left(request.indexOf("\r\n\r\n")).split('\n')) {
        if (line.toLower().startsWith(name.toLower() + ':')) {
            return line.mid(name.size() + 1).trimmed();
        }
    }

    return {};
}

// The fields of a "Digest a="b", c=d" header.
QHash<QByteArray, QByteArray> digestFields(const QByteArray &authorization)
{
    static const QRegularExpression field(QStringLiteral(R"re((\w+)=(?:"([^"]*)"|([^,\s]*)))re"));
    QHash<QByteArray, QByteArray> fields;
    auto it = field.globalMatch(QString::fromLatin1(authorization.mid(7)));

    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        const QString value = match.captured(2).isNull() ? match.captured(3) : match.captured(2);
        fields.insert(match.captured(1).toLatin1(), value.toLatin1());
    }

    return fields;
}

// Whether 'request' carries a valid digest answer (RFC 7616, MD5, qop=auth) for the login.
bool validDigest(const QByteArray &request, const QByteArray &user, const QByteArray &password)
{
    const QByteArray authorization = header(request, "Authorization");

    if (!authorization.startsWith("Digest ")) {
        return false;
    }

    const QHash<QByteArray, QByteArray> f = digestFields(authorization);
    const QByteArray method = request.left(request.indexOf(' '));
    const QByteArray ha1 = md5(user + ':' + s_realm + ':' + password);
    const QByteArray ha2 = md5(method + ':' + f.value("uri"));
    const QByteArray expected = md5(ha1 + ':' + s_nonce + ':' + f.value("nc") + ':'
                                    + f.value("cnonce") + ':' + f.value("qop") + ':' + ha2);

    return f.value("username") == user && f.value("nonce") == s_nonce
        && f.value("response") == expected;
}

void challenge(QTcpSocket *socket, const QByteArray &scheme)
{
    const QByteArray value = scheme == "Basic"
        ? "Basic realm=\"" + s_realm + '"'
        : "Digest realm=\"" + s_realm + "\", qop=\"auth\", nonce=\"" + s_nonce + '"';
    socket->write("HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: " + value
                  + "\r\nContent-Length: 0\r\n\r\n");
}

// A server behind a login with 'scheme' ("Basic" or "Digest") for me/secret.
FakeServer::Handler loginWith(const QByteArray &scheme)
{
    return [scheme](QTcpSocket *socket, const QByteArray &request, int) {
        const bool ok = scheme == "Basic"
            ? header(request, "Authorization") == "Basic " + QByteArray("me:secret").toBase64()
            : validDigest(request, "me", "secret");

        if (!ok) {
            challenge(socket, scheme);

            return;
        }

        FakeServer::reply(socket, R"({"name":"Tvheadend"})");
    };
}

ServerConfig serverOn(const FakeServer &server, const QString &password = QStringLiteral("secret"))
{
    ServerConfig config;
    config.host = QStringLiteral("127.0.0.1");
    config.port = server.port();
    config.username = QStringLiteral("me");
    config.password = password;

    return config;
}

ApiResult get(TvhApi &api, const QString &path)
{
    ApiResult result;
    bool done = false;
    api.get(path, {}, [&](const ApiResult &r) {
        result = r;
        done = true;
    });

    if (!QTest::qWaitFor(
            [&]() {
                return done;
            },
            10000)) {
        result.error = QStringLiteral("no answer");
    }

    return result;
}
}

// TvhApi answering the server's login challenge (Basic or Digest) with the login of
// the configured server.
class TvhApiTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    static void answersChallenge_data()
    {
        QTest::addColumn<QByteArray>("scheme");
        QTest::newRow("basic") << QByteArray("Basic");
        // TVHeadend's default.
        QTest::newRow("digest") << QByteArray("Digest");
    }

    static void answersChallenge()
    {
        QFETCH(QByteArray, scheme);
        FakeServer server(loginWith(scheme));
        TvhApi api;
        api.setServer(serverOn(server));

        const ApiResult result = get(api, QStringLiteral("api/serverinfo"));

        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(result.json().object().value(QLatin1String("name")).toString(),
                 QStringLiteral("Tvheadend"));
        // Asked once without the login, then once with it.
        QCOMPARE(server.requests().size(), 2);
    }

    // A wrong password is tried once, not until the server locks the user out.
    static void triesWrongPasswordOnce_data()
    {
        answersChallenge_data();
    }

    static void triesWrongPasswordOnce()
    {
        QFETCH(QByteArray, scheme);
        FakeServer server(loginWith(scheme));
        TvhApi api;
        api.setServer(serverOn(server, QStringLiteral("wrong")));

        const ApiResult result = get(api, QStringLiteral("api/serverinfo"));

        QVERIFY(!result.ok);
        QCOMPARE(result.httpStatus, 401);
        QCOMPARE(server.requests().size(), 2);
    }

    static void postsWithLogin()
    {
        FakeServer server(loginWith("Digest"));
        TvhApi api;
        api.setServer(serverOn(server));
        ApiResult result;
        bool done = false;
        QUrlQuery form;
        form.addQueryItem(QStringLiteral("limit"), QStringLiteral("1"));

        api.post(QStringLiteral("api/epg/events/grid"), form, [&](const ApiResult &r) {
            result = r;
            done = true;
        });

        QTRY_VERIFY(done);
        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(FakeServer::body(server.requests().constLast()), QByteArray("limit=1"));
    }

    // "Test connection" checks the login of the settings being edited, not the saved one.
    static void probesWithGivenLogin()
    {
        FakeServer server(loginWith("Digest"));
        TvhApi api;
        api.setServer(serverOn(server, QStringLiteral("old")));
        ApiResult result;
        bool done = false;

        api.probe(serverOn(server), QStringLiteral("api/serverinfo"), [&](const ApiResult &r) {
            result = r;
            done = true;
        });

        QTRY_VERIFY(done);
        QVERIFY2(result.ok, qPrintable(result.error));
    }

    // What the settings page and the notifications show for a failed request.
    static void describesHttpErrors_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("error");

        QTest::newRow("forbidden")
            << 403 << QStringLiteral("Access denied – the user lacks permission on the server");
        QTest::newRow("not found") << 404 << QStringLiteral("Not found (/api/serverinfo)");
    }

    static void describesHttpErrors()
    {
        QFETCH(int, status);
        QFETCH(QString, error);

        FakeServer server([status](QTcpSocket *socket, const QByteArray &, int) {
            FakeServer::reply(socket, "{}", "application/json", status);
        });
        TvhApi api;
        api.setServer(serverOn(server));

        const ApiResult result = get(api, QStringLiteral("api/serverinfo"));

        QVERIFY(!result.ok);
        QCOMPARE(result.httpStatus, status);
        QCOMPARE(result.error, error);
    }

    static void describesRefusedConnection()
    {
        ServerConfig config;
        config.host = QStringLiteral("127.0.0.1");
        config.port = 1;
        TvhApi api;
        api.setServer(config);

        const ApiResult result = get(api, QStringLiteral("api/serverinfo"));

        QVERIFY(!result.ok);
        QCOMPARE(result.httpStatus, 0);
        QCOMPARE(result.error,
                 QStringLiteral("Connection refused – is the server running on that port?"));
    }

    // A guide or playlist on another host never gets the server's login, even when it asks.
    static void sendsNoLoginToOtherHost()
    {
        FakeServer server(loginWith("Basic"));
        TvhApi api;
        ServerConfig config = serverOn(server);
        config.host = QStringLiteral("tvheadend.invalid");
        api.setServer(config);
        ApiResult result;
        bool done = false;

        api.get(server.url(QStringLiteral("/epg.xml")), [&](const ApiResult &r) {
            result = r;
            done = true;
        });

        QTRY_VERIFY(done);
        QCOMPARE(result.httpStatus, 401);
        QCOMPARE(server.requests().size(), 1);
        QVERIFY(header(server.requests().first(), "Authorization").isEmpty());
    }

    // A new refresh drops the requests of the old one without calling their callbacks.
    static void abortAllDropsCallbacks()
    {
        // Never answers.
        FakeServer server([](QTcpSocket *, const QByteArray &, int) { });
        TvhApi api;
        api.setServer(serverOn(server));
        int calls = 0;

        api.get(QStringLiteral("api/serverinfo"), {}, [&](const ApiResult &) {
            ++calls;
        });
        QTRY_COMPARE(server.requests().size(), 1);

        api.abortAll();
        QTest::qWait(200);

        QCOMPARE(calls, 0);
    }
};

QTEST_GUILESS_MAIN(TvhApiTest)

#include "test_tvhapi.moc"
