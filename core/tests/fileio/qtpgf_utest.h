/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Date        : 2009-02-04
 * Description : an unit-test to check Qt PGF interface
 *
 * SPDX-FileCopyrightText: 2011-2026 by Gilles Caulier <caulier dot gilles at gmail dot com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

#pragma once

// Qt includes

#include <QObject>

class QtPGFTest : public QObject
{
    Q_OBJECT

public:

    explicit QtPGFTest(QObject* const parent = nullptr);

private Q_SLOTS:

    void testCreatesNewFile();
    void testOverwritesAndTruncates();
    void testRejectsNullImage_data();
    void testRejectsNullImage();
    void testRejectsUnavailableDestination();
#ifdef Q_OS_WIN
    void testBlockedWritePreservesFile();
    void testOverwritePreservesAlternateStream();
#endif
    void testQtPGFIface();
};
