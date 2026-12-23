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

#pragma once

// Local includes

#include "actionthreadbase.h"
#include "videoeditwriter.h"

using namespace Digikam;

namespace DigikamGenericVideoEditorPlugin
{

/**
 * Filmstrip constants shared by the thread, the dialog and the timeline widget.
 */
const int FilmstripTiles = 40;   ///< Number of thumbnails in the timeline filmstrip.
const int FilmstripTileW  = 128; ///< Tile width in the strip image, in pixels.
const int FilmstripTileH  = 72;  ///< Tile height in the strip image, in pixels.

class VideoEditorTask : public ActionJob
{
    Q_OBJECT

public:

    explicit VideoEditorTask(QObject* const parent, const VideoEditSettings& settings);

Q_SIGNALS:

    void signalProgress(int percent);
    void signalTrimDone(const Digikam::VideoEditResult& result);

public Q_SLOTS:

    void slotCancel();

protected:

    void run() override;

private:

    class Private;
    Private* const d = nullptr;
};

// ---------------------------------------------------------------------

/**
 * A job to render the filmstrip of the media as a single strip image:
 * FilmstripTiles thumbnails joined horizontally in one QImage.
 * A null image is emitted when the media cannot be decoded.
 */
class VideoEditorThumbTask : public ActionJob
{
    Q_OBJECT

public:

    explicit VideoEditorThumbTask(QObject* const parent, const QString& path);

Q_SIGNALS:

    void signalStripReady(const QImage& strip);

public Q_SLOTS:

    void slotCancel();

protected:

    void run() override;

private:

    class Private;
    Private* const d = nullptr;
};

// ---------------------------------------------------------------------

/**
 * A job to render a preview frame of the media at the play-head position,
 * with the rotation and the video adjustments of the settings applied.
 * A null image is emitted when the frame cannot be decoded.
 */
class VideoEditorPreviewTask : public ActionJob
{
    Q_OBJECT

public:

    VideoEditorPreviewTask(QObject* const parent,
                           const QString& path,
                           qint64 timeMSecs,
                           const VideoEditSettings& settings);

Q_SIGNALS:

    void signalPreviewReady(const QImage& frame);

public Q_SLOTS:

    void slotCancel();

protected:

    void run() override;

private:

    class Private;
    Private* const d = nullptr;
};

// ---------------------------------------------------------------------

class VideoEditorThread : public ActionThreadBase
{
    Q_OBJECT

public:

    explicit VideoEditorThread(QObject* const parent = nullptr);
    ~VideoEditorThread() override;

    void trimVideo(const VideoEditSettings& settings);
    void generateFilmstrip(const QString& path);
    void renderPreview(const QString& path,
                       qint64 timeMSecs,
                       const VideoEditSettings& settings);
    void cancel() override;

Q_SIGNALS:

    void signalProgress(int percent);
    void signalTrimDone(const Digikam::VideoEditResult& result);
    void signalStripReady(const QImage& strip);
    void signalPreviewReady(const QImage& frame);

    /**
     * Signal to emit to sub-tasks to cancel processing.
     */
    void signalCancelTask();

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace DigikamGenericVideoEditorPlugin
