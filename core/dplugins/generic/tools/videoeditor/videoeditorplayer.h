/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-23
 * Description : Video Editor player widget
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QMediaPlayer>
#include <QAudioOutput>
#include <QUrl>
#include <QWidget>

class QLabel;
class QToolButton;
class QSlider;
class QVideoFrame;

namespace DigikamGenericVideoEditorPlugin
{

/**
 * A simple video player widget used by the Video Editor dialog.
 * It provides playback control, position and volume. The video frames
 * are rendered on the CPU: the widget receives the raw frames from a
 * private video sink, and paints them itself with the orientation
 * detected by the digiKam media probe, like the Video Editor
 * thumbnails and previews already do.
 */
class VideoEditorPlayer : public QWidget
{
    Q_OBJECT

public:

    explicit VideoEditorPlayer(QWidget* const parent = nullptr);
    ~VideoEditorPlayer() override;

    void load(const QUrl& url);
    void setRotation(int degrees);
    void setSourceSize(int width, int height);

    bool   isPlaying() const;
    qint64 duration() const;
    qint64 position() const;

public Q_SLOTS:

    void togglePlay();
    void seek(qint64 msecs);
    void setVolume(int);

Q_SIGNALS:

    void signalDurationChanged(qint64 msecs);
    void signalPositionChanged(qint64 msecs);
    void signalPlayStateChanged(bool playing);
    void signalPlayerError(const QString& error);

private Q_SLOTS:

    void slotPlaybackStateChanged(QMediaPlayer::PlaybackState state);
    void slotPositionChanged(qint64 position);
    void slotDurationChanged(qint64 duration);
    void slotVideoFrameChanged(const QVideoFrame& frame);
    void slotHandlePlayerError(QMediaPlayer::Error error, const QString& errorString);

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace DigikamGenericVideoEditorPlugin
