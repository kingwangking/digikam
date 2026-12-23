/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2026-12-10
 * Description : Unit tests for the title of date albums
 *
 * SPDX-FileCopyrightText: 2026 by Advaith SK <hestichero@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QObject>
#include <QLocale>

class DateAlbumTitleTest : public QObject
{
    Q_OBJECT

public:

    explicit DateAlbumTitleTest(QObject* const parent = nullptr)
        : QObject(parent)
    {
    }

private Q_SLOTS:

    void init();
    void cleanup();

    void testMonthTitleUsesLocale_data();
    void testMonthTitleUsesLocale();
    void testYearTitle();
    void testRootTitle();

private:

    QLocale m_defaultLocale;
};
