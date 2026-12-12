/*
 * RemoteAudioPipeline.h - schedule blocks for the VST3 and CLAP DSP helpers
 *
 * Copyright (c) 2026 LMMS developers
 *
 * This file is part of LMMS - https://lmms.io
 * Licensed under the GNU General Public License, version 2 or later.
 */

#ifndef LMMS_REMOTE_AUDIO_PIPELINE_H
#define LMMS_REMOTE_AUDIO_PIPELINE_H

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

#if defined(__linux__)
#include <cerrno>
#include <ctime>
#include <semaphore.h>
#endif

#include "Vst3SharedAudio.h"

namespace lmms
{

inline int remoteAudioBufferPeriods(std::size_t deviceFrames, std::size_t periodFrames)
{
	return periodFrames > 0 ? static_cast<int>((deviceFrames + periodFrames - 1) / periodFrames) : 1;
}

// The helper processes submitted slots in order and posts one completion per
// slot. The device can request several engine periods in one callback.
class RemoteAudioPipeline
{
public:
	explicit RemoteAudioPipeline(int bufferedPeriods)
		: m_delay(std::clamp(bufferedPeriods, 1, vst3::maxAudioSlots - 1))
	{
	}

	int latencyPeriods() const { return m_delay; }
	int slotCount() const { return m_delay == 1 ? 1 : m_delay + 1; }

	void reset()
	{
		m_period.store(0, std::memory_order_relaxed);
		m_submitted = m_completed = m_consumed = 0;
	}

	int64_t nextPeriod() { return m_period.fetch_add(1, std::memory_order_relaxed); }

	int inputSlot() const
	{
		return m_submitted - m_consumed < static_cast<uint64_t>(slotCount()) ? index(m_submitted) : -1;
	}

	void submitted(int64_t period)
	{
		m_sentPeriod[index(m_submitted++)] = period;
	}

	struct Completion
	{
		int slot = -1;
		bool onTime = false;
	};

	Completion take(int64_t period)
	{
		if (m_consumed == m_completed || !due(m_consumed, period)) { return {}; }
		const int slot = index(m_consumed++);
		return {slot, m_delay == 1 || m_sentPeriod[slot] == period - m_delay};
	}

#if defined(__linux__)
	bool collect(sem_t* done, int64_t period, bool offline)
	{
		timespec deadline{};
		if (offline)
		{
			if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) { return false; }
			deadline.tv_sec += 5;
		}
		while (m_completed < m_submitted)
		{
			const bool wait = offline && due(m_completed, period);
			int result;
			do
			{
				result = wait ? sem_timedwait(done, &deadline) : sem_trywait(done);
			}
			while (result != 0 && errno == EINTR);
			if (result != 0) { return errno == EAGAIN; }
			++m_completed;
		}
		return true;
	}
#endif

private:
	int index(uint64_t sequence) const { return static_cast<int>(sequence % slotCount()); }
	bool due(uint64_t sequence, int64_t period) const
	{
		return m_delay == 1 || m_sentPeriod[index(sequence)] <= period - m_delay;
	}

	const int m_delay;
	std::atomic<int64_t> m_period{0};
	uint64_t m_submitted = 0;
	uint64_t m_completed = 0;
	uint64_t m_consumed = 0;
	std::array<int64_t, vst3::maxAudioSlots> m_sentPeriod{};
};

} // namespace lmms

#endif // LMMS_REMOTE_AUDIO_PIPELINE_H
