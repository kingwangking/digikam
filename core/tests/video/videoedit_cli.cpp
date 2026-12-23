/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-23
 * Description : Video Editor engine CLI test tool
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

// Qt includes

#include <QCoreApplication>
#include <QFileInfo>

// Local includes

#include "videoeditwriter.h"
#include "digikam_debug.h"

using namespace Digikam;

int main(int argc, char** argv)
{
    if (argc <= 1)
    {
        qCDebug(DIGIKAM_TESTS_LOG) << "videoedit_cli - Video Editor engine test tool";
        qCDebug(DIGIKAM_TESTS_LOG) << "Usage: <videofile> [startMSecs endMSecs rotationDegrees [preset videoCrf [brightness contrast saturation gamma exposure [straightenDegrees [resolutionHeight]]]]]";
        qCDebug(DIGIKAM_TESTS_LOG) << "Without extra argument, only the media probe is performed.";
        qCDebug(DIGIKAM_TESTS_LOG) << "Preset: 0 = stream copy, 1 = MP4/H.264, 2 = MP4/H.265, 3 = WebM/VP9.";
        qCDebug(DIGIKAM_TESTS_LOG) << "Adjustments (re-encode only): eq brightness [-1,1], contrast/saturation/gamma (neutral 1), exposure in EV [-3,3].";
        qCDebug(DIGIKAM_TESTS_LOG) << "Straighten: free angle rotation in degrees [-45,45], re-encode only, zoomed and cropped like a smartphone.";
        qCDebug(DIGIKAM_TESTS_LOG) << "Resolution: target height in pixels, 0 = original, re-encode only, never scaled up.";
        return -1;
    }

    QCoreApplication app(argc, argv);

    const QString path = QString::fromLocal8Bit(argv[1]);

    VideoEditInfo info = VideoEditWriter::probeVideo(path);

    if (!info.valid)
    {
        qCDebug(DIGIKAM_TESTS_LOG) << "Cannot probe" << path << ":" << info.error;
        return -1;
    }

    qCDebug(DIGIKAM_TESTS_LOG) << "File           :" << path;
    qCDebug(DIGIKAM_TESTS_LOG) << "Container      :" << info.containerName;
    qCDebug(DIGIKAM_TESTS_LOG) << "Size           :" << info.width << "x" << info.height;
    qCDebug(DIGIKAM_TESTS_LOG) << "Duration       :" << info.durationMSecs << "msecs";
    qCDebug(DIGIKAM_TESTS_LOG) << "Video codec    :" << info.videoCodecName;
    qCDebug(DIGIKAM_TESTS_LOG) << "Audio codec    :" << info.audioCodecName;
    qCDebug(DIGIKAM_TESTS_LOG) << "Rotation       :" << info.rotationDegrees << "deg.";
    qCDebug(DIGIKAM_TESTS_LOG) << "Rotation meta  :" << info.supportsRotationMetadata();

    if (argc < 5)
    {
        return 0;
    }

    const Digikam::VideoEditPreset preset = (Digikam::VideoEditPreset)((argc >= 6)
                                                ? QString::fromLatin1(argv[5]).toInt()
                                                : 0);
    const int videoCrf = (argc >= 7) ? QString::fromLatin1(argv[6]).toInt() : 23;

    const QFileInfo fi(path);
    const QString ext  = (preset == Digikam::PresetStreamCopy)
                          ? fi.suffix()
                          : Digikam::videoEditPresetExtension(preset);
    const QString out = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() +
                       QLatin1String("_trimmed") + QLatin1Char('.') + ext;

    VideoEditSettings settings;
    settings.inputPath      = path;
    settings.outputPath     = out;
    settings.outputTempPath = out + QLatin1String(".part");
    settings.startMSecs     = QString::fromLatin1(argv[2]).toLongLong();
    settings.endMSecs       = QString::fromLatin1(argv[3]).toLongLong();
    settings.rotationDegrees = QString::fromLatin1(argv[4]).toInt();
    settings.outputPreset   = preset;
    settings.videoCrf        = videoCrf;

    if (argc >= 12)
    {
        settings.videoBrightness = QString::fromLatin1(argv[7]).toDouble();
        settings.videoContrast   = QString::fromLatin1(argv[8]).toDouble();
        settings.videoSaturation = QString::fromLatin1(argv[9]).toDouble();
        settings.videoGamma      = QString::fromLatin1(argv[10]).toDouble();
        settings.videoExposure   = QString::fromLatin1(argv[11]).toDouble();
    }

    if (argc >= 13)
    {
        settings.videoStraighten = QString::fromLatin1(argv[12]).toDouble();
    }

    if (argc >= 14)
    {
        settings.videoResolutionHeight = QString::fromLatin1(argv[13]).toInt();
    }

    settings.keepFileDate   = true;

    qCDebug(DIGIKAM_TESTS_LOG) << "Trimming" << settings.startMSecs << "to" << settings.endMSecs
                              << "msecs, rotation" << settings.rotationDegrees
                              << "deg, preset" << preset << ", crf" << videoCrf;
    qCDebug(DIGIKAM_TESTS_LOG) << "Adjustments   : brightness" << settings.videoBrightness
                              << ", contrast" << settings.videoContrast
                              << ", saturation" << settings.videoSaturation
                              << ", gamma" << settings.videoGamma
                              << ", exposure" << settings.videoExposure
                              << ", straighten" << settings.videoStraighten << "deg"
                              << ", resolution height" << settings.videoResolutionHeight << "px";
    qCDebug(DIGIKAM_TESTS_LOG) << "Target file   :" << settings.outputPath;

    VideoEditResult result = VideoEditWriter::trimVideo(
                                 settings,
                                 [](int percent)
                                 {
                                     qCDebug(DIGIKAM_TESTS_LOG) << "Progress:" << percent << "%";
                                 }
                             );

    if (!result.success)
    {
        qCDebug(DIGIKAM_TESTS_LOG) << "Processing failed:" << result.error;
        return -1;
    }

    qCDebug(DIGIKAM_TESTS_LOG) << "Processing done :" << result.outputPath;
    qCDebug(DIGIKAM_TESTS_LOG) << "Effective range :" << result.effectiveStartMSecs
                              << "to" << result.effectiveEndMSecs << "msecs";

    return 0;
}
