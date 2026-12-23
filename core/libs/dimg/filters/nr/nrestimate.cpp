/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2012-10-18
 * Description : Wavelets YCrCb Noise Reduction settings estimation by image content analys.
 *               Wavelets theory is based on "À Trous" Discrete Wavelet Transform
 *               described into "The Handbook of Astronomical Image Processing" book
 *               from Richard Berry and James Burnell, chapter 18.
 *               See this wiki page for details:
 *               community.kde.org/Digikam/SoK2012/AutoNR
 *
 * SPDX-FileCopyrightText: 2012-2013 by Sayantan Datta <sayantan dot knz at gmail dot com>
 * SPDX-FileCopyrightText: 2012-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#include "nrestimate.h"

// C++ includes

#include <cmath>
#include <cfloat>
#include <cstring>

// OpenCV includes

#include "digikam_opencv.h"

// Qt includes

#include <QTextStream>
#include <QFile>
#include <QFileInfo>

// Local includes

#include "digikam_debug.h"

namespace Digikam
{

class Q_DECL_HIDDEN NREstimate::Private
{
public:

    Private() = default;

    NRContainer prm;

    QString     path;                   ///< Path to host log files.

    float*      fimg[3]         = { nullptr };
    const uint  clusterCount    = 30;
    const uint  tileSize        = 256;   ///< Size of squared tile sampled from original image.
};

NREstimate::NREstimate(DImg* const img, QObject* const parent)
    : DImgThreadedAnalyser(parent, QLatin1String("NREstimate")),
      d                   (new Private)
{
    // Analyse a reduced image built from tiles sampled by image quadrants.
    // This will speed-up computation time with OpenCV, and skip image borders,
    // which are typically not representative of the scene noise contents.

    setOriginalImage(buildSampleImage(img));
}

DImg NREstimate::buildSampleImage(const DImg* const img) const
{
    // Sample up to 2 tiles by dimension, leading to a maximum sample image of 512x512 pixels,
    // similar to the previous implementation based on the image Top/Left corner.

    uint w     = img->width();
    uint h     = img->height();
    uint tw    = qMin<uint>(d->tileSize, w);
    uint th    = qMin<uint>(d->tileSize, h);
    uint nx    = (w >= (2 * tw)) ? 2 : 1;
    uint ny    = (h >= (2 * th)) ? 2 : 1;

    DImg sample(nx * tw, ny * th, img->sixteenBit(), img->hasAlpha());
    uint bytes = (uint)img->bytesDepth();

    for (uint iy = 0 ; iy < ny ; ++iy)
    {
        for (uint ix = 0 ; ix < nx ; ++ix)
        {
            // Center the tile in the current image sub-rectangle.

            uint sx = (nx == 1) ? ((w - tw) / 2) : (ix * (w / 2) + ((w / 2) - tw) / 2);
            uint sy = (ny == 1) ? ((h - th) / 2) : (iy * (h / 2) + ((h / 2) - th) / 2);

            DImg tile = img->copy(sx, sy, tw, th);

            // Copy the tile scan-lines inside the sample image.

            for (uint y = 0 ; y < th ; ++y)
            {
                memcpy(sample.bits() + ((((iy * th) + y) * (nx * tw) + (ix * tw)) * bytes),
                       tile.bits()   + ((y * tw) * bytes),
                       tw * bytes);
            }
        }
    }

    return sample;
}

NREstimate::~NREstimate()
{
    delete d;
}

void NREstimate::setLogFilesPath(const QString& path)
{
    d->path = path;
}

void NREstimate::readImage() const
{
    DColor col;

    // Convert pixel values as floats on the 8 bits scale, as expected by the noise level
    // heuristics below, including with 16 bits image where color components are ranged
    // to [0..65535] (255 / 65535 = 1 / 257).

    const float scale = m_orgImage.sixteenBit() ? 257.0F : 1.0F;

    for (int c = 0 ; runningFlag() && (c < 3) ; ++c)
    {
        d->fimg[c] = new float[m_orgImage.numPixels()]();
    }

    int j = 0;

    for (uint y = 0 ; runningFlag() && (y < m_orgImage.height()) ; ++y)
    {
        for (uint x = 0 ; runningFlag() && (x < m_orgImage.width()) ; ++x)
        {
            col           = m_orgImage.getPixelColor(x, y);
            d->fimg[0][j] = col.red()   / scale;
            d->fimg[1][j] = col.green() / scale;
            d->fimg[2][j] = col.blue()  / scale;
            j++;
        }
    }
}

NRContainer NREstimate::settings() const
{
    return d->prm;
}

void NREstimate::startAnalyse()
{

#ifndef __clang_analyzer__

    // Nothing to estimate with an empty image: return the default settings.

    if (m_orgImage.isNull())
    {
        postProgress(100);

        return;
    }

    readImage();
    postProgress(5);

    //--convert fimg to Cv::Mat*-------------------------------------------------------------------------------

    // convert the image into YCrCb color model

    NRFilter::srgb2ycbcr(d->fimg, m_orgImage.numPixels());

    // One dimensional CvMat which stores the image

    cv::Mat points    = cv::Mat(m_orgImage.numPixels(), 3, CV_32FC1);

    // matrix to store the index of the clusters

    cv::Mat clusters  = cv::Mat(m_orgImage.numPixels(), 1, CV_32SC1);

    // pointer variable to handle the CvMat* points (the image in CvMat format)

    float* pointsPtr = reinterpret_cast<float*>(points.data);

    for (uint x = 0 ; runningFlag() && (x < m_orgImage.numPixels()) ; ++x)
    {
        for (int y = 0 ; runningFlag() && (y < 3) ; ++y)
        {
            *pointsPtr++ = (float)d->fimg[y][x];
        }
    }

    qCDebug(DIGIKAM_DIMG_LOG) << "Everything ready for the cvKmeans2 or as it seems to";
    postProgress(10);

    //-- KMEANS ---------------------------------------------------------------------------------------------

    if (runningFlag())
    {
        cv::kmeans(points, d->clusterCount, clusters,
                  cv::TermCriteria(cv::TermCriteria::EPS + cv::TermCriteria::MAX_ITER, 10, 1.0), 3, cv::KMEANS_PP_CENTERS);
    }

    qCDebug(DIGIKAM_DIMG_LOG) << "cv::kmeans successfully run";
    postProgress(15);

    //-- Divide into cluster->columns, sample->rows, in matrix standard deviation ---------------------------

    QScopedArrayPointer<int> rowPosition(new int[d->clusterCount] { 0 });

    // The row position array would just make the hold the number of elements in each cluster

    for (uint i = 0 ; runningFlag() && (i < d->clusterCount) ; ++i)
    {
        // initializing the cluster count array

        rowPosition[i] = 0;
    }

    int rowIndex    = 0;
    int columnIndex = 0;

    for (uint i = 0 ; runningFlag() && (i < m_orgImage.numPixels()) ; ++i)
    {
        columnIndex = clusters.at<int>(i);
        rowPosition[columnIndex]++;
    }

/*
    qCDebug(DIGIKAM_DIMG_LOG) << "Lets see what the rowPosition array looks like : ";

    for (uint i = 0 ; runningFlag() && (i < d->clusterCount) ; ++i)
    {
        qCDebug(DIGIKAM_DIMG_LOG) << "Cluster : "<< i << " the count is :" << rowPosition[i];
    }
*/

    qCDebug(DIGIKAM_DIMG_LOG) << "array indexed, and ready to find maximum";
    postProgress(20);

    //-- Finding maximum of the rowPosition array ------------------------------------------------------------

    int max = rowPosition[0];

    for (uint i = 1 ; runningFlag() && (i < d->clusterCount) ; ++i)
    {
        if (rowPosition[i] > max)
        {
            max = rowPosition[i];
        }
    }

    QString maxString;
    maxString.append(QString::number(max));

    qCDebug(DIGIKAM_DIMG_LOG) << QString::fromLatin1("maximum declared = %1").arg(maxString);
    postProgress(25);

    //-- Divide and conquer ---------------------------------------------------------------------------------

    cv::Mat sd = cv::Mat(max, (d->clusterCount * points.cols), CV_32FC1);

    postProgress(30);

    //-- Initialize the rowPosition array -------------------------------------------------------------------

    QScopedArrayPointer<int> rPosition(new int[d->clusterCount] { 0 });

    for (uint i = 0 ; runningFlag() && (i < d->clusterCount) ; ++i)
    {
        rPosition[i] = 0;
    }

    float* ptr = nullptr;

    qCDebug(DIGIKAM_DIMG_LOG) << "The rowPosition array is ready!";
    postProgress(40);

    for (uint i = 0 ; runningFlag() && (i < m_orgImage.numPixels()) ; ++i)
    {
        columnIndex = clusters.at<int>(i);
        rowIndex    = rPosition[columnIndex];

        // moving to the right row

        ptr         = reinterpret_cast<float*>(sd.data + rowIndex*(sd.step));

        // moving to the right column

        for (int j = 0 ; runningFlag() && (j < columnIndex) ; ++j)
        {
            for (int z = 0 ; runningFlag() && (z < (points.cols)) ; ++z)
            {
                ptr++;
            }
        }

        for (int z = 0 ; runningFlag() && (z < (points.cols)) ; ++z)
        {
            *ptr++ = points.at<float>(i, z);
        }

        rPosition[columnIndex] = rPosition[columnIndex] + 1;
    }

    qCDebug(DIGIKAM_DIMG_LOG) << "sd matrix creation over!";
    postProgress(50);

    //-- This part of the code would involve the sd matrix and make the mean and the std of the data -------------------

    cv::Scalar std;
    cv::Scalar mean;
    int      totalcount = 0; // Number of non-empty clusters
    cv::Mat meanStore    = cv::Mat(d->clusterCount, points.cols, CV_32FC1);
    cv::Mat stdStore     = cv::Mat(d->clusterCount, points.cols, CV_32FC1);
    float* meanStorePtr = reinterpret_cast<float*>(meanStore.data);
    float* stdStorePtr  = reinterpret_cast<float*>(stdStore.data);

    for (int i = 0 ; runningFlag() && (i < sd.cols) ; ++i)
    {
        // cppcheck-suppress knownConditionTrueFalse
        if (runningFlag() && (rowPosition[(i/points.cols)] >= 1))
        {
            cv::Mat workingArr = cv::Mat(rowPosition[(i / points.cols)], 1, CV_32FC1);
            ptr               = reinterpret_cast<float*>(workingArr.data);

            // cppcheck-suppress knownConditionTrueFalse
            for (int j = 0 ; runningFlag() && (j < rowPosition[(i / (points.cols))]) ; ++j)
            {
                *ptr++ = sd.at<float>(j, i);
            }

            cv::meanStdDev(workingArr, mean, std);
            *meanStorePtr++ = (float)mean.val[0];
            *stdStorePtr++  = (float)std.val[0];
            totalcount++;
        }
    }

    qCDebug(DIGIKAM_DIMG_LOG) << "Make the mean and the std of the data";
    postProgress(60);

    // -----------------------------------------------------------------------------------------------------------------

    meanStorePtr = reinterpret_cast<float*>(meanStore.data);
    stdStorePtr  = reinterpret_cast<float*>(stdStore.data);

    if (runningFlag() && !d->path.isEmpty())
    {
        QFileInfo logInfo(d->path);
        QString logFile = logInfo.absolutePath() + QLatin1Char('/') +
                          logInfo.completeBaseName() + QLatin1String("-logMeanStd.txt");

        QFile filems(logFile);

        if (filems.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream oms(&filems);
            oms << "Mean Data\n";

            for (int i = 0 ; i < totalcount ; ++i)
            {
                oms << *meanStorePtr++;
                oms << "\t";

                if (((i + 1) % 3) == 0)
                {
                    oms << "\n";
                }
            }

            oms << "\nStd Data\n";

            for (int i = 0 ; i < totalcount ; ++i)
            {
                oms << *stdStorePtr++;
                oms << "\t";

                if (((i + 1) % 3) == 0)
                {
                    oms << "\n";
                }
            }

            filems.close();

            qCDebug(DIGIKAM_DIMG_LOG) << "Done with the basic work of storing the mean and the std";
        }
    }

    postProgress(70);

    //-- Calculating weighted mean, and weighted std -----------------------------------------------------------

    QTextStream owms;
    QFile       filewms;

    if (runningFlag() && !d->path.isEmpty())
    {
        QFileInfo logInfo(d->path);
        QString logFile2 = logInfo.absolutePath() + QLatin1Char('/') +
                           logInfo.completeBaseName() + QLatin1String("-logWeightedMeanStd.txt");

        filewms.setFileName(logFile2);

        if (filewms.open(QIODevice::WriteOnly | QIODevice::Text))
            owms.setDevice(&filewms);
    }

    QString info;
    float   datasd[3] = {0.0f, 0.0f, 0.0f};

    for (int j = 0 ; runningFlag() && (j < points.cols) ; ++j)
    {
        // Weighted accumulators must be reset for each channel.

        float weightedMean = 0.0f;
        float weightedStd  = 0.0f;

        meanStorePtr = reinterpret_cast<float*>(meanStore.data);
        stdStorePtr  = reinterpret_cast<float*>(stdStore.data);

        // Move to the first entry dedicated to the current channel. Each cluster adds
        // points.cols consecutive entries to the matrix, one per channel, and the pointer
        // is already positioned at the beginning of the matrix.

        for (int moveToChannel = 0 ; moveToChannel < j ; ++moveToChannel)
        {
            meanStorePtr++;
            stdStorePtr++;
        }

        for (uint i = 0 ; i < d->clusterCount ; ++i)
        {
            if (rowPosition[i] >= 1)
            {
                weightedMean += (*meanStorePtr) * rowPosition[i];
                weightedStd  += (*stdStorePtr)  * rowPosition[i];
                meanStorePtr += points.cols;
                stdStorePtr  += points.cols;
            }
        }

        weightedMean = weightedMean / (m_orgImage.numPixels());
        weightedStd  = weightedStd  / (m_orgImage.numPixels());
        datasd[j]    = weightedStd;

        if (!d->path.isEmpty())
        {
            owms << QLatin1String("\nChannel : ")     << j            << QLatin1Char('\n');
            owms << QLatin1String("Weighted Mean : ") << weightedMean << QLatin1Char('\n');
            owms << QLatin1String("Weighted Std  : ") << weightedStd  << QLatin1Char('\n');
        }

        info.append(QLatin1String("\n\nChannel: "));
        info.append(QString::number(j));
        info.append(QLatin1String("\nWeighted Mean: "));
        info.append(QString::number(weightedMean));
        info.append(QLatin1String("\nWeighted Standard Deviation: "));
        info.append(QString::number(weightedStd));
    }

    if (runningFlag() && !d->path.isEmpty())
    {
        filewms.close();
    }

    qCDebug(DIGIKAM_DIMG_LOG) << "Info : " << info;
    postProgress(80);

    // -- adaptation ---------------------------------------------------------------------------------------

    double L      = 1.2;
    double LSoft  = 0.9;
    double Cr     = 1.2;
    double CrSoft = 0.9;
    double Cb     = 1.2;
    double CbSoft = 0.9;

    if (runningFlag())
    {
        if      (datasd[0] < 7)
        {
            L = datasd[0] - 0.98;
        }

        // cppcheck-suppress knownConditionTrueFalse
        else if ((datasd[0] >= 7) && (datasd[0] < 8))
        {
            L = datasd[0] - 1.2;
        }

        else if ((datasd[0] >= 8) && (datasd[0] < 9))
        {
            L = datasd[0] - 1.5;
        }

        else
        {
            L = datasd[0] - 1.7;
        }

        if (L < 0)
        {
            L = 0;
        }

        if (L > 9)
        {
            L = 9;
        }

        Cr = datasd[2] * 0.8;
        Cb = datasd[1] * 0.8;

        if (Cr > 7)
        {
            Cr = 7;
        }

        if (Cb > 7)
        {
            Cb = 7;
        }

        L  = floorf(L  * 100) / 100;
        Cb = floorf(Cb * 100) / 100;
        Cr = floorf(Cr * 100) / 100;

        if      (L > 9)
        {
            LSoft = CrSoft = CbSoft = 0.8;
        }
        else if (L > 3)
        {
            LSoft = CrSoft = CbSoft = 0.7;
        }
        else
        {
            LSoft = CrSoft = CbSoft = 0.6;
        }
    }

    d->prm.thresholds[0] = L;
    d->prm.thresholds[1] = Cb;
    d->prm.thresholds[2] = Cr;
    d->prm.softness[0]   = LSoft;
    d->prm.softness[1]   = CbSoft;
    d->prm.softness[2]   = CrSoft;

    qCDebug(DIGIKAM_DIMG_LOG) << "All is completed";
    postProgress(90);

    //-- releasing matrices and closing files ----------------------------------------------------------------------

    for (uint i = 0 ; i < 3 ; ++i)
    {
        delete [] d->fimg[i];
    }

    postProgress(100);

#endif

}

} // namespace Digikam

#include "moc_nrestimate.cpp"
