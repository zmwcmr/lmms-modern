/*
 * AudioDeviceConvertTest.cpp - tests for AudioDevice int16 buffer conversions
 *
 * This file is part of LMMS - https://lmms.io
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <array>
#include <vector>

#include <QtTest>

#include "AudioDevice.h"
#include "AudioEngine.h"
#include "Engine.h"
#include "SampleFrame.h"

namespace {

//! Minimal AudioDevice that exposes the protected conversion helpers.
class ConverterDevice : public lmms::AudioDevice
{
public:
	explicit ConverterDevice(lmms::ch_cnt_t channels)
		: AudioDevice(channels, lmms::Engine::audioEngine())
	{
	}

	using AudioDevice::toInt16;
	using AudioDevice::toInt16leInterleaved;

	void startProcessingImpl() override {}
	void stopProcessingImpl() override {}
};

} // namespace

class AudioDeviceConvertTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		lmms::Engine::init(true);
		lmms::Engine::audioEngine()->audioDev()->stopProcessing();
	}

	void cleanupTestCase() { lmms::Engine::destroy(); }
	void interleavedStereoMatchesChannels()
	{
		ConverterDevice device{2};
		const std::array src = {
			lmms::SampleFrame{0.0f, 1.0f},
			lmms::SampleFrame{-1.0f, 0.5f},
		};
		std::array<lmms::int_sample_t, 4> dst{};

		device.toInt16leInterleaved(src, dst);

		QCOMPARE(dst[0], static_cast<lmms::int_sample_t>(0));
		QCOMPARE(dst[1], lmms::OUTPUT_SAMPLE_MULTIPLIER);
		QCOMPARE(dst[2], static_cast<lmms::int_sample_t>(-lmms::OUTPUT_SAMPLE_MULTIPLIER));
		QCOMPARE(dst[3], static_cast<lmms::int_sample_t>(lmms::OUTPUT_SAMPLE_MULTIPLIER / 2));
	}

	void interleavedMonoDownmixesBothChannels()
	{
		// Before the upstream refactor a one-channel device only converted the
		// left channel, so the right channel was dropped instead of mixed in.
		ConverterDevice device{1};
		const std::array src = {
			lmms::SampleFrame{0.5f, 0.5f},
			lmms::SampleFrame{-0.5f, -0.5f},
		};
		std::array<lmms::int_sample_t, 2> dst{};

		device.toInt16leInterleaved(src, dst);

		QCOMPARE(dst[0], static_cast<lmms::int_sample_t>(lmms::OUTPUT_SAMPLE_MULTIPLIER / 2));
		QCOMPARE(dst[1], static_cast<lmms::int_sample_t>(-lmms::OUTPUT_SAMPLE_MULTIPLIER / 2));
	}

	void interleavedClipsOutOfRangeSamples()
	{
		ConverterDevice device{2};
		const std::array src = {
			lmms::SampleFrame{2.0f, -3.0f},
		};
		std::array<lmms::int_sample_t, 2> dst{};

		device.toInt16leInterleaved(src, dst);

		QCOMPARE(dst[0], lmms::OUTPUT_SAMPLE_MULTIPLIER);
		QCOMPARE(dst[1], static_cast<lmms::int_sample_t>(-lmms::OUTPUT_SAMPLE_MULTIPLIER));
	}

	void interleavedHonoursStrideForStereoFrames()
	{
		ConverterDevice device{2};
		const std::array src = {
			lmms::SampleFrame{0.25f, -0.25f},
			lmms::SampleFrame{0.75f, -0.75f},
		};
		std::array<lmms::int_sample_t, 4> dst{};

		device.toInt16leInterleaved(src, dst);

		const auto quarter = static_cast<lmms::int_sample_t>(lmms::OUTPUT_SAMPLE_MULTIPLIER / 4);
		const auto threeQuarters = static_cast<lmms::int_sample_t>(lmms::OUTPUT_SAMPLE_MULTIPLIER * 3 / 4);
		QCOMPARE(dst[0], quarter);
		QCOMPARE(dst[1], -quarter);
		QCOMPARE(dst[2], threeQuarters);
		QCOMPARE(dst[3], -threeQuarters);
	}

	void plainBufferConversionClipsAndScales()
	{
		ConverterDevice device{2};
		const std::array<lmms::sample_t, 4> src = {0.0f, 1.0f, -1.0f, 4.0f};
		std::array<lmms::int_sample_t, 4> dst{};

		device.toInt16(src, dst);

		QCOMPARE(dst[0], static_cast<lmms::int_sample_t>(0));
		QCOMPARE(dst[1], lmms::OUTPUT_SAMPLE_MULTIPLIER);
		QCOMPARE(dst[2], static_cast<lmms::int_sample_t>(-lmms::OUTPUT_SAMPLE_MULTIPLIER));
		QCOMPARE(dst[3], lmms::OUTPUT_SAMPLE_MULTIPLIER);
	}
};

QTEST_GUILESS_MAIN(AudioDeviceConvertTest)
#include "AudioDeviceConvertTest.moc"
