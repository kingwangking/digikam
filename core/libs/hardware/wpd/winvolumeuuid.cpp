/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-12
 * Description : Native Windows volume UUID lookup implementation
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "winvolumeuuid.h"

#ifdef Q_OS_WIN

// Qt includes

#include <QDir>
#include <QString>

// Windows includes

#include <windows.h>

namespace Digikam
{

namespace
{

/**
 * @return The native volume GUID of the drive mounted at the given root
 * path, like {XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}, or a null string
 * when the drive has no volume name.
 */
QString s_volumeGUIDForRootPath(const QString& nativeRootPath)
{
    wchar_t buffer[MAX_PATH + 1] = {};

    if (!GetVolumeNameForVolumeMountPointW((LPCWSTR)nativeRootPath.utf16(), buffer, MAX_PATH + 1))
    {
        return QString();
    }

    const QString name  = QString::fromWCharArray(buffer);
    const int     open  = name.indexOf(QLatin1Char('{'));
    const int     close = name.indexOf(QLatin1Char('}'), open);

    if ((open < 0) || (close < open))
    {
        return QString();
    }

    return name.mid(open, close - open + 1);
}

} // namespace

QString nativeVolumeUUID(const QString& path)
{
    const QString cleanPath = QDir::fromNativeSeparators(path);

    if (cleanPath.isEmpty())
    {
        return QString();
    }

    const DWORD driveMask = GetLogicalDrives();

    // The volume hosting the path is the drive with the matching root
    // path prefix, and the returned UUID is the same native volume GUID
    // as the enumeration reports.

    for (int i = 0 ; i < 26 ; ++i)
    {
        if (!(driveMask & (1u << i)))
        {
            continue;
        }

        const QString letter     = QString(QLatin1Char(char('A' + i)));
        const QString nativeRoot = letter + QLatin1String(":\\");
        const QString rootPath   = letter + QLatin1String(":/");

        if (!cleanPath.startsWith(rootPath, Qt::CaseInsensitive))
        {
            continue;
        }

        return s_volumeGUIDForRootPath(nativeRoot);
    }

    return QString();
}

} // namespace Digikam

#endif // Q_OS_WIN
