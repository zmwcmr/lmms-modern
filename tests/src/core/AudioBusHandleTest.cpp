/*
 * AudioBusHandleTest.cpp - audio-level multi-output bus routing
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

#include <vector>

#include "AudioBusHandle.h"
#include "AudioEngine.h"
#include "Engine.h"
#include "Mixer.h"
#include "PlayHandle.h"
#include "SampleFrame.h"

using namespace lmms;

namespace
{

//! Writes a constant stereo signal, so the test can tell the two buses apart.
class ConstantPlayHandle : public PlayHandle
{
public:
	explicit ConstantPlayHandle(float value)
		: PlayHandle(Type::InstrumentPlayHandle), m_value(value)
	{
	}

	void play(SampleFrame* buffer) override
	{
		if (buffer == nullptr) { return; }
		const auto frames = Engine::audioEngine()->framesPerPeriod();
		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			buffer[frame] = {m_value, m_value};
		}
	}

	bool isFinished() const override { return false; }
	bool isFromTrack(const Track*) const override { return false; }

private:
	float m_value;
};

} // namespace

class AudioBusHandleTest : public QObject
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

	void routesSecondaryOutputToMixerChannel_data()
	{
		QTest::addColumn<float>("mainLevel");
		QTest::newRow("both") << 0.5f;
		QTest::newRow("aux-only") << 0.0f;
	}

	void routesSecondaryOutputToMixerChannel()
	{
		QFETCH(float, mainLevel);
		// Keep the dummy device's render thread out of this manual mixer round.
		Engine::audioEngine()->requestChangeInModel();
		struct UnlockModel
		{
			~UnlockModel() { Engine::audioEngine()->doneChangeInModel(); }
		} unlockModel;

		Mixer& mixer = *Engine::mixer();
		const int sourceChannel = mixer.createChannel();
		const int targetChannel = mixer.createChannel();
		QVERIFY(mixer.setChannelMultiOutput(sourceChannel, 1, targetChannel));

		AudioBusHandle bus(QStringLiteral("multiout"), false);
		bus.setNextMixerChannel(sourceChannel);
		bus.setSecondaryOutputCount(1);
		AudioBuffer* const aux = bus.secondaryOutputBuffer(1);
		QVERIFY(aux != nullptr);

		ConstantPlayHandle handle(mainLevel);
		handle.doProcessing();
		bus.addPlayHandle(&handle);

		const auto frames = Engine::audioEngine()->framesPerPeriod();
		for (ch_cnt_t channel = 0; channel < 2; ++channel)
		{
			auto data = aux->buffer(channel);
			QVERIFY(!data.empty());
			for (f_cnt_t frame = 0; frame < frames; ++frame)
			{
				data[frame] = 0.25f;
			}
		}

		mixer.prepareMasterMix();
		bus.doProcessing();

		// The main bus reaches the track channel; the auxiliary bus is routed
		// to its own channel and must not be folded into the source as well.
		auto* const source = mixer.mixerChannel(sourceChannel);
		QCOMPARE(source->m_buffer.buffer(0)[0], mainLevel);
		QCOMPARE(source->m_inputSecondaryBuffers.size(), 1u);
		QCOMPARE(source->m_inputSecondaryBuffers[0]->buffer(0)[0], 0.25f);

		// Run the channels in dependency order. This is the same doProcessing()
		// path the mixer jobs use, but deterministic in a unit test.
		auto* const target = mixer.mixerChannel(targetChannel);
		auto* const master = mixer.mixerChannel(0);
		source->queue();
		QVERIFY(source->process());
		target->queue();
		QVERIFY(target->process());
		master->queue();
		QVERIFY(master->process());

		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			QCOMPARE(master->m_buffer.buffer(0)[frame], mainLevel + 0.25f);
			QCOMPARE(master->m_buffer.buffer(1)[frame], mainLevel + 0.25f);
		}

		QCOMPARE(aux->buffer(0)[0], 0.f);
		bus.removePlayHandle(&handle);
		mixer.deleteChannel(targetChannel);
		mixer.deleteChannel(sourceChannel);
	}
	void alignsMixerInputs_data()
	{
		QTest::addColumn<bool>("sidechain");
		QTest::newRow("sidechain") << true;
		QTest::newRow("aux") << false;
	}

	void alignsMixerInputs()
	{
		QFETCH(bool, sidechain);
		auto guard = Engine::audioEngine()->requestChangesGuard();
		Mixer& mixer = *Engine::mixer();
		const int from = mixer.createChannel();
		const int to = mixer.createChannel();
		mixer.deleteChannelSend(from, 0);
		QVERIFY(sidechain ? mixer.setChannelSidechain(to, from) : mixer.setChannelMultiOutput(from, 1, to));
		AudioBusHandle bus("source", false);
		bus.setNextMixerChannel(from);
		bus.setSourceLatency(128);
		mixer.updateLatencyCompensation();
		QCOMPARE(mixer.totalLatency(), 128);

		bus.setSourceLatency(0);
		AudioBusHandle other("other", false);
		other.setNextMixerChannel(to);
		other.setSourceLatency(8);
		mixer.prepareMasterMix();
		mixer.updateLatencyCompensation();
		QCOMPARE(mixer.totalLatency(), 8);
		auto* source = mixer.mixerChannel(from);
		auto* target = mixer.mixerChannel(to);
		if (sidechain)
		{
			source->m_buffer.buffer(0)[0] = 1.f;
			source->m_buffer.updateAllSilenceFlags();
		}
		else
		{
			bus.setSecondaryOutputCount(1);
			bus.secondaryOutputBuffer(1)->buffer(0)[0] = 1.f;
			bus.doProcessing();
		}
		source->queue();
		QVERIFY(source->process());
		target->queue();
		QVERIFY(target->process());
		const auto* result = sidechain ? target->m_fxChain.sidechainBuffer() : &target->m_buffer;
		QVERIFY(result);
		QCOMPARE(result->buffer(0)[0], 0.f);
		QCOMPARE(result->buffer(0)[8], 1.f);
		mixer.deleteChannel(to);
		mixer.deleteChannel(from);
	}
};

QTEST_GUILESS_MAIN(AudioBusHandleTest)

#include "AudioBusHandleTest.moc"
