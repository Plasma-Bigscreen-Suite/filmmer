/*
 * SPDX-FileCopyrightText: 2026 shreyasajj
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef FAKESERVER_H
#define FAKESERVER_H

#include <QHash>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

// An HTTP server on the loopback address for tests. It serves scripted replies
// and remembers what it was asked, so code that talks to a server can be tested
// without a network.
class FakeServer : public QObject
{
public:
    // Called for each complete request (head and body) with its number (from 0).
    using Handler = std::function<void(QTcpSocket *, const QByteArray &request, int number)>;

    explicit FakeServer(Handler handler)
        : m_handler(std::move(handler))
    {
        if (!m_server.listen(QHostAddress::LocalHost)) {
            qFatal("Cannot listen on the loopback address");
        }

        connect(&m_server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
                    read(socket);
                });
                connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
                    m_partial.remove(socket);
                    socket->deleteLater();
                });
            }
        });
    }

    // Open connections would otherwise report their end to members that are gone.
    ~FakeServer() override
    {
        const QList<QTcpSocket *> sockets = m_server.findChildren<QTcpSocket *>();

        for (QTcpSocket *socket : sockets) {
            socket->disconnect(this);
        }
    }

    Q_DISABLE_COPY_MOVE(FakeServer)

    [[nodiscard]] QUrl url(const QString &path = QStringLiteral("/stream")) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path));
    }

    [[nodiscard]] quint16 port() const
    {
        return m_server.serverPort();
    }

    [[nodiscard]] QList<QByteArray> requests() const
    {
        return m_requests;
    }

    // "/api/epg/events/grid" of "POST /api/epg/events/grid?x=1 HTTP/1.1".
    static QString path(const QByteArray &request)
    {
        return target(request).path();
    }

    static QUrlQuery query(const QByteArray &request)
    {
        return QUrlQuery(target(request));
    }

    // Header names are case-insensitive; their values retain their original bytes.
    static QByteArray header(const QByteArray &request, const QByteArray &name)
    {
        const QByteArray head = request.left(request.indexOf("\r\n\r\n"));

        for (const QByteArray &line : head.split('\n')) {
            const qsizetype colon = line.indexOf(':');

            if (colon >= 0 && line.left(colon).compare(name, Qt::CaseInsensitive) == 0) {
                return line.mid(colon + 1).trimmed();
            }
        }

        return {};
    }

    static QByteArray body(const QByteArray &request)
    {
        const qsizetype end = request.indexOf("\r\n\r\n");

        return end < 0 ? QByteArray() : request.mid(end + 4);
    }

    // A complete reply that closes the connection.
    static void reply(QTcpSocket *socket,
                      const QByteArray &body,
                      const QByteArray &type = "application/json",
                      int status = 200)
    {
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: " + type
                      + "\r\nContent-Length: " + QByteArray::number(body.size())
                      + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
    }

private:
    static QUrl target(const QByteArray &request)
    {
        const QList<QByteArray> words = request.left(request.indexOf("\r\n")).split(' ');

        return words.size() < 2 ? QUrl() : QUrl(QString::fromLatin1(words.at(1)));
    }

    static qsizetype contentLength(const QByteArray &head)
    {
        for (const QByteArray &line : head.split('\n')) {
            const QByteArray trimmed = line.trimmed();

            if (trimmed.toLower().startsWith("content-length:")) {
                return trimmed.mid(15).trimmed().toLongLong();
            }
        }

        return 0;
    }

    // Requests can arrive in pieces (a POST's body after its head); the handler only
    // gets complete ones.
    void read(QTcpSocket *socket)
    {
        QByteArray &data = m_partial[socket];
        data += socket->readAll();

        for (;;) {
            const qsizetype headEnd = data.indexOf("\r\n\r\n");

            if (headEnd < 0) {
                return;
            }

            const qsizetype size = headEnd + 4 + contentLength(data.left(headEnd));

            if (data.size() < size) {
                return;
            }

            const QByteArray request = data.left(size);
            data.remove(0, size);
            m_requests.append(request);
            m_handler(socket, request, int(m_requests.size()) - 1);

            if (!m_partial.contains(socket)) {
                return;
            }
        }
    }

    QTcpServer m_server;
    Handler m_handler;
    QList<QByteArray> m_requests;
    QHash<QTcpSocket *, QByteArray> m_partial;
};

#endif // FAKESERVER_H
