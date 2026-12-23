/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-23
 * Description : Video Editor main dialog
 *
 * SPDX-FileCopyrightText: 2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QImage>
#include <QUrl>

// Local includes

#include "dplugindialog.h"
#include "dinfointerface.h"
#include "videoeditwriter.h"

using namespace Digikam;

class QEvent;

namespace DigikamGenericVideoEditorPlugin
{

class VideoEditorPlayer;
class VideoEditorTimeline;

class VideoEditorDlg : public DPluginDialog
{
    Q_OBJECT

public:

    explicit VideoEditorDlg(QWidget* const parent, DInfoInterface* const iface);
    ~VideoEditorDlg() override;

    /**
     * Load a video file to edit. The file must be a single video media,
     * not a collection item group.
     */
    void setVideo(const QUrl& url);

protected:

    bool eventFilter(QObject* obj, QEvent* ev) override;

private Q_SLOTS:

    // Player feedback.

    void slotPlayerDurationChanged(qint64 duration);
    void slotPlayerPositionChanged(qint64 position);
    void slotTimelinePositionChanged(qint64 position);
    void slotPlayerError(const QString& error);

    // Trim selection.

    void slotSelectionChanged(qint64 startMSecs, qint64 endMSecs);
    void slotSetStart();
    void slotSetEnd();
    void slotResetSelection();

    // Filmstrip.

    void slotStripReady(const QImage& strip);

    // Video adjustments.

    void slotAdjustmentChanged();
    void slotResetAdjustments();
    void slotRenderPreview();
    void slotPreviewReady(const QImage& frame);

    // Processing.

    void slotStartStop();
    void slotProgress(int percent);
    void slotTrimDone(const Digikam::VideoEditResult& result);

private:

    void updateSelectionLabel();
    void updateTargetLabel();
    void updateTrimPreviews();
    void updateAdjustmentLabels();
    void requestPreview();
    QString targetFilePath() const;
    void setBusy(bool busy);
    void readSettings();
    void saveSettings();

private:

    class Private;
    Private* const d = nullptr;
};

} // namespace DigikamGenericVideoEditorPlugin
