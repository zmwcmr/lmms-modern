/*
 * PluginScanNotifierTest.cpp - scan completion delivery from worker threads
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 */

#include <QtTest>

#include <QSignalSpy>

#include <thread>

#include "PluginScanNotifier.h"

using namespace lmms;

class PluginScanNotifierTest : public QObject
{
	Q_OBJECT

private slots:
	void deliversFromWorkerThread()
	{
		PluginScanNotifier& notifier = PluginScanNotifier::instance();
		QSignalSpy spy(&notifier, &PluginScanNotifier::scanFinished);
		QVERIFY(spy.isValid());

		std::thread worker([&notifier] {
			notifier.notify(PluginScanFormat::Vst3);
		});
		worker.join();

		// The worker has no event loop; delivery must happen in this thread.
		QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
		QCOMPARE(spy.takeFirst().at(0).toInt(),
			static_cast<int>(PluginScanFormat::Vst3));
	}
};

QTEST_GUILESS_MAIN(PluginScanNotifierTest)

#include "PluginScanNotifierTest.moc"
