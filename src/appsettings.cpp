// SPDX-FileCopyrightText: 2026 Jan Claußen <jan.claussen10@web.de>
//
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "appsettings.h"

#include "colorschemes.h"
#include "networkauth.h"
#include "secretstore.h"
#include "sourceurlstore.h"
#include "streambuffer.h"

#include <QPointer>
#include <QQmlEngine>
#include <QSettings>
#include <QStandardPaths>

namespace
{
const QString s_passwordKey = // NOLINT(bugprone-throwing-static-initialization)
    QStringLiteral("server-password");

constexpr int32_t kDefaultGuideDays = 14;
constexpr int32_t kDefaultTvhPort = 9981;
constexpr int32_t kMaxPort = 65535;
}

AppSettings *AppSettings::instance()
{
    static auto *s_instance =
        new AppSettings(std::make_unique<KeychainSecretStore>(),
                        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                            + QStringLiteral("/source-urls.json"));
    return s_instance;
}

AppSettings *AppSettings::create(QQmlEngine *, QJSEngine *)
{
    auto *self = instance();
    QQmlEngine::setObjectOwnership(self, QQmlEngine::CppOwnership);
    return self;
}

AppSettings::AppSettings(std::unique_ptr<SecretStore> secrets,
                         const QString &urlFallbackPath,
                         QObject *parent)
    : QObject(parent)
    , m_secrets(std::move(secrets))
    , m_urlStore(new SourceUrlStore(m_secrets.get(), urlFallbackPath, this))
{
    QSettings settings;

    settings.beginGroup(QStringLiteral("server"));

    m_server.backend =
        ServerConfig::backendFromString(settings.value(QStringLiteral("backend")).toString());

    m_server.host = settings.value(QStringLiteral("host")).toString();
    m_server.port = settings.value(QStringLiteral("port"), kDefaultTvhPort).toInt();
    m_server.https = settings.value(QStringLiteral("https"), false).toBool();
    m_server.username = settings.value(QStringLiteral("username")).toString();
    settings.endGroup();

    m_streamProfile =
        settings.value(QStringLiteral("playback/profile"), QStringLiteral("pass")).toString();

    m_guideDays =
        qBound(1, settings.value(QStringLiteral("guide/days"), 3).toInt(), kDefaultGuideDays);
    m_playbackBuffer =
        StreamBuffer::normalizeMode(settings.value(QStringLiteral("playback/buffer"), 2).toInt());

    m_stopInBackground = settings.value(QStringLiteral("playback/stopInBackground"), true).toBool();
    m_confirmQuit = settings.value(QStringLiteral("playback/confirmQuit"), true).toBool();
    m_lastChannel = settings.value(QStringLiteral("playback/lastChannel")).toString();

    m_colorScheme =
        settings.value(QStringLiteral("appearance/colorScheme"), ColorSchemes::s_default)
            .toString();
    m_colorSchemes = ColorSchemes::available();

    connect(m_urlStore, &SourceUrlStore::loaded, this, &AppSettings::applyLoadedUrls);
    connect(m_urlStore,
            &SourceUrlStore::noticeChanged,
            this,
            &AppSettings::secretStoreStatusChanged);

    NetworkAuth::setActiveServer(m_server);
    m_urlsPending = true;
    m_urlStore->load();
    loadPassword();
    m_credentialsReady = !m_passwordPending && !m_urlsPending;
}

AppSettings::~AppSettings() = default;

void AppSettings::setLastChannel(const QString &uuid)
{
    if (uuid == m_lastChannel) {
        return;
    }

    m_lastChannel = uuid;
    QSettings().setValue(QStringLiteral("playback/lastChannel"), uuid);
    Q_EMIT lastChannelChanged();
}

void AppSettings::applyColorScheme() const
{
    ColorSchemes::apply(m_colorScheme);
}

void AppSettings::previewColorScheme(const QString &id)
{
    ColorSchemes::apply(id);
}

void AppSettings::loadPassword()
{
    if (m_server.username.isEmpty()) {
        return;
    }

    m_passwordPending = true;
    const QPointer<AppSettings> self(this);

    m_secrets->read(s_passwordKey,
                    [self](SecretStore::Result result, const QString &value, const QString &error) {
                        if (!self) {
                            return;
                        }

                        if (result == SecretStore::Result::Ok) {
                            self->m_server.password = value;
                            self->setPasswordStatus({});
                        } else if (result == SecretStore::Result::Failed) {
                            qWarning() << "Reading password from secret store failed:" << error;
                            self->setPasswordStatus(tr("Secret store unavailable: %1").arg(error));
                        }

                        NetworkAuth::setActiveServer(self->m_server);
                        self->m_passwordPending = false;
                        Q_EMIT self->changed();
                        self->updateCredentialsReady();
                    });
}

void AppSettings::storePassword(const QString &password)
{
    const QPointer<AppSettings> self(this);
    const auto done = [self](SecretStore::Result result, const QString &error) {
        if (!self) {
            return;
        }

        if (result == SecretStore::Result::Ok) {
            self->setPasswordStatus({});
        } else {
            qWarning() << "Storing password in secret store failed:" << error;
            self->setPasswordStatus(
                tr("Password could not be stored securely and is kept for this session only (%1)")
                    .arg(error));
        }
    };

    if (password.isEmpty()) {
        m_secrets->remove(s_passwordKey, done);
    } else {
        m_secrets->write(s_passwordKey, password, done);
    }
}

void AppSettings::setPasswordStatus(const QString &status)
{
    if (status == m_passwordStatus) {
        return;
    }

    m_passwordStatus = status;
    Q_EMIT secretStoreStatusChanged();
}

QString AppSettings::secretStoreStatus() const
{
    QStringList lines{m_passwordStatus, m_urlStore->notice()};
    lines.removeAll(QString());

    return lines.join(QLatin1Char('\n'));
}

void AppSettings::applyLoadedUrls(const SourceUrls &urls)
{
    m_server.playlistUrl = urls.playlist;
    m_server.xmltvUrl = urls.xmltv;
    m_urlsPending = false;

    NetworkAuth::setActiveServer(m_server);
    Q_EMIT changed();
    updateCredentialsReady();
}

void AppSettings::updateCredentialsReady()
{
    const bool ready = !m_passwordPending && !m_urlsPending;
    if (ready == m_credentialsReady) {
        return;
    }

    m_credentialsReady = ready;
    Q_EMIT credentialsReadyChanged();
}

void AppSettings::save(const QVariantMap &values)
{
    const ServerConfig previous = m_server;

    m_server.backend = ServerConfig::backendFromString(
        values.value(QStringLiteral("backend"), backend()).toString());
    m_server.host = values.value(QStringLiteral("host"), m_server.host).toString().trimmed();
    m_server.port =
        qBound(1, values.value(QStringLiteral("port"), m_server.port).toInt(), kMaxPort);
    m_server.https = values.value(QStringLiteral("useHttps"), m_server.https).toBool();
    m_server.username =
        values.value(QStringLiteral("username"), m_server.username).toString().trimmed();
    m_server.playlistUrl =
        values.value(QStringLiteral("playlistUrl"), m_server.playlistUrl).toString().trimmed();
    m_server.xmltvUrl =
        values.value(QStringLiteral("xmltvUrl"), m_server.xmltvUrl).toString().trimmed();

    if (values.contains(QStringLiteral("password"))) {
        m_server.password = values.value(QStringLiteral("password")).toString();
    }

    if (m_server.username.isEmpty()) {
        m_server.password.clear();
    }

    m_streamProfile =
        values.value(QStringLiteral("streamProfile"), m_streamProfile).toString().trimmed();

    if (m_streamProfile.isEmpty()) {
        m_streamProfile = QStringLiteral("pass");
    }

    m_guideDays = qBound(1,
                         values.value(QStringLiteral("guideDays"), m_guideDays).toInt(),
                         kDefaultGuideDays);
    m_playbackBuffer = StreamBuffer::normalizeMode(
        values.value(QStringLiteral("playbackBuffer"), m_playbackBuffer).toInt());
    m_stopInBackground =
        values.value(QStringLiteral("stopInBackground"), m_stopInBackground).toBool();
    m_confirmQuit = values.value(QStringLiteral("confirmQuit"), m_confirmQuit).toBool();
    m_colorScheme = values.value(QStringLiteral("colorScheme"), m_colorScheme).toString();

    QSettings settings;
    settings.beginGroup(QStringLiteral("server"));
    settings.setValue(QStringLiteral("backend"), backend());
    settings.setValue(QStringLiteral("host"), m_server.host);
    settings.setValue(QStringLiteral("port"), m_server.port);
    settings.setValue(QStringLiteral("https"), m_server.https);
    settings.setValue(QStringLiteral("username"), m_server.username);
    settings.endGroup();
    settings.setValue(QStringLiteral("playback/profile"), m_streamProfile);
    settings.setValue(QStringLiteral("guide/days"), m_guideDays);
    settings.setValue(QStringLiteral("playback/buffer"), m_playbackBuffer);
    settings.setValue(QStringLiteral("playback/stopInBackground"), m_stopInBackground);
    settings.setValue(QStringLiteral("playback/confirmQuit"), m_confirmQuit);
    settings.setValue(QStringLiteral("appearance/colorScheme"), m_colorScheme);
    applyColorScheme();

    if (m_server.password != previous.password) {
        storePassword(m_server.password);
    }

    // While the stored addresses can't be read the fields show them empty; saving
    // other settings then leaves the stored ones alone.
    const SourceUrls urls{.playlist = m_server.playlistUrl, .xmltv = m_server.xmltvUrl};
    if (urls != SourceUrls{.playlist = previous.playlistUrl, .xmltv = previous.xmltvUrl}) {
        m_urlStore->store(urls);
        m_urlsPending = false;
        updateCredentialsReady();
    }

    NetworkAuth::setActiveServer(m_server);
    Q_EMIT changed();
    Q_EMIT saved(!(m_server == previous));
}
