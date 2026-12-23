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

#include "exiftoolexit_utest.h"

// Qt includes

#include <QDeadlineTimer>
#include <QFile>
#include <QTest>
#include <QThread>

// Local includes

#include "exiftoolparser.h"
#include "exiftoolprocess.h"

using namespace Digikam;

namespace
{

/**
 * Loads a file with its own parser in another thread, like the collection scanner does.
 */
class LoadThread : public QThread
{
public:

    explicit LoadThread(const QString& path)
        : m_path(path)
    {
    }

    void run() override
    {
        ExifToolParser parser(nullptr);
        m_loaded = parser.load(m_path);
    }

    bool loaded() const
    {
        return m_loaded;
    }

private:

    QString m_path;
    bool    m_loaded = true;
};

LoadThread* startLoad(const QString& path)
{
    LoadThread* const thread = new LoadThread(path);
    thread->start();

    return thread;
}

/**
 * A load that hangs cannot be stopped, and its thread would also block the end
 * of the test, so stop the whole test then.
 */
bool waitForLoad(LoadThread* const thread)
{
    if (!thread->wait(QDeadlineTimer(30000)))
    {
        qFatal("Loading hangs");
    }

    const bool loaded = thread->loaded();
    delete thread;

    return loaded;
}

} // namespace

void ExifToolExitTest::initTestCase()
{
    QVERIFY(m_dir.isValid());

    // The fake ExifTool never reads the file, it only has to exist

    m_image        = m_dir.filePath(QLatin1String("image.jpg"));
    m_fakeExifTool = m_dir.filePath(QLatin1String("exiftool"));

    QFile image(m_image);
    QVERIFY(image.open(QIODevice::WriteOnly));

    // Start the ExifTool thread

    new ExifToolParser(this);
}

void ExifToolExitTest::testExitWhileLoading()
{
    QVERIFY(startFakeExifTool("echo 'Cannot load a Perl module' >&2; exit 1"));

    QVERIFY(!waitForLoad(startLoad(m_image)));
}

void ExifToolExitTest::testCrashWhileLoading()
{
    QVERIFY(startFakeExifTool("kill -KILL $$"));

    QVERIFY(!waitForLoad(startLoad(m_image)));
}

void ExifToolExitTest::testExitWithQueuedLoad()
{
    QVERIFY(startFakeExifTool("sleep 2; exit 1"));

    LoadThread* const running = startLoad(m_image);

    // The second load waits in the queue until ExifTool is done with the first

    QTRY_VERIFY(ExifToolProcess::instance()->exifToolIsBusy());

    LoadThread* const queued  = startLoad(m_image);

    QVERIFY(!waitForLoad(running));
    QVERIFY(!waitForLoad(queued));
}

void ExifToolExitTest::testRestartWithQueuedLoad()
{
    // ExifTool never answers, the loads end only with the restart

    QVERIFY(startFakeExifTool(":"));

    LoadThread* const running = startLoad(m_image);

    QTRY_VERIFY(ExifToolProcess::instance()->exifToolIsBusy());

    LoadThread* const queued  = startLoad(m_image);

    // Let the second load reach the queue

    QTest::qWait(1000);

    // A new ExifTool path restarts ExifTool, as a settings change does

    const QString otherExifTool = m_dir.filePath(QLatin1String("exiftool-other"));
    QVERIFY(QFile::copy(m_fakeExifTool, otherExifTool));

    ExifToolProcess::instance()->setExifToolProgram(otherExifTool);

    QVERIFY(!waitForLoad(running));
    QVERIFY(!waitForLoad(queued));
}

bool ExifToolExitTest::startFakeExifTool(const QByteArray& action)
{
    // Reads commands like "exiftool -stay_open true -@ -" does,
    // and runs the action when the first command is complete.

    QFile script(m_fakeExifTool);

    if (!script.open(QIODevice::WriteOnly))
    {
        return false;
    }

    script.write("#!/bin/sh\n"
                 "while read -r line\n"
                 "do\n"
                 "    if [ \"$line\" = \"-execute\" ]\n"
                 "    then\n"
                 "        " + action + "\n"
                 "    fi\n"
                 "done\n");
    script.close();

    if (!script.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
    {
        return false;
    }

    // Starts a new ExifTool when the previous one has ended

    ExifToolProcess::instance()->setExifToolProgram(m_fakeExifTool);

    return ExifToolProcess::instance()->exifToolAvailable();
}

QTEST_GUILESS_MAIN(ExifToolExitTest)

#include "moc_exiftoolexit_utest.cpp"
