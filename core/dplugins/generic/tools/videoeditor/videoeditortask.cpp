/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-23
 * Description : Video Editor thread and task
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "videoeditortask.h"

// Qt includes

#include <QImage>
#include <QPainter>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QTransform>

// Local includes

#include "videothumbdecoder.h"
#include "videothumbwriter.h"

namespace DigikamGenericVideoEditorPlugin
{

namespace
{

/**
 * Render the filmstrip of the media with the FFmpeg based thumbnail decoder.
 * Return a null image when the media cannot be decoded or when cancelled.
 */
QImage renderFilmstrip(const QString& path,
                       const std::function<bool()>& cancelled)
{
    VideoThumbDecoder decoder(path);

    if (!decoder.getInitialized())
    {
        return QImage();
    }

    const int duration = decoder.getDuration();     // In seconds.

    if (duration <= 0)
    {
        return QImage();
    }

    QImage strip(FilmstripTiles * FilmstripTileW, FilmstripTileH,
                 QImage::Format_RGB32);
    strip.fill(Qt::black);

    // The frames of the filmstrip must show the orientation stored in the
    // container, like the player does: a vertical video must appear vertical
    // in the timeline and in the start/end frame previews.

    const VideoEditInfo info    = VideoEditWriter::probeVideo(path);
    const int rotation = info.valid ? info.rotationDegrees : 0;

    QPainter painter(&strip);

    // A frame must be decoded before the first seek.

    decoder.decodeVideoFrame();

    for (int i = 0 ; i < FilmstripTiles ; ++i)
    {
        if (cancelled())
        {
            return QImage();
        }

        const int timePoint = (duration * i) / FilmstripTiles;

        decoder.seek(timePoint);
        decoder.decodeVideoFrame();

        VideoFrame frame;

        decoder.getScaledVideoFrame(FilmstripTileH, true, frame);

        QImage image;
        VideoThumbWriter writer;

        writer.writeFrame(frame, image);

        if (!image.isNull())
        {
            if (rotation != 0)
            {
                image = image.transformed(QTransform().rotate(rotation),
                                          Qt::SmoothTransformation);
            }

            const QRect cell(i * FilmstripTileW, 0, FilmstripTileW, FilmstripTileH);
            const QSize scaled = image.size().scaled(cell.size(), Qt::KeepAspectRatio);
            const QRect target(cell.center() - QPoint(scaled.width()  / 2,
                                                     scaled.height() / 2),
                               scaled);

            painter.drawImage(target, image);
        }
    }

    return strip;
}

} // namespace

class Q_DECL_HIDDEN VideoEditorTask::Private
{
public:

    Private() = default;

public:

    VideoEditSettings settings;
    bool              cancel = false;
};

VideoEditorTask::VideoEditorTask(QObject* const parent, const VideoEditSettings& settings)
    : ActionJob(parent),
      d        (new Private)
{
    d->settings = settings;
}

void VideoEditorTask::run()
{
    ActionJob::run();     // To customize thread name.

    VideoEditResult result = VideoEditWriter::trimVideo(
                                 d->settings,
                                 [this](int percent)
                                 {
                                     Q_EMIT signalProgress(percent);
                                 },
                                 [this]() -> bool
                                 {
                                     return d->cancel;
                                 }
                             );

    Q_EMIT signalTrimDone(result);
    Q_EMIT signalDone();
}

void VideoEditorTask::slotCancel()
{
    d->cancel = true;
}

// ---------------------------------------------------------------------

class Q_DECL_HIDDEN VideoEditorThumbTask::Private
{
public:

    Private() = default;

public:

    QString path;
    bool    cancel = false;
};

VideoEditorThumbTask::VideoEditorThumbTask(QObject* const parent, const QString& path)
    : ActionJob(parent),
      d        (new Private)
{
    d->path = path;
}

void VideoEditorThumbTask::run()
{
    ActionJob::run();     // To customize thread name.

    QImage strip;

    if (!d->cancel)
    {
        strip = renderFilmstrip(d->path,
                                [this]() -> bool
                                {
                                    return d->cancel;
                                });
    }

    Q_EMIT signalStripReady(strip);
    Q_EMIT signalDone();
}

void VideoEditorThumbTask::slotCancel()
{
    d->cancel = true;
}

// ---------------------------------------------------------------------

class Q_DECL_HIDDEN VideoEditorPreviewTask::Private
{
public:

    Private() = default;

public:

    QString           path;
    qint64            timeMSecs = 0;
    VideoEditSettings settings;
    bool              cancel    = false;
};

VideoEditorPreviewTask::VideoEditorPreviewTask(QObject* const parent,
                                               const QString& path,
                                               qint64 timeMSecs,
                                               const VideoEditSettings& settings)
    : ActionJob(parent),
      d        (new Private)
{
    d->path      = path;
    d->timeMSecs = timeMSecs;
    d->settings  = settings;
}

void VideoEditorPreviewTask::run()
{
    ActionJob::run();     // To customize thread name.

    QImage frame;

    if (!d->cancel)
    {
        frame = VideoEditWriter::renderPreviewFrame(d->path, d->timeMSecs, d->settings);
    }

    Q_EMIT signalPreviewReady(frame);
    Q_EMIT signalDone();
}

void VideoEditorPreviewTask::slotCancel()
{
    d->cancel = true;
}

// ---------------------------------------------------------------------

class Q_DECL_HIDDEN VideoEditorThread::Private
{
public:

    Private() = default;
};

VideoEditorThread::VideoEditorThread(QObject* const parent)
    : ActionThreadBase(parent),
      d               (new Private)
{
    qRegisterMetaType<Digikam::VideoEditResult>();
    qRegisterMetaType<QImage>();
}

VideoEditorThread::~VideoEditorThread()
{
    cancel();
    wait();
    delete d;
}

void VideoEditorThread::trimVideo(const VideoEditSettings& settings)
{
    // The action thread runs the job loop only when it is started.

    if (!isRunning())
    {
        start();
    }

    VideoEditorTask* const t = new VideoEditorTask(this, settings);

    connect(t, SIGNAL(signalProgress(int)),
            this, SIGNAL(signalProgress(int)));

    connect(t, SIGNAL(signalTrimDone(Digikam::VideoEditResult)),
            this, SIGNAL(signalTrimDone(Digikam::VideoEditResult)));

    connect(this, SIGNAL(signalCancelTask()),
            t, SLOT(slotCancel()), Qt::QueuedConnection);

    ActionJobCollection collection;
    collection.insert(t, 0);
    appendJobs(collection);
}

void VideoEditorThread::generateFilmstrip(const QString& path)
{
    // The action thread runs the job loop only when it is started.

    if (!isRunning())
    {
        start();
    }

    VideoEditorThumbTask* const t = new VideoEditorThumbTask(this, path);

    connect(t, SIGNAL(signalStripReady(QImage)),
            this, SIGNAL(signalStripReady(QImage)));

    connect(this, SIGNAL(signalCancelTask()),
            t, SLOT(slotCancel()), Qt::QueuedConnection);

    ActionJobCollection collection;
    collection.insert(t, 0);
    appendJobs(collection);
}

void VideoEditorThread::renderPreview(const QString& path,
                                      qint64 timeMSecs,
                                      const VideoEditSettings& settings)
{
    // The action thread runs the job loop only when it is started.

    if (!isRunning())
    {
        start();
    }

    VideoEditorPreviewTask* const t = new VideoEditorPreviewTask(this, path, timeMSecs, settings);

    connect(t, SIGNAL(signalPreviewReady(QImage)),
            this, SIGNAL(signalPreviewReady(QImage)));

    connect(this, SIGNAL(signalCancelTask()),
            t, SLOT(slotCancel()), Qt::QueuedConnection);

    ActionJobCollection collection;
    collection.insert(t, 0);
    appendJobs(collection);
}

void VideoEditorThread::cancel()
{
    if (isRunning())
    {
        Q_EMIT signalCancelTask();
    }

    ActionThreadBase::cancel();
}

} // namespace DigikamGenericVideoEditorPlugin

#include "moc_videoeditortask.cpp"
