/*
 * Vst3SharedAudio.h - shared memory layout for the DSP host
 *
 * Copyright (c) 2026 LMMS developers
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
 * Boston, MA 02110-1301, USA.
 *
 */

#ifndef LMMS_VST3_SHARED_AUDIO_H
#define LMMS_VST3_SHARED_AUDIO_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>

namespace lmms::vst3
{

inline constexpr uint32_t sharedMagic = 0x56334453; // "V3DS"
inline constexpr uint32_t sharedVersion = 5;
inline constexpr int maxBlockSize = 4096;
inline constexpr int maxMidiEvents = 128;
inline constexpr int maxParameterEvents = 64;
inline constexpr int maxBuses = 4;
inline constexpr int maxBusChannels = 2;
// One slot per engine period in the largest device buffer, plus one spare.
inline constexpr int maxAudioSlots = 17;

struct SharedMidiEvent
{
	int32_t type = 0;
	int32_t channel = 0;
	int32_t data1 = 0;
	int32_t data2 = 0;
	int32_t sampleOffset = 0;
	float value = 0.0f;
	int32_t sysexSize = 0;
	uint8_t sysex[512] = {};
};

struct SharedParameterEvent
{
	uint32_t id = 0;
	int32_t sampleOffset = 0;
	double value = 0.0;
};

struct SharedBusInfo
{
	int32_t channels = 0;
	int32_t isMain = 1;
	int32_t isSidechain = 0;
	char name[64] = {};
};

struct SharedFeedbackEvent
{
	uint32_t id = 0;
	int32_t isGesture = 0;
	int32_t begin = 0;
	int32_t reserved = 0;
	double value = 0.0;
};

inline constexpr int maxFeedbackEvents = maxParameterEvents * 2;

struct SharedAudioBlock
{
	int32_t nframes = 0;
	double tempo = 120.0;
	int32_t playing = 0;
	double projectTimeQuarters = 0.0;
	double barPositionQuarters = 0.0;
	int64_t projectTimeSamples = 0;
	int64_t continuousTimeSamples = 0;
	int32_t timeSigNumerator = 4;
	int32_t timeSigDenominator = 4;
	int32_t cycleActive = 0;
	double cycleStartQuarters = 0.0;
	double cycleEndQuarters = 0.0;
	int32_t offline = 0;

	int32_t midiCount = 0;
	SharedMidiEvent midi[maxMidiEvents] = {};
	int32_t parameterCount = 0;
	SharedParameterEvent parameters[maxParameterEvents] = {};

	// Plugin-originated parameter/gesture feedback, written by the host and
	// consumed by the client after each processed block.
	int32_t feedbackCount = 0;
	SharedFeedbackEvent feedback[maxFeedbackEvents] = {};

	// Set by the plugin through clap_host_state.mark_dirty().
	int32_t dirtyFlag = 0;
	// Set when the plugin asked to rescan its parameters.
	int32_t paramsChanged = 0;

	int32_t inputBusCount = 0;
	int32_t outputBusCount = 0;
	int32_t inputChannels[maxBuses] = {};
	int32_t outputChannels[maxBuses] = {};
	float inputBusData[maxBuses][maxBusChannels][maxBlockSize] = {};
	float outputBusData[maxBuses][maxBusChannels][maxBlockSize] = {};
};

struct alignas(SharedAudioBlock) SharedAudio
{
	uint32_t magic = sharedMagic;
	uint32_t version = sharedVersion;
	int32_t slotCount = 1;
	std::atomic<bool> stop{false};
	// Updated by the helper after reactivation, independent of queued audio slots.
	std::atomic<int32_t> latency{-1};
	int32_t inputBusCount = 0;
	int32_t outputBusCount = 0;
	SharedBusInfo inputBusInfo[maxBuses] = {};
	SharedBusInfo outputBusInfo[maxBuses] = {};

	static constexpr std::size_t sizeFor(int count)
	{
		return sizeof(SharedAudio) + sizeof(SharedAudioBlock) * count;
	}

	static SharedAudio* create(void* storage, int count)
	{
		auto* shared = new (storage) SharedAudio;
		shared->slotCount = count;
		for (int i = 0; i < count; ++i)
		{
			new (shared->blockStorage(i)) SharedAudioBlock;
		}
		return shared;
	}

	bool valid(std::size_t bytes) const
	{
		return magic == sharedMagic && version == sharedVersion && slotCount > 0
			&& slotCount <= maxAudioSlots && bytes >= sizeFor(slotCount);
	}

	SharedAudioBlock& block(int index)
	{
		return *std::launder(reinterpret_cast<SharedAudioBlock*>(blockStorage(index)));
	}

private:
	void* blockStorage(int index)
	{
		return reinterpret_cast<std::byte*>(this) + sizeFor(index);
	}
};

} // namespace lmms::vst3

#endif // LMMS_VST3_SHARED_AUDIO_H
