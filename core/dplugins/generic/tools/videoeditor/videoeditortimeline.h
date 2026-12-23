/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-23
 * Description : Video Editor trim timeline widget
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QImage>
#include <QWidget>

namespace DigikamGenericVideoEditorPlugin
{

/**
 * A horizontal timeline showing the video duration, the current play-head
 * position, and the trim selection with two draggable handles, like the
 * iOS Photos video trimmer.
 *
 * - Dragging a handle changes the selection start or end.
 * - Clicking or dragging inside the timeline moves the play-head.
 */
class VideoEditorTimeline : public QWidget
{
    Q_OBJECT

public:

    explicit VideoEditorTimeline(QWidget* const parent = nullptr);

    void setDuration(qint64 msecs);
    void setPosition(qint64 msecs);
    void setSelection(qint64 startMSecs, qint64 endMSecs);

    /**
     * Set the filmstrip image displayed as background of the timeline:
     * FilmstripTiles thumbnails joined horizontally in one image.
     * A null image restores the plain groove rendering.
     */
    void setFilmstrip(const QImage& strip);

    qint64 position() const;
    qint64 selectionStart() const;
    qint64 selectionEnd() const;

    static QString timeToString(qint64 msecs);

Q_SIGNALS:

    /**
     * Emitted when the user moves the play-head with the mouse.
     */
    void signalPositionChanged(qint64 msecs);

    /**
     * Emitted when the user changes the trim selection with the mouse.
     */
    void signalSelectionChanged(qint64 startMSecs, qint64 endMSecs);

protected:

    void paintEvent(QPaintEvent* e)          override;
    void mousePressEvent(QMouseEvent* e)     override;
    void mouseMoveEvent(QMouseEvent* e)     override;
    void mouseReleaseEvent(QMouseEvent* e)  override;
    QSize minimumSizeHint() const            override;
    QSize sizeHint() const                   override;

private:

    enum DragMode
    {
        DragNone = 0,
        DragPlayhead,
        DragStart,
        DragEnd
    };

    int  msecsToX(qint64 msecs) const;
    qint64 xToMSecs(int x) const;

private:

    qint64    m_duration = 0;
    qint64    m_position = 0;
    qint64    m_start    = 0;
    qint64    m_end      = 0;
    QImage    m_strip;
    DragMode  m_drag     = DragNone;
};

} // namespace DigikamGenericVideoEditorPlugin
