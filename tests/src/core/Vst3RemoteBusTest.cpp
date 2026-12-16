/*
 * Vst3RemoteBusTest.cpp - remote VST3 DSP bus layout and sidechain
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

#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <cmath>
#include <csignal>
#include <utility>
#include <vector>

#include <unistd.h>

#include "PluginHost.h"
#include "Vst3PluginHost.h"
#include "Vst3RemoteHostClient.h"

using namespace lmms;

class Vst3RemoteBusTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		qputenv("LMMS_VST3_HOST",
			QByteArrayLiteral(LMMS_VST3_HOST_EXECUTABLE));
	}

	void forwardsEditsAndLatencyFromProcess()
	{
		qputenv("LMMS_FAKE_VST3_LATENCY", "1");
		const auto restore = qScopeGuard([] { qunsetenv("LMMS_FAKE_VST3_LATENCY"); });
		QStringList events;
		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);
		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		host.setParameterGestureCallback([&](uint32_t id, bool begin) {
			if (id == 1) { events << (begin ? "begin" : "end"); }
		});
		host.setParameterChangeCallback([&](uint32_t id, double value) {
			if (id == 1 && value == 0.75) { events << "edit"; }
		});
		float input[64]{}, left[64]{}, right[64]{};
		host.process(input, input, left, right, 64);
		QTRY_COMPARE_WITH_TIMEOUT(events, (QStringList{"begin", "edit", "end"}), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(host.latencySamples(), 96 + 64, 3000);
	}

	void sidechainOverRemoteBus()
	{
		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		const auto inputs = adapter.inputBuses();
		QCOMPARE(inputs.size(), 2u);
		QCOMPARE(inputs[1].role, PluginBusRole::Sidechain);
		
		constexpr int frames = 64;
		std::vector<float> mainL(frames, 1.0f);
		std::vector<float> mainR(frames, 1.0f);
		std::vector<float> sideL(frames, 0.5f);
		std::vector<float> sideR(frames, 0.5f);
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* main[2] = { mainL.data(), mainR.data() };
		float* side[2] = { sideL.data(), sideR.data() };
		float* output[2] = { outL.data(), outR.data() };
		PluginBusBlock inputBuses[2] = {
			PluginBusBlock{ main, 2 },
			PluginBusBlock{ side, 2 },
		};
		PluginProcessBlock block;
		block.inputs = main;
		block.outputs = output;
		block.inputChannels = 2;
		block.outputChannels = 2;
		block.frames = frames;
		block.inputBuses = inputBuses;
		block.inputBusCount = 2;

		QVERIFY(adapter.process(block));
		// The remote host consumes the previous block asynchronously; the
		// first call primes the pipeline. Pump a few blocks until the result
		// arrives instead of expecting synchronous output.
		for (int attempt = 0; attempt < 100 && outL[2] == 0.0f; ++attempt)
		{
			QTest::qWait(10);
			adapter.process(block);
		}
		for (int frame = 2; frame < frames; ++frame)
		{
			QCOMPARE(outL[frame], 0.75f);
			QCOMPARE(outR[frame], 0.75f);
		}
		adapter.unload();
	}

	void crashIsReported()
	{
		// Disable the automatic restart so the crash state stays observable.
		qputenv("LMMS_VST3_REMOTE_RESTART", "0");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_VST3_REMOTE_RESTART");
		});

		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;

		QTemporaryDir logDirectory;
		QVERIFY(logDirectory.isValid());
		qputenv("LMMS_PLUGIN_CRASH_DIR", logDirectory.path().toUtf8());
		const auto restoreLogDirectory = qScopeGuard([] {
			qunsetenv("LMMS_PLUGIN_CRASH_DIR");
		});

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		const auto pid = host.hostProcessId();
		QVERIFY(pid > 0);
		QVERIFY(!adapter.hasHostCrashed());
		::kill(static_cast<pid_t>(pid), SIGKILL);

		QTRY_VERIFY_WITH_TIMEOUT(adapter.hasHostCrashed(), 5000);
		QVERIFY(!adapter.hostCrashMessage().isEmpty());
		const PluginCrashReport report = adapter.crashReport();
		QVERIFY(report.crashed);
		QCOMPARE(report.format, PluginFormat::Vst3);
		QCOMPARE(report.hostPid, pid);
		QCOMPARE(report.signalNumber, SIGKILL);
		QCOMPARE(report.phase, PluginCrashPhase::Idle);
		QCOMPARE(report.pluginPath, QStringLiteral(VST3_FAKE_BUNDLE));
		QVERIFY(!report.logPath.isEmpty());
		QVERIFY(QFileInfo::exists(report.logPath));
		const QString details = adapter.hostCrashDetails();
		QVERIFY(details.contains(QStringLiteral("Format: VST3")));
		QVERIFY(details.contains(
			QStringLiteral("signal 9 (SIGKILL)")));

		adapter.clearHostCrash();
		QVERIFY(!adapter.hasHostCrashed());
		adapter.unload();
	}

	void reconfiguresWithoutRestartingHost()
	{
		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		const auto pid = host.hostProcessId();
		QVERIFY(adapter.reconfigure(48000.0, 512, &error));
		QVERIFY2(adapter.reconfigure(96000.0, 256, &error),
			qPrintable(error));
		QCOMPARE(host.hostProcessId(), pid);
		QVERIFY(adapter.isLoaded());

		constexpr int frames = 64;
		std::vector<float> mainL(frames, 1.0f);
		std::vector<float> mainR(frames, 1.0f);
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* main[2] = { mainL.data(), mainR.data() };
		float* output[2] = { outL.data(), outR.data() };
		PluginProcessBlock block;
		block.inputs = main;
		block.outputs = output;
		block.inputChannels = 2;
		block.outputChannels = 2;
		block.frames = frames;

		QVERIFY(adapter.process(block));
		for (int attempt = 0; attempt < 100 && outL[2] == 0.0f; ++attempt)
		{
			QTest::qWait(10);
			adapter.process(block);
		}
		QCOMPARE(outL[2], 0.5f);
		QCOMPARE(outR[2], 0.5f);
		adapter.unload();
	}

	void programsRefreshOverRemoteHost()
	{
		qputenv("LMMS_FAKE_VST3_PROGRAMS", "1");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_FAKE_VST3_PROGRAMS");
		});

		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);
		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		QCOMPARE(adapter.programCount(), 3);
		QCOMPARE(adapter.programName(1), QStringLiteral("Bass"));

		QVERIFY(adapter.setProgram(2));
		QTRY_COMPARE_WITH_TIMEOUT(adapter.programCount(), 4, 3000);
		QTRY_COMPARE_WITH_TIMEOUT(adapter.programName(1),
			QStringLiteral("Lead"), 3000);
		QTRY_COMPARE_WITH_TIMEOUT(adapter.currentProgram(), 2, 3000);
		adapter.unload();
	}

	void parametersCarryUnitHierarchyOverRemoteHost()
	{
		qputenv("LMMS_FAKE_VST3_UNITS", "1");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_FAKE_VST3_UNITS");
		});

		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);
		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		const auto& parameters = adapter.parameters();
		QCOMPARE(parameters.size(), std::size_t(4));
		QCOMPARE(parameters[0].groupPath,
			QStringList{QStringLiteral("Oscillator")});
		QCOMPARE(parameters[3].groupPath, (QStringList{
			QStringLiteral("Filter"), QStringLiteral("Envelope")}));
		adapter.unload();
	}

	void editorCapabilitiesOverRemoteHost()
	{
		qputenv("LMMS_FAKE_VST3_EDITOR", "resizable");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_FAKE_VST3_EDITOR");
		});

		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);
		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		QVERIFY(host.hasEditor());
		QVERIFY(host.canResizeEditor());
		QVERIFY(!host.editorUsesContentScale());
		adapter.unload();
	}

	void fetchesDisplayValuesInOneBatch()
	{
		Vst3RemoteHostClient host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_EFFECT_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		const auto& parameters = adapter.parameters();
		QCOMPARE(parameters.size(), 1u);
		const auto id = parameters[0].id;

		const std::vector<std::pair<uint32_t, double>> values = {
			{ id, 0.25 },
			// Unknown ids fall back to the generic numeric formatting, which
			// also proves that every requested id is answered.
			{ 99, 0.75 },
		};
		const auto texts = host.parameterDisplayValues(values);
		QCOMPARE(texts.size(), 2);
		QCOMPARE(texts.value(id), QStringLiteral("25"));
		QCOMPARE(texts.value(99), QStringLiteral("0.750"));

		// A second call is served from the value-keyed cache.
		QCOMPARE(host.parameterDisplayValues(values), texts);
		QCOMPARE(host.parameterDisplayValue(id, 0.25), QStringLiteral("25"));

		adapter.unload();
	}
};

QTEST_GUILESS_MAIN(Vst3RemoteBusTest)

#include "Vst3RemoteBusTest.moc"
