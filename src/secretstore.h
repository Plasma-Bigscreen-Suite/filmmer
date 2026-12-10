/*
 * SPDX-FileCopyrightText: 2026 shreyasajj
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef SECRETSTORE_H
#define SECRETSTORE_H

#include <QString>

#include <cstdint>
#include <functional>

// Asynchronous access to named entries in a secret store. AppSettings keeps
// the server password and the source addresses in it; KeychainSecretStore is
// the system one, tests use a fake.
class SecretStore
{
public:
    enum class Result : std::uint8_t {
        Ok,
        NotFound,
        Failed,
    };

    // 'value' is only set for Result::Ok, 'error' only for Result::Failed.
    using ReadDone = std::function<void(Result result, const QString &value, const QString &error)>;
    using WriteDone = std::function<void(Result result, const QString &error)>;

    SecretStore() = default;
    virtual ~SecretStore() = default;
    SecretStore(const SecretStore &) = delete;
    SecretStore &operator=(const SecretStore &) = delete;
    SecretStore(SecretStore &&) = delete;
    SecretStore &operator=(SecretStore &&) = delete;

    // Each call runs 'done' exactly once, possibly before it returns.
    virtual void read(const QString &key, ReadDone done) = 0;
    virtual void write(const QString &key, const QString &value, WriteDone done) = 0;
    // Removing an entry that doesn't exist reports Result::Ok.
    virtual void remove(const QString &key, WriteDone done) = 0;
};

// The system secret store (KWallet or the Secret Service) through QtKeychain.
class KeychainSecretStore : public SecretStore
{
public:
    void read(const QString &key, ReadDone done) override;
    void write(const QString &key, const QString &value, WriteDone done) override;
    void remove(const QString &key, WriteDone done) override;
};

#endif // SECRETSTORE_H
