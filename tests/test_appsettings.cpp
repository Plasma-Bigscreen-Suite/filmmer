// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "appsettings.h"

#include "fakesecretstore.h"

#include <QFile>
#include <QGuiApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace
{
// An Xtream-style playlist carries the provider password in the query.
const QString s_playlist = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("http://iptv.example:8080/get.php?username=alice&password=hunter2&type=m3u");
const QString s_xmltv = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("http://iptv.example:8080/xmltv.php?username=alice&password=hunter2");
}

class AppSettingsTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    [[nodiscard]] QString fallbackPath() const
    {
        return m_dir.filePath(QStringLiteral("data/source-urls.json"));
    }

    // A settings object as on application start. The returned secret store
    // stays owned by it.
    std::unique_ptr<AppSettings> start(FakeSecretStore **secrets,
                                       const QHash<QString, QString> &entries = {},
                                       bool available = true,
                                       bool deferred = false)
    {
        auto store = std::make_unique<FakeSecretStore>();
        store->entries = entries;
        store->available = available;
        store->deferred = deferred;
        *secrets = store.get();

        return std::make_unique<AppSettings>(std::move(store), fallbackPath());
    }

    static QByteArray settingsFile()
    {
        QSettings settings;
        settings.sync();
        QFile file(settings.fileName());

        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    static QVariantMap m3uValues()
    {
        return {
            {QStringLiteral("backend"), QStringLiteral("m3u")},
            {QStringLiteral("playlistUrl"), s_playlist},
            {QStringLiteral("xmltvUrl"), s_xmltv},
        };
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("flimmer-test"));
        QCoreApplication::setApplicationName(QStringLiteral("appsettings"));
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_dir.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
    }

    void init()
    {
        QSettings().clear();
        QFile::remove(fallbackPath());
    }

    // Regression test: the addresses used to be written to the config file as they are.
    void savedConfigFileHasNoProviderPassword()
    {
        FakeSecretStore *secrets = nullptr;
        auto settings = start(&secrets);
        settings->save(m3uValues());

        QCOMPARE(settings->playlistUrl(), s_playlist);
        QVERIFY(settings->configured());
        QVERIFY(!settingsFile().isEmpty());
        QVERIFY(!settingsFile().contains("hunter2"));
        QVERIFY(!settingsFile().contains("get.php"));
    }

    void savedConfigFileHasNoProviderPasswordWithoutSecretStore()
    {
        FakeSecretStore *secrets = nullptr;
        auto settings = start(&secrets, {}, false);
        settings->save(m3uValues());

        QVERIFY(!settingsFile().contains("hunter2"));
        QVERIFY(QFile::exists(fallbackPath()));
        QVERIFY(!settings->secretStoreStatus().isEmpty());
        QVERIFY(!settings->secretStoreStatus().contains(QLatin1String("hunter2")));

        // The next start still has the playlist.
        settings = start(&secrets, {}, false);
        QCOMPARE(settings->playlistUrl(), s_playlist);
        QCOMPARE(settings->xmltvUrl(), s_xmltv);
        QVERIFY(settings->configured());
        QVERIFY(settings->credentialsReady());
    }

    void nextStartReadsTheAddressesFromTheSecretStore()
    {
        FakeSecretStore *secrets = nullptr;
        auto settings = start(&secrets);
        settings->save(m3uValues());
        const QHash<QString, QString> entries = secrets->entries;

        settings = start(&secrets, entries, true, true);

        // Counts as configured while waiting, so the app doesn't open the settings page.
        QVERIFY(settings->configured());
        QVERIFY(!settings->credentialsReady());
        QVERIFY(settings->playlistUrl().isEmpty());

        QSignalSpy ready(settings.get(), &AppSettings::credentialsReadyChanged);
        secrets->flush();

        QCOMPARE(ready.count(), 1);
        QVERIFY(settings->credentialsReady());
        QCOMPARE(settings->playlistUrl(), s_playlist);
        QCOMPARE(settings->xmltvUrl(), s_xmltv);
        QCOMPARE(settings->server().playlist().query(),
                 QStringLiteral("username=alice&password=hunter2&type=m3u"));
    }

    void migratesPlainTextAddressesOnStart()
    {
        {
            QSettings old;
            old.setValue(QStringLiteral("server/backend"), QStringLiteral("m3u"));
            old.setValue(QStringLiteral("server/playlistUrl"), s_playlist);
            old.setValue(QStringLiteral("server/xmltvUrl"), s_xmltv);
        }

        FakeSecretStore *secrets = nullptr;
        auto settings = start(&secrets);

        QCOMPARE(settings->playlistUrl(), s_playlist);
        QVERIFY(settings->credentialsReady());
        QVERIFY(!settingsFile().contains("hunter2"));
        QCOMPARE(secrets->entries.size(), 1);
    }

    void unreadableSecretStoreDoesNotLoseThePlaylist()
    {
        FakeSecretStore *secrets = nullptr;
        auto settings = start(&secrets);
        settings->save(m3uValues());
        const QHash<QString, QString> entries = secrets->entries;

        settings = start(&secrets, entries, false);

        // The app starts and says why the playlist is missing.
        QVERIFY(settings->credentialsReady());
        QVERIFY(!settings->configured());
        QVERIFY(!settings->secretStoreStatus().isEmpty());

        // Saving other settings meanwhile keeps the stored addresses.
        QVariantMap values = m3uValues();
        values[QStringLiteral("playlistUrl")] = QString();
        values[QStringLiteral("xmltvUrl")] = QString();
        values[QStringLiteral("guideDays")] = 7;
        settings->save(values);

        // Still there once the store is back.
        QCOMPARE(secrets->entries, entries);
        settings = start(&secrets, entries);
        QCOMPARE(settings->playlistUrl(), s_playlist);
        QCOMPARE(settings->guideDays(), 7);
    }

    void passwordStillComesFromTheSecretStore()
    {
        QSettings().setValue(QStringLiteral("server/username"), QStringLiteral("me"));

        FakeSecretStore *secrets = nullptr;
        auto settings = start(&secrets,
                              {{QStringLiteral("server-password"), QStringLiteral("secret")}},
                              true,
                              true);
        QVERIFY(!settings->credentialsReady());

        secrets->flush();
        QVERIFY(settings->credentialsReady());
        QVERIFY(settings->hasPassword());
        QCOMPARE(settings->server().password, QStringLiteral("secret"));

        settings->save({{QStringLiteral("password"), QStringLiteral("changed")}});
        secrets->flush();
        QCOMPARE(secrets->entries.value(QStringLiteral("server-password")),
                 QStringLiteral("changed"));
        QVERIFY(!settingsFile().contains("changed"));
    }
};

QTEST_MAIN(AppSettingsTest)
#include "test_appsettings.moc"
