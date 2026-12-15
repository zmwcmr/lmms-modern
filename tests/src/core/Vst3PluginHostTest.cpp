/*
 * Vst3PluginHostTest.cpp - tests for the generic VST3 PluginHost adapter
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

#include <QScopeGuard>

#include <cmath>
#include <vector>


#include "PluginHost.h"
#include "Vst3Host.h"
#include "Vst3PluginHost.h"

using namespace lmms;

class Vst3PluginHostTest : public QObject
{
	Q_OBJECT

private slots:
	void loadsProcessesAndAutomates()
	{
		Vst3Host host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		request.isInstrument = true;

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		QVERIFY(adapter.isLoaded());
		QCOMPARE(adapter.format(), PluginFormat::Vst3);

		// A VST3 instrument has no audio input bus.
		QVERIFY(adapter.inputBuses().empty());
		const auto outputBuses = adapter.outputBuses();
		QCOMPARE(outputBuses.size(), 1u);
		QCOMPARE(outputBuses[0].channels, 2);
		QCOMPARE(outputBuses[0].role, PluginBusRole::Main);

		const auto& parameters = adapter.parameters();
		QCOMPARE(parameters.size(), 1);
		QCOMPARE(parameters[0].id, 1u);
		QVERIFY(parameters[0].automatable);

		QVERIFY(adapter.setParameter(1, 0.75));
		QVERIFY(std::abs(adapter.parameterValue(1) - 0.75) < 0.01);

		constexpr int frames = 64;
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* outputs[2] = { outL.data(), outR.data() };

		PluginProcessBlock block;
		block.inputs = nullptr;
		block.outputs = outputs;
		block.inputChannels = 0;
		block.outputChannels = 2;
		block.frames = frames;

		QVERIFY(adapter.process(block));
		bool nonZero = false;
		for (int frame = 0; frame < frames; ++frame)
		{
			QCOMPARE(outL[frame], outR[frame]);
			nonZero = nonZero || std::abs(outL[frame]) > 0.001f;
		}
		QVERIFY(nonZero);
	}

	void reconfigureAppliesSampleRateAndKeepsState()
	{
		Vst3Host host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 4096;

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		QVERIFY(adapter.setParameter(1, 0.75));
		QVERIFY2(adapter.reconfigure(96000.0, 4096, &error),
			qPrintable(error));
		QCOMPARE(adapter.parameters().size(), std::size_t(1));
		QVERIFY(std::abs(adapter.parameterValue(1) - 0.75) < 0.01);

		constexpr int frames = 4096;
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* outputs[2] = { outL.data(), outR.data() };
		PluginProcessBlock block;
		block.inputs = nullptr;
		block.outputs = outputs;
		block.inputChannels = 0;
		block.outputChannels = 2;
		block.frames = frames;
		QVERIFY(adapter.process(block));

		// The fake instrument renders 440 Hz. At 96 kHz, 4096 frames contain
		// about 18.8 cycles; the old 48 kHz setup would produce about 37.5.
		int crossings = 0;
		for (int frame = 1; frame < frames; ++frame)
		{
			if (outL[static_cast<std::size_t>(frame - 1)] <= 0.0f
				&& outL[static_cast<std::size_t>(frame)] > 0.0f)
			{
				++crossings;
			}
		}
		QVERIFY2(crossings >= 17 && crossings <= 21,
			qPrintable(QStringLiteral("crossings=%1").arg(crossings)));
	}

	void programsFollowMidiAndRefresh()
	{
		qputenv("LMMS_FAKE_VST3_PROGRAMS", "1");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_FAKE_VST3_PROGRAMS");
		});

		Vst3Host host;
		Vst3PluginHost adapter(host);
		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		QCOMPARE(adapter.programCount(), 3);
		QCOMPARE(adapter.programName(0), QStringLiteral("Init"));
		QCOMPARE(adapter.programName(1), QStringLiteral("Bass"));
		QCOMPARE(adapter.parameters().size(), std::size_t(2));

		// Selecting the last program makes the fake plugin change its program
		// list and notify the host through restartComponent().
		QVERIFY(adapter.setProgram(2));
		QCOMPARE(adapter.currentProgram(), 2);
		QCOMPARE(adapter.programCount(), 4);
		QCOMPARE(adapter.programName(1), QStringLiteral("Lead"));
		QCOMPARE(adapter.programName(3), QStringLiteral("Keys"));

		// A VST3 MIDI program change is translated to the program-change
		// parameter, so currentProgram() tracks it without a MIDI round trip.
		PluginMidiEvent event;
		event.type = PluginMidiEvent::Type::ProgramChange;
		event.data1 = 1;
		adapter.sendMidi(event);

		constexpr int frames = 64;
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* outputs[2] = { outL.data(), outR.data() };
		PluginProcessBlock block;
		block.inputs = nullptr;
		block.outputs = outputs;
		block.inputChannels = 0;
		block.outputChannels = 2;
		block.frames = frames;
		QVERIFY(adapter.process(block));
		QCOMPARE(adapter.currentProgram(), 1);

		// Out-of-range program changes remain MIDI events and do not move the
		// selected program.
		event.data1 = 9;
		adapter.sendMidi(event);
		QVERIFY(adapter.process(block));
		QCOMPARE(adapter.currentProgram(), 1);
	}

	void parametersCarryUnitHierarchy()
	{
		qputenv("LMMS_FAKE_VST3_UNITS", "1");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_FAKE_VST3_UNITS");
		});

		Vst3Host host;
		Vst3PluginHost adapter(host);
		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		QCOMPARE(host.units().size(), std::size_t(4));
		// The synthetic root unit is hidden from display paths.
		QVERIFY(host.unitPath(0).isEmpty());
		QCOMPARE(host.unitPath(1), QStringList{QStringLiteral("Oscillator")});
		QCOMPARE(host.unitPath(3), (QStringList{
			QStringLiteral("Filter"), QStringLiteral("Envelope")}));
		QVERIFY(host.unitPath(99).isEmpty());

		const auto& parameters = adapter.parameters();
		QCOMPARE(parameters.size(), std::size_t(4));
		QCOMPARE(parameters[0].id, 1u);
		QCOMPARE(parameters[0].groupPath,
			QStringList{QStringLiteral("Oscillator")});
		QCOMPARE(parameters[1].groupPath,
			QStringList{QStringLiteral("Filter")});
		QCOMPARE(parameters[2].groupPath,
			QStringList{QStringLiteral("Filter")});
		QCOMPARE(parameters[3].groupPath, (QStringList{
			QStringLiteral("Filter"), QStringLiteral("Envelope")}));
	}

	void editorCapabilitiesProbeBeforeOpening()
	{
		qputenv("LMMS_FAKE_VST3_EDITOR", "resizable");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_FAKE_VST3_EDITOR");
		});

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;
		QString error;

		{
			Vst3Host host;
			Vst3PluginHost adapter(host);
			QVERIFY2(adapter.load(request, &error), qPrintable(error));
			// Capabilities are queried from the panel before the editor is
			// opened, so they must not depend on an active editor view.
			QVERIFY(host.hasEditor());
			QVERIFY(host.canResizeEditor());
			QVERIFY(!host.editorUsesContentScale());
		}

		qputenv("LMMS_FAKE_VST3_EDITOR", "scale");
		{
			Vst3Host host;
			Vst3PluginHost adapter(host);
			QVERIFY2(adapter.load(request, &error), qPrintable(error));
			QVERIFY(host.hasEditor());
			QVERIFY(!host.canResizeEditor());
			QVERIFY(host.editorUsesContentScale());
		}

		qunsetenv("LMMS_FAKE_VST3_EDITOR");
		{
			Vst3Host host;
			Vst3PluginHost adapter(host);
			QVERIFY2(adapter.load(request, &error), qPrintable(error));
			QVERIFY(!host.hasEditor());
			QVERIFY(!host.canResizeEditor());
			QVERIFY(!host.editorUsesContentScale());
		}
	}

	void reportsEffectBuses()
	{
		Vst3Host host;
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
		QCOMPARE(inputs[0].channels, 2);
		QCOMPARE(inputs[0].role, PluginBusRole::Main);
		QCOMPARE(inputs[1].channels, 2);
		QCOMPARE(inputs[1].role, PluginBusRole::Sidechain);
		const auto outputs = adapter.outputBuses();
		QCOMPARE(outputs.size(), 1u);
		QCOMPARE(outputs[0].channels, 2);
		QVERIFY(adapter.capabilities().multipleBuses);

		QVERIFY(adapter.setParameter(1, 1.0));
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
		for (int frame = 0; frame < frames; ++frame)
		{
			QVERIFY(std::abs(outL[frame] - 1.5f) < 1e-5f);
			QVERIFY(std::abs(outR[frame] - 1.5f) < 1e-5f);
		}
	}

	void stateRoundTrip()
	{
		Vst3Host host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		QVERIFY(adapter.setParameter(1, 0.75));

		const auto saved = adapter.saveState(&error);
		QVERIFY2(!saved.primary.isEmpty(), qPrintable(error));

		QVERIFY(adapter.setParameter(1, 0.25));
		QVERIFY2(adapter.loadState(saved, &error), qPrintable(error));
		QVERIFY(std::abs(adapter.parameterValue(1) - 0.75) < 0.01);
	}

	//! A `.vstpreset` file stores and restores the state of a real plugin
	void editorIsDeferred()
	{
		Vst3Host host;
		Vst3PluginHost adapter(host);

		PluginLoadRequest request;
		request.path = QStringLiteral(VST3_FAKE_BUNDLE);
		request.classId = QStringLiteral(VST3_FAKE_CLASS);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 512;

		QString error;
		QVERIFY2(adapter.load(request, &error), qPrintable(error));
		const auto editor = adapter.createEditor(0, &error);
		QCOMPARE(editor.kind, PluginEditorHandle::Kind::Unavailable);
		QVERIFY(!editor.error.isEmpty());

		adapter.unload();
		QVERIFY(!adapter.isLoaded());
		QVERIFY(adapter.parameters().empty());
	}
};

QTEST_MAIN(Vst3PluginHostTest)

#include "Vst3PluginHostTest.moc"
