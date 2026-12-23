/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-14
 * Description : a unit test to check that a command fails instead of hanging
 *               when ExifTool ends while it processes a command
 *
 * SPDX-FileCopyrightText: 2026 by Advaith SK <hestichero@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QObject>
#include <QTemporaryDir>

class ExifToolExitTest : public QObject
{
    Q_OBJECT

public:

    explicit ExifToolExitTest(QObject* const parent = nullptr)
        : QObject(parent)
    {
    }

private Q_SLOTS:

    void initTestCase();

    void testExitWhileLoading();
    void testCrashWhileLoading();
    void testExitWithQueuedLoad();
    void testRestartWithQueuedLoad();

private:

    bool startFakeExifTool(const QByteArray& action);

private:

    QTemporaryDir m_dir;
    QString       m_image;
    QString       m_fakeExifTool;
};
