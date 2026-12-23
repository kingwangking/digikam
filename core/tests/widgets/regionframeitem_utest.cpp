/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Description : regression test for the preview region overlay
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

// Qt includes

#include <QGraphicsWidget>
#include <QTest>

// Local includes

#include "dimg.h"
#include "graphicsdimgitem.h"
#include "graphicsdimgview.h"
#include "regionframeitem.h"

using namespace Digikam;

class RegionFrameItemTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void missingImageOverlay();
};

void RegionFrameItemTest::missingImageOverlay()
{
    GraphicsDImgView view;
    auto* const preview = new GraphicsDImgItem;
    view.setItem(preview);

    // Loading a missing file clears the preview image and leaves it empty.
    preview->setImage(DImg());
    QVERIFY(preview->sceneBoundingRect().isEmpty());

    // Face tags can still supply a region after the image failed to load.
    auto* const frame = new RegionFrameItem(preview);
    frame->setRelativeRect(QRectF(0.25, 0.25, 0.5, 0.5));
    frame->setVisible(false);

    auto* const hud = new QGraphicsWidget;
    hud->resize(100, 20);
    const QPointF initialPosition = hud->pos();
    frame->setHudWidget(hud);

    // Repositioning the HUD with empty image bounds could grow the scene and
    // recursively re-enter the sceneRectChanged handler until the stack
    // overflowed. With an empty image there are no bounds against which to
    // position the HUD, so its position must remain untouched.
    QCOMPARE(hud->pos(), initialPosition);
}

QTEST_MAIN(RegionFrameItemTest)

#include "regionframeitem_utest.moc"
