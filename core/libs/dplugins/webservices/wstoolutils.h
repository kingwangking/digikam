/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2014-09-12
 * Description : Web Service tool utils methods
 *
 * SPDX-FileCopyrightText: 2014-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QSettings>
#include <QString>
#include <QStringList>
#include <QDir>
#include <QUrl>
#include <QByteArray>
#include <QNetworkRequest>

// Local includes

#include "digikam_export.h"

namespace Digikam
{

class DIGIKAM_EXPORT WSToolUtils
{
public:

    WSToolUtils()  = default;
    ~WSToolUtils() = default;

    static QString decodeKey(const QString& key);

    /**
     * Generates random string.
     */
    static QString randomString(const int& length);

    static QDir makeTemporaryDir(const char* prefix);
    static void removeTemporaryDir(const char* prefix);

    static QSettings* getOauthSettings(QObject* const parent);

    static void saveToken(const QString& name, const QString& token);

    static QString readToken(const QString& name);

    static void clearToken(const QString& name);

    /**
     * Manage user-defined OAuth client credentials for web services.
     * Users can provide their own credentials for example when the shared digiKam API key
     * is blocked by the web service provider (as with Google, see bug #490397).
     * Returns a list of two strings (client ID, client secret) or an empty list if not set.
     */
    static void saveUserCredentials(const QString& name, const QString& clientId, const QString& clientSecret);

    static QStringList readUserCredentials(const QString& name);

    static bool hasUserCredentials(const QString& name);

    /**
     * Returns an User-Agent string based on digiKam version and project url.
     * See bug #527581.
     */
    static QByteArray userAgent();

    /**
     * Returns a network request including a dedicated User-Agent based on digiKam version and project url.
     * See bug #527581.
     */
    static QNetworkRequest createRequestWithUserAgent(const QUrl& url);

private:

    static QString oauthConfigFile();
    static QString possibleCharacters();
};

} // namespace Digikam
