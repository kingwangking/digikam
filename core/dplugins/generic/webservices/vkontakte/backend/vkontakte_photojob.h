/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2011-02-19
 * Description : a tool to export images to VKontakte web service
 *
 * Copyright (C) 2011-2015 by Alexander Potashev <aspotashev at gmail dot com>
 * Copyright (C) 2011-2022 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * This program is free software; you can redistribute it
 * and/or modify it under the terms of the GNU General
 * Public License as published by the Free Software Foundation;
 * either version 2, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * ============================================================ */

#pragma once

#include "vkontakte_jobs.h"

// Local includes

#include "vkontakte_userinfo.h"

namespace Vkontakte
{

// KJobWithSubjob::doKill will be inherited
class PhotoJob : public KJobWithSubjob
{
    Q_OBJECT

public:

    explicit PhotoJob(const QUrl& url);
    ~PhotoJob()           override;

    void start()          override;
    QImage photo() const;

private Q_SLOTS:

    void jobFinished();

private:

    // Disable
    explicit PhotoJob(QObject*) = delete;

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace Vkontakte
