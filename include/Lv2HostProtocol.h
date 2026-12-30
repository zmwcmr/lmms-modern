/*
 * Lv2HostProtocol.h - messages and shared layout for the LV2 host child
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

#ifndef LMMS_LV2_HOST_PROTOCOL_H
#define LMMS_LV2_HOST_PROTOCOL_H

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "RemotePluginBase.h"

namespace lmms::lv2host
{

/*! Messages that are specific to the LV2 host child.
 *
 *  The transport itself (shmFifo pairs, block handshake, sample rate and
 *  buffer size notifications, IdQuit) is shared with the VST2 remote host and
 *  defined in RemotePluginBase.h. Only the IDs below are new.
 */
enum MessageId : int
{
	//! child -> host: the instance is ready and the audio segment is attached
	IdReady = IdUserBase,
	//! child -> host: instantiation or segment attach failed (followed by text)
	IdFailed,
	//! child -> host: port metadata. index, symbol, name, kind, input, def, min, max
	IdPortInfo,
	//! host -> child: control value. index, value
	IdControlValue,
	//! child -> host: plugin latency in frames (only sent on change)
	IdLatency,
	//! host -> child: binary list of MIDI events for the next block
	IdMidiEvents,
	//! child -> host: binary list of MIDI events produced by the last block
	IdMidiOut,
	//! host -> child: create and show the UI with the given scale factor
	IdShowUI,
	//! host -> child: unmap the UI window
	IdHideUI,
	//! host -> child: destroy the UI and its window
	IdDestroyUI,
	//! child -> host: the UI was closed (reason text) or could not be created
	IdUiClosed,
	//! host -> child: save the plugin state into the given directory
	IdSaveState,
	//! child -> host: state save result (1 = ok)
	IdStateSaved,
	//! host -> child: restore the plugin state from the given directory
	IdRestoreState,
	//! child -> host: state restore result (1 = ok)
	IdStateRestored,
	//! host -> child: restore a factory preset by URI
	IdLoadPreset,
	//! child -> host: preset load result (1 = ok)
	IdPresetLoaded,
	//! child -> host: all control-port values after a restore (binary blob)
	IdControlValues,
	//! host -> child: transport snapshot for the next block (binary blob)
	IdTransport,
};

//! Transport fields sent from the host process to the LV2 child.
struct TransportData
{
	double tempo = 120.0;
	double projectTimeQuarters = 0.0;
	double barPositionQuarters = 0.0;
	double cycleStartQuarters = 0.0;
	double cycleEndQuarters = 0.0;
	int64_t projectTimeSamples = 0;
	int64_t continuousTimeSamples = 0;
	int32_t timeSigNumerator = 4;
	int32_t timeSigDenominator = 4;
	int32_t playing = 0;
	int32_t cycleActive = 0;
	int32_t offline = 0;
	int32_t sampleOffset = 0;
};

//! Encode a transport snapshot for `IdTransport`.
inline std::string encodeTransport(const TransportData& t)
{
	std::string blob;
	auto append = [&blob](const auto& value) {
		blob.append(reinterpret_cast<const char*>(&value), sizeof(value));
	};
	append(t.tempo);
	append(t.projectTimeQuarters);
	append(t.barPositionQuarters);
	append(t.cycleStartQuarters);
	append(t.cycleEndQuarters);
	append(t.projectTimeSamples);
	append(t.continuousTimeSamples);
	append(t.timeSigNumerator);
	append(t.timeSigDenominator);
	append(t.playing);
	append(t.cycleActive);
	append(t.offline);
	append(t.sampleOffset);
	return blob;
}

//! Decode a blob produced by encodeTransport(); returns false if truncated.
inline bool decodeTransport(const std::string& blob, TransportData& t)
{
	std::size_t offset = 0;
	auto read = [&blob, &offset](auto& value) {
		if (offset + sizeof(value) > blob.size()) { return false; }
		std::memcpy(&value, blob.data() + offset, sizeof(value));
		offset += sizeof(value);
		return true;
	};
	return read(t.tempo)
		&& read(t.projectTimeQuarters)
		&& read(t.barPositionQuarters)
		&& read(t.cycleStartQuarters)
		&& read(t.cycleEndQuarters)
		&& read(t.projectTimeSamples)
		&& read(t.continuousTimeSamples)
		&& read(t.timeSigNumerator)
		&& read(t.timeSigDenominator)
		&& read(t.playing)
		&& read(t.cycleActive)
		&& read(t.offline)
		&& read(t.sampleOffset);
}

//! One MIDI event with a block-relative frame offset.
struct MidiEventData
{
	uint32_t frame = 0;
	std::vector<uint8_t> data;
};

/*! Encode a MIDI event list for the message channel.
 *
 *  Layout (host-endian, both sides run on the same machine):
 *  `uint32 count` followed by `uint32 frame`, `uint32 size`, `size` bytes for
 *  every event. The message transport is binary safe, so no base64 is needed.
 */
inline std::string encodeMidiEvents(const std::vector<MidiEventData>& events)
{
	std::string blob;
	blob.reserve(4 + events.size() * 8);
	const auto appendU32 = [&blob](uint32_t value) {
		blob.append(reinterpret_cast<const char*>(&value), sizeof(value));
	};
	appendU32(static_cast<uint32_t>(events.size()));
	for (const auto& event : events)
	{
		appendU32(event.frame);
		appendU32(static_cast<uint32_t>(event.data.size()));
		blob.append(reinterpret_cast<const char*>(event.data.data()), event.data.size());
	}
	return blob;
}

/*! Encode all control-port values as `uint32 count` followed by floats. */
inline std::string encodeControlValues(const std::vector<float>& values)
{
	std::string blob;
	blob.reserve(sizeof(uint32_t) + values.size() * sizeof(float));
	const auto count = static_cast<uint32_t>(values.size());
	blob.append(reinterpret_cast<const char*>(&count), sizeof(count));
	blob.append(reinterpret_cast<const char*>(values.data()),
		values.size() * sizeof(float));
	return blob;
}

//! Decode a blob produced by encodeControlValues().
inline std::vector<float> decodeControlValues(const std::string& blob)
{
	std::vector<float> values;
	uint32_t count = 0;
	if (blob.size() < sizeof(count))
	{
		return values;
	}
	std::memcpy(&count, blob.data(), sizeof(count));
	const std::size_t available = (blob.size() - sizeof(count)) / sizeof(float);
	count = std::min<uint32_t>(count, static_cast<uint32_t>(available));
	values.resize(count);
	if (count > 0)
	{
		std::memcpy(values.data(), blob.data() + sizeof(count),
			count * sizeof(float));
	}
	return values;
}

//! Decode a blob produced by encodeMidiEvents(); truncation stops decoding.
inline std::vector<MidiEventData> decodeMidiEvents(const std::string& blob)
{
	std::vector<MidiEventData> events;
	std::size_t offset = 0;
	const auto readU32 = [&blob, &offset](uint32_t& value) {
		if (offset + sizeof(value) > blob.size())
		{
			return false;
		}
		std::memcpy(&value, blob.data() + offset, sizeof(value));
		offset += sizeof(value);
		return true;
	};

	uint32_t count = 0;
	if (!readU32(count))
	{
		return events;
	}
	// `count` comes from the peer. Do not let a malformed value reserve
	// gigabytes before the first truncated event is noticed.
	const uint32_t maxBySize = static_cast<uint32_t>(
		(blob.size() - sizeof(uint32_t)) / (2 * sizeof(uint32_t)));
	count = std::min(count, maxBySize);
	events.reserve(count);
	for (uint32_t i = 0; i < count; ++i)
	{
		MidiEventData event;
		uint32_t size = 0;
		if (!readU32(event.frame) || !readU32(size) || offset + size > blob.size())
		{
			break;
		}
		event.data.assign(
			reinterpret_cast<const uint8_t*>(blob.data() + offset),
			reinterpret_cast<const uint8_t*>(blob.data() + offset + size));
		offset += size;
		events.push_back(std::move(event));
	}
	return events;
}

/*! Layout of the stereo planar audio segment.
 *
 *  Each shared slot is a float array with floatCount(frames) elements. The first
 *  two planes hold the input, the next two planes hold the output. LV2 audio
 *  ports are planar as well, so no interleaving happens on either side.
 */
struct AudioSegment
{
	static constexpr int channels = 2;
	static constexpr int maxSlots = 17;

	static constexpr std::size_t slotOffset(std::size_t frames, int slot)
	{
		return floatCount(frames) * static_cast<std::size_t>(slot);
	}

	static constexpr std::size_t floatCount(std::size_t frames)
	{
		return 2 * channels * frames;
	}

	static constexpr std::size_t inputOffset()
	{
		return 0;
	}

	static constexpr std::size_t outputOffset(std::size_t frames)
	{
		return static_cast<std::size_t>(channels) * frames;
	}
};

} // namespace lmms::lv2host

#endif // LMMS_LV2_HOST_PROTOCOL_H
