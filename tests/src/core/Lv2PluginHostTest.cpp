/*
 * Lv2PluginHostTest.cpp - tests for the generic LV2 PluginHost adapter
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA.
 *
 */

#include <QtTest>

#include <QFileInfo>
#include <QScopeGuard>
#include <QThread>

#include <cmath>
#include <vector>

#include "AudioDevice.h"
#include "AudioEngine.h"
#include "Engine.h"
#include "Lv2PluginHost.h"
#include "Model.h"
#include "PluginHost.h"
#include "Song.h"
#include "Timeline.h"
#include "TimePos.h"

using namespace lmms;

class Lv2PluginHostTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		qputenv("LV2_PATH",
			QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE))
				.absolutePath().toUtf8());
		// The default run is deterministic and in-process. The remote
		// variant sets LMMS_LV2_TEST_REMOTE=1 and exercises the child host.
		if (qEnvironmentVariableIsEmpty("LMMS_LV2_TEST_REMOTE"))
		{
			qputenv("LMMS_LV2_INPROCESS", "1");
		}
		else
		{
			qunsetenv("LMMS_LV2_INPROCESS");
			qputenv("LMMS_LV2_REMOTE", "1");
		}
		Engine::init(true);
	}

	void cleanupTestCase()
	{
		Engine::destroy();
	}

	void loadsAndProcesses()
	{
		Model parent(nullptr);
		Lv2PluginHost host(&parent);

		PluginLoadRequest request;
		request.pluginUri = QStringLiteral("http://lmms.io/lv2/fake-gain");
		request.sampleRate = 44100.0;
		request.maxBlockSize = 256;

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));
		QVERIFY(host.isLoaded());
		QCOMPARE(host.format(), PluginFormat::Lv2);

		const auto& parameters = host.parameters();
		QCOMPARE(parameters.size(), 1);
		QCOMPARE(parameters[0].id, 4u);
		QCOMPARE(parameters[0].name, QStringLiteral("Gain"));
		QCOMPARE(parameters[0].min, 0.0);
		QCOMPARE(parameters[0].max, 1.0);
		QCOMPARE(parameters[0].defaultValue, 0.5);
		QCOMPARE(host.parameterValue(4), 0.5);

		const auto inputBuses = host.inputBuses();
		QCOMPARE(inputBuses.size(), 1u);
		QCOMPARE(inputBuses[0].channels, 2);
		QCOMPARE(inputBuses[0].role, PluginBusRole::Main);
		QVERIFY(inputBuses[0].isInput);
		const auto outputBuses = host.outputBuses();
		QCOMPARE(outputBuses.size(), 1u);
		QCOMPARE(outputBuses[0].channels, 2);
		QVERIFY(!outputBuses[0].isInput);

		QVERIFY(host.setParameter(4, 0.25));
		QCOMPARE(host.parameterValue(4), 0.25);

		// Lv2Proc allocates its port buffers for the engine block size, and
		// the isolated host only accepts that block size.
		const int frames = Engine::audioEngine()->framesPerPeriod();
		std::vector<float> inL(frames, 1.0f);
		std::vector<float> inR(frames, 1.0f);
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* inputs[2] = { inL.data(), inR.data() };
		float* outputs[2] = { outL.data(), outR.data() };

		PluginProcessBlock block;
		block.inputs = inputs;
		block.outputs = outputs;
		block.inputChannels = 2;
		block.outputChannels = 2;
		block.frames = frames;

		// The isolated host buffers one block: pump until the processed
		// block arrives instead of expecting audio from the first call.
		for (int attempt = 0; attempt < 500 && outL.front() == 0.0f; ++attempt)
		{
			QVERIFY(host.process(block));
			if (outL.front() == 0.0f) { QThread::msleep(1); }
		}
		for (int frame = 0; frame < frames; ++frame)
		{
			QCOMPARE(outL[frame], 0.25f);
			QCOMPARE(outR[frame], 0.25f);
		}
	}

	void reconfiguresWithoutLosingParameters()
	{
		Model parent(nullptr);
		Lv2PluginHost host(&parent);

		PluginLoadRequest request;
		request.pluginUri = QStringLiteral("http://lmms.io/lv2/fake-gain");
		request.sampleRate = 44100.0;
		request.maxBlockSize = 256;

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));
		QVERIFY(host.setParameter(4, 0.25));
		QVERIFY2(host.reconfigure(
			static_cast<double>(Engine::audioEngine()->outputSampleRate()),
			256, &error), qPrintable(error));
		QVERIFY(host.isLoaded());
		QCOMPARE(host.parameterValue(4), 0.25);

		const int frames = Engine::audioEngine()->framesPerPeriod();
		std::vector<float> inL(frames, 1.0f);
		std::vector<float> inR(frames, 1.0f);
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* inputs[2] = { inL.data(), inR.data() };
		float* outputs[2] = { outL.data(), outR.data() };
		PluginProcessBlock block;
		block.inputs = inputs;
		block.outputs = outputs;
		block.inputChannels = 2;
		block.outputChannels = 2;
		block.frames = frames;
		for (int attempt = 0; attempt < 500 && outL.front() == 0.0f; ++attempt)
		{
			QVERIFY(host.process(block));
			if (outL.front() == 0.0f) { QThread::msleep(1); }
		}
		QCOMPARE(outL.front(), 0.25f);
		QCOMPARE(outR.front(), 0.25f);
	}

	void reportsSidechainBuses()
	{
		Model parent(nullptr);
		Lv2PluginHost host(&parent);

		PluginLoadRequest request;
		request.pluginUri = QStringLiteral(
			"http://lmms.io/lv2/fake-sidechain");
		request.sampleRate = 44100.0;
		request.maxBlockSize = 256;

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));

		const auto inputs = host.inputBuses();
		QCOMPARE(inputs.size(), 2u);
		QCOMPARE(inputs[0].channels, 2);
		QCOMPARE(inputs[0].role, PluginBusRole::Main);
		QVERIFY(inputs[0].isInput);
		QCOMPARE(inputs[1].channels, 2);
		QCOMPARE(inputs[1].role, PluginBusRole::Sidechain);
		QVERIFY(inputs[1].isInput);

		const auto outputs = host.outputBuses();
		QCOMPARE(outputs.size(), 1u);
		QCOMPARE(outputs[0].channels, 2);
		QCOMPARE(outputs[0].role, PluginBusRole::Main);
		QVERIFY(!outputs[0].isInput);

		// The isolated host protocol does not carry sidechain audio yet;
		// layout discovery is still valid there.
		if (!qEnvironmentVariableIsEmpty("LMMS_LV2_TEST_REMOTE"))
		{
			return;
		}

		const int frames = Engine::audioEngine()->framesPerPeriod();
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
		QVERIFY(host.process(block));
		for (int frame = 0; frame < frames; ++frame)
		{
			QCOMPARE(outL[frame], 1.5f);
			QCOMPARE(outR[frame], 1.5f);
		}
	}

	void reportsMultiOutputBuses()
	{
		Model parent(nullptr);
		Lv2PluginHost host(&parent);

		PluginLoadRequest request;
		request.pluginUri = QStringLiteral(
			"http://lmms.io/lv2/fake-multiout");
		request.sampleRate = 44100.0;
		request.maxBlockSize = 256;

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));

		const auto inputs = host.inputBuses();
		QCOMPARE(inputs.size(), 1u);
		QCOMPARE(inputs[0].channels, 2);
		const auto outputs = host.outputBuses();
		QCOMPARE(outputs.size(), 2u);
		QCOMPARE(outputs[0].channels, 2);
		QCOMPARE(outputs[0].role, PluginBusRole::Main);
		QCOMPARE(outputs[1].channels, 2);
		QCOMPARE(outputs[1].role, PluginBusRole::Auxiliary);

		if (!qEnvironmentVariableIsEmpty("LMMS_LV2_TEST_REMOTE"))
		{
			return;
		}

		const int frames = Engine::audioEngine()->framesPerPeriod();
		std::vector<float> inL(frames, 1.0f);
		std::vector<float> inR(frames, 1.0f);
		std::vector<float> out1L(frames, 0.0f);
		std::vector<float> out1R(frames, 0.0f);
		std::vector<float> out2L(frames, 0.0f);
		std::vector<float> out2R(frames, 0.0f);
		float* input[2] = { inL.data(), inR.data() };
		float* output1[2] = { out1L.data(), out1R.data() };
		float* output2[2] = { out2L.data(), out2R.data() };
		PluginBusBlock outputBuses[2] = {
			PluginBusBlock{ output1, 2 },
			PluginBusBlock{ output2, 2 },
		};
		PluginProcessBlock block;
		block.inputs = input;
		block.outputs = output1;
		block.inputChannels = 2;
		block.outputChannels = 2;
		block.frames = frames;
		block.outputBuses = outputBuses;
		block.outputBusCount = 2;
		QVERIFY(host.process(block));
		for (int frame = 0; frame < frames; ++frame)
		{
			QCOMPARE(out1L[frame], 1.0f);
			QCOMPARE(out2L[frame], 0.5f);
		}
	}

	void forwardsTransportPositionAndFreeWheeling()
	{
		auto* engine = Engine::audioEngine();
		auto* audioDev = engine->audioDev();
		auto* song = Engine::getSong();
		QVERIFY(engine != nullptr);
		QVERIFY(song != nullptr);
		audioDev->stopProcessing();
		const auto restart = qScopeGuard(
			[audioDev] { audioDev->startProcessing(); });
		const auto resetSong = [song]
		{
			if (song->isExporting()) { song->stopExport(); }
			song->stop();
			song->getTimeline(Song::PlayMode::Song).setLoopEnabled(false);
			song->getTimeSigModel().setNumerator(4);
			song->getTimeSigModel().setDenominator(4);
			song->tempoModel().setValue(140);
			song->setPlayPos(0);
		};
		resetSong();

		song->getTimeSigModel().setNumerator(7);
		song->getTimeSigModel().setDenominator(8);
		song->tempoModel().setValue(600);
		auto& timeline = song->getTimeline(Song::PlayMode::Song);
		timeline.setLoopPoints(TimePos(0), TimePos(96));
		timeline.setLoopEnabled(true);
		song->setPlayPos(0);

		Model parent(nullptr);
		Lv2PluginHost host(&parent);
		PluginLoadRequest request;
		request.pluginUri = QStringLiteral("http://lmms.io/lv2/fake-transport");
		request.sampleRate = static_cast<double>(engine->outputSampleRate());
		const int frames = static_cast<int>(engine->framesPerPeriod());
		request.maxBlockSize = frames;
		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));

		std::vector<float> inL(static_cast<std::size_t>(frames), 0.0f);
		std::vector<float> inR(static_cast<std::size_t>(frames), 0.0f);
		std::vector<float> outL(static_cast<std::size_t>(frames), 0.0f);
		std::vector<float> outR(static_cast<std::size_t>(frames), 0.0f);
		float* inputs[2] = { inL.data(), inR.data() };
		float* outputs[2] = { outL.data(), outR.data() };
		PluginProcessBlock block;
		block.inputs = inputs;
		block.outputs = outputs;
		block.inputChannels = 2;
		block.outputChannels = 2;
		block.frames = frames;

		const auto captureAt = [&](qint64 expectedFrame)
		{
			for (int attempt = 0; attempt < 500; ++attempt)
			{
				host.process(block);
				if (std::abs(outL[12] - 4242.0f) < 0.5f
					&& std::abs(outL[0] - static_cast<float>(expectedFrame)) < 1.0f)
				{
					return true;
				}
				QThread::msleep(2);
			}
			return false;
		};

		song->playSong();
		song->processNextBuffer();
		const auto first = song->blockTransportInfo();
		QVERIFY(first.cycleActive);
		QCOMPARE(first.timeSigNumerator, 7);
		QCOMPARE(first.timeSigDenominator, 8);
		QVERIFY2(captureAt(first.projectTimeSamples),
			"no LV2 transport position was observed");
		QVERIFY(std::abs(outL[0] - first.projectTimeSamples) < 1.0f);
		QVERIFY(std::abs(outL[1] - first.projectTimeQuarters) < 0.001f);
		QVERIFY(std::abs(outL[2]
			- (first.projectTimeQuarters - first.barPositionQuarters)) < 0.001f);
		QVERIFY(std::abs(outL[3] - first.tempo) < 0.01f);
		QVERIFY(std::abs(outL[4]) < 0.001f);
		QVERIFY(std::abs(outL[5] - 8.0f) < 0.01f);
		QVERIFY(std::abs(outL[6] - 7.0f) < 0.01f);
		QVERIFY(std::abs(outL[7] - 1.0f) < 0.01f);
		QVERIFY(std::abs(outL[8] - first.sampleOffset) < 0.01f);
		QVERIFY(std::abs(outL[9]) < 0.01f);
		QVERIFY(std::abs(outL[10] - 1.0f) < 0.01f);
		QCOMPARE(static_cast<int>(std::lround(outL[11])), 8);

		// A seek updates the position event without restarting playback.
		song->setPlayPos(TimePos(48));
		song->processNextBuffer();
		const auto seek = song->blockTransportInfo();
		QVERIFY(seek.cycleActive);
		QVERIFY(seek.projectTimeSamples > 0);
		QVERIFY2(captureAt(seek.projectTimeSamples),
			"LV2 transport position did not follow the seek");
		QVERIFY(std::abs(outL[0] - seek.projectTimeSamples) < 1.0f);
		QVERIFY(std::abs(outL[1] - seek.projectTimeQuarters) < 0.001f);
		QVERIFY(std::abs(outL[9]) < 0.01f);

		// Offline rendering drives the lv2:freeWheeling control port to 1.
		song->stop();
		song->startExport();
		song->processNextBuffer();
		const auto exported = song->blockTransportInfo();
		QVERIFY(exported.offline);
		QVERIFY(exported.playing);
		QVERIFY2(captureAt(exported.projectTimeSamples),
			"offline LV2 transport block was not observed");
		QVERIFY(std::abs(outL[0] - exported.projectTimeSamples) < 1.0f);
		QVERIFY(std::abs(outL[7] - 1.0f) < 0.01f);
		QVERIFY(std::abs(outL[9] - 1.0f) < 0.01f);

		song->stopExport();
		host.unload();
		resetSong();
	}

	void stateRoundTrip()
	{
		Model parent(nullptr);
		Lv2PluginHost host(&parent);

		PluginLoadRequest request;
		request.pluginUri = QStringLiteral("http://lmms.io/lv2/fake-gain");
		request.sampleRate = 44100.0;
		request.maxBlockSize = 256;

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));
		QVERIFY(host.setParameter(4, 0.25));

		const auto saved = host.saveState(&error);
		QVERIFY2(!saved.primary.isEmpty(), qPrintable(error));

		QVERIFY(host.setParameter(4, 0.75));
		QCOMPARE(host.parameterValue(4), 0.75);

		QVERIFY2(host.loadState(saved, &error), qPrintable(error));
		QCOMPARE(host.parameterValue(4), 0.25);
	}

	void programsAndEditor()
	{
		Model parent(nullptr);
		Lv2PluginHost host(&parent);

		PluginLoadRequest request;
		request.pluginUri = QStringLiteral("http://lmms.io/lv2/fake-gain");

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));
		QCOMPARE(host.programCount(), 0);
		QVERIFY(!host.setProgram(0));

		const auto editor = host.createEditor(0, &error);
		QCOMPARE(editor.kind, PluginEditorHandle::Kind::Unavailable);
		QVERIFY(!editor.error.isEmpty());

		host.unload();
		QVERIFY(!host.isLoaded());
		QVERIFY(host.parameters().empty());
	}

	void rejectsUnknownPlugin()
	{
		Model parent(nullptr);
		Lv2PluginHost host(&parent);

		PluginLoadRequest request;
		request.pluginUri = QStringLiteral("http://lmms.io/lv2/does-not-exist");

		QString error;
		QVERIFY(!host.load(request, &error));
		QVERIFY(!error.isEmpty());
		QVERIFY(!host.isLoaded());
	}

	void missingHostDoesNotFallBackToInProcess()
	{
		const bool modeWasSet =
			qEnvironmentVariableIsSet("LMMS_PLUGIN_HOST_MODE");
		const QByteArray oldMode = qgetenv("LMMS_PLUGIN_HOST_MODE");
		const bool hostWasSet = qEnvironmentVariableIsSet("LMMS_LV2_HOST");
		const QByteArray oldHost = qgetenv("LMMS_LV2_HOST");
		const auto restore = [&] {
			if (modeWasSet) { qputenv("LMMS_PLUGIN_HOST_MODE", oldMode); }
			else { qunsetenv("LMMS_PLUGIN_HOST_MODE"); }
			if (hostWasSet) { qputenv("LMMS_LV2_HOST", oldHost); }
			else { qunsetenv("LMMS_LV2_HOST"); }
		};

		qputenv("LMMS_PLUGIN_HOST_MODE", "isolated");
		qputenv("LMMS_LV2_HOST", "/nonexistent/lmms-lv2-host");

		Model parent(nullptr);
		Lv2PluginHost host(&parent);
		PluginLoadRequest request;
		request.pluginUri = QStringLiteral("http://lmms.io/lv2/fake-gain");
		request.sampleRate = 44100.0;
		request.maxBlockSize = 256;

		QString error;
		const bool loaded = host.load(request, &error);
		restore();
		QVERIFY(!loaded);
		QVERIFY(!error.isEmpty());
		QVERIFY(!host.isLoaded());
		QVERIFY(!host.isProcessIsolated());
	}
};

QTEST_GUILESS_MAIN(Lv2PluginHostTest)

#include "Lv2PluginHostTest.moc"
