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

#include "nrestimate_utest.h"

// C++ includes

#include <random>

// OpenCV includes

#include "digikam_opencv.h"

// Qt includes

#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QTest>

// Local includes

#include "dcolor.h"
#include "dimg.h"
#include "nrestimate.h"
#include "nrfilter.h"

using namespace Digikam;

QTEST_GUILESS_MAIN(NREstimateTest)

namespace
{

// Fixed seed shared by the synthetic noise generator and by the OpenCV
// random number generator used by the k-means pass: the estimation
// is deterministic for a same input image.

const unsigned int noiseSeed = 20261221;

// Build a synthetic image with 4 horizontal gray bands, where an independent
// Gaussian noise with the given standard deviation is added to each color
// component. With 16 bits depth, the pixel values are the 8 bits values
// multiplied by 257, so both depths describe exactly the same scene.

DImg createBandedImage(int width, int height, bool sixteenBit, double sigma)
{
    const int grayLevels[4] = { 80, 120, 160, 200 };

    std::mt19937 generator(noiseSeed);
    std::normal_distribution<double> noise(0.0, (sigma > 0.0) ? sigma : 1.0);

    auto noisyValue = [&]() -> double
    {
        return (sigma > 0.0) ? noise(generator) : 0.0;
    };

    DImg img(width, height, sixteenBit, false);

    for (int y = 0 ; y < height ; ++y)
    {
        const int gray = grayLevels[(4 * y) / height];

        for (int x = 0 ; x < width ; ++x)
        {
            const int r = qBound(0, static_cast<int>(gray + noisyValue()), 255);
            const int g = qBound(0, static_cast<int>(gray + noisyValue()), 255);
            const int b = qBound(0, static_cast<int>(gray + noisyValue()), 255);

            DColor color(sixteenBit ? (r * 257) : r,
                         sixteenBit ? (g * 257) : g,
                         sixteenBit ? (b * 257) : b,
                         sixteenBit ? 65535  : 255,
                         sixteenBit);

            img.setPixelColor(x, y, color);
        }
    }

    return img;
}

// Build a synthetic image with 27 well separated colors (a 3x3x3 lattice of
// RGB components 32, 128, 224, leading to pairwise YCbCb distances around 50),
// where an independent Gaussian noise is added to each color component. The
// k-means pass then assigns about one cluster per color patch, and the
// estimated noise levels stay close to the injected noise standard deviation.
// With fewer colors, the clusters would split the noise distribution itself,
// and the estimated levels would be significantly lower.

DImg createNoisyImage(int width, int height, double sigma)
{
    const int lattice[3] = { 32, 128, 224 };

    std::mt19937 generator(noiseSeed);
    std::normal_distribution<double> noise(0.0, sigma);

    DImg img(width, height, false, false);

    for (int y = 0 ; y < height ; ++y)
    {
        const int g0 = lattice[(3 * y) / height];
        const int by = y / qMax(1, height / 9);

        for (int x = 0 ; x < width ; ++x)
        {
            const int r0 = lattice[(3 * x) / width];
            const int b0 = lattice[((x / qMax(1, width / 9)) + (3 * by)) % 3];

            const int r = qBound(0, static_cast<int>(r0 + noise(generator)), 255);
            const int g = qBound(0, static_cast<int>(g0 + noise(generator)), 255);
            const int b = qBound(0, static_cast<int>(b0 + noise(generator)), 255);

            img.setPixelColor(x, y, DColor(r, g, b, 255, false));
        }
    }

    return img;
}

// Build a synthetic image with 8 horizontal gray bands, where the same Gaussian
// noise value is added to the 3 color components of each pixel. The image
// contains luminance noise only: the chrominance components are constant for
// the whole image (with R = G = B, the YCrCb conversion maps to Cb = Cr = 0.5).

DImg createLumaNoisyImage(int width, int height, double sigma)
{
    const int grayLevels[8] = { 24, 56, 88, 120, 152, 184, 216, 248 };

    std::mt19937 generator(noiseSeed);
    std::normal_distribution<double> noise(0.0, sigma);

    DImg img(width, height, false, false);

    for (int y = 0 ; y < height ; ++y)
    {
        const int gray = grayLevels[(8 * y) / height];

        for (int x = 0 ; x < width ; ++x)
        {
            const int v = qBound(0, static_cast<int>(gray + noise(generator)), 255);

            img.setPixelColor(x, y, DColor(v, v, v, 255, false));
        }
    }

    return img;
}

// Reset the OpenCV thread local random generator used by the k-means pass
// to pick the initial centers, then run the noise estimation on the image.

NRContainer estimateSettings(DImg* const img)
{
    cv::theRNG() = cv::RNG(noiseSeed);

    NREstimate estimate(img);
    estimate.startFilterDirectly();

    return estimate.settings();
}

// Return true if the settings stay in the ranges supported by the tools.

bool settingsInRange(const NRContainer& prm)
{
    for (int i = 0 ; i < 3 ; ++i)
    {
        if ((prm.thresholds[i] <   0.0) || (prm.thresholds[i] > 10.0) ||
            (prm.softness[i]   <   0.0) || (prm.softness[i]   >  1.0))
        {
            return false;
        }
    }

    return true;
}

} // namespace

NREstimateTest::NREstimateTest(QObject* const parent)
    : QObject(parent)
{
}

void NREstimateTest::testEmptyImage()
{
    DImg img;

    NRContainer prm = estimateSettings(&img);

    // Without image data, the analysis is skipped and the default settings are returned.

    QCOMPARE(prm.thresholds[0], 1.2);
    QCOMPARE(prm.thresholds[1], 0.0);
    QCOMPARE(prm.thresholds[2], 0.0);
    QCOMPARE(prm.softness[0],   0.9);
    QCOMPARE(prm.softness[1],   0.0);
    QCOMPARE(prm.softness[2],   0.0);
}

void NREstimateTest::testCleanImage()
{
    DImg img = createBandedImage(512, 512, false, 0.0);

    NRContainer prm = estimateSettings(&img);

    // A clean image does not contain noise to reduce, and the softest
    // settings are selected for the lowest estimated noise level.

    QCOMPARE(prm.thresholds[0], 0.0);
    QCOMPARE(prm.thresholds[1], 0.0);
    QCOMPARE(prm.thresholds[2], 0.0);
    QCOMPARE(prm.softness[0],   0.6);
    QCOMPARE(prm.softness[1],   0.6);
    QCOMPARE(prm.softness[2],   0.6);
}

void NREstimateTest::testNoisyImage()
{
    DImg img = createNoisyImage(512, 512, 8.0);

    NRContainer prm = estimateSettings(&img);

    // The luminance and chrominance noise is detected on the 3 channels.

    QVERIFY2(prm.thresholds[0] > 1.0, "luminance noise not detected");
    QVERIFY2(prm.thresholds[1] > 1.0, "blue chrominance noise not detected");
    QVERIFY2(prm.thresholds[2] > 1.0, "red chrominance noise not detected");

    // The softness is adapted to the estimated luminance noise level.

    QCOMPARE(prm.softness[0], 0.7);

    QVERIFY2(settingsInRange(prm), "settings out of range");
}

void NREstimateTest::testLumaOnlyNoise()
{
    DImg img = createLumaNoisyImage(512, 512, 8.0);

    NRContainer prm = estimateSettings(&img);

    // The image contains luminance noise only: the chrominance thresholds
    // must stay to zero, and the luminance threshold must be derived from
    // the luminance noise.

    QVERIFY2(prm.thresholds[0] > 0.5, "luminance noise not detected");

    QCOMPARE(prm.thresholds[1], 0.0);
    QCOMPARE(prm.thresholds[2], 0.0);

    QVERIFY2(settingsInRange(prm), "settings out of range");
}

void NREstimateTest::testNoiseMonotonicity()
{
    DImg lowImg  = createNoisyImage(512, 512, 2.0);
    DImg highImg = createNoisyImage(512, 512, 8.0);

    NRContainer low  = estimateSettings(&lowImg);
    NRContainer high = estimateSettings(&highImg);

    // The estimated luminance threshold grows with the noise level.

    QVERIFY2(low.thresholds[0]   > 0.0, "low noise level not detected");
    QVERIFY2(high.thresholds[0] > low.thresholds[0], "luminance threshold is not monotonic with the noise level");

    QVERIFY2(settingsInRange(low),  "settings out of range");
    QVERIFY2(settingsInRange(high), "settings out of range");
}

void NREstimateTest::testSixteenBitScaling()
{
    DImg img8  = createBandedImage(512, 512, false, 6.0);
    DImg img16 = createBandedImage(512, 512, true,  6.0);

    QVERIFY(!img8.sixteenBit());
    QVERIFY(img16.sixteenBit());

    NRContainer prm8  = estimateSettings(&img8);
    NRContainer prm16 = estimateSettings(&img16);

    // Both depths describe the same scene: the estimated settings must be identical.

    QCOMPARE(prm16.thresholds[0], prm8.thresholds[0]);
    QCOMPARE(prm16.thresholds[1], prm8.thresholds[1]);
    QCOMPARE(prm16.thresholds[2], prm8.thresholds[2]);
    QCOMPARE(prm16.softness[0],   prm8.softness[0]);
    QCOMPARE(prm16.softness[1],   prm8.softness[1]);
    QCOMPARE(prm16.softness[2],   prm8.softness[2]);
}

void NREstimateTest::testQuadrantSampling()
{
    // The Top/Left quadrant is clean, and the rest of the image contains
    // noise: the analysis must sample the image contents beyond the
    // Top/Left corner.

    DImg img = createNoisyImage(1024, 1024, 8.0);

    // Flatten the Top/Left quadrant.

    for (int y = 0 ; y < 512 ; ++y)
    {
        for (int x = 0 ; x < 512 ; ++x)
        {
            img.setPixelColor(x, y, DColor(128, 128, 128, 255, false));
        }
    }

    NRContainer prm = estimateSettings(&img);

    // The luminance and chrominance noise is detected.

    QVERIFY2(prm.thresholds[0] > 0.5, "luminance noise not detected");
    QVERIFY2(prm.thresholds[1] > 0.0, "blue chrominance noise not detected");
    QVERIFY2(prm.thresholds[2] > 0.0, "red chrominance noise not detected");

    QVERIFY2(settingsInRange(prm), "settings out of range");
}

void NREstimateTest::testSmallImage()
{
    // Smaller than one sample tile: the whole image is analysed.

    DImg smallImg = createNoisyImage(200, 150, 8.0);

    NRContainer small = estimateSettings(&smallImg);

    QVERIFY2(small.thresholds[0] > 1.0, "luminance noise not detected on a small image");
    QVERIFY2(settingsInRange(small),    "settings out of range");

    // Very small: most of the k-means clusters stay empty.

    DImg tinyImg = createNoisyImage(60, 40, 8.0);

    NRContainer tiny = estimateSettings(&tinyImg);

    QVERIFY2(tiny.thresholds[0] > 1.0, "luminance noise not detected on a tiny image");
    QVERIFY2(settingsInRange(tiny),    "settings out of range");
}

void NREstimateTest::testLogFiles()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    DImg img = createNoisyImage(512, 512, 6.0);

    cv::theRNG() = cv::RNG(noiseSeed);

    NREstimate estimate(&img);
    estimate.setLogFilesPath(dir.filePath(QLatin1String("sample.jpg")));
    estimate.startFilterDirectly();

    // The log files are created next to the analysed image, not in the current directory.

    QVERIFY2(QFile::exists(dir.filePath(QLatin1String("sample-logMeanStd.txt"))),
             "mean/std log file not created next to the analysed image");

    QVERIFY2(QFile::exists(dir.filePath(QLatin1String("sample-logWeightedMeanStd.txt"))),
             "weighted mean/std log file not created next to the analysed image");
}

#include "moc_nrestimate_utest.cpp"
