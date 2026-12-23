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

#include "videoeditwriter.h"

// Qt includes

#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QVector>

// C++ includes

#include <cstdio>

// KDE includes

#include <klocalizedstring.h>

// FFmpeg includes

extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersrc.h>
#include <libavfilter/buffersink.h>
#include <libavutil/avutil.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/dict.h>
#include <libavutil/display.h>
#include <libavutil/mathematics.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace Digikam
{

namespace
{

/**
 * Convert a packet timestamp to milliseconds.
 * Return -1 if the packet has no usable timestamp.
 */
qint64 packetMSecs(const AVPacket* const pkt, const AVStream* const stream)
{
    if (!pkt || !stream)
    {
        return -1;
    }

    qint64 ts = (pkt->pts != AV_NOPTS_VALUE) ? pkt->pts : pkt->dts;

    if (ts == AV_NOPTS_VALUE)
    {
        return -1;
    }

    return av_rescale_q(ts, stream->time_base, av_make_q(1, 1000));
}

/**
 * Read the current clockwise orientation of the video stream from the
 * container display matrix. This is the same decoding as in DMetadata
 * (see dmetadata_video.cpp).
 */
int sourceRotationDegrees(AVFormatContext* const ic, int videoStreamIndex)
{
    AVStream* const stream = ic->streams[videoStreamIndex];

#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(60, 29, 100)

    const AVPacketSideData* const sd = av_packet_side_data_get(stream->codecpar->coded_side_data,
                                                               stream->codecpar->nb_coded_side_data,
                                                               AV_PKT_DATA_DISPLAYMATRIX);
    const quint8* const sideData = sd ? sd->data : nullptr;

#elif LIBAVFORMAT_VERSION_INT >= AV_VERSION_INT(55, 18, 0)

    const quint8* const sideData = reinterpret_cast<const quint8*>(
                                   av_stream_get_side_data(stream,
                                                           AV_PKT_DATA_DISPLAYMATRIX,
                                                           nullptr));

#endif

#if LIBAVFORMAT_VERSION_INT >= AV_VERSION_INT(55, 18, 0)

    if (sideData)
    {
        double r = av_display_rotation_get(reinterpret_cast<const qint32*>(sideData));

        if (!qIsNaN(r))
        {
            r -= 360 * qFloor(r / 360 + 0.9 / 360);

            return (qRound(360 - r) % 360);
        }
    }

#endif

    return 0;
}

/**
 * Write the absolute clockwise orientation of the target video stream in the
 * container display matrix. QuickTime based containers only.
 * NOTE: display matrix rotation is counter-clockwise, target is clockwise.
 */
bool writeRotationMetadata(AVStream* const outStream, int clockwiseDegrees)
{
    int32_t* const matrix = reinterpret_cast<int32_t*>(av_mallocz(9 * sizeof(int32_t)));

    if (!matrix)
    {
        return false;
    }

    av_display_rotation_set(matrix, -(double)clockwiseDegrees);

#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(60, 31, 100)

    if (!av_packet_side_data_add(&outStream->codecpar->coded_side_data,
                                 &outStream->codecpar->nb_coded_side_data,
                                 AV_PKT_DATA_DISPLAYMATRIX,
                                 reinterpret_cast<uint8_t*>(matrix),
                                 9 * sizeof(int32_t),
                                 0))
    {
        return false;
    }

#elif LIBAVFORMAT_VERSION_INT >= AV_VERSION_INT(55, 18, 0)

    av_stream_set_side_data(outStream,
                            AV_PKT_DATA_DISPLAYMATRIX,
                            reinterpret_cast<uint8_t*>(matrix));

#else

    // Rotation metadata support requires at least FFmpeg 5 API,
    // which digiKam enforces at build time.

    return false;

#endif

    return true;
}

/**
 * Return true if the container can store a rotation display matrix.
 * QuickTime based containers are "mov,mp4,m4a,3gp,3g2,mj2" in FFmpeg.
 */
bool containerSupportsRotation(const QString& formatName)
{
    return (formatName.contains(QLatin1String("mov"), Qt::CaseInsensitive) ||
            formatName.contains(QLatin1String("mp4"), Qt::CaseInsensitive) ||
            formatName.contains(QLatin1String("3g2"), Qt::CaseInsensitive) ||
            formatName.contains(QLatin1String("3gp"), Qt::CaseInsensitive));
}

// ---------------------------------------------------------------------
// Transcode (phase 2): re-encode the video with a transpose filter to bake
// the orientation, and copy or re-encode the audio stream.

/**
 * Video encoder short name for a re-encoding preset.
 */
const char* videoEncoderName(VideoEditPreset preset)
{
    switch (preset)
    {
        case PresetMp4H264:  return "libx264";
        case PresetMp4H265:  return "libx265";
        case PresetWebmVp9:  return "libvpx-vp9";
        default:             return nullptr;
    }
}

/**
 * Target container short name for a re-encoding preset.
 */
const char* containerName(VideoEditPreset preset)
{
    return (preset == PresetWebmVp9) ? "webm" : "mp4";
}

/**
 * Return true if the settings hold at least one non-neutral video
 * adjustment, a free angle rotation, or a video size change.
 * All of them are only applied with a re-encoding preset.
 */
bool videoAdjustmentsUsed(const VideoEditSettings& settings)
{
    return ((settings.videoBrightness != 0.0) ||
            (settings.videoContrast   != 1.0) ||
            (settings.videoSaturation != 1.0) ||
            (settings.videoGamma      != 1.0) ||
            (settings.videoExposure   != 0.0) ||
            (settings.videoStraighten != 0.0) ||
            (settings.videoResolutionHeight != 0));
}

/**
 * Filter chain to rotate the video frames clockwise, to apply the video
 * adjustments, and to convert the frames to yuv420p for the encoder.
 * The chain is shared by the transcode operation and the preview frame.
 */
QString videoFilterDesc(const VideoEditSettings& settings)
{
    QStringList parts;

    switch (((settings.rotationDegrees % 360) + 360) % 360)
    {
        case 90:
            parts << QLatin1String("transpose=1");
            break;

        case 180:
            parts << QLatin1String("transpose=1,transpose=1");
            break;

        case 270:
            parts << QLatin1String("transpose=2");
            break;

        default:
            break;
    }

    if (settings.videoStraighten != 0.0)
    {
        // Free angle rotation to straighten the horizon. The frames are
        // zoomed by cos(a) + (long side / short side) * sin(a) before the
        // rotation, then cropped back to the original size, so the rotated
        // contents cover the whole frame and no black corner is visible.
        // The zoom factor is scale invariant, so each filter computes it
        // locally with its own input dimensions. Sizes are rounded to even
        // numbers for the yuv420p encoder.

        const QString deg  = QString::number(settings.videoStraighten, 'f', 2);
        const QString adeg = QString::number(qAbs(settings.videoStraighten), 'f', 2);

        const QString zoom = QString::fromLatin1(
                                 "(cos(%1*PI/180)+max(iw,ih)/min(iw,ih)*sin(%1*PI/180))").arg(adeg);

        parts << QString::fromLatin1("scale=w='2*trunc(iw*%1/2)':h='2*trunc(ih*%1/2)':flags=lanczos").arg(zoom);
        parts << QString::fromLatin1("rotate=%1*PI/180:c=black").arg(deg);
        parts << QString::fromLatin1("crop=w='2*trunc(iw/(2*%1))':h='2*trunc(ih/(2*%1))'").arg(zoom);
    }

    if (settings.videoResolutionHeight > 0)
    {
        // Scale the video down to the target height, preserving the aspect
        // ratio, and never scaling up: min(ih, target). The width follows
        // the aspect ratio and is rounded to an even value with -2.

        parts << QString::fromLatin1("scale=w=-2:h='2*trunc(min(ih,%1)/2)'")
                     .arg(settings.videoResolutionHeight);
    }

    if (settings.videoExposure != 0.0)
    {
        parts << QString::fromLatin1("exposure=exposure=%1")
                     .arg(settings.videoExposure, 0, 'f', 2);
    }

    QStringList eq;

    if (settings.videoBrightness != 0.0)
    {
        eq << QString::fromLatin1("brightness=%1")
                  .arg(settings.videoBrightness, 0, 'f', 2);
    }

    if (settings.videoContrast != 1.0)
    {
        eq << QString::fromLatin1("contrast=%1")
                  .arg(settings.videoContrast, 0, 'f', 2);
    }

    if (settings.videoSaturation != 1.0)
    {
        eq << QString::fromLatin1("saturation=%1")
                  .arg(settings.videoSaturation, 0, 'f', 2);
    }

    if (settings.videoGamma != 1.0)
    {
        eq << QString::fromLatin1("gamma=%1")
                  .arg(settings.videoGamma, 0, 'f', 2);
    }

    if (!eq.isEmpty())
    {
        parts << QString::fromLatin1("eq=%1").arg(eq.join(QLatin1Char(':')));
    }

    parts << QLatin1String("format=yuv420p");

    return parts.join(QLatin1Char(','));
}

// ---------------------------------------------------------------------

/**
 * All FFmpeg contexts of a transcode session, released in the destructor.
 */
class Q_DECL_HIDDEN TranscodeSession
{
public:

    ~TranscodeSession()
    {
        av_frame_free(&videoDecFrame);
        av_frame_free(&videoFiltFrame);
        av_frame_free(&audioDecFrame);
        av_frame_free(&audioEncFrame);
        av_frame_free(&audioSwrFrame);

        avcodec_free_context(&videoDecCtx);
        avcodec_free_context(&videoEncCtx);
        avcodec_free_context(&audioDecCtx);
        avcodec_free_context(&audioEncCtx);

        swr_free(&swr);
        av_audio_fifo_free(fifo);

        avfilter_graph_free(&graph);

        if (fileOpened)
        {
            avio_closep(&oc->pb);
        }

        avformat_free_context(oc);
        avformat_close_input(&ic);
    }

public:

    AVFormatContext*  ic             = nullptr;
    AVFormatContext*  oc             = nullptr;
    bool              fileOpened     = false;

    // Video

    AVCodecContext*   videoDecCtx    = nullptr;
    AVCodecContext*   videoEncCtx    = nullptr;
    AVFrame*          videoDecFrame  = nullptr;
    AVFrame*          videoFiltFrame = nullptr;
    int               inVideoIndex   = -1;
    AVStream*         inVideoStream  = nullptr;
    AVStream*         outVideoStream = nullptr;
    AVRational        fps            = { 25, 1 };

    AVFilterGraph*    graph          = nullptr;
    AVFilterContext*  buffersrcCtx   = nullptr;
    AVFilterContext*  buffersinkCtx   = nullptr;

    // Audio

    int               inAudioIndex   = -1;
    AVStream*         outAudioStream = nullptr;
    bool              audioCopy      = true;
    AVCodecContext*   audioDecCtx    = nullptr;
    AVCodecContext*   audioEncCtx    = nullptr;
    SwrContext*       swr            = nullptr;
    AVAudioFifo*      fifo           = nullptr;
    AVFrame*          audioDecFrame  = nullptr;
    AVFrame*          audioEncFrame  = nullptr;
    AVFrame*          audioSwrFrame  = nullptr;
    qint64            audioSamples   = 0;

    // Extra data tracks (metadata, tags), copied to the target file.

    QVector<int>      extraOutIndex;
};

/**
 * Push a decoded audio frame through the resampler and the fifo,
 * and encode as many complete audio frames as possible.
 * Return false on error.
 */
bool pushAudioFrame(TranscodeSession* const ctx, const AVFrame* const inFrame, QString& error)
{
    if (!ctx->swr)
    {
        return true;
    }

    // Resample the decoded frame to the encoder format.
    // A null input frame drains the resampler.

    av_frame_unref(ctx->audioSwrFrame);

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)

    ctx->audioSwrFrame->format     = ctx->audioEncCtx->sample_fmt;
    ctx->audioSwrFrame->sample_rate = ctx->audioEncCtx->sample_rate;
    av_channel_layout_copy(&ctx->audioSwrFrame->ch_layout, &ctx->audioEncCtx->ch_layout);

#else

    ctx->audioSwrFrame->format         = ctx->audioEncCtx->sample_fmt;
    ctx->audioSwrFrame->sample_rate    = ctx->audioEncCtx->sample_rate;
    ctx->audioSwrFrame->channel_layout = ctx->audioEncCtx->channel_layout;
    ctx->audioSwrFrame->channels       = ctx->audioEncCtx->channels;

#endif

    if (swr_convert_frame(ctx->swr, ctx->audioSwrFrame, inFrame) < 0)
    {
        error = i18n("Cannot convert the audio stream to the target format.");

        return false;
    }

    if (ctx->audioSwrFrame->nb_samples > 0)
    {
        av_audio_fifo_write(ctx->fifo,
                            reinterpret_cast<void**>(ctx->audioSwrFrame->extended_data),
                            ctx->audioSwrFrame->nb_samples);
    }

    return true;
}

/**
 * Encode as many complete audio frames as available in the fifo.
 * With pad == true, the last incomplete frame is padded with silence.
 * Return false on error.
 */
bool encodeAudioFromFifo(TranscodeSession* const ctx, bool pad, QString& error)
{
    while (av_audio_fifo_size(ctx->fifo) >= ctx->audioEncCtx->frame_size)
    {
        av_audio_fifo_read(ctx->fifo,
                           reinterpret_cast<void**>(ctx->audioEncFrame->extended_data),
                           ctx->audioEncCtx->frame_size);

        ctx->audioEncFrame->pts = ctx->audioSamples;

        ctx->audioSamples += ctx->audioEncFrame->nb_samples;

        AVPacket* pkt = av_packet_alloc();

        int ret = avcodec_send_frame(ctx->audioEncCtx, ctx->audioEncFrame);

        while (ret >= 0)
        {
            ret = avcodec_receive_packet(ctx->audioEncCtx, pkt);

            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            {
                break;
            }

            if (ret < 0)
            {
                error = i18n("Cannot encode the audio stream.");

                av_packet_free(&pkt);

                return false;
            }

            av_packet_rescale_ts(pkt, ctx->audioEncCtx->time_base, ctx->outAudioStream->time_base);
            pkt->stream_index = ctx->outAudioStream->index;

            if (av_interleaved_write_frame(ctx->oc, pkt) < 0)
            {
                error = i18n("Cannot write the audio stream in target file.");

                av_packet_free(&pkt);

                return false;
            }
        }

        av_packet_free(&pkt);
    }

    if (pad && (av_audio_fifo_size(ctx->fifo) > 0))
    {
        // Pad the last incomplete frame with silence.

        const int remaining = av_audio_fifo_size(ctx->fifo);
        const int frameSize = ctx->audioEncCtx->frame_size;

        av_audio_fifo_read(ctx->fifo,
                           reinterpret_cast<void**>(ctx->audioEncFrame->extended_data),
                           remaining);

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)

        const int nbChannels = ctx->audioEncCtx->ch_layout.nb_channels;

#else

        const int nbChannels = ctx->audioEncCtx->channels;

#endif

        av_samples_set_silence(ctx->audioEncFrame->extended_data,
                               remaining,
                               frameSize - remaining,
                               nbChannels,
                               ctx->audioEncCtx->sample_fmt);

        ctx->audioEncFrame->nb_samples = frameSize;
        ctx->audioEncFrame->pts        = ctx->audioSamples;

        ctx->audioSamples += frameSize;

        AVPacket* pkt = av_packet_alloc();

        int ret = avcodec_send_frame(ctx->audioEncCtx, ctx->audioEncFrame);

        while (ret >= 0)
        {
            ret = avcodec_receive_packet(ctx->audioEncCtx, pkt);

            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            {
                break;
            }

            if (ret < 0)
            {
                error = i18n("Cannot encode the audio stream.");

                av_packet_free(&pkt);

                return false;
            }

            av_packet_rescale_ts(pkt, ctx->audioEncCtx->time_base, ctx->outAudioStream->time_base);
            pkt->stream_index = ctx->outAudioStream->index;

            if (av_interleaved_write_frame(ctx->oc, pkt) < 0)
            {
                error = i18n("Cannot write the audio stream in target file.");

                av_packet_free(&pkt);

                return false;
            }
        }

        av_packet_free(&pkt);
    }

    return true;
}

/**
 * Drain the audio encoder with a null frame.
 * Return false on error.
 */
bool flushAudioEncoder(TranscodeSession* const ctx, QString& error)
{
    AVPacket* pkt = av_packet_alloc();

    int ret = avcodec_send_frame(ctx->audioEncCtx, nullptr);

    while (ret >= 0)
    {
        ret = avcodec_receive_packet(ctx->audioEncCtx, pkt);

        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
        {
            break;
        }

        if (ret < 0)
        {
            error = i18n("Cannot encode the audio stream.");

            av_packet_free(&pkt);

            return false;
        }

        av_packet_rescale_ts(pkt, ctx->audioEncCtx->time_base, ctx->outAudioStream->time_base);
        pkt->stream_index = ctx->outAudioStream->index;

        if (av_interleaved_write_frame(ctx->oc, pkt) < 0)
        {
            error = i18n("Cannot write the audio stream in target file.");

            av_packet_free(&pkt);

            return false;
        }
    }

    av_packet_free(&pkt);

    return true;
}

/**
 * Send a filtered video frame to the video encoder, write the packets.
 * Return false on error.
 */
bool encodeVideoFrame(TranscodeSession* const ctx, AVFrame* const frame, QString& error)
{
    AVPacket* pkt = av_packet_alloc();

    int ret = avcodec_send_frame(ctx->videoEncCtx, frame);

    while (ret >= 0)
    {
        ret = avcodec_receive_packet(ctx->videoEncCtx, pkt);

        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
        {
            break;
        }

        if (ret < 0)
        {
            error = i18n("Cannot encode the video stream.");

            av_packet_free(&pkt);

            return false;
        }

        av_packet_rescale_ts(pkt, ctx->videoEncCtx->time_base, ctx->outVideoStream->time_base);
        pkt->stream_index = ctx->outVideoStream->index;

        if (av_interleaved_write_frame(ctx->oc, pkt) < 0)
        {
            error = i18n("Cannot write the video stream in target file.");

            av_packet_free(&pkt);

            return false;
        }
    }

    av_packet_free(&pkt);

    return true;
}

/**
 * Push a decoded video frame through the filter graph,
 * and encode all frames coming out of the graph.
 * Return false on error.
 */
bool pushVideoFrame(TranscodeSession* const ctx, AVFrame* const inFrame, QString& error)
{
    if (inFrame && (av_buffersrc_add_frame(ctx->buffersrcCtx, inFrame) < 0))
    {
        error = i18n("Cannot push the video frame to the filter graph.");

        return false;
    }

    if (!inFrame)
    {
        if (av_buffersrc_add_frame(ctx->buffersrcCtx, nullptr) < 0)
        {
            error = i18n("Cannot flush the video filter graph.");

            return false;
        }
    }

    while (av_buffersink_get_frame(ctx->buffersinkCtx, ctx->videoFiltFrame) >= 0)
    {
        ctx->videoFiltFrame->pts = av_rescale_q(ctx->videoFiltFrame->pts,
                                                ctx->inVideoStream->time_base,
                                                ctx->videoEncCtx->time_base);

        if (!encodeVideoFrame(ctx, ctx->videoFiltFrame, error))
        {
            av_frame_unref(ctx->videoFiltFrame);

            return false;
        }

        av_frame_unref(ctx->videoFiltFrame);
    }

    return true;
}

/**
 * The transcode operation: decode, rotate with a transpose filter,
 * re-encode the video, copy or re-encode the audio.
 */
VideoEditResult transcodeVideo(const VideoEditSettings& settings,
                               const VideoEditWriter::ProgressFunc& progress,
                               const VideoEditWriter::CancelFunc& cancelled)
{
    VideoEditResult result;

    const QFileInfo fi(settings.inputPath);

    TranscodeSession ctx;
    qint64 endMSecs        = settings.endMSecs;
    qint64 firstVideoMSecs = -1;
    qint64 lastVideoMSecs  = -1;
    QString error;

    // --- Open input ----------------------------------------------------

    if (avformat_open_input(&ctx.ic, settings.inputPath.toUtf8().constData(), nullptr, nullptr) < 0)
    {
        result.error = i18n("Cannot open input video file.");

        return result;
    }

    if (avformat_find_stream_info(ctx.ic, nullptr) < 0)
    {
        result.error = i18n("Cannot find stream information in video file.");

        return result;
    }

    for (unsigned int i = 0 ; i < ctx.ic->nb_streams ; ++i)
    {
        if ((ctx.inVideoIndex < 0) && (ctx.ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO))
        {
            ctx.inVideoIndex = (int)i;
        }

        if ((ctx.inAudioIndex < 0) && (ctx.ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO))
        {
            ctx.inAudioIndex = (int)i;
        }
    }

    if (ctx.inVideoIndex < 0)
    {
        result.error = i18n("No video stream found in file.");

        return result;
    }

    ctx.inVideoStream = ctx.ic->streams[ctx.inVideoIndex];

    if (endMSecs <= 0)
    {
        endMSecs = ((ctx.ic->duration != AV_NOPTS_VALUE) && (ctx.ic->duration > 0))
                   ? (qint64)(ctx.ic->duration / (AV_TIME_BASE / 1000))
                   : 0;
    }

    if ((endMSecs > 0) && (settings.startMSecs >= endMSecs))
    {
        result.error = i18n("Invalid selection range.");

        return result;
    }

    // --- Open the video decoder ----------------------------------------

    const AVCodec* const videoDec = avcodec_find_decoder(ctx.inVideoStream->codecpar->codec_id);

    if (!videoDec)
    {
        result.error = i18n("Cannot find the video decoder.");

        return result;
    }

    ctx.videoDecCtx = avcodec_alloc_context3(videoDec);

    if (avcodec_parameters_to_context(ctx.videoDecCtx, ctx.inVideoStream->codecpar) < 0)
    {
        result.error = i18n("Cannot setup the video decoder.");

        return result;
    }

    ctx.videoDecCtx->pkt_timebase = ctx.inVideoStream->time_base;

    if (avcodec_open2(ctx.videoDecCtx, videoDec, nullptr) < 0)
    {
        result.error = i18n("Cannot open the video decoder.");

        return result;
    }

    // --- Create the output context -------------------------------------

    if (avformat_alloc_output_context2(&ctx.oc,
                                       nullptr,
                                       containerName(settings.outputPreset),
                                       settings.outputTempPath.toUtf8().constData()) < 0)
    {
        result.error = i18n("Cannot create output video file.");

        return result;
    }

    // --- Video filter graph: transpose + adjustments + format ----------

    const AVFilter* const buffersrc  = avfilter_get_by_name("buffer");
    const AVFilter* const buffersink = avfilter_get_by_name("buffersink");

    if (!buffersrc || !buffersink)
    {
        result.error = i18n("Cannot find the FFmpeg buffer filters.");

        return result;
    }

    ctx.graph = avfilter_graph_alloc();

    AVRational sar = ctx.videoDecCtx->sample_aspect_ratio;

    if (sar.den <= 0)
    {
        sar = AVRational{0, 1};
    }

    char args[512];

    snprintf(args, sizeof(args),
             "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=%d/%d",
             ctx.videoDecCtx->width,
             ctx.videoDecCtx->height,
             ctx.videoDecCtx->pix_fmt,
             ctx.inVideoStream->time_base.num,
             ctx.inVideoStream->time_base.den,
             sar.num,
             sar.den);

    if (avfilter_graph_create_filter(&ctx.buffersrcCtx, buffersrc, "in", args, nullptr, ctx.graph) < 0)
    {
        result.error = i18n("Cannot create the video filter graph.");

        return result;
    }

    if (avfilter_graph_create_filter(&ctx.buffersinkCtx, buffersink, "out", nullptr, nullptr, ctx.graph) < 0)
    {
        result.error = i18n("Cannot create the video filter graph.");

        return result;
    }

    AVFilterInOut* outputs = avfilter_inout_alloc();
    AVFilterInOut* inputs   = avfilter_inout_alloc();

    const QString filterDesc = videoFilterDesc(settings);

    outputs->name       = av_strdup("in");
    outputs->filter_ctx = ctx.buffersrcCtx;
    outputs->pad_idx    = 0;
    outputs->next       = nullptr;

    inputs->name       = av_strdup("out");
    inputs->filter_ctx = ctx.buffersinkCtx;
    inputs->pad_idx    = 0;
    inputs->next       = nullptr;

    const int parseRet = avfilter_graph_parse_ptr(ctx.graph,
                                                 filterDesc.toUtf8().constData(),
                                                 &inputs,
                                                 &outputs,
                                                 nullptr);

    avfilter_inout_free(&inputs);
    avfilter_inout_free(&outputs);

    if ((parseRet < 0) || (avfilter_graph_config(ctx.graph, nullptr) < 0))
    {
        result.error = i18n("Cannot configure the video filter graph.");

        return result;
    }

    // --- Video encoder -------------------------------------------------

    const AVCodec* const videoEnc = avcodec_find_encoder_by_name(videoEncoderName(settings.outputPreset));

    if (!videoEnc)
    {
        result.error = i18n("The %1 video encoder is not available in this build.",
                            QString::fromLatin1(videoEncoderName(settings.outputPreset)));

        return result;
    }

    ctx.videoEncCtx = avcodec_alloc_context3(videoEnc);

    AVRational fps = ctx.inVideoStream->avg_frame_rate;

    if (fps.num > 0 && fps.den > 0)
    {
        ctx.fps = fps;
    }

    ctx.videoEncCtx->width     = av_buffersink_get_w(ctx.buffersinkCtx);
    ctx.videoEncCtx->height    = av_buffersink_get_h(ctx.buffersinkCtx);
    ctx.videoEncCtx->pix_fmt   = AV_PIX_FMT_YUV420P;
    ctx.videoEncCtx->time_base = av_inv_q(ctx.fps);
    ctx.videoEncCtx->sample_aspect_ratio = av_buffersink_get_sample_aspect_ratio(ctx.buffersinkCtx);
    ctx.videoEncCtx->gop_size   = 250;

    if (settings.outputPreset == PresetWebmVp9)
    {
        // The VP9 encoder works in constant quality mode with a null bit rate.

        ctx.videoEncCtx->bit_rate = 0;
    }

    // NOTE: the constant rate factor is a private option of the encoders.

    AVDictionary* encOpts = nullptr;

    av_dict_set(&encOpts, "crf", QByteArray::number(settings.videoCrf).constData(), 0);

    const int openRet = avcodec_open2(ctx.videoEncCtx, videoEnc, &encOpts);

    av_dict_free(&encOpts);

    if (openRet < 0)
    {
        result.error = i18n("Cannot open the %1 video encoder.",
                            QString::fromLatin1(videoEncoderName(settings.outputPreset)));

        return result;
    }

    ctx.outVideoStream = avformat_new_stream(ctx.oc, nullptr);

    if (!ctx.outVideoStream)
    {
        result.error = i18n("Cannot allocate the output video stream.");

        return result;
    }

    if (avcodec_parameters_from_context(ctx.outVideoStream->codecpar, ctx.videoEncCtx) < 0)
    {
        result.error = i18n("Cannot copy the video stream parameters.");

        return result;
    }

    ctx.outVideoStream->time_base = ctx.videoEncCtx->time_base;

    // --- Audio: copy, or re-encode to AAC/Opus --------------------------

    if (ctx.inAudioIndex >= 0)
    {
        AVStream* const inAudioStream = ctx.ic->streams[ctx.inAudioIndex];
        const AVCodecID audioCodecId   = inAudioStream->codecpar->codec_id;

        ctx.audioCopy = (avformat_query_codec(ctx.oc->oformat, audioCodecId, FF_COMPLIANCE_NORMAL) == 1);

        if (ctx.audioCopy)
        {
            ctx.outAudioStream = avformat_new_stream(ctx.oc, nullptr);

            if (!ctx.outAudioStream ||
                (avcodec_parameters_copy(ctx.outAudioStream->codecpar, inAudioStream->codecpar) < 0))
            {
                result.error = i18n("Cannot copy the audio stream parameters.");

                return result;
            }

            ctx.outAudioStream->codecpar->codec_tag = 0;
            ctx.outAudioStream->time_base           = inAudioStream->time_base;
        }
        else
        {
            const AVCodec* const audioDec = avcodec_find_decoder(audioCodecId);

            if (!audioDec)
            {
                result.error = i18n("Cannot find the audio decoder.");

                return result;
            }

            ctx.audioDecCtx = avcodec_alloc_context3(audioDec);

            if ((avcodec_parameters_to_context(ctx.audioDecCtx, inAudioStream->codecpar) < 0) ||
                (avcodec_open2(ctx.audioDecCtx, audioDec, nullptr) < 0))
            {
                result.error = i18n("Cannot open the audio decoder.");

                return result;
            }

            ctx.audioDecCtx->pkt_timebase = inAudioStream->time_base;

            const AVCodecID targetAudioId = (settings.outputPreset == PresetWebmVp9)
                                            ? AV_CODEC_ID_OPUS
                                            : AV_CODEC_ID_AAC;

            const AVCodec* const audioEnc = avcodec_find_encoder(targetAudioId);

            if (!audioEnc)
            {
                result.error = i18n("Cannot find the %1 audio encoder.",
                                    QString::fromLatin1(targetAudioId == AV_CODEC_ID_OPUS ? "Opus" : "AAC"));

                return result;
            }

            ctx.audioEncCtx = avcodec_alloc_context3(audioEnc);

            ctx.audioEncCtx->sample_fmt = AV_SAMPLE_FMT_FLTP;
            ctx.audioEncCtx->bit_rate   = 128000;

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)

            // The Opus encoder only supports 48 kHz and up to 2 channels.

            if (targetAudioId == AV_CODEC_ID_OPUS)
            {
                ctx.audioEncCtx->sample_rate = 48000;

                if (ctx.audioDecCtx->ch_layout.nb_channels > 2)
                {
                    av_channel_layout_default(&ctx.audioEncCtx->ch_layout, 2);
                }
                else
                {
                    av_channel_layout_copy(&ctx.audioEncCtx->ch_layout, &ctx.audioDecCtx->ch_layout);
                }
            }
            else
            {
                ctx.audioEncCtx->sample_rate = (ctx.audioDecCtx->sample_rate > 0)
                                               ? ctx.audioDecCtx->sample_rate
                                               : 44100;

                av_channel_layout_copy(&ctx.audioEncCtx->ch_layout, &ctx.audioDecCtx->ch_layout);
            }

#else

            if (targetAudioId == AV_CODEC_ID_OPUS)
            {
                ctx.audioEncCtx->sample_rate    = 48000;
                ctx.audioEncCtx->channels       = qMin(2, ctx.audioDecCtx->channels);
                ctx.audioEncCtx->channel_layout = av_get_default_channel_layout(ctx.audioEncCtx->channels);
            }
            else
            {
                ctx.audioEncCtx->sample_rate    = (ctx.audioDecCtx->sample_rate > 0)
                                                  ? ctx.audioDecCtx->sample_rate
                                                  : 44100;
                ctx.audioEncCtx->channels       = ctx.audioDecCtx->channels;
                ctx.audioEncCtx->channel_layout = ctx.audioDecCtx->channel_layout;
            }

#endif

            if (avcodec_open2(ctx.audioEncCtx, audioEnc, nullptr) < 0)
            {
                result.error = i18n("Cannot open the audio encoder.");

                return result;
            }

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)

            if (swr_alloc_set_opts2(&ctx.swr,
                                    &ctx.audioEncCtx->ch_layout,
                                    ctx.audioEncCtx->sample_fmt,
                                    ctx.audioEncCtx->sample_rate,
                                    &ctx.audioDecCtx->ch_layout,
                                    ctx.audioDecCtx->sample_fmt,
                                    ctx.audioDecCtx->sample_rate,
                                    0, nullptr) < 0)

#else

            ctx.swr = swr_alloc_set_opts(nullptr,
                                         ctx.audioEncCtx->channel_layout,
                                         ctx.audioEncCtx->sample_fmt,
                                         ctx.audioEncCtx->sample_rate,
                                         ctx.audioDecCtx->channel_layout,
                                         ctx.audioDecCtx->sample_fmt,
                                         ctx.audioDecCtx->sample_rate,
                                         0, nullptr);

            if (!ctx.swr)

#endif

            {
                result.error = i18n("Cannot create the audio resampler.");

                return result;
            }

            if (swr_init(ctx.swr) < 0)
            {
                result.error = i18n("Cannot initialize the audio resampler.");

                return result;
            }

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)

            const int nbChannels = ctx.audioEncCtx->ch_layout.nb_channels;

#else

            const int nbChannels = ctx.audioEncCtx->channels;

#endif

            ctx.fifo = av_audio_fifo_alloc(ctx.audioEncCtx->sample_fmt, nbChannels, 1);

            if (!ctx.fifo)
            {
                result.error = i18n("Cannot allocate the audio fifo.");

                return result;
            }

            // The audio frame to encode.

            ctx.audioEncFrame = av_frame_alloc();
            ctx.audioEncFrame->format     = ctx.audioEncCtx->sample_fmt;
            ctx.audioEncFrame->nb_samples = ctx.audioEncCtx->frame_size;
            ctx.audioEncFrame->sample_rate = ctx.audioEncCtx->sample_rate;

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)

            av_channel_layout_copy(&ctx.audioEncFrame->ch_layout, &ctx.audioEncCtx->ch_layout);

#else

            ctx.audioEncFrame->channel_layout = ctx.audioEncCtx->channel_layout;
            ctx.audioEncFrame->channels       = ctx.audioEncCtx->channels;

#endif

            if (av_frame_get_buffer(ctx.audioEncFrame, 0) < 0)
            {
                result.error = i18n("Cannot allocate the audio frame.");

                return result;
            }

            ctx.audioSwrFrame = av_frame_alloc();

            ctx.outAudioStream = avformat_new_stream(ctx.oc, nullptr);

            if (!ctx.outAudioStream ||
                (avcodec_parameters_from_context(ctx.outAudioStream->codecpar, ctx.audioEncCtx) < 0))
            {
                result.error = i18n("Cannot copy the audio stream parameters.");

                return result;
            }

            ctx.outAudioStream->time_base = ctx.audioEncCtx->time_base;
        }
    }

    // --- Extra data tracks: preserve the media metadata -----------------
    // Apple media files store the GPS coordinates and the tags in data
    // tracks, not only in the container metadata. Copy these tracks to
    // the target file when the target container is QuickTime based, so
    // that the metadata are not lost by the re-encoding. Only the first
    // sample of each track is copied: these tracks hold the metadata in
    // one sample at the media start, and the sample timestamps are not
    // relevant after a trim.

    ctx.extraOutIndex.fill(-1, (int)ctx.ic->nb_streams);

    if ((settings.outputPreset == PresetMp4H264) || (settings.outputPreset == PresetMp4H265))
    {
        for (unsigned int i = 0 ; i < ctx.ic->nb_streams ; ++i)
        {
            if ((ctx.ic->streams[i]->codecpar->codec_type != AVMEDIA_TYPE_DATA) ||
                ((int)i == ctx.inVideoIndex)                        ||
                ((int)i == ctx.inAudioIndex))
            {
                continue;
            }

            AVStream* const outDataStream = avformat_new_stream(ctx.oc, nullptr);

            if (!outDataStream ||
                (avcodec_parameters_copy(outDataStream->codecpar, ctx.ic->streams[i]->codecpar) < 0))
            {
                result.error = i18n("Cannot copy the metadata tracks to target file.");

                return result;
            }

            outDataStream->time_base = ctx.ic->streams[i]->time_base;

            ctx.extraOutIndex[(int)i] = (int)outDataStream->index;
        }
    }

    // --- Copy container metadata, write header --------------------------

    if (ctx.ic->metadata)
    {
        av_dict_copy(&ctx.oc->metadata, ctx.ic->metadata, 0);
    }

    AVDictionary* muxOpts = nullptr;

    if (settings.outputPreset != PresetWebmVp9)
    {
        // Fast start: relocate the MP4 index at the beginning of the file.

        av_dict_set(&muxOpts, "movflags", "+faststart", 0);
    }

    if (!(ctx.oc->oformat->flags & AVFMT_NOFILE))
    {
        if (avio_open(&ctx.oc->pb, settings.outputTempPath.toUtf8().constData(), AVIO_FLAG_WRITE) < 0)
        {
            result.error = i18n("Cannot open output video file for writing.");

            av_dict_free(&muxOpts);

            return result;
        }

        ctx.fileOpened = true;
    }

    if (avformat_write_header(ctx.oc, &muxOpts) < 0)
    {
        result.error = i18n("Cannot write video file header.");

        av_dict_free(&muxOpts);

        return result;
    }

    av_dict_free(&muxOpts);

    AVPacket* pkt = av_packet_alloc();

    if (!pkt)
    {
        result.error = i18n("Cannot allocate the packet buffer.");

        return result;
    }

    // --- Copy the first sample of the extra metadata tracks --------------
    // The metadata samples sit at the media start: the scan stops at the
    // first video packet, and the input is rewound before the processing.

    bool extraTracksScanned = false;

    for (int outIndex : ctx.extraOutIndex)
    {
        if (outIndex >= 0)
        {
            extraTracksScanned = true;
        }
    }

    if (extraTracksScanned)
    {
        QVector<bool> gotExtra((int)ctx.ic->nb_streams, false);
        int extraRemaining = 0;

        for (int outIndex : ctx.extraOutIndex)
        {
            if (outIndex >= 0)
            {
                ++extraRemaining;
            }
        }

        while ((extraRemaining > 0) && (av_read_frame(ctx.ic, pkt) >= 0))
        {
            const int inIndex = pkt->stream_index;

            if (ctx.extraOutIndex[inIndex] >= 0)
            {
                if (!gotExtra[inIndex])
                {
                    gotExtra[inIndex] = true;
                    --extraRemaining;

                    AVPacket* outPkt = av_packet_clone(pkt);

                    if (outPkt)
                    {
                        outPkt->stream_index = ctx.extraOutIndex[inIndex];

                        if (av_interleaved_write_frame(ctx.oc, outPkt) < 0)
                        {
                            result.error = i18n("Cannot write the metadata tracks in target file.");
                        }

                        av_packet_free(&outPkt);
                    }
                }
            }
            else if (inIndex == ctx.inVideoIndex)
            {
                // The media samples begin: the metadata samples are read.

                av_packet_unref(pkt);

                break;
            }

            av_packet_unref(pkt);
        }
    }

    // --- Seek to the selection start ------------------------------------

    bool seekDone = false;

    if (settings.startMSecs > 0)
    {
        seekDone = (av_seek_frame(ctx.ic, -1, settings.startMSecs * 1000, AVSEEK_FLAG_BACKWARD) >= 0);
    }
    else if (extraTracksScanned)
    {
        // Rewind the metadata scan, to not miss the first media packets.

        seekDone = (av_seek_frame(ctx.ic, -1, 0, AVSEEK_FLAG_BACKWARD) >= 0);
    }

    if ((settings.startMSecs > 0) && !seekDone)
    {
        av_packet_free(&pkt);

        result.error = i18n("Cannot seek in input video file.");

        return result;
    }

    // --- Process packets --------------------------------------------------

    ctx.videoDecFrame  = av_frame_alloc();
    ctx.videoFiltFrame  = av_frame_alloc();
    ctx.audioDecFrame   = av_frame_alloc();

    bool stop = false;

    while (!stop && (av_read_frame(ctx.ic, pkt) >= 0))
    {
        if (cancelled && cancelled())
        {
            result.cancelled = true;
            stop             = true;

            av_packet_unref(pkt);

            break;
        }

        if (pkt->stream_index == ctx.inVideoIndex)
        {
            // --- Video: decode, filter, encode -----------------------

            const qint64 ptsMSecs = (pkt->pts != AV_NOPTS_VALUE)
                                    ? av_rescale_q(pkt->pts, ctx.inVideoStream->time_base, av_make_q(1, 1000))
                                    : -1;

            if ((endMSecs > 0) && (ptsMSecs > endMSecs))
            {
                stop = true;

                av_packet_unref(pkt);

                break;
            }

            if (ptsMSecs >= 0)
            {
                if (firstVideoMSecs < 0)
                {
                    firstVideoMSecs = ptsMSecs;
                }

                lastVideoMSecs = qMax(lastVideoMSecs, ptsMSecs);

                if (progress && (endMSecs > settings.startMSecs))
                {
                    const qint64 percentVal = ((ptsMSecs - settings.startMSecs) * 100) /
                                              (endMSecs - settings.startMSecs);

                    progress((int)qBound((qint64)0, percentVal, (qint64)99));
                }
            }

            if (avcodec_send_packet(ctx.videoDecCtx, pkt) >= 0)
            {
                while (avcodec_receive_frame(ctx.videoDecCtx, ctx.videoDecFrame) >= 0)
                {
                    if (!pushVideoFrame(&ctx, ctx.videoDecFrame, error))
                    {
                        result.error = error;
                        stop         = true;

                        break;
                    }

                    av_frame_unref(ctx.videoDecFrame);
                }
            }
        }
        else if ((pkt->stream_index == ctx.inAudioIndex) && ctx.outAudioStream)
        {
            if (ctx.audioCopy)
            {
                // --- Audio: stream copy --------------------------------

                AVPacket* outPkt = av_packet_clone(pkt);

                if (outPkt)
                {
                    outPkt->stream_index = ctx.outAudioStream->index;
                    av_packet_rescale_ts(outPkt, ctx.ic->streams[ctx.inAudioIndex]->time_base,
                                         ctx.outAudioStream->time_base);

                    if (av_interleaved_write_frame(ctx.oc, outPkt) < 0)
                    {
                        result.error = i18n("Cannot write the audio stream in target file.");
                        stop         = true;
                    }

                    av_packet_free(&outPkt);
                }
            }
            else if (avcodec_send_packet(ctx.audioDecCtx, pkt) >= 0)
            {
                // --- Audio: decode, resample, encode --------------------

                while (avcodec_receive_frame(ctx.audioDecCtx, ctx.audioDecFrame) >= 0)
                {
                    if (!pushAudioFrame(&ctx, ctx.audioDecFrame, error) ||
                        !encodeAudioFromFifo(&ctx, false, error))
                    {
                        result.error = error;
                        stop         = true;

                        break;
                    }

                    av_frame_unref(ctx.audioDecFrame);
                }
            }
        }

        av_packet_unref(pkt);
    }

    av_packet_free(&pkt);

    // --- Flush the pipeline ------------------------------------------------

    if (!result.cancelled && result.error.isEmpty())
    {
        // Video decoder drain.

        avcodec_send_packet(ctx.videoDecCtx, nullptr);

        while (avcodec_receive_frame(ctx.videoDecCtx, ctx.videoDecFrame) >= 0)
        {
            pushVideoFrame(&ctx, ctx.videoDecFrame, error);
            av_frame_unref(ctx.videoDecFrame);
        }

        // Video filter graph and encoder drain.

        pushVideoFrame(&ctx, nullptr, error);
        encodeVideoFrame(&ctx, nullptr, error);

        // Audio decoder, resampler, fifo and encoder drain.

        if (!ctx.audioCopy && ctx.audioDecCtx)
        {
            avcodec_send_packet(ctx.audioDecCtx, nullptr);

            while (avcodec_receive_frame(ctx.audioDecCtx, ctx.audioDecFrame) >= 0)
            {
                pushAudioFrame(&ctx, ctx.audioDecFrame, error);
                av_frame_unref(ctx.audioDecFrame);
            }

            pushAudioFrame(&ctx, nullptr, error);            // Drain the resampler.
            encodeAudioFromFifo(&ctx, true, error);           // Encode the last frame, padded.
            flushAudioEncoder(&ctx, error);
        }
    }

    if (result.error.isEmpty() && !error.isEmpty())
    {
        result.error = error;
    }

    // --- Finalize -----------------------------------------------------------

    if (!result.cancelled && result.error.isEmpty())
    {
        if (av_write_trailer(ctx.oc) < 0)
        {
            result.error = i18n("Cannot finalize output video file.");
        }
    }

    if (ctx.fileOpened)
    {
        avio_closep(&ctx.oc->pb);
        ctx.fileOpened = false;
    }

    if (result.cancelled)
    {
        QFile::remove(settings.outputTempPath);
        result.error = i18n("Processing cancelled.");

        return result;
    }

    if (!result.error.isEmpty() || (firstVideoMSecs < 0))
    {
        QFile::remove(settings.outputTempPath);

        if (result.error.isEmpty())
        {
            result.error = i18n("No video frame processed.");
        }

        return result;
    }

    if (QFile::exists(settings.outputPath))
    {
        QFile::remove(settings.outputTempPath);
        result.error = i18n("Output video file already exists.");

        return result;
    }

    if (!QFile::rename(settings.outputTempPath, settings.outputPath))
    {
        QFile::remove(settings.outputTempPath);
        result.error = i18n("Cannot rename temporary video file.");

        return result;
    }

    if (settings.keepFileDate)
    {
        QFile out(settings.outputPath);

        if (out.open(QIODevice::ReadWrite))
        {
            out.setFileTime(fi.lastModified(), QFileDevice::FileModificationTime);
            out.close();
        }
    }

    if (progress)
    {
        progress(100);
    }

    result.success             = true;
    result.outputPath          = settings.outputPath;
    result.effectiveStartMSecs = firstVideoMSecs;
    result.effectiveEndMSecs   = lastVideoMSecs;

    return result;
}


} // namespace

// ---------------------------------------------------------------------

bool VideoEditInfo::supportsRotationMetadata() const
{
    return containerSupportsRotation(containerName);
}

VideoEditInfo VideoEditWriter::probeVideo(const QString& filePath)
{
    VideoEditInfo info;
    AVFormatContext* ic = nullptr;

    if (avformat_open_input(&ic, filePath.toUtf8().constData(), nullptr, nullptr) < 0)
    {
        info.error = i18n("Cannot open video file with FFmpeg.");

        return info;
    }

    if (avformat_find_stream_info(ic, nullptr) < 0)
    {
        info.error = i18n("Cannot find stream information in video file.");

        avformat_close_input(&ic);

        return info;
    }

    for (unsigned int i = 0 ; i < ic->nb_streams ; ++i)
    {
        if ((info.videoStreamIndex < 0) && (ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO))
        {
            info.videoStreamIndex = (int)i;
        }

        if ((info.audioStreamIndex < 0) && (ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO))
        {
            info.audioStreamIndex = (int)i;
        }
    }

    if (info.videoStreamIndex < 0)
    {
        info.error = i18n("No video stream found in file.");

        avformat_close_input(&ic);

        return info;
    }

    const AVStream* const vs = ic->streams[info.videoStreamIndex];

    info.width  = vs->codecpar->width;
    info.height = vs->codecpar->height;

    const AVCodecDescriptor* const vdesc = avcodec_descriptor_get(vs->codecpar->codec_id);

    if (vdesc)
    {
        info.videoCodecName = QString::fromLatin1(vdesc->name);
    }

    if (info.audioStreamIndex >= 0)
    {
        const AVCodecDescriptor* const adesc = avcodec_descriptor_get(ic->streams[info.audioStreamIndex]->codecpar->codec_id);

        if (adesc)
        {
            info.audioCodecName = QString::fromLatin1(adesc->name);
        }
    }

    info.containerName  = QString::fromLatin1(ic->iformat ? ic->iformat->name : "");
    info.durationMSecs  = ((ic->duration != AV_NOPTS_VALUE) && (ic->duration > 0))
                          ? (qint64)(ic->duration / (AV_TIME_BASE / 1000))
                          : 0;
    info.rotationDegrees = sourceRotationDegrees(ic, info.videoStreamIndex);
    info.valid           = true;

    avformat_close_input(&ic);

    return info;
}

VideoEditResult VideoEditWriter::trimVideo(const VideoEditSettings& settings,
                                           const ProgressFunc& progress,
                                           const CancelFunc& cancelled)
{
    if (settings.outputPreset != PresetStreamCopy)
    {
        return transcodeVideo(settings, progress, cancelled);
    }

    VideoEditResult result;

    if (videoAdjustmentsUsed(settings))
    {
        result.error = i18n("Video adjustments require a re-encoded output format.");

        return result;
    }

    const QFileInfo fi(settings.inputPath);

    if (!fi.exists() || !fi.isFile())
    {
        result.error = i18n("Input video file does not exist.");

        return result;
    }

    if (settings.outputPath.isEmpty() || settings.outputTempPath.isEmpty())
    {
        result.error = i18n("Output file path is invalid.");

        return result;
    }

    AVFormatContext* ic = nullptr;
    AVFormatContext* oc = nullptr;
    AVPacket* pkt       = nullptr;
    bool fileOpened     = false;
    qint64 endMSecs     = settings.endMSecs;
    qint64 firstVideoMSecs = -1;
    qint64 lastVideoMSecs  = -1;

    // --- Open input file ------------------------------------------------

    if (avformat_open_input(&ic, settings.inputPath.toUtf8().constData(), nullptr, nullptr) < 0)
    {
        result.error = i18n("Cannot open input video file.");

        return result;
    }

    if (avformat_find_stream_info(ic, nullptr) < 0)
    {
        result.error = i18n("Cannot find stream information in video file.");

        avformat_close_input(&ic);

        return result;
    }

    int videoStreamIndex = -1;

    for (unsigned int i = 0 ; i < ic->nb_streams ; ++i)
    {
        if (ic->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
        {
            videoStreamIndex = (int)i;
            break;
        }
    }

    if (videoStreamIndex < 0)
    {
        result.error = i18n("No video stream found in file.");

        avformat_close_input(&ic);

        return result;
    }

    if (endMSecs <= 0)
    {
        endMSecs = ((ic->duration != AV_NOPTS_VALUE) && (ic->duration > 0))
                   ? (qint64)(ic->duration / (AV_TIME_BASE / 1000))
                   : 0;
    }

    if ((endMSecs > 0) && (settings.startMSecs >= endMSecs))
    {
        result.error = i18n("Invalid selection range.");

        avformat_close_input(&ic);

        return result;
    }

    // --- Create output context with the same container ------------------

    if (avformat_alloc_output_context2(&oc,
                                       nullptr,
                                       ic->iformat ? ic->iformat->name : nullptr,
                                       settings.outputTempPath.toUtf8().constData()) < 0)
    {
        result.error = i18n("Cannot create output video file.");

        avformat_close_input(&ic);

        return result;
    }

    // Map all input streams to output streams, in the same order.
    // Packet stream indexes are therefore identical in input and output.

    for (unsigned int i = 0 ; i < ic->nb_streams ; ++i)
    {
        AVStream* const inStream = ic->streams[i];
        AVStream* const outStream = avformat_new_stream(oc, nullptr);

        if (!outStream)
        {
            result.error = i18n("Cannot allocate output stream.");

            avformat_free_context(oc);
            avformat_close_input(&ic);

            return result;
        }

        if (avcodec_parameters_copy(outStream->codecpar, inStream->codecpar) < 0)
        {
            result.error = i18n("Cannot copy stream parameters.");

            avformat_free_context(oc);
            avformat_close_input(&ic);

            return result;
        }

        // Let the muxer pick the codec tag for the target container.

        outStream->codecpar->codec_tag = 0;

        if (inStream->metadata)
        {
            av_dict_copy(&outStream->metadata, inStream->metadata, 0);
        }
    }

    if (ic->metadata)
    {
        av_dict_copy(&oc->metadata, ic->metadata, 0);
    }

    // --- Rotation metadata ----------------------------------------------

    const int targetRotation  = ((settings.rotationDegrees % 360) + 360) % 360;
    const int currentRotation = sourceRotationDegrees(ic, videoStreamIndex);

    if (targetRotation != currentRotation)
    {
        if (!containerSupportsRotation(QString::fromLatin1(oc->oformat ? oc->oformat->name : "")))
        {
            result.error = i18n("Rotation metadata is only supported by QuickTime based containers "
                                "(MP4, MOV). Please use a MP4/MOV file as input, or keep the current orientation.");

            avformat_free_context(oc);
            avformat_close_input(&ic);

            return result;
        }

        if (!writeRotationMetadata(oc->streams[videoStreamIndex], targetRotation))
        {
            result.error = i18n("Cannot write rotation metadata in output video file.");

            avformat_free_context(oc);
            avformat_close_input(&ic);

            return result;
        }
    }

    // --- Open output file -------------------------------------------------

    if (!(oc->oformat->flags & AVFMT_NOFILE))
    {
        if (avio_open(&oc->pb, settings.outputTempPath.toUtf8().constData(), AVIO_FLAG_WRITE) < 0)
        {
            result.error = i18n("Cannot open output video file for writing.");

            avformat_free_context(oc);
            avformat_close_input(&ic);

            return result;
        }

        fileOpened = true;
    }

    if (avformat_write_header(oc, nullptr) < 0)
    {
        result.error = i18n("Cannot write video file header. The stream copy is probably not "
                            "supported by the target container.");

        if (fileOpened)
        {
            avio_closep(&oc->pb);
        }

        avformat_free_context(oc);
        avformat_close_input(&ic);

        return result;
    }

    // --- Seek to the selection start --------------------------------------
    // The seek lands on the key-frame at or before the requested time:
    // the trim is loss-less, the effective start can be slightly earlier.

    if (settings.startMSecs > 0)
    {
        if (av_seek_frame(ic, -1, settings.startMSecs * 1000, AVSEEK_FLAG_BACKWARD) < 0)
        {
            result.error = i18n("Cannot seek in input video file.");

            if (fileOpened)
            {
                avio_closep(&oc->pb);
            }

            avformat_free_context(oc);
            avformat_close_input(&ic);

            return result;
        }
    }

    // --- Copy packets ------------------------------------------------------

    pkt = av_packet_alloc();

    if (!pkt)
    {
        result.error = i18n("Cannot allocate video packet.");

        if (fileOpened)
        {
            avio_closep(&oc->pb);
        }

        avformat_free_context(oc);
        avformat_close_input(&ic);

        return result;
    }

    while (av_read_frame(ic, pkt) >= 0)
    {
        if (cancelled && cancelled())
        {
            result.cancelled = true;

            av_packet_unref(pkt);

            break;
        }

        const AVStream* const inStream  = ic->streams[pkt->stream_index];
        AVStream* const outStream       = oc->streams[pkt->stream_index];

        const qint64 ptsMSecs = packetMSecs(pkt, inStream);

        if ((pkt->stream_index == videoStreamIndex) && (ptsMSecs >= 0))
        {
            if ((endMSecs > 0) && (ptsMSecs > endMSecs))
            {
                av_packet_unref(pkt);

                break;
            }

            if (firstVideoMSecs < 0)
            {
                firstVideoMSecs = ptsMSecs;
            }

            lastVideoMSecs = qMax(lastVideoMSecs, ptsMSecs);

            if (progress && (endMSecs > settings.startMSecs))
            {
                const qint64 percentVal = ((ptsMSecs - settings.startMSecs) * 100) /
                                          (endMSecs - settings.startMSecs);

                const int percent = (int)qBound((qint64)0, percentVal, (qint64)99);

                progress(percent);
            }
        }

        av_packet_rescale_ts(pkt, inStream->time_base, outStream->time_base);

        if (av_interleaved_write_frame(oc, pkt) < 0)
        {
            result.error = i18n("Cannot write video packet. The stream copy is probably not "
                                "supported by the target container.");

            av_packet_unref(pkt);

            break;
        }

        av_packet_unref(pkt);
    }

    if (!result.cancelled)
    {
        if (result.error.isEmpty())
        {
            if (av_write_trailer(oc) < 0)
            {
                result.error = i18n("Cannot finalize output video file.");
            }
        }
    }

    av_packet_free(&pkt);

    avformat_free_context(oc);
    avformat_close_input(&ic);

    if (result.cancelled)
    {
        QFile::remove(settings.outputTempPath);
        result.error = i18n("Processing cancelled.");

        return result;
    }

    if (!result.error.isEmpty() || (firstVideoMSecs < 0))
    {
        QFile::remove(settings.outputTempPath);

        if (result.error.isEmpty())
        {
            result.error = i18n("No video packet processed.");
        }

        return result;
    }

    // --- Publish the target file ----------------------------------------

    if (QFile::exists(settings.outputPath))
    {
        QFile::remove(settings.outputTempPath);
        result.error = i18n("Output video file already exists.");

        return result;
    }

    if (!QFile::rename(settings.outputTempPath, settings.outputPath))
    {
        QFile::remove(settings.outputTempPath);
        result.error = i18n("Cannot rename temporary video file.");

        return result;
    }

    if (settings.keepFileDate)
    {
        QFile out(settings.outputPath);

        if (out.open(QIODevice::ReadWrite))
        {
            out.setFileTime(fi.lastModified(), QFileDevice::FileModificationTime);
            out.close();
        }
    }

    if (progress)
    {
        progress(100);
    }

    result.success             = true;
    result.outputPath          = settings.outputPath;
    result.effectiveStartMSecs = firstVideoMSecs;
    result.effectiveEndMSecs   = lastVideoMSecs;

    return result;
}

QImage VideoEditWriter::renderPreviewFrame(const QString& filePath,
                                          qint64 timeMSecs,
                                          const VideoEditSettings& settings)
{
    QImage preview;

    AVFormatContext* ic            = nullptr;
    AVCodecContext*  decCtx        = nullptr;
    AVFilterGraph*   graph         = nullptr;
    AVFilterContext* buffersrcCtx   = nullptr;
    AVFilterContext* buffersinkCtx  = nullptr;
    AVFrame*         decFrame      = nullptr;
    AVFrame*         filtFrame     = nullptr;
    AVPacket*        pkt           = nullptr;
    SwsContext*      swsCtx        = nullptr;

    // --- Open input and find the video stream ----------------------------

    if (avformat_open_input(&ic, filePath.toUtf8().constData(), nullptr, nullptr) < 0)
    {
        return preview;
    }

    if (avformat_find_stream_info(ic, nullptr) < 0)
    {
        avformat_close_input(&ic);

        return preview;
    }

    const int videoStreamIndex = av_find_best_stream(ic, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);

    if (videoStreamIndex < 0)
    {
        avformat_close_input(&ic);

        return preview;
    }

    AVStream* const stream = ic->streams[videoStreamIndex];
    const AVCodec* const dec = avcodec_find_decoder(stream->codecpar->codec_id);

    if (!dec)
    {
        avformat_close_input(&ic);

        return preview;
    }

    decCtx = avcodec_alloc_context3(dec);

    if (!decCtx)
    {
        avformat_close_input(&ic);

        return preview;
    }

    if (avcodec_parameters_to_context(decCtx, stream->codecpar) < 0)
    {
        avcodec_free_context(&decCtx);
        avformat_close_input(&ic);

        return preview;
    }

    decCtx->pkt_timebase = stream->time_base;

    if (avcodec_open2(decCtx, dec, nullptr) < 0)
    {
        avcodec_free_context(&decCtx);
        avformat_close_input(&ic);

        return preview;
    }

    // --- Seek to the target time, then decode the first frame found -----
    // The seek is backward: the first frame decoded after the seek is
    // at, or just before, the target time. This is accurate enough for
    // a preview, and robust with all kinds of media.

    if (timeMSecs > 0)
    {
        const qint64 ts = av_rescale_q(timeMSecs, AVRational{1, 1000}, stream->time_base);

        if (av_seek_frame(ic, videoStreamIndex, ts, AVSEEK_FLAG_BACKWARD) < 0)
        {
            // The seek failed: the first frames of the media are decoded.
        }

        avcodec_flush_buffers(decCtx);
    }

    decFrame  = av_frame_alloc();
    filtFrame = av_frame_alloc();
    pkt       = av_packet_alloc();

    bool gotFrame = false;

    while (!gotFrame && (av_read_frame(ic, pkt) >= 0))
    {
        if (pkt->stream_index == videoStreamIndex)
        {
            if (avcodec_send_packet(decCtx, pkt) >= 0)
            {
                while (avcodec_receive_frame(decCtx, decFrame) >= 0)
                {
                    gotFrame = true;

                    break;
                }
            }
        }

        av_packet_unref(pkt);
    }

    av_packet_free(&pkt);

    if (!gotFrame)
    {
        av_frame_free(&decFrame);
        av_frame_free(&filtFrame);
        avcodec_free_context(&decCtx);
        avformat_close_input(&ic);

        return preview;
    }

    // --- Filter graph: same filter chain than for a transcode ------------

    const AVFilter* const buffersrc  = avfilter_get_by_name("buffer");
    const AVFilter* const buffersink = avfilter_get_by_name("buffersink");

    graph = avfilter_graph_alloc();

    AVRational sar = decCtx->sample_aspect_ratio;

    if (sar.den <= 0)
    {
        sar = AVRational{0, 1};
    }

    char args[512];

    snprintf(args, sizeof(args),
             "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=%d/%d",
             decCtx->width,
             decCtx->height,
             decCtx->pix_fmt,
             stream->time_base.num,
             stream->time_base.den,
             sar.num,
             sar.den);

    if (!graph || !buffersrc || !buffersink ||
        (avfilter_graph_create_filter(&buffersrcCtx, buffersrc, "in", args, nullptr, graph) < 0) ||
        (avfilter_graph_create_filter(&buffersinkCtx, buffersink, "out", nullptr, nullptr, graph) < 0))
    {
        av_frame_free(&decFrame);
        av_frame_free(&filtFrame);
        avcodec_free_context(&decCtx);
        avfilter_graph_free(&graph);
        avformat_close_input(&ic);

        return preview;
    }

    AVFilterInOut* outputs = avfilter_inout_alloc();
    AVFilterInOut* inputs  = avfilter_inout_alloc();

    outputs->name       = av_strdup("in");
    outputs->filter_ctx = buffersrcCtx;
    outputs->pad_idx    = 0;
    outputs->next       = nullptr;

    inputs->name        = av_strdup("out");
    inputs->filter_ctx  = buffersinkCtx;
    inputs->pad_idx     = 0;
    inputs->next        = nullptr;

    const QString filterDesc = videoFilterDesc(settings);

    const int parseRet = avfilter_graph_parse_ptr(graph,
                                                  filterDesc.toUtf8().constData(),
                                                  &inputs,
                                                  &outputs,
                                                  nullptr);

    avfilter_inout_free(&inputs);
    avfilter_inout_free(&outputs);

    if ((parseRet < 0)                            ||
        (avfilter_graph_config(graph, nullptr) < 0) ||
        (av_buffersrc_add_frame(buffersrcCtx, decFrame) < 0) ||
        (av_buffersink_get_frame(buffersinkCtx, filtFrame) < 0))
    {
        av_frame_free(&decFrame);
        av_frame_free(&filtFrame);
        avcodec_free_context(&decCtx);
        avfilter_graph_free(&graph);
        avformat_close_input(&ic);

        return preview;
    }

    // --- Convert the filtered frame to RGB for a QImage ------------------

    swsCtx = sws_getContext(filtFrame->width,
                            filtFrame->height,
                            static_cast<AVPixelFormat>(filtFrame->format),
                            filtFrame->width,
                            filtFrame->height,
                            AV_PIX_FMT_RGB24,
                            SWS_BICUBIC,
                            nullptr,
                            nullptr,
                            nullptr);

    if (swsCtx)
    {
        QImage image(filtFrame->width, filtFrame->height, QImage::Format_RGB888);

        uint8_t* dstData[4]     = { image.bits(), nullptr, nullptr, nullptr };
        int      dstStride[4]   = { static_cast<int>(image.bytesPerLine()), 0, 0, 0 };

        if (sws_scale(swsCtx,
                      filtFrame->data,
                      filtFrame->linesize,
                      0,
                      filtFrame->height,
                      dstData,
                      dstStride) == filtFrame->height)
        {
            preview = image;
        }
    }

    sws_freeContext(swsCtx);
    av_frame_free(&decFrame);
    av_frame_free(&filtFrame);
    avfilter_graph_free(&graph);
    avcodec_free_context(&decCtx);
    avformat_close_input(&ic);

    return preview;
}

} // namespace Digikam
