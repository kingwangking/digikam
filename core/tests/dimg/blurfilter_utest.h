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

#pragma once

// Qt includes

#include <QObject>

// Local includes

#include "dimg.h"

class BlurFilterTest : public QObject
{
    Q_OBJECT

public:

    explicit BlurFilterTest(QObject* const parent = nullptr);

private Q_SLOTS:

    void testBlurMatchesReference();
    void testBlurMatchesReference_data();
    void testBlurCostIsSublinearInRadius();

private:

    Digikam::DImg makeNoiseImage(int width, int height, bool sixteenBit) const;
    Digikam::DImg referenceBoxBlur(const Digikam::DImg& src, int radius) const;
};
