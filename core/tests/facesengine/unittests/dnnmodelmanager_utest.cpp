/* ============================================================
 *
 * This file is a part of digiKam project
 * https://www.digikam.org
 *
 * Description : unit tests for the DNN model configuration lookup
 *
 * SPDX-FileCopyrightText: 2026 by Andreas Winther
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ============================================================ */

// Qt includes

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTest>

// Local includes

#include "dnnmodelmanager.h"

using namespace Digikam;

class DNNModelManagerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(QLatin1String("digikam"));
    }

    void init()
    {
        qunsetenv("DIGIKAM_DNN_MODEL_CONF");
    }

    void testBundledConfigTakesPrecedenceOverDisk()
    {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                            QLatin1String("/digikam/dnnmodels/");
        QVERIFY(QDir().mkpath(dir));
        QFile diskConfig(dir + QLatin1String("dnnmodels.conf"));
        QVERIFY(diskConfig.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        const auto removeDiskConfig = qScopeGuard([&diskConfig] { diskConfig.remove(); });
        diskConfig.close();

        const DNNModelManager manager;
        QVERIFY(manager.getModel(QLatin1String("YuNet"), DNNUsageFaceDetection));
    }

    void testExplicitOverrideTakesPrecedenceOverBundledConfig()
    {
        QTemporaryFile overrideConfig;
        QVERIFY(overrideConfig.open());
        overrideConfig.close();
        QVERIFY(qputenv("DIGIKAM_DNN_MODEL_CONF", QFile::encodeName(overrideConfig.fileName())));

        const DNNModelManager manager;
        QVERIFY(!manager.getModel(QLatin1String("YuNet"), DNNUsageFaceDetection));
    }
};

QTEST_MAIN(DNNModelManagerTest)

#include "dnnmodelmanager_utest.moc"
