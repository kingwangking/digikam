/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-21
 * Description : unit test for the Noise Reduction settings estimation.
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QObject>

class NREstimateTest : public QObject
{
    Q_OBJECT

public:

    explicit NREstimateTest(QObject* const parent = nullptr);

private Q_SLOTS:

    // Estimation on an empty image: no analysis, default settings.

    void testEmptyImage();

    // Estimation on a clean synthetic image: zero thresholds, softest settings.

    void testCleanImage();

    // Estimation on a noisy synthetic image: noise detected on all channels.

    void testNoisyImage();

    // Luminance noise only: the chrominance channels do not contain noise,
    // so their thresholds must stay to zero, and the luminance threshold
    // must be derived from the luminance noise.

    void testLumaOnlyNoise();

    // The luminance threshold grows with the noise level.

    void testNoiseMonotonicity();

    // The same scene described with 8 bits and 16 bits depths
    // leads to identical settings.

    void testSixteenBitScaling();

    // Noise outside the image Top/Left corner is detected.

    void testQuadrantSampling();

    // Estimation on images smaller than the sample tile,
    // including mostly empty k-means clusters.

    void testSmallImage();

    // Log files are created next to the analysed image.

    void testLogFiles();
};
