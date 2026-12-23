/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * SPDX-FileCopyrightText: 2026 digiKam contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

#include <QMap>
#include <QPersistentModelIndex>

#include <utility>

#include "facetagsiface.h"
#include "itemmodel.h"

namespace Digikam
{

/**
 * Face actions which can be triggered from configurable keyboard shortcuts.
 */
enum class ShortcutAction
{
    ConfirmFace,
    RemoveFace,
    RejectSuggestion,
    IgnoreFace
};

inline QMap<int, QList<QPersistentModelIndex> > peopleFaceShortcutTargets(
    QList<QModelIndex> indexes, const QModelIndex& fallback,
    ShortcutAction action)
{
    if (indexes.isEmpty() && fallback.isValid())
    {
        indexes << fallback;
    }

    QMap<int, QList<QPersistentModelIndex> > targets;

    for (const QModelIndex& index : std::as_const(indexes))
    {
        const FaceTagsIface face = FaceTagsIface::fromVariant(index.data(ItemModel::ExtraDataRole));

        if (((action == ShortcutAction::ConfirmFace) && face.isUnconfirmedName() && (face.tagId() > 0)) ||
            ((action == ShortcutAction::RemoveFace) && !face.isNull()) ||
            ((action == ShortcutAction::RejectSuggestion) && face.isUnconfirmedName()) ||
            ((action == ShortcutAction::IgnoreFace) && face.isUnconfirmedType()))
        {
            const int key = (action == ShortcutAction::ConfirmFace) ? face.tagId() : 0;
            targets[key] << QPersistentModelIndex(index);
        }
    }

    return targets;
}

} // namespace Digikam
