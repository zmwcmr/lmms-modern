/*
 * PluginTransportTest.cpp - tests for block-synchronized plugin transport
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

#include <cmath>

#include <QDomDocument>
#include <QFile>
#include <QTemporaryDir>

#include "AudioEngine.h"
#include "Engine.h"
#include "PluginTransport.h"
#include "Song.h"
#include "Timeline.h"
#include "TimePos.h"

using namespace lmms;

class PluginTransportTest : public QObject
{
	Q_OBJECT

private:
	static void resetSong(Song* song)
	{
		if (song->isExporting()) { song->stopExport(); }
		song->stop();
		auto& timeline = song->getTimeline(Song::PlayMode::Song);
		timeline.setLoopEnabled(false);
		song->getTimeSigModel().setNumerator(4);
		song->getTimeSigModel().setDenominator(4);
		song->tempoModel().setValue(140);
		song->clearTempoMapSegments();
		song->setPlayPos(0, Song::PlayMode::Song);
	}

	static void applySegments(Song* song)
	{
		song->clearTempoMapSegments();
		song->setTempoAt(0, 600);
		song->setTimeSignatureAt(0, 4, 4);
		song->setTempoAt(192, 900);
		song->setTimeSignatureAt(192, 7, 8);
		song->setTempoAt(360, 300);
		song->setTimeSignatureAt(360, 3, 4);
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

	void loopSeekAndContinuousTime()
	{
		auto* engine = Engine::audioEngine();
		auto* song = Engine::getSong();
		QVERIFY(engine != nullptr);
		QVERIFY(song != nullptr);
		resetSong(song);

		song->getTimeSigModel().setNumerator(7);
		song->getTimeSigModel().setDenominator(8);
		song->tempoModel().setValue(600);
		auto& timeline = song->getTimeline(Song::PlayMode::Song);
		timeline.setLoopPoints(TimePos(0), TimePos(96));
		timeline.setLoopEnabled(true);
		song->setPlayPos(0);
		song->playSong();
		const f_cnt_t frames = engine->framesPerPeriod();

		song->processNextBuffer();
		const PluginTransportInfo first = song->blockTransportInfo();
		QVERIFY(first.playing);
		QVERIFY(!first.offline);
		QCOMPARE(first.timeSigNumerator, 7);
		QCOMPARE(first.timeSigDenominator, 8);
		QVERIFY(first.cycleActive);
		QCOMPARE(first.cycleStartQuarters, 0.0);
		QCOMPARE(first.cycleEndQuarters, 2.0);
		QCOMPARE(first.projectTimeSamples, qint64{0});
		QCOMPARE(first.continuousTimeSamples, qint64{0});
		QCOMPARE(first.sampleOffset, 0);

		qint64 lastProject = first.projectTimeSamples;
		qint64 lastContinuous = first.continuousTimeSamples;
		bool wrapped = false;
		for (int block = 0; block < 128 && !wrapped; ++block)
		{
			song->processNextBuffer();
			const PluginTransportInfo info = song->blockTransportInfo();
			QCOMPARE(info.continuousTimeSamples,
				lastContinuous + static_cast<qint64>(frames));
			QVERIFY(info.cycleActive);
			QCOMPARE(info.cycleStartQuarters, 0.0);
			QCOMPARE(info.cycleEndQuarters, 2.0);
			if (info.projectTimeSamples < lastProject)
			{
				wrapped = true;
				QVERIFY(info.projectTimeSamples >= 0);
				QVERIFY(info.projectTimeSamples
					< 2 * static_cast<qint64>(frames));
			}
			else
			{
				QVERIFY(info.projectTimeSamples > lastProject);
			}
			lastProject = info.projectTimeSamples;
			lastContinuous = info.continuousTimeSamples;
		}
		QVERIFY2(wrapped, "playback did not wrap at the loop end");

		// A seek while playing does not reset the continuous frame counter.
		song->setPlayPos(TimePos(48));
		song->processNextBuffer();
		const PluginTransportInfo seek = song->blockTransportInfo();
		const qint64 expectedSeek = std::llround(48.0 * Engine::framesPerTick());
		QVERIFY(std::abs(seek.projectTimeSamples - expectedSeek) <= 1);
		QVERIFY(std::abs(seek.projectTimeQuarters - 1.0) < 0.001);
		QCOMPARE(seek.continuousTimeSamples, lastContinuous + static_cast<qint64>(frames));
		QVERIFY(seek.cycleActive);

		lastContinuous = seek.continuousTimeSamples;
		song->processNextBuffer();
		const PluginTransportInfo afterSeek = song->blockTransportInfo();
		QCOMPARE(afterSeek.continuousTimeSamples, lastContinuous + static_cast<qint64>(frames));
		QVERIFY(afterSeek.projectTimeSamples > seek.projectTimeSamples);

		// Starting playback again resets only the continuous counter.
		song->stop();
		timeline.setLoopEnabled(false);
		song->setPlayPos(0);
		song->playSong();
		song->processNextBuffer();
		const PluginTransportInfo restarted = song->blockTransportInfo();
		QCOMPARE(restarted.continuousTimeSamples, qint64{0});
		QCOMPARE(restarted.projectTimeSamples, qint64{0});
		QVERIFY(!restarted.cycleActive);

		resetSong(song);
	}

	void meterChangesAtBlockBoundariesAndExport()
	{
		auto* song = Engine::getSong();
		QVERIFY(song != nullptr);
		resetSong(song);

		const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
		song->tempoModel().setValue(600);
		song->setPlayPos(0);
		song->playSong();
		song->processNextBuffer();
		const auto before = song->blockTransportInfo();
		QCOMPARE(before.timeSigNumerator, 4);
		QCOMPARE(before.timeSigDenominator, 4);
		QCOMPARE(before.continuousTimeSamples, qint64{0});

		song->getTimeSigModel().setNumerator(7);
		song->getTimeSigModel().setDenominator(8);
		song->processNextBuffer();
		const auto sevenEight = song->blockTransportInfo();
		QCOMPARE(sevenEight.timeSigNumerator, 7);
		QCOMPARE(sevenEight.timeSigDenominator, 8);
		QCOMPARE(sevenEight.continuousTimeSamples,
			static_cast<qint64>(frames));

		song->getTimeSigModel().setNumerator(3);
		song->getTimeSigModel().setDenominator(4);
		song->processNextBuffer();
		const auto threeFour = song->blockTransportInfo();
		QCOMPARE(threeFour.timeSigNumerator, 3);
		QCOMPARE(threeFour.timeSigDenominator, 4);
		QCOMPARE(threeFour.continuousTimeSamples,
			2 * static_cast<qint64>(frames));

		PluginTransportInfo changed = threeFour;
		changed.sampleOffset = 1;
		QVERIFY(!sameTransport(threeFour, changed));
		changed = threeFour;
		changed.continuousTimeSamples += 1;
		QVERIFY(!sameTransport(threeFour, changed));

		// Exporting uses the same snapshot path with the offline flag set.
		song->stop();
		song->startExport();
		song->processNextBuffer();
		const auto exported = song->blockTransportInfo();
		QVERIFY(exported.playing);
		QVERIFY(exported.offline);
		QCOMPARE(exported.continuousTimeSamples, qint64{0});
		QVERIFY(!exported.cycleActive);

		resetSong(song);
	}

	void segmentedTempoAndMeterDrivePlayback()
	{
		auto* engine = Engine::audioEngine();
		auto* song = Engine::getSong();
		QVERIFY(engine != nullptr);
		QVERIFY(song != nullptr);
		resetSong(song);
		applySegments(song);
		QCOMPARE(song->tempoMap().segments().size(), std::size_t{3});

		const auto rate = engine->outputSampleRate();
		const auto frames = engine->framesPerPeriod();
		song->getTimeline(Song::PlayMode::Song).setLoopEnabled(false);
		song->setPlayPos(0, Song::PlayMode::Song);
		song->playSong();

		bool saw600 = false;
		bool saw900 = false;
		bool saw300 = false;
		for (int block = 0; block < 320; ++block)
		{
			const tick_t startTick = song->getPlayPos().getTicks();
			const float startOffset = song->getTimeline().frameOffset();
			if (startTick >= 504) { break; }
			song->processNextBuffer();
			const auto info = song->blockTransportInfo();
			const auto& segment = song->tempoMap().segmentAt(startTick);
			QCOMPARE(info.timeSigNumerator, segment.numerator);
			QCOMPARE(info.timeSigDenominator, segment.denominator);
			QVERIFY(std::abs(info.tempo - segment.bpm) < 0.001);
			const qint64 expectedSamples = static_cast<qint64>(std::llround(
				song->tempoMap().framesAtTick(startTick, rate) + startOffset));
			QCOMPARE(info.projectTimeSamples, expectedSamples);
			const double expectedQuarters = (startTick
				+ startOffset / song->tempoMap().framesPerTickAt(startTick, rate))
				/ 48.0;
			QVERIFY(std::abs(info.projectTimeQuarters - expectedQuarters) < 1e-6);
			QVERIFY(std::abs(info.barPositionQuarters
				- song->tempoMap().barPositionQuartersAt(startTick)) < 1e-9);
			QCOMPARE(info.continuousTimeSamples,
				static_cast<qint64>(block) * static_cast<qint64>(frames));

			if (std::abs(info.tempo - 600.0) < 0.001) { saw600 = true; }
			if (std::abs(info.tempo - 900.0) < 0.001) { saw900 = true; }
			if (std::abs(info.tempo - 300.0) < 0.001) { saw300 = true; }

			const tick_t endTick = song->getPlayPos().getTicks();
			const double expectedSeconds =
				song->tempoMap().secondsAtTick(endTick, rate)
				+ song->getTimeline().frameOffset() / rate;
			QVERIFY(std::abs(song->getTimeline().getElapsedSeconds()
				- expectedSeconds) < 1e-6);
			if (endTick >= 504) { break; }
		}
		QVERIFY(saw600 && saw900 && saw300);

		const auto beforeSeek = song->blockTransportInfo();
		song->setPlayPos(250, Song::PlayMode::Song);
		song->processNextBuffer();
		const auto seek = song->blockTransportInfo();
		QVERIFY(std::abs(seek.tempo - 900.0) < 0.001);
		QCOMPARE(seek.timeSigNumerator, 7);
		QCOMPARE(seek.timeSigDenominator, 8);
		QCOMPARE(seek.projectTimeSamples,
			static_cast<qint64>(std::llround(
				song->tempoMap().framesAtTick(250, rate))));
		QVERIFY(std::abs(seek.projectTimeQuarters - 250.0 / 48.0) < 1e-6);
		QVERIFY(std::abs(seek.barPositionQuarters - 4.0) < 1e-9);
		QCOMPARE(seek.continuousTimeSamples,
			beforeSeek.continuousTimeSamples + static_cast<qint64>(frames));

		resetSong(song);
	}

	void segmentedLoopPersistenceExportAndLegacy()
	{
		auto* engine = Engine::audioEngine();
		auto* song = Engine::getSong();
		QVERIFY(engine != nullptr);
		QVERIFY(song != nullptr);
		resetSong(song);
		applySegments(song);

		const auto rate = engine->outputSampleRate();
		const auto frames = static_cast<qint64>(engine->framesPerPeriod());
		auto& timeline = song->getTimeline(Song::PlayMode::Song);
		timeline.setLoopPoints(TimePos(96), TimePos(240));
		timeline.setLoopEnabled(true);
		song->setPlayPos(0, Song::PlayMode::Song);
		song->playSong();

		song->processNextBuffer();
		const auto first = song->blockTransportInfo();
		QVERIFY(first.cycleActive);
		QCOMPARE(first.cycleStartQuarters, 2.0);
		QCOMPARE(first.cycleEndQuarters, 5.0);
		QVERIFY(std::abs(first.tempo - 600.0) < 0.001);
		QCOMPARE(first.timeSigNumerator, 4);
		QCOMPARE(first.timeSigDenominator, 4);
		QCOMPARE(first.projectTimeSamples,
			static_cast<qint64>(std::llround(
				song->tempoMap().framesAtTick(96, rate))));
		QCOMPARE(first.continuousTimeSamples, qint64{0});

		qint64 previousProject = first.projectTimeSamples;
		qint64 previousContinuous = first.continuousTimeSamples;
		bool wrapped = false;
		bool saw900InLoop = false;
		for (int block = 0; block < 160; ++block)
		{
			const tick_t startTick = song->getPlayPos().getTicks();
			const float startOffset = timeline.frameOffset();
			song->processNextBuffer();
			const auto info = song->blockTransportInfo();
			QVERIFY(info.cycleActive);
			QCOMPARE(info.cycleStartQuarters, 2.0);
			QCOMPARE(info.cycleEndQuarters, 5.0);
			const auto& segment = song->tempoMap().segmentAt(startTick);
			QVERIFY(std::abs(info.tempo - segment.bpm) < 0.001);
			QCOMPARE(info.timeSigNumerator, segment.numerator);
			QCOMPARE(info.timeSigDenominator, segment.denominator);
			if (std::abs(info.tempo - 900.0) < 0.001)
			{
				saw900InLoop = true;
			}
			QCOMPARE(info.projectTimeSamples, static_cast<qint64>(std::llround(
				song->tempoMap().framesAtTick(startTick, rate) + startOffset)));
			QCOMPARE(info.continuousTimeSamples, previousContinuous + frames);
			if (info.projectTimeSamples < previousProject)
			{
				wrapped = true;
				const qint64 loopStart = static_cast<qint64>(std::llround(
					song->tempoMap().framesAtTick(96, rate)));
				QVERIFY(info.projectTimeSamples >= loopStart);
				QVERIFY(info.projectTimeSamples < loopStart + 2 * frames);
			}
			previousProject = info.projectTimeSamples;
			previousContinuous = info.continuousTimeSamples;
			if (wrapped && saw900InLoop) { break; }
		}
		QVERIFY2(wrapped && saw900InLoop,
			"segmented loop did not wrap across both tempo segments");

		// Persist segments and loop state, then reopen the project.
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("segmented.mmp"));
		song->stop();
		QVERIFY(song->saveProjectFile(path));
		song->loadProject(path);
		QCOMPARE(song->tempoMap().segments().size(), std::size_t{3});
		QVERIFY(std::abs(song->tempoMap().tempoAt(0) - 600.0) < 0.001);
		QVERIFY(std::abs(song->tempoMap().tempoAt(192) - 900.0) < 0.001);
		QCOMPARE(song->tempoMap().timeSignatureAt(192).numerator(), 7);
		QCOMPARE(song->tempoMap().timeSignatureAt(192).denominator(), 8);
		auto& loadedTimeline = song->getTimeline(Song::PlayMode::Song);
		QCOMPARE(loadedTimeline.loopBegin().getTicks(), tick_t{96});
		QCOMPARE(loadedTimeline.loopEnd().getTicks(), tick_t{240});
		QVERIFY(loadedTimeline.loopEnabled());

		loadedTimeline.setLoopEnabled(false);
		song->setPlayPos(210, Song::PlayMode::Song);
		song->playSong();
		song->processNextBuffer();
		const auto restored = song->blockTransportInfo();
		QVERIFY(std::abs(restored.tempo - 900.0) < 0.001);
		QCOMPARE(restored.timeSigNumerator, 7);
		QCOMPARE(restored.timeSigDenominator, 8);
		QCOMPARE(restored.projectTimeSamples,
			static_cast<qint64>(std::llround(
				song->tempoMap().framesAtTick(210, rate))));
		QVERIFY(std::abs(restored.barPositionQuarters - 4.0) < 1e-9);
		QCOMPARE(restored.continuousTimeSamples, qint64{0});

		// Offline export follows the same segmented positions.
		song->stop();
		song->startExport();
		bool sawExportSegment = false;
		for (int block = 0; block < 160; ++block)
		{
			const tick_t startTick = song->getPlayPos().getTicks();
			const float startOffset = timeline.frameOffset();
			song->processNextBuffer();
			const auto info = song->blockTransportInfo();
			QVERIFY(info.offline);
			QVERIFY(info.playing);
			const auto& segment = song->tempoMap().segmentAt(startTick);
			QVERIFY(std::abs(info.tempo - segment.bpm) < 0.001);
			QCOMPARE(info.timeSigNumerator, segment.numerator);
			QCOMPARE(info.projectTimeSamples, static_cast<qint64>(std::llround(
				song->tempoMap().framesAtTick(startTick, rate) + startOffset)));
			if (std::abs(info.tempo - 900.0) < 0.001)
			{
				sawExportSegment = true;
				break;
			}
		}
		QVERIFY(sawExportSegment);
		song->stopExport();

		// A legacy project without <tempomap> keeps its constant bpm/meter.
		QFile input(path);
		QVERIFY(input.open(QIODevice::ReadOnly));
		QDomDocument document;
		QVERIFY(document.setContent(&input));
		input.close();
		QDomElement content = document.documentElement()
			.firstChildElement(QStringLiteral("song"));
		QVERIFY(!content.isNull());
		const QDomElement mapNode =
			content.firstChildElement(QStringLiteral("tempomap"));
		QVERIFY(!mapNode.isNull());
		content.removeChild(mapNode);
		const QString legacyPath = dir.filePath(QStringLiteral("legacy.mmp"));
		QFile output(legacyPath);
		QVERIFY(output.open(QIODevice::WriteOnly | QIODevice::Truncate));
		QCOMPARE(output.write(document.toByteArray()), qint64(
			document.toByteArray().size()));
		output.close();

		song->loadProject(legacyPath);
		QCOMPARE(song->tempoMap().segments().size(), std::size_t{1});
		QVERIFY(std::abs(song->tempoMap().tempoAt(0) - 600.0) < 0.001);
		QCOMPARE(song->tempoMap().timeSignatureAt(0).numerator(), 4);
		song->getTimeline(Song::PlayMode::Song).setLoopEnabled(false);
		song->setPlayPos(192, Song::PlayMode::Song);
		song->playSong();
		song->processNextBuffer();
		const auto legacy = song->blockTransportInfo();
		QVERIFY(std::abs(legacy.tempo - 600.0) < 0.001);
		QCOMPARE(legacy.timeSigNumerator, 4);
		const double legacyFrames = 192.0 * rate * 60.0 / (600.0 * 48.0);
		QCOMPARE(legacy.projectTimeSamples,
			static_cast<qint64>(std::llround(legacyFrames)));

		resetSong(song);
	}
};

QTEST_GUILESS_MAIN(PluginTransportTest)

#include "PluginTransportTest.moc"
