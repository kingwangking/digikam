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

#include "videoeditordlg.h"

// Qt includes

#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QComboBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QUrl>
#include <QVBoxLayout>

// KDE includes

#include <klocalizedstring.h>
#include <ksharedconfig.h>
#include <kconfiggroup.h>

// Local includes

#include "digikam_debug.h"
#include "videoeditorplayer.h"
#include "videoeditortimeline.h"
#include "videoeditortask.h"

namespace DigikamGenericVideoEditorPlugin
{

/**
 * A small widget to display a still frame preview, aspect-preserved.
 */
class Q_DECL_HIDDEN VideoEditorFrameView : public QWidget
{
public:

    explicit VideoEditorFrameView(QWidget* const parent)
        : QWidget(parent)
    {
        setMinimumSize(120, 90);
    }

    void setImage(const QImage& img)
    {
        m_image = img;
        update();
    }

protected:

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);

        p.fillRect(rect(), palette().color(QPalette::Base));

        if (!m_image.isNull())
        {
            const QSize scaled = m_image.size().scaled(size(), Qt::KeepAspectRatio);

            p.drawImage(QRect((width()  - scaled.width())  / 2,
                              (height() - scaled.height()) / 2,
                              scaled.width(),
                              scaled.height()),
                        m_image);
        }
    }

private:

    QImage m_image;
};

// ---------------------------------------------------------------------

namespace
{

/**
 * Map the [-100, 100] slider range to the FFmpeg eq brightness value.
 */
double sliderToBrightness(const int value)
{
    return value / 100.0;
}

/**
 * Map the [-100, 100] slider range to an FFmpeg eq factor,
 * with a neutral value of 1.0 (contrast, saturation, gamma).
 */
double sliderToScaleFactor(const int value)
{
    return 1.0 + (value / 100.0);
}

/**
 * Map the [-100, 100] slider range to the FFmpeg exposure filter
 * value in EV, in [-3.0, 3.0].
 */
double sliderToExposure(const int value)
{
    return (value * 3.0) / 100.0;
}

/**
 * Create a slider row for a video adjustment in the given grid:
 * a title label, the slider, and a value label filled later.
 */
QSlider* createAdjustmentRow(QGridLayout* const grid,
                              const QString& title,
                              QLabel** const valueLabel,
                              QWidget* const parent)
{
    QSlider* const slider = new QSlider(Qt::Horizontal, parent);
    QLabel* const label   = new QLabel(parent);

    slider->setRange(-100, 100);
    slider->setValue(0);

    const int row = grid->rowCount();

    grid->addWidget(new QLabel(title, parent), row, 0, 1, 1);
    grid->addWidget(slider,                  row, 1, 1, 1);
    grid->addWidget(label,                   row, 2, 1, 1);

    *valueLabel = label;

    return slider;
}

/**
 * Create a row of the media metadata grid:
 * a title label, and a value label filled when a media is loaded.
 */
void createMetaRow(QGridLayout* const grid,
                   const QString& title,
                   QLabel** const valueLabel,
                   QWidget* const parent)
{
    QLabel* const label = new QLabel(parent);

    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);

    const int row = grid->rowCount();

    grid->addWidget(new QLabel(title, parent), row, 0, 1, 1);
    grid->addWidget(label,                   row, 1, 1, 1);

    *valueLabel = label;
}

} // namespace

// ---------------------------------------------------------------------

class Q_DECL_HIDDEN VideoEditorDlg::Private
{
public:

    Private() = default;

public:

    DInfoInterface*       iface         = nullptr;
    QUrl                  url;

    VideoEditInfo         info;
    VideoEditorThread*    thread        = nullptr;

    VideoEditorPlayer*    player        = nullptr;
    VideoEditorTimeline*  timeline      = nullptr;

    VideoEditorFrameView* startView    = nullptr;
    VideoEditorFrameView* endView      = nullptr;

    QImage                filmstrip;

    QLabel*               metaFileLbl     = nullptr;
    QLabel*               metaContainerLbl = nullptr;
    QLabel*               metaVideoLbl    = nullptr;
    QLabel*               metaAudioLbl    = nullptr;
    QLabel*               metaSizeLbl     = nullptr;
    QLabel*               metaDurationLbl  = nullptr;
    QLabel*               metaOrientationLbl = nullptr;

    QLabel*               selectionLbl  = nullptr;
    QLabel*               targetLbl     = nullptr;
    QString               targetPath;

    QComboBox*            rotationCB    = nullptr;
    QComboBox*            formatCB     = nullptr;
    QComboBox*            qualityCB     = nullptr;
    QComboBox*            resolutionCB  = nullptr;
    QLineEdit*            targetDirEdt  = nullptr;
    QLineEdit*            suffixEdt     = nullptr;
    QCheckBox*            keepDateCB    = nullptr;

    QSlider*              brightSld     = nullptr;
    QSlider*              contrastSld   = nullptr;
    QSlider*              gammaSld      = nullptr;
    QSlider*              saturationSld = nullptr;
    QSlider*              exposureSld   = nullptr;

    QSlider*              straightenSld  = nullptr;

    QLabel*               brightVal     = nullptr;
    QLabel*               contrastVal   = nullptr;
    QLabel*               gammaVal      = nullptr;
    QLabel*               saturationVal = nullptr;
    QLabel*               exposureVal   = nullptr;

    QLabel*               straightenVal = nullptr;

    VideoEditorFrameView* adjustView    = nullptr;
    QTimer*               previewTimer  = nullptr;

    QTabWidget*           settingsTabs  = nullptr;
    QSplitter*            splitter      = nullptr;

    QProgressBar*         progressBar  = nullptr;

    bool                  busy          = false;
};

VideoEditorDlg::VideoEditorDlg(QWidget* const parent, DInfoInterface* const iface)
    : DPluginDialog(parent, QLatin1String("VideoEditorDialog")),
      d                            (new Private)
{
    d->iface = iface;

    setWindowTitle(i18nc("@title:window", "Video Editor"));
    setWindowIcon(QIcon::fromTheme(QLatin1String("edit-cut")));
    setModal(false);

    qRegisterMetaType<Digikam::VideoEditResult>();

    d->thread = new VideoEditorThread(this);

    d->player    = new VideoEditorPlayer(this);
    d->timeline  = new VideoEditorTimeline(this);

    d->startView = new VideoEditorFrameView(this);
    d->startView->setToolTip(i18n("Frame at the start of the selection"));

    d->endView   = new VideoEditorFrameView(this);
    d->endView->setToolTip(i18n("Frame at the end of the selection"));

    // --- Trim selection -----------------------------------------------------

    d->selectionLbl = new QLabel(this);
    d->selectionLbl->setWordWrap(true);

    QPushButton* const startSetBtn = new QPushButton(i18nc("@action:button", "Set &Start"), this);
    QPushButton* const endSetBtn   = new QPushButton(i18nc("@action:button", "Set &End"), this);
    QPushButton* const resetBtn    = new QPushButton(i18nc("@action:button", "&Reset"), this);

    startSetBtn->setIcon(QIcon::fromTheme(QLatin1String("media-seek-backward")));
    endSetBtn->setIcon(QIcon::fromTheme(QLatin1String("media-seek-forward")));
    resetBtn->setIcon(QIcon::fromTheme(QLatin1String("edit-reset")));

    startSetBtn->setToolTip(i18n("Set the selection start at the current play-head position"));
    endSetBtn->setToolTip(i18n("Set the selection end at the current play-head position"));

    QHBoxLayout* const selBox = new QHBoxLayout();
    selBox->addWidget(new QLabel(i18n("Selection:"), this));
    selBox->addWidget(d->selectionLbl, 10);
    selBox->addWidget(startSetBtn);
    selBox->addWidget(endSetBtn);
    selBox->addWidget(resetBtn);

    // --- Orientation ---------------------------------------------------------

    d->rotationCB = new QComboBox(this);
    d->rotationCB->addItem(i18n("Do not rotate (current orientation)"),  0);
    d->rotationCB->addItem(i18n("Rotate 90° clockwise"),                 90);
    d->rotationCB->addItem(i18n("Rotate 180°"),                         180);
    d->rotationCB->addItem(i18n("Rotate 270° (90° counterclockwise)"),  270);
    d->rotationCB->setToolTip(i18n("The orientation is stored in the video container as metadata.\n"
                                    "This is a loss-less operation. Only MP4/MOV containers support it."));

    QGridLayout* const rotGrid = new QGridLayout();
    rotGrid->addWidget(new QLabel(i18n("Orientation:"), this), 0, 0, 1, 1);
    rotGrid->addWidget(d->rotationCB,                            0, 1, 1, 1);
    rotGrid->setColumnStretch(1, 10);

    // A free angle rotation, to fix for example a crooked horizon.

    d->straightenSld = new QSlider(Qt::Horizontal, this);
    d->straightenSld->setRange(-45, 45);
    d->straightenSld->setValue(0);
    d->straightenSld->setToolTip(i18n("Rotate the video by a free angle to straighten a crooked horizon.\n"
                                       "The video is zoomed and cropped to hide the rotation corners.\n"
                                       "This requires a re-encoded output format."));

    d->straightenVal = new QLabel(this);

    rotGrid->addWidget(new QLabel(i18n("Straighten:"), this), 1, 0, 1, 1);
    rotGrid->addWidget(d->straightenSld,                       1, 1, 1, 1);
    rotGrid->addWidget(d->straightenVal,                        1, 2, 1, 1);

    // --- Adjustments ------------------------------------------------------

    d->previewTimer = new QTimer(this);
    d->previewTimer->setSingleShot(true);
    d->previewTimer->setInterval(400);

    QGridLayout* const adjGrid = new QGridLayout();

    d->brightSld     = createAdjustmentRow(adjGrid, i18n("Brightness:"), &d->brightVal, this);
    d->contrastSld   = createAdjustmentRow(adjGrid, i18n("Contrast:"),   &d->contrastVal, this);
    d->gammaSld      = createAdjustmentRow(adjGrid, i18n("Gamma:"),      &d->gammaVal, this);
    d->saturationSld = createAdjustmentRow(adjGrid, i18n("Saturation:"), &d->saturationVal, this);
    d->exposureSld   = createAdjustmentRow(adjGrid, i18n("Exposure:"),   &d->exposureVal, this);
    adjGrid->setColumnStretch(1, 10);

    d->brightSld->setToolTip(i18n("Adjust the video brightness. Neutral value is 0."));
    d->contrastSld->setToolTip(i18n("Adjust the video contrast. Neutral value is 0."));
    d->gammaSld->setToolTip(i18n("Adjust the video gamma. Neutral value is 0."));
    d->saturationSld->setToolTip(i18n("Adjust the video color saturation. Neutral value is 0."));
    d->exposureSld->setToolTip(i18n("Adjust the video exposure in EV. Neutral value is 0."));

    QPushButton* const adjResetBtn = new QPushButton(i18nc("@action:button", "Re&set"), this);
    adjResetBtn->setIcon(QIcon::fromTheme(QLatin1String("edit-reset")));
    adjResetBtn->setToolTip(i18n("Reset all the adjustments to their neutral value"));

    const int adjBtnRow = adjGrid->rowCount();

    adjGrid->addWidget(adjResetBtn, adjBtnRow, 0, 1, 3);

    d->adjustView = new VideoEditorFrameView(this);
    d->adjustView->setMinimumSize(220, 150);
    d->adjustView->setToolTip(i18n("Frame preview at the current play-head position, "
                                   "with the orientation and the adjustments applied"));

    QLabel* const adjHint = new QLabel(
        i18n("The adjustments are applied with a re-encoded output format. "
             "The preview is refreshed at the play-head position when you change a value."), this);
    adjHint->setWordWrap(true);

    QVBoxLayout* const adjSideBox = new QVBoxLayout();
    adjSideBox->addWidget(d->adjustView, 10);
    adjSideBox->addWidget(adjHint);

    QHBoxLayout* const adjBox = new QHBoxLayout();
    adjBox->addLayout(adjGrid, 10);
    adjBox->addLayout(adjSideBox, 3);

    // --- Output ---------------------------------------------------------------

    d->targetDirEdt = new QLineEdit(this);
    d->targetDirEdt->setClearButtonEnabled(true);

    QToolButton* const targetDirBtn = new QToolButton(this);
    targetDirBtn->setIcon(QIcon::fromTheme(QLatin1String("folder-open")));
    targetDirBtn->setToolTip(i18n("Select the target folder for the processed video"));

    d->suffixEdt = new QLineEdit(this);
    d->suffixEdt->setClearButtonEnabled(true);

    d->keepDateCB = new QCheckBox(i18n("Keep the original file date"), this);
    d->keepDateCB->setChecked(true);

    d->formatCB = new QComboBox(this);
    d->formatCB->addItem(i18n("Same as original (loss-less stream copy)"),
                         QVariant::fromValue(static_cast<int>(Digikam::PresetStreamCopy)));
    d->formatCB->addItem(i18n("MP4 - H.264 video (re-encode)"),
                         QVariant::fromValue(static_cast<int>(Digikam::PresetMp4H264)));
    d->formatCB->addItem(i18n("MP4 - H.265 video (re-encode)"),
                         QVariant::fromValue(static_cast<int>(Digikam::PresetMp4H265)));
    d->formatCB->addItem(i18n("WebM - VP9 video (re-encode)"),
                         QVariant::fromValue(static_cast<int>(Digikam::PresetWebmVp9)));
    d->formatCB->setToolTip(i18n("The video is re-encoded with the selected format when a target "
                                 "format is chosen. With a re-encoding format, the orientation "
                                 "is baked in the video frames, whatever the input container."));

    d->qualityCB = new QComboBox(this);
    d->qualityCB->addItem(i18n("High quality (larger files)"),  18);
    d->qualityCB->addItem(i18n("Balanced"),                     23);
    d->qualityCB->addItem(i18n("Small files (lower quality)"), 28);
    d->qualityCB->setToolTip(i18n("The video quality of the re-encoded target file."));
    d->qualityCB->setEnabled(false);

    QGridLayout* const outGrid = new QGridLayout();
    outGrid->addWidget(new QLabel(i18n("Target folder:"), this),   0, 0, 1, 1);
    outGrid->addWidget(d->targetDirEdt,                             0, 1, 1, 1);
    outGrid->addWidget(targetDirBtn,                                 0, 2, 1, 1);
    outGrid->addWidget(new QLabel(i18n("File name suffix:"), this), 1, 0, 1, 1);
    outGrid->addWidget(d->suffixEdt,                                 1, 1, 1, 2);
    outGrid->addWidget(new QLabel(i18n("Output format:"), this),     2, 0, 1, 1);
    outGrid->addWidget(d->formatCB,                                  2, 1, 1, 2);
    outGrid->addWidget(new QLabel(i18n("Quality:"), this),           3, 0, 1, 1);
    outGrid->addWidget(d->qualityCB,                                 3, 1, 1, 2);

    d->resolutionCB = new QComboBox(this);
    d->resolutionCB->addItem(i18n("Same as original"),          0);
    d->resolutionCB->addItem(i18n("4K UHD (2160p)"),         2160);
    d->resolutionCB->addItem(i18n("Full HD (1080p)"),        1080);
    d->resolutionCB->addItem(i18n("HD (720p)"),               720);
    d->resolutionCB->addItem(i18n("SD (480p)"),               480);
    d->resolutionCB->setToolTip(i18n("Scale the re-encoded video down to the selected height.\n"
                                      "The aspect ratio is preserved, and a video is never scaled up.\n"
                                      "This requires a re-encoded output format."));

    outGrid->addWidget(new QLabel(i18n("Resolution:"), this),       4, 0, 1, 1);
    outGrid->addWidget(d->resolutionCB,                              4, 1, 1, 2);
    outGrid->addWidget(d->keepDateCB,                               5, 0, 1, 3);
    outGrid->setColumnStretch(1, 10);

    // The target file path is displayed below the settings, squeezed in
    // the middle: a too much long path must not widen the settings view.

    QLabel* const targetTitle = new QLabel(i18n("Target File:"), this);

    d->targetLbl = new QLabel(this);
    d->targetLbl->setTextFormat(Qt::PlainText);
    d->targetLbl->setToolTip(i18n("The path of the processed video file"));
    d->targetLbl->installEventFilter(this);

    QVBoxLayout* const outBox = new QVBoxLayout();
    outBox->addLayout(outGrid);
    outBox->addWidget(targetTitle);
    outBox->addWidget(d->targetLbl);
    outBox->addStretch(10);

    // --- Processing --------------------------------------------------------------

    d->progressBar = new QProgressBar(this);
    d->progressBar->setRange(0, 100);
    d->progressBar->setValue(0);
    d->progressBar->setVisible(false);

    // --- Buttons -----------------------------------------------------------------

    m_buttons->addButton(QDialogButtonBox::Close);
    m_buttons->addButton(QDialogButtonBox::Ok);

    m_buttons->button(QDialogButtonBox::Ok)->setText(i18nc("@action:button", "&Save"));
    m_buttons->button(QDialogButtonBox::Ok)->setIcon(QIcon::fromTheme(QLatin1String("document-save")));
    m_buttons->button(QDialogButtonBox::Ok)->setToolTip(i18n("Save the trimmed video file"));

    // --- Layout ---------------------------------------------------------------------

    QHBoxLayout* const previewBox = new QHBoxLayout();
    previewBox->setContentsMargins(0, 0, 0, 0);
    previewBox->addWidget(d->startView, 2);
    previewBox->addWidget(d->player, 10);
    previewBox->addWidget(d->endView, 2);

    // Left side: the previews, the timeline, and the selection buttons only.

    QWidget* const editorBoxWidget = new QWidget(this);

    QVBoxLayout* const editorBox = new QVBoxLayout(editorBoxWidget);
    editorBox->setContentsMargins(0, 0, 0, 0);
    editorBox->addLayout(previewBox, 10);
    editorBox->addWidget(d->timeline);
    editorBox->addLayout(selBox);

    // Right side: the settings, one tab per section. The Metadata tab
    // comes first: the user checks that he edits the right media before
    // to change any setting.

    d->settingsTabs = new QTabWidget(this);

    QWidget* const metaTab  = new QWidget(this);
    QGridLayout* const metaGrid = new QGridLayout(metaTab);

    createMetaRow(metaGrid, i18n("File:"),        &d->metaFileLbl,       this);
    createMetaRow(metaGrid, i18n("Container:"),  &d->metaContainerLbl, this);
    createMetaRow(metaGrid, i18n("Video codec:"), &d->metaVideoLbl,     this);
    createMetaRow(metaGrid, i18n("Audio codec:"), &d->metaAudioLbl,     this);
    createMetaRow(metaGrid, i18n("Dimensions:"),  &d->metaSizeLbl,      this);
    createMetaRow(metaGrid, i18n("Duration:"),   &d->metaDurationLbl,   this);
    createMetaRow(metaGrid, i18n("Orientation:"), &d->metaOrientationLbl, this);
    metaGrid->setColumnStretch(1, 10);
    metaGrid->setRowStretch(metaGrid->rowCount(), 10);

    d->settingsTabs->addTab(metaTab, i18nc("@title:tab", "Metadata"));

    QWidget* const rotTab = new QWidget(this);
    QVBoxLayout* const rotTabBox = new QVBoxLayout(rotTab);
    rotTabBox->addLayout(rotGrid);
    rotTabBox->addStretch();

    d->settingsTabs->addTab(rotTab, i18nc("@title:tab", "Orientation"));

    QWidget* const adjTab = new QWidget(this);
    QVBoxLayout* const adjTabBox = new QVBoxLayout(adjTab);
    adjTabBox->addLayout(adjBox);
    adjTabBox->addStretch();

    d->settingsTabs->addTab(adjTab, i18nc("@title:tab", "Adjustments"));

    QWidget* const outTab = new QWidget(this);
    QVBoxLayout* const outTabBox = new QVBoxLayout(outTab);
    outTabBox->addLayout(outBox);
    outTabBox->addStretch();

    d->settingsTabs->addTab(outTab, i18nc("@title:tab", "Output"));

    // A splitter lets the user give the room he wants to the media view
    // and to the settings view.

    d->splitter = new QSplitter(Qt::Horizontal, this);
    d->splitter->setChildrenCollapsible(false);
    d->splitter->addWidget(editorBoxWidget);
    d->splitter->addWidget(d->settingsTabs);
    d->splitter->setStretchFactor(0, 10);
    d->splitter->setStretchFactor(1, 4);

    QVBoxLayout* const vbx = new QVBoxLayout(this);
    vbx->addWidget(d->splitter, 10);
    vbx->addWidget(d->progressBar);
    vbx->addWidget(m_buttons);

    // --- Connections ----------------------------------------------------------------

    connect(d->player, SIGNAL(signalDurationChanged(qint64)),
            this, SLOT(slotPlayerDurationChanged(qint64)));

    connect(d->player, SIGNAL(signalPositionChanged(qint64)),
            this, SLOT(slotPlayerPositionChanged(qint64)));

    connect(d->player, SIGNAL(signalPlayerError(QString)),
            this, SLOT(slotPlayerError(QString)));

    connect(d->timeline, SIGNAL(signalPositionChanged(qint64)),
            this, SLOT(slotTimelinePositionChanged(qint64)));

    connect(d->timeline, SIGNAL(signalSelectionChanged(qint64,qint64)),
            this, SLOT(slotSelectionChanged(qint64,qint64)));

    connect(startSetBtn, SIGNAL(clicked()),
            this, SLOT(slotSetStart()));

    connect(endSetBtn, SIGNAL(clicked()),
            this, SLOT(slotSetEnd()));

    connect(resetBtn, SIGNAL(clicked()),
            this, SLOT(slotResetSelection()));

    connect(m_buttons->button(QDialogButtonBox::Ok), SIGNAL(clicked()),
            this, SLOT(slotStartStop()));

    connect(d->thread, SIGNAL(signalProgress(int)),
            this, SLOT(slotProgress(int)));

    connect(d->thread, SIGNAL(signalStripReady(QImage)),
            this, SLOT(slotStripReady(QImage)));

    connect(d->brightSld, &QSlider::valueChanged,
            this, &VideoEditorDlg::slotAdjustmentChanged);

    connect(d->contrastSld, &QSlider::valueChanged,
            this, &VideoEditorDlg::slotAdjustmentChanged);

    connect(d->gammaSld, &QSlider::valueChanged,
            this, &VideoEditorDlg::slotAdjustmentChanged);

    connect(d->saturationSld, &QSlider::valueChanged,
            this, &VideoEditorDlg::slotAdjustmentChanged);

    connect(d->exposureSld, &QSlider::valueChanged,
            this, &VideoEditorDlg::slotAdjustmentChanged);

    connect(d->straightenSld, &QSlider::valueChanged,
            this, &VideoEditorDlg::slotAdjustmentChanged);

    connect(adjResetBtn, &QPushButton::clicked,
            this, &VideoEditorDlg::slotResetAdjustments);

    connect(d->previewTimer, &QTimer::timeout,
            this, &VideoEditorDlg::slotRenderPreview);

    connect(d->thread, SIGNAL(signalPreviewReady(QImage)),
            this, SLOT(slotPreviewReady(QImage)));

    connect(targetDirBtn, &QToolButton::clicked,
            this, [this]()
        {
            const QString dir = QFileDialog::getExistingDirectory(
                                    this,
                                    i18nc("@title:window", "Select Target Folder"),
                                    d->targetDirEdt->text().isEmpty()
                                        ? QFileInfo(d->url.toLocalFile()).absolutePath()
                                        : d->targetDirEdt->text());

            if (!dir.isEmpty())
            {
                d->targetDirEdt->setText(dir);
                updateTargetLabel();
            }
        });

    connect(d->targetDirEdt, &QLineEdit::textEdited,
            this, [this]()
        {
            updateTargetLabel();
        });

    connect(d->formatCB, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, [this](int)
        {
            const Digikam::VideoEditPreset preset = static_cast<Digikam::VideoEditPreset>(
                                                        d->formatCB->currentData().toInt());

            d->qualityCB->setEnabled(preset != Digikam::PresetStreamCopy);

            updateTargetLabel();
        });

    connect(d->thread, SIGNAL(signalTrimDone(Digikam::VideoEditResult)),
            this, SLOT(slotTrimDone(Digikam::VideoEditResult)));

    connect(m_buttons->button(QDialogButtonBox::Close), SIGNAL(clicked()),
            this, SLOT(reject()));

    // --- Shortcuts ---------------------------------------------------------------------

    QShortcut* const playSc = new QShortcut(Qt::Key_Space, this);
    connect(playSc, &QShortcut::activated, d->player, &VideoEditorPlayer::togglePlay);

    QShortcut* const startSc = new QShortcut(Qt::Key_I, this);
    connect(startSc, &QShortcut::activated, this, &VideoEditorDlg::slotSetStart);

    QShortcut* const endSc = new QShortcut(Qt::Key_O, this);
    connect(endSc, &QShortcut::activated, this, &VideoEditorDlg::slotSetEnd);

    // ---

    readSettings();

    updateAdjustmentLabels();
}

VideoEditorDlg::~VideoEditorDlg()
{
    saveSettings();
    delete d;
}

void VideoEditorDlg::setVideo(const QUrl& url)
{
    d->url = url;
    d->info = VideoEditWriter::probeVideo(url.toLocalFile());

    if (!d->info.valid)
    {
        QMessageBox::critical(this, qApp->applicationName(),
                              i18n("Cannot load \"%1\" as a video file:\n%2",
                                   url.toLocalFile(), d->info.error));
        return;
    }

    d->player->load(url);
    d->player->setRotation(d->info.rotationDegrees);
    d->player->setSourceSize(d->info.width, d->info.height);

    setWindowTitle(i18nc("@title:window", "Video Editor - %1",
                         QFileInfo(url.toLocalFile()).fileName()));

    d->timeline->setDuration(d->info.durationMSecs);

    // Fill the metadata tab, so the user can check that he edits
    // the right media.

    const QFileInfo fileInfo(url.toLocalFile());

    d->metaFileLbl->setText(fileInfo.fileName());
    d->metaFileLbl->setToolTip(url.toLocalFile());

    d->metaContainerLbl->setText(d->info.containerName);
    d->metaVideoLbl->setText(d->info.videoCodecName);
    d->metaAudioLbl->setText(d->info.audioCodecName.isEmpty()
                                 ? i18nc("no audio codec", "none")
                                 : d->info.audioCodecName);
    d->metaSizeLbl->setText(i18n("%1 x %2 pixels",
                                 QString::number(d->info.width),
                                 QString::number(d->info.height)));
    d->metaDurationLbl->setText(VideoEditorTimeline::timeToString(d->info.durationMSecs));

    const bool portrait = ((d->info.rotationDegrees == 90) ||
                           (d->info.rotationDegrees == 270));

    d->metaOrientationLbl->setText(i18n("%1 degrees, %2",
                                        QString::number(d->info.rotationDegrees),
                                        portrait ? i18n("portrait") : i18n("landscape")));

    // Set the current orientation as default choice.

    const int idx = d->rotationCB->findData(d->info.rotationDegrees);

    if (idx >= 0)
    {
        d->rotationCB->setCurrentIndex(idx);
    }

    // The target folder defaults to the source folder,
    // unless a custom folder is already configured.

    if (d->targetDirEdt->text().trimmed().isEmpty())
    {
        d->targetDirEdt->setText(QFileInfo(url.toLocalFile()).absolutePath());
    }

    updateSelectionLabel();
    updateTargetLabel();

    d->filmstrip = QImage();
    d->timeline->setFilmstrip(QImage());
    d->startView->setImage(QImage());
    d->endView->setImage(QImage());

    d->thread->generateFilmstrip(url.toLocalFile());

    // Render the first adjustment preview frame at the media start.

    requestPreview();
}

void VideoEditorDlg::slotPlayerDurationChanged(qint64 duration)
{
    if (duration > 0)
    {
        d->timeline->setDuration(duration);
        updateSelectionLabel();
    }
}

void VideoEditorDlg::slotPlayerPositionChanged(qint64 position)
{
    d->timeline->setPosition(position);

    // Loop the playback within the trim selection, like the iOS Photos editor.

    if (d->player->isPlaying() && (position >= d->timeline->selectionEnd()))
    {
        d->player->seek(d->timeline->selectionStart());
    }
}

void VideoEditorDlg::slotTimelinePositionChanged(qint64 position)
{
    d->player->seek(position);
}

void VideoEditorDlg::slotPlayerError(const QString& error)
{
    qCDebug(DIGIKAM_DPLUGIN_GENERIC_LOG) << "Video Editor: player error:" << error;
}

void VideoEditorDlg::slotSelectionChanged(qint64 startMSecs, qint64 endMSecs)
{
    Q_UNUSED(startMSecs)
    Q_UNUSED(endMSecs)

    updateSelectionLabel();
    updateTrimPreviews();

    // Start playing at the selection start if the play-head is outside the selection.

    const qint64 pos = d->player->position();

    if ((pos < d->timeline->selectionStart()) || (pos > d->timeline->selectionEnd()))
    {
        d->player->seek(d->timeline->selectionStart());
    }
}

void VideoEditorDlg::slotSetStart()
{
    d->timeline->setSelection(d->player->position(), d->timeline->selectionEnd());
    d->timeline->setPosition(d->player->position());
    slotSelectionChanged(d->timeline->selectionStart(), d->timeline->selectionEnd());
}

void VideoEditorDlg::slotSetEnd()
{
    d->timeline->setSelection(d->timeline->selectionStart(), d->player->position());
    slotSelectionChanged(d->timeline->selectionStart(), d->timeline->selectionEnd());
}

void VideoEditorDlg::slotResetSelection()
{
    if (d->info.durationMSecs > 0)
    {
        d->timeline->setSelection(0, d->info.durationMSecs);
    }

    slotSelectionChanged(d->timeline->selectionStart(), d->timeline->selectionEnd());
}

void VideoEditorDlg::updateSelectionLabel()
{
    d->selectionLbl->setText(i18n("%1 to %2 (%3 selected)",
                                  VideoEditorTimeline::timeToString(d->timeline->selectionStart()),
                                  VideoEditorTimeline::timeToString(d->timeline->selectionEnd()),
                                  VideoEditorTimeline::timeToString(
                                      d->timeline->selectionEnd() - d->timeline->selectionStart())));
}

QString VideoEditorDlg::targetFilePath() const
{
    const QFileInfo fi(d->url.toLocalFile());

    // The target folder falls back to the source folder
    // when it is empty or does not exist.

    QString dir = d->targetDirEdt->text().trimmed();

    if (dir.isEmpty() || !QFileInfo(dir).isDir())
    {
        dir = fi.absolutePath();
    }

    const QString suffix = d->suffixEdt->text().trimmed();
    const QString base   = suffix.isEmpty()
                           ? fi.completeBaseName()
                           : fi.completeBaseName() + suffix;

    const Digikam::VideoEditPreset preset = static_cast<Digikam::VideoEditPreset>(
                                                d->formatCB->currentData().toInt());

    const QString ext = (preset == Digikam::PresetStreamCopy)
                        ? fi.suffix()
                        : Digikam::videoEditPresetExtension(preset);

    QString path = dir + QLatin1Char('/') + base + QLatin1Char('.') + ext;

    // Find a non existing target file.

    int counter = 1;

    while (QFile::exists(path))
    {
        path = dir + QLatin1Char('/') + base +
               QString::fromLatin1("-%1").arg(counter) +
               QLatin1Char('.') + ext;
        ++counter;
    }

    return path;
}

void VideoEditorDlg::updateTargetLabel()
{
    if (!d->info.valid)
    {
        d->targetPath.clear();
        d->targetLbl->clear();
        d->targetLbl->setToolTip(QString());

        return;
    }

    d->targetPath = targetFilePath();

    // Squeeze the path in the middle to the label width: the full path
    // is available in the tooltip.

    d->targetLbl->setText(d->targetLbl->fontMetrics().elidedText(
                              d->targetPath, Qt::ElideMiddle, d->targetLbl->width()));
    d->targetLbl->setToolTip(d->targetPath);
}

bool VideoEditorDlg::eventFilter(QObject* obj, QEvent* ev)
{
    if ((obj == d->targetLbl) && (ev->type() == QEvent::Resize))
    {
        // Squeeze again the target file path with the new label width.

        d->targetLbl->setText(d->targetLbl->fontMetrics().elidedText(
                                  d->targetPath, Qt::ElideMiddle, d->targetLbl->width()));
    }

    return DPluginDialog::eventFilter(obj, ev);
}

void VideoEditorDlg::slotStartStop()
{
    if (d->busy)
    {
        d->thread->cancel();

        return;
    }

    if (!d->info.valid)
    {
        QMessageBox::warning(this, qApp->applicationName(),
                             i18n("No video file loaded."));
        return;
    }

    const qint64 startMSecs = d->timeline->selectionStart();
    const qint64 endMSecs   = d->timeline->selectionEnd();

    if (endMSecs <= startMSecs)
    {
        QMessageBox::warning(this, qApp->applicationName(),
                             i18n("The selection is empty. Please select a region of interest first."));
        return;
    }

    const int rotation = d->rotationCB->currentData().toInt();

    const Digikam::VideoEditPreset preset = static_cast<Digikam::VideoEditPreset>(
                                                d->formatCB->currentData().toInt());

    if ((preset == Digikam::PresetStreamCopy) && (rotation != d->info.rotationDegrees) &&
        !d->info.supportsRotationMetadata())
    {
        QMessageBox::warning(this, qApp->applicationName(),
                             i18n("Changing the orientation requires a QuickTime based container (MP4, MOV), "
                                  "or a re-encoded output format.\n"
                                  "This video uses the \"%1\" container.", d->info.containerName));
        return;
    }

    const bool adjustmentsUsed =
        (d->brightSld->value()          != 0)   ||
        (d->contrastSld->value()        != 0)   ||
        (d->gammaSld->value()            != 0)   ||
        (d->saturationSld->value()      != 0)   ||
        (d->exposureSld->value()        != 0)   ||
        (d->straightenSld->value()      != 0)   ||
        (d->resolutionCB->currentData().toInt() != 0);

    if ((preset == Digikam::PresetStreamCopy) && adjustmentsUsed)
    {
        QMessageBox::warning(this, qApp->applicationName(),
                             i18n("Video adjustments, the free angle rotation, and the resolution change require a re-encoded output format."));
        return;
    }

    VideoEditSettings settings;
    settings.inputPath      = d->url.toLocalFile();
    settings.outputPath     = targetFilePath();
    settings.outputTempPath = settings.outputPath + QLatin1String(".part");
    settings.startMSecs     = startMSecs;
    settings.endMSecs       = endMSecs;
    settings.rotationDegrees = rotation;
    settings.outputPreset   = preset;
    settings.videoCrf       = d->qualityCB->currentData().toInt();
    settings.videoBrightness = sliderToBrightness(d->brightSld->value());
    settings.videoContrast   = sliderToScaleFactor(d->contrastSld->value());
    settings.videoSaturation = sliderToScaleFactor(d->saturationSld->value());
    settings.videoGamma      = sliderToScaleFactor(d->gammaSld->value());
    settings.videoExposure   = sliderToExposure(d->exposureSld->value());
    settings.videoStraighten = d->straightenSld->value();
    settings.videoResolutionHeight = d->resolutionCB->currentData().toInt();
    settings.keepFileDate    = d->keepDateCB->isChecked();

    setBusy(true);
    d->progressBar->setValue(0);
    d->thread->trimVideo(settings);
}

void VideoEditorDlg::slotProgress(int percent)
{
    d->progressBar->setValue(percent);
}

void VideoEditorDlg::slotStripReady(const QImage& strip)
{
    d->filmstrip = strip;
    d->timeline->setFilmstrip(strip);
    updateTrimPreviews();
}

void VideoEditorDlg::slotAdjustmentChanged()
{
    updateAdjustmentLabels();
    requestPreview();
}

void VideoEditorDlg::slotResetAdjustments()
{
    // The valueChanged signal is only emitted when the value changes,
    // so the preview is only requested when an adjustment was not neutral.

    d->brightSld->setValue(0);
    d->contrastSld->setValue(0);
    d->gammaSld->setValue(0);
    d->saturationSld->setValue(0);
    d->exposureSld->setValue(0);
}

void VideoEditorDlg::slotRenderPreview()
{
    if (!d->info.valid || d->busy)
    {
        return;
    }

    VideoEditSettings settings;
    settings.rotationDegrees  = d->rotationCB->currentData().toInt();
    settings.videoBrightness  = sliderToBrightness(d->brightSld->value());
    settings.videoContrast    = sliderToScaleFactor(d->contrastSld->value());
    settings.videoSaturation  = sliderToScaleFactor(d->saturationSld->value());
    settings.videoGamma       = sliderToScaleFactor(d->gammaSld->value());
    settings.videoExposure    = sliderToExposure(d->exposureSld->value());
    settings.videoStraighten  = d->straightenSld->value();
    settings.videoResolutionHeight = d->resolutionCB->currentData().toInt();

    d->thread->renderPreview(d->url.toLocalFile(), d->player->position(), settings);
}

void VideoEditorDlg::slotPreviewReady(const QImage& frame)
{
    d->adjustView->setImage(frame);
}

void VideoEditorDlg::updateAdjustmentLabels()
{
    d->brightVal->setText(QString::number(d->brightSld->value()));
    d->contrastVal->setText(QString::number(d->contrastSld->value()));
    d->gammaVal->setText(QString::number(d->gammaSld->value()));
    d->saturationVal->setText(QString::number(d->saturationSld->value()));
    d->exposureVal->setText(QString::number(d->exposureSld->value()));
    d->straightenVal->setText(QString::number(d->straightenSld->value()) + QStringLiteral("\u00B0"));
}

void VideoEditorDlg::requestPreview()
{
    if (!d->info.valid)
    {
        return;
    }

    // Debounced: the preview is rendered when the user stops
    // to change an adjustment, not at each slider tick.

    d->previewTimer->start();
}

void VideoEditorDlg::updateTrimPreviews()
{
    if (d->filmstrip.isNull() || (d->info.durationMSecs <= 0))
    {
        return;
    }

    // Sample the filmstrip tiles nearest to the selection bounds.

    const int startIdx = qBound(0,
                                (int)((d->timeline->selectionStart() * FilmstripTiles) /
                                      d->info.durationMSecs),
                                FilmstripTiles - 1);

    const int endIdx = qBound(0,
                              (int)((d->timeline->selectionEnd() * FilmstripTiles) /
                                    d->info.durationMSecs),
                              FilmstripTiles - 1);

    d->startView->setImage(d->filmstrip.copy(startIdx * FilmstripTileW, 0,
                                             FilmstripTileW, FilmstripTileH));
    d->endView->setImage(d->filmstrip.copy(endIdx * FilmstripTileW, 0,
                                          FilmstripTileW, FilmstripTileH));
}

void VideoEditorDlg::slotTrimDone(const Digikam::VideoEditResult& result)
{
    setBusy(false);
    d->progressBar->setValue(0);

    if (result.success)
    {
        QMessageBox::information(
            this, qApp->applicationName(),
            i18n("Video processed successfully to:\n%1\n\n"
                 "The selection is aligned on video key-frames to keep the process loss-less:\n"
                 "the effective range is %2 to %3.",
                 result.outputPath,
                 VideoEditorTimeline::timeToString(result.effectiveStartMSecs),
                 VideoEditorTimeline::timeToString(result.effectiveEndMSecs)));

        updateTargetLabel();
    }
    else if (!result.cancelled)
    {
        QMessageBox::warning(this, qApp->applicationName(), result.error);
    }
}

void VideoEditorDlg::setBusy(bool busy)
{
    d->busy = busy;

    QPushButton* const okBtn = m_buttons->button(QDialogButtonBox::Ok);

    okBtn->setText(busy ? i18nc("@action:button", "&Abort")
                        : i18nc("@action:button", "&Save"));
    okBtn->setIcon(busy ? QIcon::fromTheme(QLatin1String("dialog-cancel"))
                        : QIcon::fromTheme(QLatin1String("document-save")));
    okBtn->setToolTip(busy ? i18n("Abort the video processing")
                           : i18n("Save the trimmed video file"));

    d->progressBar->setVisible(busy);
    d->player->setEnabled(!busy);
    d->timeline->setEnabled(!busy);
    d->rotationCB->setEnabled(!busy);
    d->suffixEdt->setEnabled(!busy);
    d->keepDateCB->setEnabled(!busy);
    m_buttons->button(QDialogButtonBox::Close)->setEnabled(!busy);
}

void VideoEditorDlg::readSettings()
{
    KSharedConfigPtr config = KSharedConfig::openConfig();
    KConfigGroup group       = config->group(QLatin1String("VideoEditor Settings"));

    d->targetDirEdt->setText(group.readEntry(QLatin1String("Target Folder"), QString()));
    d->suffixEdt->setText(group.readEntry(QLatin1String("Output File Suffix"),
                                          QString::fromLatin1("_trimmed")));
    d->keepDateCB->setChecked(group.readEntry(QLatin1String("Keep Original File Date"), true));

    d->formatCB->setCurrentIndex(qBound(0,
                                        group.readEntry(QLatin1String("Output Format"), 0),
                                        d->formatCB->count() - 1));
    d->qualityCB->setCurrentIndex(qBound(0,
                                         group.readEntry(QLatin1String("Video Quality"), 1),
                                         d->qualityCB->count() - 1));
    d->qualityCB->setEnabled(d->formatCB->currentData().toInt() !=
                             static_cast<int>(Digikam::PresetStreamCopy));

    {
        const int idx = d->resolutionCB->findData(group.readEntry(QLatin1String("Output Resolution"), 0));

        if (idx >= 0)
        {
            d->resolutionCB->setCurrentIndex(idx);
        }
    }

    d->brightSld->setValue(group.readEntry(QLatin1String("Adjust Brightness"), 0));
    d->contrastSld->setValue(group.readEntry(QLatin1String("Adjust Contrast"), 0));
    d->gammaSld->setValue(group.readEntry(QLatin1String("Adjust Gamma"), 0));
    d->saturationSld->setValue(group.readEntry(QLatin1String("Adjust Saturation"), 0));
    d->exposureSld->setValue(group.readEntry(QLatin1String("Adjust Exposure"), 0));
    d->straightenSld->setValue(qBound(-45,
                                      group.readEntry(QLatin1String("Straighten Angle"), 0),
                                      45));

    d->settingsTabs->setCurrentIndex(qBound(0,
                                            group.readEntry(QLatin1String("Settings Tab"), 0),
                                            d->settingsTabs->count() - 1));

    // The splitter layout is restored when valid for the current widget set.

    const QByteArray splitterState = group.readEntry(QLatin1String("Splitter State"),
                                                     QByteArray());

    if (!splitterState.isEmpty())
    {
        d->splitter->restoreState(splitterState);
    }

    connect(d->suffixEdt, &QLineEdit::textEdited,
            this, [this]()
        {
            updateTargetLabel();
        });
}

void VideoEditorDlg::saveSettings()
{
    KSharedConfigPtr config = KSharedConfig::openConfig();
    KConfigGroup group       = config->group(QLatin1String("VideoEditor Settings"));

    // The custom target folder is remembered only when it differs
    // from the source video folder, to keep the source folder as default.

    const QString srcDir = QFileInfo(d->url.toLocalFile()).absolutePath();

    group.writeEntry(QLatin1String("Target Folder"),
                     (d->targetDirEdt->text() == srcDir) ? QString()
                                                        : d->targetDirEdt->text());
    group.writeEntry(QLatin1String("Output File Suffix"), d->suffixEdt->text());
    group.writeEntry(QLatin1String("Output Format"), d->formatCB->currentData().toInt());
    group.writeEntry(QLatin1String("Video Quality"), d->qualityCB->currentData().toInt());
    group.writeEntry(QLatin1String("Output Resolution"), d->resolutionCB->currentData().toInt());
    group.writeEntry(QLatin1String("Adjust Brightness"), d->brightSld->value());
    group.writeEntry(QLatin1String("Adjust Contrast"), d->contrastSld->value());
    group.writeEntry(QLatin1String("Adjust Gamma"), d->gammaSld->value());
    group.writeEntry(QLatin1String("Adjust Saturation"), d->saturationSld->value());
    group.writeEntry(QLatin1String("Adjust Exposure"), d->exposureSld->value());
    group.writeEntry(QLatin1String("Straighten Angle"), d->straightenSld->value());
    group.writeEntry(QLatin1String("Settings Tab"), d->settingsTabs->currentIndex());
    group.writeEntry(QLatin1String("Splitter State"), d->splitter->saveState());
    group.writeEntry(QLatin1String("Keep Original File Date"), d->keepDateCB->isChecked());
    group.sync();
}

} // namespace DigikamGenericVideoEditorPlugin

#include "moc_videoeditordlg.cpp"
