/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-21
 * Description : A unit test for the Gaussian Blur threaded image filter.
 *
 * SPDX-FileCopyrightText: 2026 by Aviral Garg <gargaviral99 at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "blurfilter_utest.h"

// C++ includes

#include <limits>

// Qt includes

#include <QTest>
#include <QElapsedTimer>
#include <QRandomGenerator>

// Local includes

#include "blurfilter.h"

using namespace Digikam;

QTEST_GUILESS_MAIN(BlurFilterTest)

BlurFilterTest::BlurFilterTest(QObject* const parent)
    : QObject(parent)
{
}

DImg BlurFilterTest::makeNoiseImage(int width, int height, bool sixteenBit) const
{
    DImg img(width, height, sixteenBit, true);
    QRandomGenerator rng(0x5eed);

    for (int y = 0 ; y < height ; ++y)
    {
        if (sixteenBit)
        {
            unsigned short* const line = reinterpret_cast<unsigned short*>(img.scanLine(y));

            for (int i = 0 ; i < (width * 4) ; ++i)
            {
                line[i] = (unsigned short)rng.bounded(65536);
            }
        }
        else
        {
            uchar* const line = img.scanLine(y);

            for (int i = 0 ; i < (width * 4) ; ++i)
            {
                line[i] = (uchar)rng.bounded(256);
            }
        }
    }

    return img;
}

/**
 * A deliberately naive box blur, written out the long way so it does not share
 * any of the filter's own machinery. Every output pixel sums its whole clamped
 * window from scratch. Slow, but it is the definition the filter has to meet.
 */
DImg BlurFilterTest::referenceBoxBlur(const DImg& src, int radius) const
{
    const int width      = src.width();
    const int height     = src.height();
    const bool sixteenBit = src.sixteenBit();

    DImg dst = src.copy();

    if (width <= ((radius << 1) + 1))
    {
        return dst;
    }

    for (int y = 0 ; y < height ; ++y)
    {
        int my = y - radius;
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

            quint64 sum[4] = { 0, 0, 0, 0 };

            for (int yy = my ; yy < (my + mh) ; ++yy)
            {
                for (int xx = mx ; xx < (mx + mw) ; ++xx)
                {
                    if (sixteenBit)
                    {
                        const unsigned short* const p =
                            reinterpret_cast<const unsigned short*>(src.scanLine(yy)) + (4 * xx);

                        for (int c = 0 ; c < 4 ; ++c)
                        {
                            sum[c] += p[c];
                        }
                    }
                    else
                    {
                        const uchar* const p = src.scanLine(yy) + (4 * xx);

                        for (int c = 0 ; c < 4 ; ++c)
                        {
                            sum[c] += p[c];
                        }
                    }
                }
            }

            const quint64 mt = (quint64)mw * (quint64)mh;

            if (sixteenBit)
            {
                unsigned short* const q = reinterpret_cast<unsigned short*>(dst.scanLine(y)) + (4 * x);

                for (int c = 0 ; c < 4 ; ++c)
                {
                    q[c] = (unsigned short)(mt ? (sum[c] / mt) : 0);
                }
            }
            else
            {
                uchar* const q = dst.scanLine(y) + (4 * x);

                for (int c = 0 ; c < 4 ; ++c)
                {
                    q[c] = (uchar)(mt ? (sum[c] / mt) : 0);
                }
            }
        }
    }

    return dst;
}

void BlurFilterTest::testBlurMatchesReference_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::addColumn<bool>("sixteenBit");
    QTest::addColumn<int>("radius");

    // Small radius, so the window slides without ever being clamped on both sides.
    QTest::newRow("8bit r3")         << 120 << 80  << false << 3;
    QTest::newRow("16bit r3")        << 120 << 80  << true  << 3;

    // Radius close to half the height, so the vertical window is clamped on
    // every row and never reaches its nominal size.
    QTest::newRow("8bit r30 narrow") << 120 << 50  << false << 30;

    // Radius just under the width guard, the last size the filter still runs on.
    QTest::newRow("8bit r59")        << 120 << 40  << false << 59;
    QTest::newRow("16bit r20")       << 100 << 100 << true  << 20;
}

void BlurFilterTest::testBlurMatchesReference()
{
    QFETCH(int,  width);
    QFETCH(int,  height);
    QFETCH(bool, sixteenBit);
    QFETCH(int,  radius);

    DImg src      = makeNoiseImage(width, height, sixteenBit);
    DImg expected = referenceBoxBlur(src, radius);

    DImg input    = src.copy();
    BlurFilter filter(&input, nullptr, radius);
    filter.startFilterDirectly();
    DImg actual   = filter.getTargetImage();

    QCOMPARE(actual.width(),      expected.width());
    QCOMPARE(actual.height(),     expected.height());
    QCOMPARE(actual.sixteenBit(), expected.sixteenBit());

    qint64 worst = 0;
    int worstX   = -1;
    int worstY   = -1;

    for (int y = 0 ; y < height ; ++y)
    {
        for (int i = 0 ; i < (width * 4) ; ++i)
        {
            qint64 a = 0;
            qint64 e = 0;

            if (sixteenBit)
            {
                a = reinterpret_cast<const unsigned short*>(actual.scanLine(y))[i];
                e = reinterpret_cast<const unsigned short*>(expected.scanLine(y))[i];
            }
            else
            {
                a = actual.scanLine(y)[i];
                e = expected.scanLine(y)[i];
            }

            if (qAbs(a - e) > worst)
            {
                worst  = qAbs(a - e);
                worstX = i / 4;
                worstY = y;
            }
        }
    }

    if (worst != 0)
    {
        qWarning("Largest deviation at pixel (%d, %d), off by %lld",
                 worstX, worstY, worst);
    }

    QCOMPARE(worst, (qint64)0);
}

/**
 * A box blur costs the same whatever the radius, because each window can be
 * carried from the previous one instead of being summed again. If the filter
 * ever goes back to re-summing the whole window per output pixel its cost
 * becomes proportional to the radius, and this fails.
 */
void BlurFilterTest::testBlurCostIsSublinearInRadius()
{
    const int width  = 900;
    const int height = 600;
    DImg src         = makeNoiseImage(width, height, false);

    auto timeAt = [&src](int radius) -> qint64
    {
        qint64 best = std::numeric_limits<qint64>::max();

        for (int i = 0 ; i < 3 ; ++i)
        {
            DImg input = src.copy();
            QElapsedTimer t;
            t.start();
            BlurFilter filter(&input, nullptr, radius);
            filter.startFilterDirectly();
            best = qMin(best, t.nsecsElapsed());
        }

        return best;
    };

    const qint64 small = timeAt(4);
    const qint64 large = timeAt(40);

    QVERIFY2(small > 0, "timer produced no elapsed time for the small radius");

    // Ten times the radius. Re-summing every window would cost roughly ten
    // times as much; carrying it costs about the same. Four is far above the
    // noise of a carried window and far below the ten a re-summed one needs.
    const double ratio = (double)large / (double)small;

    if (ratio >= 4.0)
    {
        qWarning("Radius 40 cost %.2fx radius 4, so the window is being re-summed "
                 "per output pixel rather than carried", ratio);
    }

    QVERIFY(ratio < 4.0);
}
