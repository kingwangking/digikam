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

#include "videoeditortimeline.h"

// Qt includes

#include <QPainter>
#include <QRect>
#include <QSize>
#include <QMouseEvent>

// Local includes

#include "videoeditortask.h"

namespace DigikamGenericVideoEditorPlugin
{

namespace
{

const int Margins          = 6;     ///< Horizontal margins in pixels.
const int GrooveHeight     = 8;     ///< Groove height in pixels.
const int HandleWidth      = 10;    ///< Handle width in pixels.
const int HandleHeight     = 26;    ///< Handle height in pixels.
const qint64 MinSelection  = 200;   ///< Minimal selection duration in milliseconds.

} // namespace

VideoEditorTimeline::VideoEditorTimeline(QWidget* const parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setMinimumHeight(76);
}

QSize VideoEditorTimeline::minimumSizeHint() const
{
    return QSize(240, 76);
}

QSize VideoEditorTimeline::sizeHint() const
{
    return QSize(480, 76);
}

qint64 VideoEditorTimeline::position() const
{
    return m_position;
}

qint64 VideoEditorTimeline::selectionStart() const
{
    return m_start;
}

qint64 VideoEditorTimeline::selectionEnd() const
{
    return m_end;
}

QString VideoEditorTimeline::timeToString(qint64 msecs)
{
    qint64 totalSecs = msecs / 1000;
    const int  msecsPart = (int)(msecs % 1000);
    const int  secs  = (int)(totalSecs % 60);
    const int  mins  = (int)((totalSecs / 60) % 60);
    const int  hours = (int)(totalSecs / 3600);

    if (hours > 0)
    {
        return QString::fromLatin1("%1:%2:%3.%4")
               .arg(hours, 2, 10, QLatin1Char('0'))
               .arg(mins,  2, 10, QLatin1Char('0'))
               .arg(secs,  2, 10, QLatin1Char('0'))
               .arg(msecsPart / 100);
    }

    return QString::fromLatin1("%1:%2.%3")
           .arg(mins, 2, 10, QLatin1Char('0'))
           .arg(secs, 2, 10, QLatin1Char('0'))
           .arg(msecsPart / 100);
}

void VideoEditorTimeline::setDuration(qint64 msecs)
{
    m_duration = qMax<qint64>(0, msecs);
    m_start    = 0;
    m_end      = m_duration;
    m_position = 0;
    update();
}

void VideoEditorTimeline::setPosition(qint64 msecs)
{
    m_position = qBound<qint64>(0, msecs, m_duration);
    update();
}

void VideoEditorTimeline::setSelection(qint64 startMSecs, qint64 endMSecs)
{
    if (m_duration <= 0)
    {
        return;
    }

    m_start = qBound<qint64>(0, startMSecs, qMax<qint64>(0, m_duration - MinSelection));
    m_end   = qBound<qint64>(m_start + MinSelection, endMSecs, m_duration);
    update();
}

void VideoEditorTimeline::setFilmstrip(const QImage& strip)
{
    m_strip = strip;
    update();
}

int VideoEditorTimeline::msecsToX(qint64 msecs) const
{
    const int w = width() - (2 * Margins);

    if ((m_duration <= 0) || (w <= 0))
    {
        return Margins;
    }

    return (int)(Margins + ((qreal)msecs * (qreal)w / (qreal)m_duration));
}

qint64 VideoEditorTimeline::xToMSecs(int x) const
{
    const int w = width() - (2 * Margins);

    if ((m_duration <= 0) || (w <= 0))
    {
        return 0;
    }

    return (qint64)(((qreal)(x - Margins) * (qreal)m_duration) / (qreal)w);
}

void VideoEditorTimeline::paintEvent(QPaintEvent* e)
{
    Q_UNUSED(e)

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // The top row is dedicated to the selection times labels,
    // the filmstrip or the groove and the handles are drawn at the bottom.

    const int fmH     = fontMetrics().height();
    const int bandH   = qMax(GrooveHeight + 12, FilmstripTileH / 2);
    const int bandY   = height() - (bandH + 10);
    const int bandW   = width() - (2 * Margins);
    const QRect bandRect(Margins, bandY, bandW, bandH);

    if (m_duration <= 0)
    {
        // --- Plain groove when no media ---------------------------------------

        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::Mid));
        p.drawRoundedRect(QRect(Margins, bandY + (bandH / 2) - (GrooveHeight / 2),
                                bandW, GrooveHeight), 3, 3);

        return;
    }

    const int xs = msecsToX(m_start);
    const int xe = msecsToX(m_end);

    // --- Band background ------------------------------------------------------

    if (!m_strip.isNull())
    {
        // Filmstrip: tiles drawn at a fixed display size, sampled from the strip.

        const int cellW  = qMax(16, FilmstripTileW / 2);
        const int cellH = qMax(12, FilmstripTileH / 2);
        const int cells = qMax(1, bandW / cellW);

        for (int j = 0 ; j < cells ; ++j)
        {
            const int srcIdx = (j * FilmstripTiles) / cells;
            const QRect src(srcIdx * FilmstripTileW, 0, FilmstripTileW, FilmstripTileH);
            const QRect dst(Margins + (j * cellW), bandY, cellW, cellH);

            p.drawImage(dst, m_strip, src);
        }

        // Dim the parts outside the selection.

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 110));

        if (xs > Margins)
        {
            p.drawRect(QRect(Margins, bandY, xs - Margins, bandH));
        }

        if (xe < (Margins + bandW))
        {
            p.drawRect(QRect(xe, bandY, (Margins + bandW) - xe, bandH));
        }
    }
    else
    {
        // --- Plain groove ----------------------------------------------------

        const QRect grooveRect(Margins, bandY + (bandH / 2) - (GrooveHeight / 2),
                               bandW, GrooveHeight);

        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::Mid));
        p.drawRoundedRect(grooveRect, 3, 3);

        QRect selRect(xs, grooveRect.top() - 5, xe - xs, GrooveHeight + 10);

        p.setOpacity(0.85);
        p.setBrush(palette().color(QPalette::Highlight));
        p.drawRoundedRect(selRect, 3, 3);
        p.setOpacity(1.0);
    }

    // --- Selection border -----------------------------------------------------

    p.setOpacity(1.0);

    p.setPen(QPen(palette().color(QPalette::Highlight), 2));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRect(xs, bandY, xe - xs, bandH), 3, 3);

    // --- Selection times labels, on a dedicated row above the band.

    p.setPen(palette().color(QPalette::Text));
    p.drawText(QRect(Margins, 2, (width() / 2) - Margins, fmH),
                Qt::AlignLeft | Qt::AlignVCenter, timeToString(m_start));
    p.drawText(QRect(width() / 2, 2, (width() / 2) - Margins, fmH),
                Qt::AlignRight | Qt::AlignVCenter, timeToString(m_end));

    // --- Handles -------------------------------------------------------------

    const int hy = bandY + (bandH / 2) - (HandleHeight / 2);

    for (int hx : { xs, xe })
    {
        QRect handleRect(hx - (HandleWidth / 2), hy, HandleWidth, HandleHeight);

        p.setBrush(palette().color(QPalette::Button));
        p.setPen(QPen(palette().color(QPalette::WindowText), 1));
        p.drawRoundedRect(handleRect, 3, 3);

        // Grip line.

        p.setPen(palette().color(QPalette::Mid));
        p.drawLine(hx, hy + 6, hx, hy + HandleHeight - 6);
    }

    // --- Play-head -------------------------------------------------------------

    const int xp = msecsToX(m_position);

    p.setPen(QPen(palette().color(QPalette::WindowText), 2));
    p.drawLine(xp, fmH + 6, xp, height() - 2);
}

void VideoEditorTimeline::mousePressEvent(QMouseEvent* e)
{
    if ((m_duration <= 0) || (e->button() != Qt::LeftButton))
    {
        e->ignore();
        return;
    }

    e->accept();

    const int x  = e->position().toPoint().x();
    const int xs = msecsToX(m_start);
    const int xe = msecsToX(m_end);
    const int hit = qMax(HandleWidth, 12);

    if (qAbs(x - xs) <= (hit / 2))
    {
        m_drag = DragStart;
    }
    else if (qAbs(x - xe) <= (hit / 2))
    {
        m_drag = DragEnd;
    }
    else
    {
        m_drag = DragPlayhead;

        const qint64 pos = qBound<qint64>(0, xToMSecs(x), m_duration);

        setPosition(pos);
        Q_EMIT signalPositionChanged(m_position);
    }
}

void VideoEditorTimeline::mouseMoveEvent(QMouseEvent* e)
{
    if (m_duration <= 0)
    {
        e->ignore();
        return;
    }

    e->accept();

    const int x = e->position().toPoint().x();

    if (m_drag == DragNone)
    {
        // Update the cursor shape near the handles.

        const int xs = msecsToX(m_start);
        const int xe = msecsToX(m_end);
        const int hit = qMax(HandleWidth, 12);

        if ((qAbs(x - xs) <= (hit / 2)) || (qAbs(x - xe) <= (hit / 2)))
        {
            setCursor(Qt::SizeHorCursor);
        }
        else
        {
            unsetCursor();
        }

        return;
    }

    switch (m_drag)
    {
        case DragPlayhead:
        {
            setPosition(qBound<qint64>(0, xToMSecs(x), m_duration));
            Q_EMIT signalPositionChanged(m_position);
            break;
        }

        case DragStart:
        {
            const qint64 start = qBound<qint64>(0, xToMSecs(x), qMax<qint64>(0, m_end - MinSelection));

            if (start != m_start)
            {
                m_start = start;
                Q_EMIT signalSelectionChanged(m_start, m_end);
                update();
            }
            break;
        }

        case DragEnd:
        {
            const qint64 end = qBound<qint64>(m_start + MinSelection, xToMSecs(x), m_duration);

            if (end != m_end)
            {
                m_end = end;
                Q_EMIT signalSelectionChanged(m_start, m_end);
                update();
            }
            break;
        }

        default:
        {
            break;
        }
    }
}

void VideoEditorTimeline::mouseReleaseEvent(QMouseEvent* e)
{
    if (m_drag != DragNone)
    {
        m_drag = DragNone;
        unsetCursor();
        e->accept();
        return;
    }

    e->ignore();
}

} // namespace DigikamGenericVideoEditorPlugin

#include "moc_videoeditortimeline.cpp"
