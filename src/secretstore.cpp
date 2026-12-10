// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "secretstore.h"

#include <qt6keychain/keychain.h>

namespace
{
// All of Flimmer's entries live under this service name.
const QString s_service = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("flimmer");

SecretStore::Result resultOf(const QKeychain::Job *job)
{
    switch (job->error()) {
    case QKeychain::NoError:
        return SecretStore::Result::Ok;
    case QKeychain::EntryNotFound:
        return SecretStore::Result::NotFound;
    default:
        return SecretStore::Result::Failed;
    }
}

// Runs 'job' and hands its result to 'done'. The job deletes itself afterwards.
void run(QKeychain::Job *job, const QString &key, const SecretStore::WriteDone &done)
{
    job->setKey(key);
    QObject::connect(job, &QKeychain::Job::finished, job, [job, done] {
        done(resultOf(job), job->errorString());
    });
    job->start();
}
}

void KeychainSecretStore::read(const QString &key, ReadDone done)
{
    auto *job = new QKeychain::ReadPasswordJob(s_service);
    job->setKey(key);
    QObject::connect(job, &QKeychain::Job::finished, job, [job, done = std::move(done)] {
        const Result result = resultOf(job);
        done(result,
             result == Result::Ok ? job->textData() : QString(),
             result == Result::Failed ? job->errorString() : QString());
    });
    job->start();
}

void KeychainSecretStore::write(const QString &key, const QString &value, WriteDone done)
{
    auto *job = new QKeychain::WritePasswordJob(s_service);
    job->setTextData(value);
    run(job, key, [done = std::move(done)](Result result, const QString &error) {
        // Writing never legitimately reports a missing entry.
        done(result == Result::Ok ? Result::Ok : Result::Failed, error);
    });
}

void KeychainSecretStore::remove(const QString &key, WriteDone done)
{
    run(new QKeychain::DeletePasswordJob(s_service),
        key,
        [done = std::move(done)](Result result, const QString &error) {
            done(result == Result::Failed ? Result::Failed : Result::Ok, error);
        });
}
