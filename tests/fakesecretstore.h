/*
 * SPDX-FileCopyrightText: 2026 shreyasajj
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef FAKESECRETSTORE_H
#define FAKESECRETSTORE_H

#include "secretstore.h"

#include <QHash>
#include <QList>

#include <functional>

// An in-memory secret store for tests. 'available = false' behaves like a
// missing or locked system store; 'deferred' holds answers until flush().
class FakeSecretStore : public SecretStore
{
public:
    QHash<QString, QString> entries;
    bool available = true;
    bool deferred = false;
    int reads = 0;
    int writes = 0;

    void read(const QString &key, ReadDone done) override
    {
        ++reads;
        answer([this, key, done] {
            if (!available) {
                done(Result::Failed, {}, unavailable());
            } else if (!entries.contains(key)) {
                done(Result::NotFound, {}, {});
            } else {
                done(Result::Ok, entries.value(key), {});
            }
        });
    }

    void write(const QString &key, const QString &value, WriteDone done) override
    {
        ++writes;
        answer([this, key, value, done] {
            if (!available) {
                done(Result::Failed, unavailable());
                return;
            }

            entries.insert(key, value);
            done(Result::Ok, {});
        });
    }

    void remove(const QString &key, WriteDone done) override
    {
        answer([this, key, done] {
            if (!available) {
                done(Result::Failed, unavailable());
                return;
            }

            entries.remove(key);
            done(Result::Ok, {});
        });
    }

    // Answers the held requests in order.
    void flush()
    {
        while (!m_pending.isEmpty()) {
            m_pending.takeFirst()();
        }
    }

private:
    static QString unavailable()
    {
        return QStringLiteral("No keychain service available");
    }

    void answer(const std::function<void()> &reply)
    {
        if (deferred) {
            m_pending.append(reply);
        } else {
            reply();
        }
    }

    QList<std::function<void()>> m_pending;
};

#endif // FAKESECRETSTORE_H
