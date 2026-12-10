// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sourceurlstore.h"

#include "secretstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <QSettings>

namespace
{
// QSettings group of the server settings.
const QString s_group = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("server");
// Where older versions kept the addresses in plain text.
const QString s_legacyPlaylistKey = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("playlistUrl");
const QString s_legacyXmltvKey = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("xmltvUrl");
// Records where the addresses are: s_inSecretStore, s_inFile or nothing.
const QString s_locationKey = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("urlStore");
const QString s_inSecretStore = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("secret-store");
const QString s_inFile = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("file");
// Name of the secret store entry holding both addresses.
const QString s_secretKey = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("source-urls");

QByteArray encode(const SourceUrls &urls)
{
    const QJsonObject object{
        {QStringLiteral("playlist"), urls.playlist},
        {QStringLiteral("xmltv"), urls.xmltv},
    };

    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool decode(const QByteArray &data, SourceUrls *urls)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject()) {
        return false;
    }

    const QJsonObject object = document.object();
    urls->playlist = object.value(QStringLiteral("playlist")).toString();
    urls->xmltv = object.value(QStringLiteral("xmltv")).toString();

    return true;
}
}

SourceUrlStore::SourceUrlStore(SecretStore *secrets, QString fallbackPath, QObject *parent)
    : QObject(parent)
    , m_secrets(secrets)
    , m_fallbackPath(std::move(fallbackPath))
{
}

void SourceUrlStore::load()
{
    ++m_generation;

    QString location;
    bool legacy = false;
    SourceUrls urls;

    {
        QSettings settings;
        settings.beginGroup(s_group);
        legacy = settings.contains(s_legacyPlaylistKey) || settings.contains(s_legacyXmltvKey);
        urls.playlist = settings.value(s_legacyPlaylistKey).toString();
        urls.xmltv = settings.value(s_legacyXmltvKey).toString();
        location = settings.value(s_locationKey).toString();
    }

    // Older versions: use the addresses right away and move them out of the config file.
    if (legacy) {
        Q_EMIT loaded(urls);
        store(urls);

        return;
    }

    if (location == s_inSecretStore) {
        loadFromSecretStore();

        return;
    }

    if (location == s_inFile && !readFile(&urls)) {
        setNotice(tr("The playlist address could not be read from %1").arg(m_fallbackPath));
    }

    Q_EMIT loaded(urls);
}

void SourceUrlStore::loadFromSecretStore()
{
    const int generation = m_generation;
    const QPointer<SourceUrlStore> self(this);

    m_secrets->read(
        s_secretKey,
        [self, generation](SecretStore::Result result, const QString &value, QString error) {
            if (!self || generation != self->m_generation) {
                return;
            }

            SourceUrls urls;

            if (result == SecretStore::Result::Ok && decode(value.toUtf8(), &urls)) {
                self->setNotice({});
                Q_EMIT self->loaded(urls);

                return;
            }

            if (result == SecretStore::Result::NotFound) {
                // Someone removed the entry (or the whole wallet); there is nothing left to read.
                setLocation({});
                self->setNotice(
                    tr("The playlist address is no longer in the secret store. "
                       "Please enter it again."));
            } else {
                if (result == SecretStore::Result::Ok) {
                    error = tr("unreadable entry");
                }

                // The entry stays where it is, so it is there again once the store can be read.
                qWarning() << "Reading the source addresses from the secret store failed:" << error;
                self->setNotice(tr("The playlist address is in the secret store, which can't be "
                                   "read right now (%1). Unlock it and restart Flimmer.")
                                    .arg(error));
            }

            Q_EMIT self->loaded({});
        });
}

void SourceUrlStore::store(const SourceUrls &urls)
{
    const int generation = ++m_generation;

    if (urls.isEmpty()) {
        clear();

        return;
    }

    const QPointer<SourceUrlStore> self(this);

    m_secrets->write(s_secretKey,
                     QString::fromUtf8(encode(urls)),
                     [self, generation, urls](SecretStore::Result result, const QString &error) {
                         if (!self || generation != self->m_generation) {
                             return;
                         }

                         if (result != SecretStore::Result::Ok) {
                             self->storeInFile(urls, error);

                             return;
                         }

                         setLocation(s_inSecretStore);
                         QFile::remove(self->m_fallbackPath);
                         self->setNotice({});
                     });
}

void SourceUrlStore::storeInFile(const SourceUrls &urls, const QString &secretStoreError)
{
    qWarning() << "Storing the source addresses in the secret store failed:" << secretStoreError;

    if (!writeFile(urls)) {
        setNotice(tr("The playlist address could not be saved and is only kept until Flimmer "
                     "is closed (%1)")
                      .arg(secretStoreError));

        return;
    }

    setLocation(s_inFile);
    setNotice(tr("No secret store is available (%1), so the playlist address is kept in %2, "
                 "which only you can read")
                  .arg(secretStoreError, m_fallbackPath));
}

void SourceUrlStore::clear()
{
    const bool inSecretStore =
        QSettings().value(s_group + QLatin1Char('/') + s_locationKey).toString() == s_inSecretStore;

    setLocation({});
    QFile::remove(m_fallbackPath);
    setNotice({});

    // Without the location the entry is never read again, so a failure here only leaves it unused.
    if (inSecretStore) {
        m_secrets->remove(s_secretKey, [](SecretStore::Result, const QString &) { });
    }
}

void SourceUrlStore::setLocation(const QString &location)
{
    QSettings settings;
    settings.beginGroup(s_group);
    settings.remove(s_legacyPlaylistKey);
    settings.remove(s_legacyXmltvKey);

    if (location.isEmpty()) {
        settings.remove(s_locationKey);
    } else {
        settings.setValue(s_locationKey, location);
    }

    settings.endGroup();
    settings.sync();
}

void SourceUrlStore::setNotice(const QString &notice)
{
    if (notice == m_notice) {
        return;
    }

    m_notice = notice;
    Q_EMIT noticeChanged();
}

bool SourceUrlStore::writeFile(const SourceUrls &urls) const
{
    if (!QDir().mkpath(QFileInfo(m_fallbackPath).absolutePath())) {
        return false;
    }

    QSaveFile file(m_fallbackPath);

    // Restrict the temporary file before anything is written to it; it becomes the real file.
    if (!file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        return false;
    }

    const QByteArray data = encode(urls);

    return file.write(data) == data.size() && file.commit();
}

bool SourceUrlStore::readFile(SourceUrls *urls) const
{
    QFile file(m_fallbackPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    return decode(file.readAll(), urls);
}
