/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-23
 * Description : Video Editor engine : media probe and lossless trim writer
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QImage>
#include <QMetaType>
#include <QString>
#include <QtGlobal>
#include <functional>

// Local includes

#include "digikam_export.h"

namespace Digikam
{

/**
 * Properties of a video media, as detected with FFmpeg.
 * NOTE: the class is exported for the method defined in videoeditwriter.cpp,
 * as the whole class must be visible out of digiKam core library.
 */
struct DIGIKAM_EXPORT VideoEditInfo
{
    bool    valid            = false;
    QString error;

    int     videoStreamIndex = -1;
    int     audioStreamIndex = -1;

    int     width            = 0;
    int     height           = 0;
    qint64  durationMSecs    = 0;

    QString containerName;
    QString videoCodecName;
    QString audioCodecName;

    /**
     * Current clockwise orientation of the video, in degrees,
     * as stored in the container display matrix (0, 90, 180, 270).
     */
    int     rotationDegrees  = 0;

    /**
     * Return true if the target container can store a rotation
     * as metadata (QuickTime based containers only).
     */
    bool supportsRotationMetadata() const;
};

/**
 * Output preset of the video editor.
 */
enum VideoEditPreset
{
    PresetStreamCopy = 0,   ///< Same container: loss-less stream copy.
    PresetMp4H264,          ///< MP4 container with H.264 video, re-encoded.
    PresetMp4H265,          ///< MP4 container with H.265 video, re-encoded.
    PresetWebmVp9           ///< WebM container with VP9 video, re-encoded.
};

/**
 * Target file extension for an output preset ("mp4", "webm", ...).
 * With the stream copy preset, the extension of the input file is used.
 */
inline QString videoEditPresetExtension(VideoEditPreset preset)
{
    switch (preset)
    {
        case PresetMp4H264:
        case PresetMp4H265:  return QLatin1String("mp4");
        case PresetWebmVp9:  return QLatin1String("webm");
        default:             return QString();
    }
}

/**
 * Parameters of a lossless trim operation.
 */
struct VideoEditSettings
{
    QString inputPath;
    QString outputPath;
    QString outputTempPath;

    qint64  startMSecs       = 0;
    qint64  endMSecs         = 0;       ///< 0 = end of the media.

    /**
     * Absolute clockwise orientation of the target file, in degrees.
     * The value includes the current orientation stored in input file.
     */
    int     rotationDegrees  = 0;

    /**
     * Output preset. With a re-encoding preset, the orientation is baked
     * in the video frames with a transpose filter (whatever the input
     * container), and the audio stream is copied when the target container
     * supports it, else re-encoded (AAC for MP4, Opus for WebM).
     */
    VideoEditPreset outputPreset = PresetStreamCopy;

    /**
     * Constant Rate Factor for the re-encoded video (0-51).
     */
    int     videoCrf        = 23;

    /**
     * Video adjustments applied with a re-encoding preset, through the
     * FFmpeg eq and exposure filters in the filter graph.
     * Brightness is in [-1.0, 1.0] with 0.0 as neutral value;
     * contrast, saturation and gamma are neutral at 1.0;
     * exposure is in EV in [-3.0, 3.0] with 0.0 as neutral value.
     * Adjustments are ignored with the stream copy preset.
     */
    double  videoBrightness = 0.0;
    double  videoContrast   = 1.0;
    double  videoSaturation = 1.0;
    double  videoGamma      = 1.0;
    double  videoExposure   = 0.0;

    /**
     * Free angle rotation in degrees, applied after the orientation to
     * straighten the horizon, in [-45.0, 45.0], default 0.0. The frames
     * are zoomed and cropped to hide the rotation corners, like the
     * straighten tool of a smartphone. Like the adjustments, it is only
     * applied with a re-encoding preset.
     */
    double  videoStraighten  = 0.0;

    /**
     * Target video height in pixels, 0 to keep the original size.
     * The aspect ratio is preserved, the width is rounded to an even
     * value for the yuv420p encoder, and the video is never scaled up:
     * a target height larger than the source height is ignored.
     * Like the adjustments, it is only applied with a re-encoding preset.
     */
    int     videoResolutionHeight = 0;

    bool    keepFileDate     = true;
};

/**
 * Result of a lossless trim operation.
 */
struct VideoEditResult
{
    bool    success          = false;
    bool    cancelled        = false;
    QString error;
    QString outputPath;

    /**
     * Effective start and end times of the target file, in milliseconds.
     * The effective start is the first video key-frame at or before the
     * requested start time: the trim is loss-less and aligned on key-frames.
     */
    qint64  effectiveStartMSecs = 0;
    qint64  effectiveEndMSecs   = 0;
};

/**
 * The Video Editor engine.
 *
 * The engine is a thin layer over FFmpeg libraries (libavformat, libavcodec,
 * libavutil) already linked by digiKam for video thumbnails and the media
 * player backend. All operations are performed in-process: no external
 * FFmpeg binary is used.
 *
 * trimVideo() copies packets from input to output without re-encoding
 * (stream copy), exactly like the ffmpeg CLI with "-c copy". Streams are
 * preserved as-is, container metadata are copied, and the video orientation
 * can be changed through the container display matrix (QuickTime based
 * containers only).
 */
class DIGIKAM_EXPORT VideoEditWriter
{
public:

    /**
     * Progress callback: percent value in [0, 100].
     */
    typedef std::function<void(int)> ProgressFunc;

    /**
     * Cancel callback: return true to abort processing.
     */
    typedef std::function<bool()> CancelFunc;

public:

    /**
     * Open the media with FFmpeg and collect stream properties.
     */
    static VideoEditInfo probeVideo(const QString& filePath);

    /**
     * Perform a trim of the media, loss-less with the stream copy preset,
     * or re-encoded with a transcode preset. The output file is first
     * written to outputTempPath, then renamed to outputPath when
     * processing completes successfully.
     */
    static VideoEditResult trimVideo(const VideoEditSettings& settings,
                                     const ProgressFunc& progress = nullptr,
                                     const CancelFunc& cancelled  = nullptr);

    /**
     * Render the video frame at the given time with the rotation and the
     * adjustments of the settings applied, as a RGB image for preview.
     * The filter graph is the same than for a transcode operation, so the
     * preview matches the target file. Return a null image when the frame
     * cannot be extracted.
     */
    static QImage renderPreviewFrame(const QString& filePath,
                                     qint64 timeMSecs,
                                     const VideoEditSettings& settings);
};

} // namespace Digikam

Q_DECLARE_METATYPE(Digikam::VideoEditResult)
