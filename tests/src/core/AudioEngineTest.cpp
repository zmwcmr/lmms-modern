/*
 * AudioEngineTest.cpp - tests for audio engine rendering
 *
 * This file is part of LMMS - https://lmms.io
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <algorithm>
#include <array>
#include <chrono>
#include <future>

#include <QtTest>

#include "AudioEngine.h"
#include "Engine.h"

class AudioEngineTest : public QObject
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

	void realtimeRenderFillsSilenceDuringModelChanges()
	{
		using namespace lmms;

		auto* engine = Engine::audioEngine();
		engine->renderNextPeriod();
		std::array<float, 8> interleaved;
		std::array<float, 4> left;
		std::array<float, 4> right;
		interleaved.fill(1.f);
		left.fill(1.f);
		right.fill(1.f);

		std::future<void> render;
		std::future_status status;
		{
			const auto modelGuard = engine->requestChangesGuard();
			render = std::async(std::launch::async, [&] {
				float* planar[] = {left.data(), right.data()};
				engine->renderNextBuffer(InterleavedBufferView<float>{interleaved.data(), 2, 4});
				engine->renderNextBuffer(PlanarBufferView<float>{planar, 2, 4});
			});
			status = render.wait_for(std::chrono::seconds{2});
		}
		render.get();

		QVERIFY(status == std::future_status::ready);
		const auto isSilent = [](float sample) { return sample == 0.f; };
		QVERIFY(std::ranges::all_of(interleaved, isSilent));
		QVERIFY(std::ranges::all_of(left, isSilent));
		QVERIFY(std::ranges::all_of(right, isSilent));

		int periodsRendered = 0;
		QObject observer;
		connect(engine, &AudioEngine::nextAudioBuffer, &observer,
			[&] { ++periodsRendered; }, Qt::DirectConnection);
		engine->renderNextBuffer(InterleavedBufferView<float>{interleaved.data(), 2, 4});
		QCOMPARE(periodsRendered, 1);
	}
};

QTEST_MAIN(AudioEngineTest)

#include "AudioEngineTest.moc"
