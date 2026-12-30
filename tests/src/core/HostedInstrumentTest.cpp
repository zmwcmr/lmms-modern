/*
 * HostedInstrumentTest.cpp - tests for the generic instrument wrapper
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

#include <QDomDocument>
#include <QDomElement>
#include <QScopeGuard>

#include <thread>
#include <vector>

#include "AudioDevice.h"
#include "AudioEngine.h"
#include "AudioBuffer.h"
#include "AutomatableModel.h"
#include "DummyInstrument.h"
#include "Engine.h"
#include "FakePluginHost.h"
#include "HostedInstrument.h"
#include "MidiEvent.h"
#include "Plugin.h"
#include "RenderHealth.h"
#include "SampleFrame.h"
#include "Song.h"

using namespace lmms;

class HostedInstrumentTest : public QObject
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

	void playsAndForwardsMidi()
	{
		static const Plugin::Descriptor descriptor{
			"hostedtest", "Hosted Test", "test", "LMMS", 1,
			Plugin::Type::Instrument, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		HostedInstrument instrument(nullptr, &descriptor, nullptr,
			std::move(host),
			Instrument::Flag::IsSingleStreamed | Instrument::Flag::IsMidiBased);
		instrument.initializeModels();

		const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
		std::vector<SampleFrame> buffer(static_cast<std::size_t>(frames));
		instrument.play(buffer.data());

		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			QCOMPARE(buffer[static_cast<std::size_t>(frame)][0], 0.5f);
			QCOMPARE(buffer[static_cast<std::size_t>(frame)][1], 0.5f);
		}

		QVERIFY(instrument.handleMidiEvent(
			MidiEvent(MidiNoteOn, 0, 60, 100), TimePos(0), 0));
		QCOMPARE(hostPtr->m_midi.size(), 1u);
		QCOMPARE(hostPtr->m_midi[0].type, PluginMidiEvent::Type::NoteOn);
		QCOMPARE(hostPtr->m_midi[0].data1, 60);
		QVERIFY(std::abs(hostPtr->m_midi[0].value - 100.0f / 127.0f) < 1e-4f);

		QCOMPARE(instrument.latency(), 42);
		QCOMPARE(instrument.nodeName(), QStringLiteral("hostedinstrument"));
	}

	void forwardsBlockStartTransport()
	{
		static const Plugin::Descriptor descriptor{
			"hostedtest", "Hosted Test", "test", "LMMS", 1,
			Plugin::Type::Instrument, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		HostedInstrument instrument(nullptr, &descriptor, nullptr,
			std::move(host));
		instrument.initializeModels();

		auto* engine = Engine::audioEngine();
		auto* audioDev = engine->audioDev();
		audioDev->stopProcessing();
		const auto restart = qScopeGuard(
			[audioDev] { audioDev->startProcessing(); });
		auto* song = Engine::getSong();
		QVERIFY(song != nullptr);
		if (song->isExporting()) { song->stopExport(); }
		song->stop();
		auto& timeline = song->getTimeline(Song::PlayMode::Song);
		timeline.setLoopPoints(TimePos(0), TimePos(96));
		timeline.setLoopEnabled(true);
		song->getTimeSigModel().setNumerator(7);
		song->getTimeSigModel().setDenominator(8);
		song->tempoModel().setValue(600);
		song->setPlayPos(0);

		const f_cnt_t frames = engine->framesPerPeriod();
		std::vector<SampleFrame> buffer(static_cast<std::size_t>(frames));
		song->playSong();
		song->processNextBuffer();
		instrument.play(buffer.data());
		QCOMPARE(hostPtr->m_transports.size(), std::size_t{1});
		QVERIFY(hostPtr->m_transports[0].cycleActive);
		QCOMPARE(hostPtr->m_transports[0].timeSigNumerator, 7);
		QCOMPARE(hostPtr->m_transports[0].timeSigDenominator, 8);
		QCOMPARE(hostPtr->m_transports[0].continuousTimeSamples, qint64{0});
		QCOMPARE(hostPtr->m_transports[0].sampleOffset, 0);

		song->processNextBuffer();
		instrument.play(buffer.data());
		QCOMPARE(hostPtr->m_transports.size(), std::size_t{2});
		QCOMPARE(hostPtr->m_transports[1].continuousTimeSamples,
			static_cast<qint64>(frames));
		QCOMPARE(hostPtr->m_transports[1].cycleStartQuarters, 0.0);
		QCOMPARE(hostPtr->m_transports[1].cycleEndQuarters, 2.0);

		song->stop();
		timeline.setLoopEnabled(false);
		song->getTimeSigModel().setNumerator(4);
		song->getTimeSigModel().setDenominator(4);
		song->tempoModel().setValue(140);
		song->setPlayPos(0);
	}

	void roundTripsState()
	{
		static const Plugin::Descriptor descriptor{
			"hostedtest", "Hosted Test", "test", "LMMS", 1,
			Plugin::Type::Instrument, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		HostedInstrument instrument(nullptr, &descriptor, nullptr,
			std::move(host));
		instrument.initializeModels();
		instrument.parameterModels().model(0)->setValue(0.25f);

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		instrument.saveSettings(document, root);
		QVERIFY(root.hasAttribute(QStringLiteral("hoststate")));

		instrument.parameterModels().model(0)->setValue(0.75f);
		hostPtr->m_values[7] = 0.25;
		instrument.loadSettings(root);
		QCOMPARE(instrument.parameterModels().model(0)->value(), 0.25f);
	}

	void reportsFailedStateSave()
	{
		static const Plugin::Descriptor descriptor{
			"hostedtest", "Hosted Test", "test", "LMMS", 1,
			Plugin::Type::Instrument, nullptr, ""
		};
		auto host = std::make_unique<FakePluginHost>();
		host->m_failStateSave = true;
		HostedInstrument instrument(nullptr, &descriptor, nullptr,
			std::move(host));
		instrument.initializeModels();

		auto* song = Engine::getSong();
		QVERIFY(song != nullptr);
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(song->saveProjectFile(dir.filePath(QStringLiteral("baseline.mmp"))));
		QVERIFY(!song->pluginSaveFailed());

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		instrument.saveSettings(document, root);
		QVERIFY(song->pluginSaveFailed());
		QVERIFY(!root.hasAttribute(QStringLiteral("hoststate")));
	}

	void syncsProgramFromMidiProgramChange()
	{
		static const Plugin::Descriptor descriptor{
			"hostedtest", "Hosted Test", "test", "LMMS", 1,
			Plugin::Type::Instrument, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		hostPtr->m_programs = { QStringLiteral("Init"),
			QStringLiteral("Bass"), QStringLiteral("Pad") };
		hostPtr->m_currentProgram = 0;
		HostedInstrument instrument(nullptr, &descriptor, nullptr,
			std::move(host));
		instrument.initializeModels();
		instrument.setCustomPresetState(true);

		QVERIFY(instrument.handleMidiEvent(
			MidiEvent(MidiProgramChange, 0, 2, 0), TimePos(0), 0));
		QCOMPARE(hostPtr->m_currentProgram, 2);
		QCOMPARE(hostPtr->m_programSetCalls, 1);
		QVERIFY(hostPtr->m_midi.empty());
		QVERIFY(!instrument.hasCustomPresetState());

		// An out-of-range program falls back to the MIDI event path.
		QVERIFY(instrument.handleMidiEvent(
			MidiEvent(MidiProgramChange, 0, 9, 0), TimePos(0), 0));
		QCOMPARE(hostPtr->m_programSetCalls, 1);
		QCOMPARE(hostPtr->m_midi.size(), 1u);
		QCOMPARE(hostPtr->m_midi[0].type,
			PluginMidiEvent::Type::ProgramChange);
		QCOMPARE(hostPtr->m_midi[0].data1, 9);

		// A program change arriving from the audio thread is applied on the
		// object's thread instead of calling the host directly there.
		std::thread worker([&] {
			instrument.handleMidiEvent(
				MidiEvent(MidiProgramChange, 0, 1, 0), TimePos(0), 0);
		});
		worker.join();
		QTRY_COMPARE_WITH_TIMEOUT(hostPtr->m_currentProgram, 1, 2000);
		QCOMPARE(hostPtr->m_programSetCalls, 2);
	}

	void reconfiguresOnAudioDeviceChange()
	{
		static const Plugin::Descriptor descriptor{
			"hostedtest", "Hosted Test", "test", "LMMS", 1,
			Plugin::Type::Instrument, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		HostedInstrument instrument(nullptr, &descriptor, nullptr,
			std::move(host));
		instrument.initializeModels();

		auto* engine = Engine::audioEngine();
		QVERIFY(engine != nullptr);
		emit engine->sampleRateChanged();

		QCOMPARE(hostPtr->m_reconfigurations.size(), 1u);
		QCOMPARE(hostPtr->m_reconfigurations.front().sampleRate,
			static_cast<double>(engine->outputSampleRate()));
		QCOMPARE(hostPtr->m_reconfigurations.front().maxBlockSize,
			static_cast<int>(engine->framesPerPeriod()));
	}

	void playsMultipleOutputBuses()
	{
		static const Plugin::Descriptor descriptor{
			"hostedtest", "Hosted Test", "test", "LMMS", 1,
			Plugin::Type::Instrument, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		host->m_outputBuses.push_back(PluginBusInfo{
			QStringLiteral("Aux"), 2, false, PluginBusRole::Auxiliary, false});
		HostedInstrument instrument(nullptr, &descriptor, nullptr,
			std::move(host));
		instrument.initializeModels();

		const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
		std::vector<SampleFrame> mainBuffer(static_cast<std::size_t>(frames));
		AudioBuffer auxBuffer(frames, 2);
		instrument.setOutputBusBuffer(1, &auxBuffer);
		instrument.play(mainBuffer.data());

		QCOMPARE(mainBuffer[0][0], 0.5f);
		QCOMPARE(mainBuffer[0][1], 0.5f);
		const auto auxLeft = auxBuffer.buffer(0);
		const auto auxRight = auxBuffer.buffer(1);
		QCOMPARE(auxLeft[0], 0.25f);
		QCOMPARE(auxRight[frames - 1], 0.25f);
	}

	void offlineWarmupDetectsSilentFirstNotes()
	{		DummyInstrument instrument(nullptr);
		auto& health = RenderHealth::instance();
		const SampleFrame noise{5e-9f, -5e-9f};
		const SampleFrame sound{0.0f, -0.25f};

		health.beginPass();
		health.record(&instrument, false, &noise, 1);
		QVERIFY(health.warmupCandidates().empty());

		health.record(&instrument, true, &noise, 1);
		auto candidates = health.warmupCandidates();
		QCOMPARE(candidates.size(), 1u);
		QCOMPARE(candidates.front().instrument, &instrument);
		QVERIFY(candidates.front().completelySilent);

		health.record(&instrument, false, &noise, 1);
		health.record(&instrument, true, &sound, 1);
		candidates = health.warmupCandidates();
		QCOMPARE(candidates.size(), 1u);
		QVERIFY(!candidates.front().completelySilent);

		health.beginPass();
		health.record(&instrument, true, &noise, 1);
		health.record(&instrument, true, &sound, 1);
		health.record(&instrument, false, &noise, 1);
		QVERIFY(health.warmupCandidates().empty());
		health.beginPass();
	}
};

QTEST_GUILESS_MAIN(HostedInstrumentTest)

#include "HostedInstrumentTest.moc"
