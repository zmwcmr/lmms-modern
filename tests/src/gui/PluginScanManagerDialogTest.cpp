/*
 * PluginScanManagerDialogTest.cpp - scan progress and cancel UI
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

#include <QDir>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>

#include "src/gui/PluginScanManagerDialog.h"

#include "PluginScanNotifier.h"

using namespace lmms;

class PluginScanManagerDialogTest : public QObject
{
	Q_OBJECT

private slots:
	void showsProgressAndCancels()
	{
		auto& notifier = PluginScanNotifier::instance();
		notifier.begin(PluginScanFormat::Vst2, 10,
			QStringLiteral("Finding VST2 plugins"));
		notifier.advance(PluginScanFormat::Vst2, QStringLiteral("alpha.so"));
		notifier.advance(PluginScanFormat::Vst2, QStringLiteral("beta.so"));

		gui::PluginScanManagerDialog dialog;
		auto* label = dialog.findChild<QLabel*>(
			QStringLiteral("scanProgressLabel"));
		auto* bar = dialog.findChild<QProgressBar*>(
			QStringLiteral("scanProgressBar"));
		auto* cancel = dialog.findChild<QPushButton*>(
			QStringLiteral("scanCancelButton"));
		QVERIFY(label != nullptr);
		QVERIFY(bar != nullptr);
		QVERIFY(cancel != nullptr);
		QVERIFY(label->text().contains(QStringLiteral("VST2")));
		QVERIFY(label->text().contains(QStringLiteral("2/10")));
		QVERIFY(label->text().contains(QStringLiteral("beta.so")));
		QVERIFY(!bar->isHidden());
		QCOMPARE(bar->maximum(), 10);
		QCOMPARE(bar->value(), 2);
		QVERIFY(!cancel->isHidden());

		cancel->click();
		QVERIFY(notifier.isCancellationRequested(PluginScanFormat::Vst2));
		notifier.finish(PluginScanFormat::Vst2, true);

		// With no running scan the progress row disappears again.
		QVERIFY(label->isHidden());
		QVERIFY(bar->isHidden());
		QVERIFY(cancel->isHidden());
	}

	void progressScreenshot()
	{
		const auto dir = qEnvironmentVariable("LMMS_PANEL_SCREENSHOT_DIR");
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }
		auto& notifier = PluginScanNotifier::instance();
		notifier.begin(PluginScanFormat::Vst2, 24,
			QStringLiteral("Finding VST2 plugins"));
		for (int index = 0; index < 9; ++index)
		{
			notifier.advance(PluginScanFormat::Vst2,
				QStringLiteral("Plugin%1.so").arg(index + 1));
		}
		notifier.begin(PluginScanFormat::Clap, 3,
			QStringLiteral("Checking CLAP plugins"));
		notifier.advance(PluginScanFormat::Clap,
			QStringLiteral("Surge XT.clap"));

		gui::PluginScanManagerDialog dialog;
		dialog.resize(900, 520);
		dialog.show();
		QTest::qWait(250);
		QVERIFY(dialog.grab().save(QDir(dir).filePath(
			QStringLiteral("plugin-scan-progress.png"))));
		notifier.requestCancelAll();
		notifier.finish(PluginScanFormat::Vst2, true);
		notifier.finish(PluginScanFormat::Clap, true);
	}
};

QTEST_MAIN(PluginScanManagerDialogTest)

#include "PluginScanManagerDialogTest.moc"
