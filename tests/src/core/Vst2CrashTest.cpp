/*
 * Vst2CrashTest.cpp - VST2 child crash containment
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

#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <vector>

#include "Engine.h"
#include "PluginHost.h"
#include "Vst2PluginHost.h"

using namespace lmms;

class Vst2CrashTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		Engine::init(true);
	}

	void cleanupTestCase()
	{
		Engine::destroy();
	}

	void crashIsContained()
	{
		QTemporaryDir logDirectory;
		QVERIFY(logDirectory.isValid());
		qputenv("LMMS_PLUGIN_CRASH_DIR", logDirectory.path().toUtf8());
		const auto restoreLogDirectory = qScopeGuard([] {
			qunsetenv("LMMS_PLUGIN_CRASH_DIR");
		});

		Vst2PluginHost host;

		PluginLoadRequest request;
		request.path = QStringLiteral(LMMS_FAKE_CRASH_VST);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 256;

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));
		QVERIFY(host.isLoaded());

		constexpr int frames = 256;
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* outputs[2] = { outL.data(), outR.data() };
		PluginProcessBlock block;
		block.inputs = nullptr;
		block.outputs = outputs;
		block.inputChannels = 0;
		block.outputChannels = 2;
		block.frames = frames;

		// The child may report the block done before the abort is observed,
		// so only require that it dies and the host stays alive.
		host.process(block);
		QTRY_VERIFY_WITH_TIMEOUT(host.hasHostCrashed(), 5000);
		QVERIFY(!host.hostCrashMessage().isEmpty());
		const PluginCrashReport report = host.crashReport();
		QVERIFY(report.crashed);
		QCOMPARE(report.format, PluginFormat::Vst2);
		QCOMPARE(report.signalNumber, 6);
		QVERIFY(report.hostPid > 0);
		QCOMPARE(report.phase, PluginCrashPhase::Processing);
		QVERIFY(!report.logPath.isEmpty());
		QVERIFY(QFileInfo::exists(report.logPath));
		const QString details = host.hostCrashDetails();
		QVERIFY(details.contains(QStringLiteral("Format: VST2")));
		QVERIFY(details.contains(QStringLiteral("signal 6 (SIGABRT)")));
		QVERIFY(details.contains(QStringLiteral("Stage: Processing")));
		QFile log(report.logPath);
		QVERIFY(log.open(QIODevice::ReadOnly));
		QVERIFY(QString::fromUtf8(log.readAll()).contains(
			QStringLiteral("Plugin path:")));
		QVERIFY(!host.process(block));

		// The UI polls this state; clearing it must not resurrect the host.
		host.clearHostCrash();
		QVERIFY(!host.hasHostCrashed());
		QVERIFY(!host.isLoaded());

		// Reloading replaces the dead child and clears the crash state.
		QString reloadError;
		QVERIFY2(host.load(request, &reloadError), qPrintable(reloadError));
		QVERIFY(!host.hasHostCrashed());
		QVERIFY(host.isLoaded());
		host.unload();
	}
};

QTEST_GUILESS_MAIN(Vst2CrashTest)

#include "Vst2CrashTest.moc"
