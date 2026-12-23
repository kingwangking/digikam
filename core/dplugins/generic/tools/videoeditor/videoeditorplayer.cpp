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

#include "videoeditorplayer.h"

// Qt includes

#include <QAudioOutput>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QMediaPlayer>
#include <QPainter>
#include <QPaintEvent>
#include <QSizeF>
#include <QSlider>
#include <QMediaMetaData>
#include <QToolButton>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoFrame>
#include <QVideoSink>

// KDE includes

#include <klocalizedstring.h>

// Local includes

#include "digikam_debug.h"

#include "digikam_globals.h"
#include "videoeditortimeline.h"

namespace DigikamGenericVideoEditorPlugin
{

/**
 * A simple widget that paints the last video frame delivered by the
 * media player, centered and scaled to fit the widget rectangle with
 * the aspect ratio preserved.
 */
class Q_DECL_HIDDEN VideoSurfaceWidget : public QWidget
{
public:

    explicit VideoSurfaceWidget(QWidget* const parent)
        : QWidget(parent)
    {
        setMinimumHeight(240);
    }

    void setFrame(const QImage& frame)
    {
        m_frame = frame;
        update();
    }

protected:

    void paintEvent(QPaintEvent*) override
    {
        if (m_frame.isNull())
        {
            return;
        }

        QPainter painter(this);

        const QSize scaled = m_frame.size().scaled(size(), Qt::KeepAspectRatio);

        const QRect target((width()  - scaled.width())  / 2,
                           (height() - scaled.height()) / 2,
                           scaled.width(),
                           scaled.height());

        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(target, m_frame);
    }

private:

    QImage m_frame;
};

class Q_DECL_HIDDEN VideoEditorPlayer::Private
{

public:

    Private() = default;

public:

    VideoSurfaceWidget*  surface   = nullptr;

    QMediaPlayer*        player    = nullptr;
    QAudioOutput*        audio     = nullptr;
    QVideoSink*          videoSink = nullptr;

    QToolButton*         playBtn   = nullptr;
    QSlider*             volume    = nullptr;
    QLabel*              timeLabel = nullptr;

    int                  rotation  = 0;   ///< Orientation from the media probe, clockwise.
    int                  sourceWidth  = 0; ///< Raw media width from the media probe.
    int                  sourceHeight = 0; ///< Raw media height from the media probe.
    int                  displayRotation = 0; ///< Rotation applied to the frames for the display.

    QSizeF               deliveredFrameSize;   ///< Size of the last video frame delivered by the back-end.
    int                  deliveredRotation = -1;///< Rotation metadata of the last delivered video frame, -1 when unknown.
    QString              lastOrientationLog;    ///< Signature of the last traced orientation resolution.
};

VideoEditorPlayer::VideoEditorPlayer(QWidget* const parent)
    : QWidget(parent),
      d      (new Private)
{
    const int spacing = Digikam::layoutSpacing();

    d->surface = new VideoSurfaceWidget(this);

    d->player    = new QMediaPlayer(this);
    d->audio     = new QAudioOutput(this);
    d->videoSink = new QVideoSink(this);

    d->player->setAudioOutput(d->audio);
    d->player->setVideoOutput(d->videoSink);

    // The Qt Multimedia back-ends deliver the raw video frames: the
    // container orientation is exposed in the media metadata, but it is
    // not applied to the delivered frames, and the rotation applied as
    // a video item transform does not render a correct display with the
    // raw frames (bug 398467). The frames are rendered on the CPU:
    // the widget converts them to images, rotates them with the
    // orientation detected by the digiKam media probe, and paints them
    // itself. The orientation source is the same than the Video Editor
    // thumbnails and previews, which already render correctly.

    d->audio->setVolume(0.8);

    d->playBtn   = new QToolButton(this);
    d->playBtn->setIcon(QIcon::fromTheme(QLatin1String("media-playback-start")));
    d->playBtn->setToolTip(i18n("Play/Pause"));

    d->volume    = new QSlider(Qt::Horizontal, this);
    d->volume->setRange(0, 100);
    d->volume->setValue(80);
    d->volume->setMaximumWidth(120);
    d->volume->setToolTip(i18n("Volume"));

    d->timeLabel = new QLabel(this);
    d->timeLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    QHBoxLayout* const ctlBox = new QHBoxLayout();
    ctlBox->setSpacing(spacing);
    ctlBox->addWidget(d->playBtn);
    ctlBox->addStretch(10);
    ctlBox->addWidget(d->timeLabel);
    ctlBox->addWidget(d->volume);

    QVBoxLayout* const vbx = new QVBoxLayout(this);
    vbx->setContentsMargins(0, 0, 0, 0);
    vbx->setSpacing(spacing);
    vbx->addWidget(d->surface, 10);
    vbx->addLayout(ctlBox);
    setLayout(vbx);

    connect(d->playBtn, SIGNAL(clicked()),
            this, SLOT(togglePlay()));

    connect(d->volume, SIGNAL(valueChanged(int)),
            this, SLOT(setVolume(int)));

    connect(d->player, SIGNAL(playbackStateChanged(QMediaPlayer::PlaybackState)),
            this, SLOT(slotPlaybackStateChanged(QMediaPlayer::PlaybackState)));

    connect(d->player, SIGNAL(positionChanged(qint64)),
            this, SLOT(slotPositionChanged(qint64)));

    connect(d->player, SIGNAL(durationChanged(qint64)),
            this, SLOT(slotDurationChanged(qint64)));

    connect(d->player, SIGNAL(errorOccurred(QMediaPlayer::Error,QString)),
            this, SLOT(slotHandlePlayerError(QMediaPlayer::Error,QString)));

    // The delivered video frames are the ground truth: they are the
    // exact contents painted by the widget, after the rotation decided
    // from the media probe.

    connect(d->videoSink, &QVideoSink::videoFrameChanged,
            this, &VideoEditorPlayer::slotVideoFrameChanged);
}

VideoEditorPlayer::~VideoEditorPlayer()
{
    delete d;
}

void VideoEditorPlayer::load(const QUrl& url)
{
    d->player->stop();
    d->player->setSource(url);
    d->timeLabel->setText(QLatin1String("00:00.0 / 00:00.0"));

    d->deliveredFrameSize = QSizeF();
    d->deliveredRotation  = -1;

    d->surface->setFrame(QImage());
}

void VideoEditorPlayer::setRotation(int degrees)
{
    // Store the orientation detected in the container by the digiKam
    // media probe, clockwise. It is applied to the delivered frames in
    // slotVideoFrameChanged().

    d->rotation = degrees;
}

void VideoEditorPlayer::setSourceSize(int width, int height)
{
    d->sourceWidth  = width;
    d->sourceHeight = height;
}

bool VideoEditorPlayer::isPlaying() const
{
    return (d->player->playbackState() == QMediaPlayer::PlayingState);
}

qint64 VideoEditorPlayer::duration() const
{
    return d->player->duration();
}

qint64 VideoEditorPlayer::position() const
{
    return d->player->position();
}

void VideoEditorPlayer::togglePlay()
{
    if (isPlaying())
    {
        d->player->pause();
    }
    else
    {
        d->player->play();
    }
}

void VideoEditorPlayer::seek(qint64 msecs)
{
    d->player->setPosition(qMax<qint64>(0, msecs));
}

void VideoEditorPlayer::setVolume(int vol)
{
    d->audio->setVolume((qreal)vol / 100.0);
}

void VideoEditorPlayer::slotPlaybackStateChanged(QMediaPlayer::PlaybackState state)
{
    d->playBtn->setIcon(QIcon::fromTheme((state == QMediaPlayer::PlayingState)
                              ? QLatin1String("media-playback-pause")
                              : QLatin1String("media-playback-start")));

    Q_EMIT signalPlayStateChanged(state == QMediaPlayer::PlayingState);
}

void VideoEditorPlayer::slotPositionChanged(qint64 position)
{
    d->timeLabel->setText(QString::fromLatin1("%1 / %2")
                          .arg(VideoEditorTimeline::timeToString(position))
                          .arg(VideoEditorTimeline::timeToString(duration())));

    Q_EMIT signalPositionChanged(position);
}

void VideoEditorPlayer::slotDurationChanged(qint64 duration)
{
    Q_EMIT signalDurationChanged(duration);
}

void VideoEditorPlayer::slotVideoFrameChanged(const QVideoFrame& frame)
{
    if (!frame.isValid())
    {
        return;
    }

    d->deliveredFrameSize = QSizeF((double)frame.width(), (double)frame.height());

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)

    // The rotation metadata of the frame: the angle to rotate
    // clockwise before displaying, already applied by the back-end on
    // the delivered frames.

    d->deliveredRotation = (int)frame.rotation();

#elif QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)

    d->deliveredRotation = (int)frame.rotationAngle();

#else

    d->deliveredRotation = 0;

#endif

    // The rotation to apply for the display: the orientation detected
    // by the digiKam media probe (clockwise, the same source than the
    // thumbnails and the previews), minus the rotation already applied
    // by the back-end on the delivered frames.

    const int alreadyApplied = (d->deliveredRotation > 0) ? d->deliveredRotation : 0;

    d->displayRotation = (((d->rotation - alreadyApplied) % 360) + 360) % 360;

    // Trace the orientation resolution, only when a value changes: this
    // function is called for each delivered video frame while playing.

    const QString logSignature = QString::fromLatin1("%1|%2x%3|%4x%5|%6|%7")
                                         .arg(d->rotation)
                                         .arg(d->sourceWidth)
                                         .arg(d->sourceHeight)
                                         .arg((int)d->deliveredFrameSize.width())
                                         .arg((int)d->deliveredFrameSize.height())
                                         .arg(d->deliveredRotation)
                                         .arg(d->displayRotation);

    if (logSignature != d->lastOrientationLog)
    {
        d->lastOrientationLog = logSignature;

        qCDebug(DIGIKAM_GENERAL_LOG) << "VideoEditor player orientation:"
                                     << "probe" << d->rotation << "deg CW"
                                     << ", source" << d->sourceWidth << "x" << d->sourceHeight
                                     << ", delivered frame" << d->deliveredFrameSize
                                     << ", delivered rotation" << d->deliveredRotation
                                     << ", Qt metadata orientation"
                                     << d->player->metaData().value(QMediaMetaData::Orientation)
                                     << "=> CPU render with rotation" << d->displayRotation << "deg";
    }

    // The frame is rendered on the CPU: convert it to an image, apply
    // the rotation, and paint it in the video surface widget.

    QImage image = frame.toImage();

    if (image.isNull())
    {
        return;
    }

    if (d->displayRotation != 0)
    {
        image = image.transformed(QTransform().rotate((qreal)d->displayRotation));
    }

    d->surface->setFrame(image);
}

void VideoEditorPlayer::slotHandlePlayerError(QMediaPlayer::Error, const QString& errorString)
{
    Q_EMIT signalPlayerError(errorString);
}

} // namespace DigikamGenericVideoEditorPlugin

#include "moc_videoeditorplayer.cpp"
