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

#include "vkontakte_photojob.h"

// Qt includes

#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

// Local includes

#include "digikam_debug.h"

namespace Vkontakte
{

class Q_DECL_HIDDEN PhotoJob::Private
{
public:

    QUrl   url;
    QImage photo;
};

PhotoJob::PhotoJob(const QUrl& url)
    : d(new Private)
{
    d->url = url;
}

PhotoJob::~PhotoJob()
{
    delete d;
}

void PhotoJob::start()
{
    qCDebug(DIGIKAM_WEBSERVICES_LOG) << "Starting photo download" << d->url;

    QNetworkAccessManager* const netMngr = new QNetworkAccessManager(this);
    QNetworkReply* const job            = netMngr->get(QNetworkRequest(d->url));
    m_job                               = job;

    connect(job, SIGNAL(finished()),
            this, SLOT(jobFinished()));
}

void PhotoJob::jobFinished()
{
    QNetworkReply* const job = m_job;

    if (!job)
    {
        return;
    }

    if (job->error() != QNetworkReply::NoError)
    {
        setError(job->error());
        setErrorText(job->errorString());
        qCWarning(DIGIKAM_WEBSERVICES_LOG) << "Job error:" << job->errorString();
    }
    else
    {
        d->photo = QImage::fromData(job->readAll());
    }

    job->deleteLater();

    emitResult();

    m_job = nullptr;
}

QImage PhotoJob::photo() const
{
    return d->photo;
}

} // namespace Vkontakte
