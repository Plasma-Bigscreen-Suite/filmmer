// SPDX-FileCopyrightText: 2026 shreyasajj
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "sourceurlstore.h"

#include "fakesecretstore.h"

#include <QCoreApplication>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace
{
// Xtream-style addresses with the provider password in the query.
const SourceUrls s_urls{
    .playlist =
        QStringLiteral("http://iptv.example:8080/get.php?username=alice&password=hunter2&type=m3u"),
    .xmltv = QStringLiteral("http://iptv.example:8080/xmltv.php?username=alice&password=hunter2"),
};
}

class SourceUrlStoreTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    [[nodiscard]] QString fallbackPath() const
    {
        return m_dir.filePath(QStringLiteral("data/source-urls.json"));
    }

    static QByteArray settingsFile()
    {
        QSettings settings;
        settings.sync();
        QFile file(settings.fileName());

        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    static QString location()
    {
        return QSettings().value(QStringLiteral("server/urlStore")).toString();
    }

    static void writeLegacy(const SourceUrls &urls)
    {
        QSettings settings;
        settings.setValue(QStringLiteral("server/host"), QStringLiteral("tv.local"));
        settings.setValue(QStringLiteral("server/playlistUrl"), urls.playlist);
        settings.setValue(QStringLiteral("server/xmltvUrl"), urls.xmltv);
    }

    static bool hasLegacy()
    {
        const QSettings settings;

        return settings.contains(QStringLiteral("server/playlistUrl"))
            || settings.contains(QStringLiteral("server/xmltvUrl"));
    }

    // Loads with a fresh store, as on the next start, and returns what it emitted.
    SourceUrls loadAgain(FakeSecretStore *secrets)
    {
        SourceUrlStore store(secrets, fallbackPath());
        QSignalSpy loaded(&store, &SourceUrlStore::loaded);
        store.load();
        secrets->flush();
        [&] {
            QCOMPARE(loaded.count(), 1);
        }();

        return loaded.isEmpty() ? SourceUrls() : loaded.first().first().value<SourceUrls>();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("flimmer-test"));
        QCoreApplication::setApplicationName(QStringLiteral("sourceurlstore"));
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_dir.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
        qRegisterMetaType<SourceUrls>();
    }

    void init()
    {
        QSettings().clear();
        QFile::remove(fallbackPath());
    }

    void storesInSecretStoreAndLoadsBack()
    {
        FakeSecretStore secrets;
        SourceUrlStore store(&secrets, fallbackPath());
        store.store(s_urls);

        QCOMPARE(location(), QStringLiteral("secret-store"));
        QVERIFY(!settingsFile().contains("hunter2"));
        QVERIFY(!settingsFile().contains("iptv.example"));
        QVERIFY(!QFile::exists(fallbackPath()));
        QVERIFY(store.notice().isEmpty());

        QCOMPARE(loadAgain(&secrets), s_urls);
    }

    void loadWaitsForTheSecretStore()
    {
        FakeSecretStore secrets;
        SourceUrlStore(&secrets, fallbackPath()).store(s_urls);

        secrets.deferred = true;
        SourceUrlStore store(&secrets, fallbackPath());
        QSignalSpy loaded(&store, &SourceUrlStore::loaded);
        store.load();
        QCOMPARE(loaded.count(), 0);

        secrets.flush();
        QCOMPARE(loaded.count(), 1);
        QCOMPARE(loaded.first().first().value<SourceUrls>(), s_urls);
    }

    void migratesPlainTextAddresses()
    {
        writeLegacy(s_urls);
        QVERIFY(settingsFile().contains("hunter2"));

        FakeSecretStore secrets;
        SourceUrlStore store(&secrets, fallbackPath());
        QSignalSpy loaded(&store, &SourceUrlStore::loaded);
        store.load();

        // The addresses are usable right away, then moved.
        QCOMPARE(loaded.count(), 1);
        QCOMPARE(loaded.first().first().value<SourceUrls>(), s_urls);
        QVERIFY(!hasLegacy());
        QVERIFY(!settingsFile().contains("hunter2"));
        QCOMPARE(location(), QStringLiteral("secret-store"));
        QCOMPARE(QSettings().value(QStringLiteral("server/host")).toString(),
                 QStringLiteral("tv.local"));

        // Running it again changes nothing.
        QCOMPARE(loadAgain(&secrets), s_urls);
        QCOMPARE(secrets.writes, 1);
    }

    void migrationRemovesPlainTextOnlyAfterTheWrite()
    {
        writeLegacy(s_urls);

        FakeSecretStore secrets;
        secrets.deferred = true;
        SourceUrlStore store(&secrets, fallbackPath());
        store.load();

        // Still in flight: the old copy is the only one.
        QVERIFY(hasLegacy());

        secrets.flush();
        QVERIFY(!hasLegacy());
        QCOMPARE(secrets.entries.size(), 1);
    }

    void migrationRepeatsAfterAnInterruption()
    {
        // A previous start wrote the secret store but stopped before cleaning up.
        FakeSecretStore secrets;
        SourceUrlStore(&secrets, fallbackPath()).store(s_urls);
        writeLegacy(s_urls);

        QCOMPARE(loadAgain(&secrets), s_urls);
        QVERIFY(!hasLegacy());
        QCOMPARE(location(), QStringLiteral("secret-store"));
        QCOMPARE(loadAgain(&secrets), s_urls);
    }

    void failedMigrationKeepsThePlainTextCopy()
    {
        writeLegacy(s_urls);

        // Neither a secret store nor a writable place for the file.
        QFile blocker(m_dir.filePath(QStringLiteral("blocker")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        const QString unwritable = m_dir.filePath(QStringLiteral("blocker/source-urls.json"));

        FakeSecretStore secrets;
        secrets.available = false;

        for (int start = 0; start < 2; ++start) {
            SourceUrlStore store(&secrets, unwritable);
            QSignalSpy loaded(&store, &SourceUrlStore::loaded);
            store.load();

            QCOMPARE(loaded.count(), 1);
            QCOMPARE(loaded.first().first().value<SourceUrls>(), s_urls);
            QVERIFY(hasLegacy());
            QVERIFY(!store.notice().isEmpty());
            QVERIFY(!store.notice().contains(QLatin1String("hunter2")));
        }

        QVERIFY(location().isEmpty());
        QVERIFY(blocker.remove());
    }

    void fallsBackToAPrivateFileWithoutSecretStore()
    {
        writeLegacy(s_urls);

        FakeSecretStore secrets;
        secrets.available = false;
        SourceUrlStore store(&secrets, fallbackPath());
        QSignalSpy notice(&store, &SourceUrlStore::noticeChanged);
        store.load();

        QVERIFY(!hasLegacy());
        QVERIFY(!settingsFile().contains("hunter2"));
        QCOMPARE(location(), QStringLiteral("file"));
        QCOMPARE(notice.count(), 1);
        QVERIFY(store.notice().contains(fallbackPath()));
        QVERIFY(!store.notice().contains(QLatin1String("hunter2")));

        QVERIFY(QFile::exists(fallbackPath()));
        const QFileDevice::Permissions others = QFileDevice::ReadGroup | QFileDevice::WriteGroup
            | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther
            | QFileDevice::ExeOther;
        QCOMPARE(QFile::permissions(fallbackPath()) & others, QFileDevice::Permissions());

        // The next start reads the file without asking the secret store.
        const int reads = secrets.reads;
        QCOMPARE(loadAgain(&secrets), s_urls);
        QCOMPARE(secrets.reads, reads);
    }

    void movesFromTheFileToTheSecretStoreOnTheNextSave()
    {
        FakeSecretStore secrets;
        secrets.available = false;
        SourceUrlStore store(&secrets, fallbackPath());
        store.store(s_urls);
        QCOMPARE(location(), QStringLiteral("file"));

        secrets.available = true;
        store.store(s_urls);

        QCOMPARE(location(), QStringLiteral("secret-store"));
        QVERIFY(!QFile::exists(fallbackPath()));
        QVERIFY(store.notice().isEmpty());
        QCOMPARE(loadAgain(&secrets), s_urls);
    }

    void unreadableSecretStoreKeepsTheEntry()
    {
        FakeSecretStore secrets;
        SourceUrlStore(&secrets, fallbackPath()).store(s_urls);

        secrets.available = false;
        SourceUrlStore store(&secrets, fallbackPath());
        QSignalSpy loaded(&store, &SourceUrlStore::loaded);
        store.load();

        QCOMPARE(loaded.count(), 1);
        QVERIFY(loaded.first().first().value<SourceUrls>().isEmpty());
        QVERIFY(!store.notice().isEmpty());
        QCOMPARE(location(), QStringLiteral("secret-store"));

        // Once the store is back, so are the addresses.
        secrets.available = true;
        QCOMPARE(loadAgain(&secrets), s_urls);
    }

    void missingEntryIsForgotten()
    {
        FakeSecretStore secrets;
        SourceUrlStore(&secrets, fallbackPath()).store(s_urls);
        secrets.entries.clear();

        SourceUrlStore store(&secrets, fallbackPath());
        QSignalSpy loaded(&store, &SourceUrlStore::loaded);
        store.load();

        QCOMPARE(loaded.count(), 1);
        QVERIFY(loaded.first().first().value<SourceUrls>().isEmpty());
        QVERIFY(!store.notice().isEmpty());
        QVERIFY(location().isEmpty());
    }

    void emptyAddressesRemoveTheStoredOnes()
    {
        FakeSecretStore secrets;
        SourceUrlStore store(&secrets, fallbackPath());
        store.store(s_urls);
        store.store({});

        QVERIFY(secrets.entries.isEmpty());
        QVERIFY(location().isEmpty());
        QVERIFY(!QFile::exists(fallbackPath()));
        QVERIFY(loadAgain(&secrets).isEmpty());
    }

    void emptyLegacyAddressesNeedNoSecretStore()
    {
        // TVHeadend setups of older versions saved empty addresses.
        writeLegacy({});

        FakeSecretStore secrets;
        QVERIFY(loadAgain(&secrets).isEmpty());
        QVERIFY(!hasLegacy());
        QCOMPARE(secrets.reads + secrets.writes, 0);
    }

    void newerAddressesWinOverAPendingRead()
    {
        FakeSecretStore secrets;
        SourceUrlStore(&secrets, fallbackPath()).store(s_urls);

        secrets.deferred = true;
        SourceUrlStore store(&secrets, fallbackPath());
        QSignalSpy loaded(&store, &SourceUrlStore::loaded);
        store.load();

        const SourceUrls newer{.playlist = QStringLiteral("http://other.example/list.m3u"),
                               .xmltv = {}};
        store.store(newer);
        secrets.flush();

        QCOMPARE(loaded.count(), 0);
        secrets.deferred = false;
        QCOMPARE(loadAgain(&secrets), newer);
    }
};

QTEST_GUILESS_MAIN(SourceUrlStoreTest)
#include "test_sourceurlstore.moc"
