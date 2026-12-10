/*
 * SPDX-FileCopyrightText: 2026 shreyasajj
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef SOURCEURLSTORE_H
#define SOURCEURLSTORE_H

#include <QObject>
#include <QString>

class SecretStore;

// The playlist and guide addresses of an M3U source.
struct SourceUrls {
    QString playlist;
    QString xmltv;

    [[nodiscard]] bool isEmpty() const
    {
        return playlist.isEmpty() && xmltv.isEmpty();
    }

    bool operator==(const SourceUrls &other) const = default;
};

// Keeps the source addresses for AppSettings. They often carry the provider's
// user name and password (e.g. Xtream "get.php?username=…&password=…"), so they
// go to the secret store and never to the config file. When no secret store
// can take them they go to 'fallbackPath', a file only the user can read.
// The config file only records where they are ("server/urlStore"). Older
// versions kept them in the config file; load() moves them out of it.
class SourceUrlStore : public QObject
{
    Q_OBJECT

public:
    SourceUrlStore(SecretStore *secrets, QString fallbackPath, QObject *parent = nullptr);

    // Emits loaded() once: right away when the addresses are in the config
    // file, in the fallback file or not stored, else when the secret store
    // answers. Addresses still in the config file are then stored the new way.
    void load();

    // Stores 'urls' in the secret store, or in the fallback file if that
    // fails. The previous copy is only removed once the new one is written.
    // Empty addresses remove the stored ones. A load() still waiting for the
    // secret store is dropped, since these addresses are newer.
    void store(const SourceUrls &urls);

    // A user-visible explanation when the addresses couldn't be read or stored
    // securely, otherwise empty.
    [[nodiscard]] QString notice() const
    {
        return m_notice;
    }

Q_SIGNALS:
    void loaded(const SourceUrls &urls);
    void noticeChanged();

private:
    void loadFromSecretStore();
    void storeInFile(const SourceUrls &urls, const QString &secretStoreError);
    void clear();
    static void setLocation(const QString &location);
    void setNotice(const QString &notice);
    [[nodiscard]] bool writeFile(const SourceUrls &urls) const;
    [[nodiscard]] bool readFile(SourceUrls *urls) const;

    SecretStore *m_secrets;
    QString m_fallbackPath;
    // Bumped by every load() and store(); answers for an older one are ignored.
    int m_generation = 0;
    QString m_notice;
};

#endif // SOURCEURLSTORE_H
