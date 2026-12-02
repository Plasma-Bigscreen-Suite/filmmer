/*
 * SPDX-FileCopyrightText: 2026 shreyasajj
 *
 * SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#ifndef SOURCECONFIG_H
#define SOURCECONFIG_H

#include "serverconfig.h"

#include <QLatin1StringView>
#include <QString>
#include <QVariantMap>

// Settings of one source of channels, which TvhBackend hands to the Source of
// that type. Secrets (the password) are kept apart from the plain 'fields'.
struct SourceConfig {
    // Values of 'type'.
    static constexpr QLatin1StringView Tvheadend{"tvheadend"};
    static constexpr QLatin1StringView M3u{"m3u"};

    QString type;
    QString name;
    QVariantMap fields;
    QVariantMap secrets;

    [[nodiscard]] QString field(const QString &key) const
    {
        return fields.value(key).toString();
    }

    [[nodiscard]] QString secret(const QString &key) const
    {
        return secrets.value(key).toString();
    }

    [[nodiscard]] bool isValid() const;

    // TVHeadend and M3U settings in the form their code uses, and back.
    [[nodiscard]] ServerConfig serverConfig() const;
    static SourceConfig fromServer(const ServerConfig &server);

    bool operator==(const SourceConfig &other) const = default;
};

#endif // SOURCECONFIG_H
