/*
 * Vst2TransportTest.cpp - VST2 audioMasterGetTime transport tests
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include <QtTest>

#include <array>
#include <cmath>
#include <vector>

#include <QElapsedTimer>
#include <QThread>

#include "AudioDevice.h"
#include "AudioEngine.h"
#include "Engine.h"
#include "PluginHost.h"
#include "Song.h"
#include "Timeline.h"
#include "TimePos.h"
#include "Vst2PluginHost.h"
#include "aeffectx.h"

using namespace lmms;

class Vst2TransportTest : public QObject
{
	Q_OBJECT

private:
	static void resetSong(Song* song)
	{
		if (song->isExporting()) { song->stopExport(); }
		song->stop();
		song->getTimeline(Song::PlayMode::Song).setLoopEnabled(false);
		song->getTimeSigModel().setNumerator(4);
		song->getTimeSigModel().setDenominator(4);
		song->tempoModel().setValue(140);
		song->clearTempoMapSegments();
		song->setPlayPos(0, Song::PlayMode::Song);
	}

	static bool captureAt(Vst2PluginHost& host, qint64 expectedSample,
		int frames, std::array<double, 13>& values)
	{
		std::vector<float> outL(static_cast<std::size_t>(frames), 0.0f);
		std::vector<float> outR(static_cast<std::size_t>(frames), 0.0f);
		float* outputs[2] = { outL.data(), outR.data() };
		PluginProcessBlock block;
		block.inputs = nullptr;
		block.outputs = outputs;
		block.inputChannels = 0;
		block.outputChannels = 2;
		block.frames = frames;

		QElapsedTimer timer;
		timer.start();
		while (timer.elapsed() < 5000)
		{
			host.process(block);
			if (std::abs(outL[12] - 4242.0f) < 0.5f
				&& std::abs(outL[0] - static_cast<float>(expectedSample)) < 1.0f)
			{
				for (std::size_t i = 0; i < values.size(); ++i)
				{
					values[i] = outL[i];
				}
				return true;
			}
			QThread::msleep(2);
		}
		return false;
	}

private slots:
	void initTestCase()
	{
		Engine::init(true);
		Engine::audioEngine()->audioDev()->stopProcessing();
	}

	void cleanupTestCase()
	{
		Engine::destroy();
	}

	void reportsLoopSeekMeterAndOfflineState()
	{
		auto* song = Engine::getSong();
		QVERIFY(song != nullptr);
		resetSong(song);

		const int frames = static_cast<int>(
			Engine::audioEngine()->framesPerPeriod());
		song->getTimeSigModel().setNumerator(7);
		song->getTimeSigModel().setDenominator(8);
		song->tempoModel().setValue(600);
		auto& timeline = song->getTimeline(Song::PlayMode::Song);
		timeline.setLoopPoints(TimePos(0), TimePos(96));
		timeline.setLoopEnabled(true);
		song->setPlayPos(0);

		Vst2PluginHost host;
		PluginLoadRequest request;
		request.path = QStringLiteral(LMMS_FAKE_TRANSPORT_VST);
		request.sampleRate =
			static_cast<double>(Engine::audioEngine()->outputSampleRate());
		request.maxBlockSize = frames;
		request.isInstrument = true;
		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));

		song->playSong();
		song->processNextBuffer();
		const auto first = song->blockTransportInfo();
		QVERIFY(first.cycleActive);

		std::array<double, 13> values{};
		QVERIFY2(captureAt(host, first.projectTimeSamples, frames, values),
			"no VST2 transport block was collected");
		QVERIFY(std::abs(values[0] - first.projectTimeSamples) < 1.0);
		QVERIFY(std::abs(values[1] - first.projectTimeQuarters) < 0.001);
		QVERIFY(std::abs(values[2] - first.tempo) < 0.01);
		QCOMPARE(static_cast<int>(std::lround(values[3])), 7);
		QCOMPARE(static_cast<int>(std::lround(values[4])), 8);
		const int firstFlags = static_cast<int>(std::lround(values[5]));
		QVERIFY(firstFlags & kVstPpqPosValid);
		QVERIFY(firstFlags & kVstTempoValid);
		QVERIFY(firstFlags & kVstBarsValid);
		QVERIFY(firstFlags & kVstCyclePosValid);
		QVERIFY(firstFlags & kVstTransportCycleActive);
		QVERIFY(firstFlags & kVstTimeSigValid);
		QVERIFY(firstFlags & kVstTransportPlaying);
		QVERIFY(std::abs(values[6] - first.cycleStartQuarters) < 0.001);
		QVERIFY(std::abs(values[7] - first.cycleEndQuarters) < 0.001);
		QVERIFY(std::abs(values[9]
			- Engine::audioEngine()->outputSampleRate()) < 0.5);
		QVERIFY(static_cast<int>(std::lround(values[10])) != 4);

		// Advance through the loop until the block position wraps.
		PluginTransportInfo previous = first;
		PluginTransportInfo wrapped;
		bool didWrap = false;
		for (int block = 0; block < 128 && !didWrap; ++block)
		{
			song->processNextBuffer();
			const PluginTransportInfo info = song->blockTransportInfo();
			if (info.projectTimeSamples < previous.projectTimeSamples)
			{
				didWrap = true;
				wrapped = info;
			}
			previous = info;
		}
		QVERIFY2(didWrap, "VST2 transport test did not reach the loop wrap");
		QVERIFY(wrapped.cycleActive);
		QVERIFY(wrapped.projectTimeSamples < 2 * frames);
		QVERIFY(captureAt(host, wrapped.projectTimeSamples, frames, values));
		QVERIFY(std::abs(values[0] - wrapped.projectTimeSamples) < 1.0);
		QVERIFY(std::abs(values[1] - wrapped.projectTimeQuarters) < 0.001);
		const int wrappedFlags = static_cast<int>(std::lround(values[5]));
		QVERIFY(wrappedFlags & kVstCyclePosValid);
		QVERIFY(wrappedFlags & kVstTransportCycleActive);

		// Seek inside the loop range.
		song->setPlayPos(TimePos(48));
		song->processNextBuffer();
		const auto seek = song->blockTransportInfo();
		QVERIFY(seek.cycleActive);
		QVERIFY(std::abs(seek.projectTimeQuarters - 1.0) < 0.001);
		QVERIFY(captureAt(host, seek.projectTimeSamples, frames, values));
		QVERIFY(std::abs(values[0] - seek.projectTimeSamples) < 1.0);
		QVERIFY(std::abs(values[1] - seek.projectTimeQuarters) < 0.001);
		const int seekFlags = static_cast<int>(std::lround(values[5]));
		QVERIFY(seekFlags & kVstTransportCycleActive);
		QVERIFY(seekFlags & kVstTransportPlaying);

		// Meter changes are visible at the next block boundary.
		song->getTimeSigModel().setNumerator(3);
		song->getTimeSigModel().setDenominator(4);
		song->processNextBuffer();
		const auto threeFour = song->blockTransportInfo();
		QVERIFY(captureAt(host, threeFour.projectTimeSamples, frames, values));
		QCOMPARE(static_cast<int>(std::lround(values[3])), 3);
		QCOMPARE(static_cast<int>(std::lround(values[4])), 4);

		// Export switches the plugin-visible process level to offline.
		song->stop();
		song->startExport();
		song->processNextBuffer();
		const auto exported = song->blockTransportInfo();
		QVERIFY(exported.offline);
		QVERIFY(captureAt(host, exported.projectTimeSamples, frames, values));
		QCOMPARE(static_cast<int>(std::lround(values[10])), 4);

		song->stopExport();
		resetSong(song);
		host.unload();
	}

	void reportsSegmentedTempoAndMeter()
	{
		auto* engine = Engine::audioEngine();
		auto* song = Engine::getSong();
		QVERIFY(engine != nullptr);
		QVERIFY(song != nullptr);
		resetSong(song);
		song->setTempoAt(0, 600);
		song->setTimeSignatureAt(0, 4, 4);
		song->setTempoAt(192, 900);
		song->setTimeSignatureAt(192, 7, 8);

		const int frames = static_cast<int>(engine->framesPerPeriod());
		Vst2PluginHost host;
		PluginLoadRequest request;
		request.path = QStringLiteral(LMMS_FAKE_TRANSPORT_VST);
		request.sampleRate = static_cast<double>(engine->outputSampleRate());
		request.maxBlockSize = frames;
		request.isInstrument = true;
		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));

		song->setPlayPos(0, Song::PlayMode::Song);
		song->playSong();
		bool reachedSegment = false;
		PluginTransportInfo crossed;
		tick_t crossedTick = 0;
		float crossedOffset = 0.0f;
		for (int block = 0; block < 200; ++block)
		{
			const tick_t startTick = song->getPlayPos().getTicks();
			const float startOffset = song->getTimeline().frameOffset();
			song->processNextBuffer();
			if (startTick >= 192)
			{
				crossed = song->blockTransportInfo();
				crossedTick = startTick;
				crossedOffset = startOffset;
				reachedSegment = true;
				break;
			}
		}
		QVERIFY(reachedSegment);
		QVERIFY(std::abs(crossed.tempo - 900.0) < 0.001);
		QCOMPARE(crossed.timeSigNumerator, 7);
		QCOMPARE(crossed.timeSigDenominator, 8);
		QCOMPARE(crossed.projectTimeSamples,
			static_cast<qint64>(std::llround(
				song->tempoMap().framesAtTick(crossedTick,
					engine->outputSampleRate()) + crossedOffset)));

		std::array<double, 13> values{};
		QVERIFY2(captureAt(host, crossed.projectTimeSamples, frames, values),
			"segmented VST2 transport was not observed");
		QVERIFY(std::abs(values[0] - crossed.projectTimeSamples) < 1.0);
		QVERIFY(std::abs(values[1] - crossed.projectTimeQuarters) < 0.001);
		QVERIFY(std::abs(values[2] - 900.0) < 0.01);
		QCOMPARE(static_cast<int>(std::lround(values[3])), 7);
		QCOMPARE(static_cast<int>(std::lround(values[4])), 8);

		host.unload();
		resetSong(song);
	}
};

QTEST_GUILESS_MAIN(Vst2TransportTest)

#include "Vst2TransportTest.moc"
