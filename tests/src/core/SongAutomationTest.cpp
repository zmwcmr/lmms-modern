/*
 * SongAutomationTest.cpp - tests for automation handling in Song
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

#include <memory>

#include <QtTest>

#include "AudioEngine.h"
#include "AutomatableModel.h"
#include "AutomationClip.h"
#include "AutomationTrack.h"
#include "Engine.h"
#include "PatternStore.h"
#include "Song.h"
#include "TimePos.h"

class SongAutomationTest : public QObject
{
	Q_OBJECT
private slots:
	void initTestCase()
	{
		lmms::Engine::init(true);
		lmms::Engine::audioEngine()->audioDev()->stopProcessing();
	}

	void cleanupTestCase()
	{
		lmms::Engine::destroy();
	}

	void negativeTimeIsClampedForPatternAutomation()
	{
		using namespace lmms;

		auto* store = Engine::patternStore();
		QVERIFY(store);
		// A malformed project can produce negative pattern positions. This
		// used to assert in Debug builds and index with a negative value in
		// release builds.
		const auto values = store->automatedValuesAt(TimePos(-1), 0);
		QVERIFY(values.empty());
	}

	//! Destroying an automated model must not leave a dangling pointer in
	//! Song::m_oldAutomatedValues (#8646).
	void destroyingAutomatedModelLeavesNoStalePointer()
	{
		using namespace lmms;

		auto song = Engine::getSong();
		QVERIFY(song);

		// Engine::init(true) still starts the dummy audio device, whose thread
		// renders continuously. This test drives processNextBuffer() itself and
		// destroys an automated model between two buffers, so keep the device
		// thread out of the song until the test is done.
		auto* audioEngine = Engine::audioEngine();
		audioEngine->requestChangeInModel();
		struct ModelLockRelease
		{
			AudioEngine* engine;
			~ModelLockRelease() { engine->doneChangeInModel(); }
		} release{audioEngine};

		auto model = std::make_unique<FloatModel>(0.0f, 0.0f, 1.0f, 0.01f);

		{
			AutomationTrack track(song);
			AutomationClip clip(&track);
			clip.putValue(TimePos(0), 0.0f, false);
			clip.putValue(TimePos(4, 0), 1.0f, false);
			clip.movePosition(TimePos(0));
			clip.addObject(model.get());

			// Let the automation system cache the model for the next buffer.
			song->playSong();
			song->processNextBuffer();
			QVERIFY(song->automatedValuesAt(TimePos(0)).contains(model.get()));
		}
		// The clip is gone now, so it cannot unregister the model from Song
		// when it is destroyed below.

		// Deleting a model (e.g. by removing a mixer send) used to leave a
		// stale pointer behind. The next buffer then dereferenced freed memory.
		model.reset();
		song->processNextBuffer();

		// Also make sure stopping works after the model is gone.
		song->stop();
	}

	void automationTicksKeepFrameOffsetsWithinPeriod()
	{
		using namespace lmms;

		auto* song = Engine::getSong();
		QVERIFY(song);
		song->stop();
		song->setPlayPos(0);
		const int oldTempo = song->getTempo();
		song->tempoModel().setValue(999);

		FloatModel model(0.25f, 0.0f, 1.0f, 0.001f);
		AutomationTrack track(song);
		AutomationClip clip(&track);
		clip.setProgressionType(AutomationClip::ProgressionType::Linear);
		QVERIFY(clip.addObject(&model));
		clip.putValue(TimePos(0), 0.0f, false);
		clip.putValue(TimePos(1), 1.0f, false);

		const int period = Engine::audioEngine()->framesPerPeriod();
		const int tickFrames =
			static_cast<int>(std::ceil(Engine::framesPerTick()));
		if (period <= tickFrames)
		{
			song->stop();
			song->tempoModel().setValue(oldTempo);
			QSKIP("Audio period too short for two automation ticks");
		}

		song->playSong();
		song->processNextBuffer();
		ValueBuffer* buffer = model.valueBuffer();
		QVERIFY(buffer != nullptr);
		QVERIFY(std::abs(buffer->value(0) - 0.0f) < 0.01f);
		QVERIFY(std::abs(buffer->value(tickFrames) - 1.0f) < 0.01f);
		song->stop();
		song->tempoModel().setValue(oldTempo);
	}
};

QTEST_MAIN(SongAutomationTest)

#include "SongAutomationTest.moc"
