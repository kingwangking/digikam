/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2005-17-07
 * Description : A Gaussian Blur threaded image filter.
 *
 * SPDX-FileCopyrightText: 2005-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 * SPDX-FileCopyrightText: 2009      by Andi Clemens <andi dot clemens at gmail dot com>
 * SPDX-FileCopyrightText: 2010      by Martin Klapetek <martin dot klapetek at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "blurfilter.h"

// Qt includes

#include <QtConcurrentRun>
#include <QtMath>
#include <QMutex>
#include <QVector>

// KDE includes

#include <klazylocalizedstring.h>

// Local includes

#include "digikam_debug.h"
#include "actionthreadbase.h"

namespace Digikam
{

class Q_DECL_HIDDEN BlurFilter::Private
{
public:

    Private() = default;

    int    radius         = 3;
    int    globalProgress = 0;

    QMutex lock;
};

BlurFilter::BlurFilter(QObject* const parent)
    : DImgThreadedFilter(parent),
      d                 (new Private)
{
    initFilter();
}

BlurFilter::BlurFilter(DImg* const orgImage, QObject* const parent, int radius)
    : DImgThreadedFilter(orgImage, parent, QLatin1String("GaussianBlur")),
      d                 (new Private)
{
    d->radius = radius;
    initFilter();
}

BlurFilter::BlurFilter(DImgThreadedFilter* const parentFilter,
                       const DImg& orgImage,
                       const DImg& destImage,
                       int progressBegin,
                       int progressEnd,
                       int radius)
    : DImgThreadedFilter(parentFilter,
                         orgImage,
                         destImage,
                         progressBegin,
                         progressEnd,
                         parentFilter->filterName() + QLatin1String(": GaussianBlur")),
      d(new Private)
{
    d->radius = radius;
    this->filterImage();
}

BlurFilter::~BlurFilter()
{
    cancelFilter();

    delete d;
}

QString BlurFilter::DisplayableName()
{
    return QString::fromUtf8(kli18n("Blur Filter").untranslatedText());
}

template <typename Px>
void BlurFilter::blurBand(uint start, uint stop)
{
    const int height = m_orgImage.height();
    const int width  = m_orgImage.width();
    const int radius = d->radius;

    int oldProgress  = 0;
    int progress     = 0;

    // One running sum per channel for each column of the current vertical
    // window.

    QVector<int> as(width, 0), rs(width, 0), gs(width, 0), bs(width, 0);

    // The vertical window only ever moves downward, so rows are added as they
    // enter it and subtracted as they leave instead of the whole window being
    // summed again for every output row.

    int  curTop = 0;
    int  curBot = 0;
    bool seeded = false;

    auto shiftRow = [&](int row, int sign)
    {
        const Px* pSrc = reinterpret_cast<const Px*>(m_orgImage.scanLine(row));

        if (sign > 0)
        {
            for (int x = 0 ; x < width ; ++x)
            {
                bs[x] += pSrc[4 * x    ];
                gs[x] += pSrc[4 * x + 1];
                rs[x] += pSrc[4 * x + 2];
                as[x] += pSrc[4 * x + 3];
            }
        }
        else
        {
            for (int x = 0 ; x < width ; ++x)
            {
                bs[x] -= pSrc[4 * x    ];
                gs[x] -= pSrc[4 * x + 1];
                rs[x] -= pSrc[4 * x + 2];
                as[x] -= pSrc[4 * x + 3];
            }
        }
    };

    for (uint y = start ; runningFlag() && (y < stop) ; ++y)
    {
        int my = (int)y - radius;
        int mh = (radius << 1) + 1;

        if (my < 0)
        {
            mh += my;
            my  = 0;
        }

        if ((my + mh) > height)
        {
            mh = height - my;
        }

        if (!seeded)
        {
            curTop = my;
            curBot = my;
            seeded = true;
        }

        while (curBot < (my + mh))
        {
            shiftRow(curBot++, 1);
        }

        while (curTop < my)
        {
            shiftRow(curTop++, -1);
        }

        if (width > ((radius << 1) + 1))
        {
            // The horizontal window only ever moves rightward, so it is carried
            // the same way as the vertical one: one column enters on the right
            // and one leaves on the left.

            uint sa = 0;
            uint sr = 0;
            uint sg = 0;
            uint sb = 0;

            for (int x = 0 ; x <= radius ; ++x)
            {
                sa += (uint)as[x];
                sr += (uint)rs[x];
                sg += (uint)gs[x];
                sb += (uint)bs[x];
            }

            Px* pDst = reinterpret_cast<Px*>(m_destImage.scanLine(y));

            for (int x = 0 ; x < width ; ++x)
            {
                int mx = x - radius;
                int mw = (radius << 1) + 1;

                if (mx < 0)
                {
                    mw += mx;
                    mx  = 0;
                }

                if ((mx + mw) > width)
                {
                    mw = width - mx;
                }

                const int mt = mw * mh;

                uint a = sa;
                uint r = sr;
                uint g = sg;
                uint b = sb;

                if (mt != 0)
                {
                    a = a / mt;
                    r = r / mt;
                    g = g / mt;
                    b = b / mt;
                }

                pDst[4 * x    ] = (Px)b;
                pDst[4 * x + 1] = (Px)g;
                pDst[4 * x + 2] = (Px)r;
                pDst[4 * x + 3] = (Px)a;

                const int entering = x + radius + 1;
                const int leaving  = x - radius;

                if (entering < width)
                {
                    sa += (uint)as[entering];
                    sr += (uint)rs[entering];
                    sg += (uint)gs[entering];
                    sb += (uint)bs[entering];
                }

                if (leaving >= 0)
                {
                    sa -= (uint)as[leaving];
                    sr -= (uint)rs[leaving];
                    sg -= (uint)gs[leaving];
                    sb -= (uint)bs[leaving];
                }
            }
        }
        else
        {
            qCDebug(DIGIKAM_DIMG_LOG) << "Radius too small...";
        }

        progress = (int)(((double)y * (100.0 / QThreadPool::globalInstance()->maxThreadCount())) / (stop-start));

        if (((progress % 5) == 0) && (progress > oldProgress))
        {
            d->lock.lock();
            oldProgress        = progress;
            d->globalProgress += 5;
            postProgress(d->globalProgress);
            d->lock.unlock();
        }
    }
}

void BlurFilter::blurMultithreaded(uint start, uint stop)
{
    ActionThreadBase::setCurrentThreadName(QLatin1String(__FUNCTION__));       // To customize thread name

    // The depth cannot change while the filter runs, so it is resolved here
    // rather than inside the pixel loops.

    if (m_orgImage.sixteenBit())
    {
        blurBand<unsigned short>(start, stop);
    }
    else
    {
        blurBand<unsigned char>(start, stop);
    }
}

void BlurFilter::filterImage()
{
    if (d->radius < 1)
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "Radius out of range...";
        m_destImage = m_orgImage;

        return;
    }

    QList<int> vals = multithreadedSteps(m_orgImage.height());
    QList <QFuture<void> > tasks;

    for (int j = 0 ; runningFlag() && (j < vals.count()-1) ; ++j)
    {
        tasks.append(QtConcurrent::run(
                                       &BlurFilter::blurMultithreaded, this,
                                       vals[j],
                                       vals[j+1]
                                      )
        );
    }

    for (QFuture<void> t : std::as_const(tasks))
    {
        t.waitForFinished();
    }
}

FilterAction BlurFilter::filterAction()
{
    FilterAction action(FilterIdentifier(), CurrentVersion());
    action.setDisplayableName(DisplayableName());

    action.addParameter(QLatin1String("radius"), d->radius);

    return action;
}

void BlurFilter::readParameters(const FilterAction& action)
{
    d->radius = action.parameter(QLatin1String("radius")).toInt();
}

} // namespace Digikam

#include "moc_blurfilter.cpp"
