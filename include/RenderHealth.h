/*
 * RenderHealth.h - per-instrument audio health during offline rendering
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

#ifndef LMMS_RENDER_HEALTH_H
#define LMMS_RENDER_HEALTH_H

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "SampleFrame.h"

namespace lmms
{

class Instrument;

/*! Records, for one offline render pass, which instruments received notes but
 *  never produced any non-zero sample.
 *
 *  Some hosted plugins build their DSP engine on a worker thread and output
 *  silence (dropping the incoming notes) until it exists. Offline renders can
 *  finish before that happens. The renderer uses this information to retry the
 *  pass after asking those instruments to warm up, instead of slowing down
 *  every export with a fixed wait.
 */
class RenderHealth
{
public:
	static RenderHealth& instance()
	{
		static RenderHealth health;
		return health;
	}

	void beginPass()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_entries.clear();
	}

	void record(Instrument* instrument, bool hadNotes,
		const SampleFrame* buffer, int frames)
	{
		if (instrument == nullptr || frames <= 0 || buffer == nullptr)
		{
			return;
		}
		Entry* entry = nullptr;
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			entry = &m_entries[instrument];
		}
		if (hadNotes)
		{
			entry->hadNotes.store(true, std::memory_order_relaxed);
		}
		if (entry->hadSound.load(std::memory_order_relaxed))
		{
			return;
		}
		for (int frame = 0; frame < frames; ++frame)
		{
			if (buffer[frame].left() != 0.0f || buffer[frame].right() != 0.0f)
			{
				entry->hadSound.store(true, std::memory_order_relaxed);
				return;
			}
		}
	}

	//! Instruments that saw notes in this pass but stayed completely silent.
	std::vector<Instrument*> silentInstruments() const
	{
		std::vector<Instrument*> result;
		std::lock_guard<std::mutex> lock(m_mutex);
		for (const auto& [instrument, entry] : m_entries)
		{
			if (entry.hadNotes.load(std::memory_order_relaxed)
				&& !entry.hadSound.load(std::memory_order_relaxed))
			{
				result.push_back(instrument);
			}
		}
		return result;
	}

private:
	RenderHealth() = default;

	struct Entry
	{
		std::atomic<bool> hadNotes { false };
		std::atomic<bool> hadSound { false };
	};

	mutable std::mutex m_mutex;
	std::unordered_map<Instrument*, Entry> m_entries;
};

} // namespace lmms

#endif // LMMS_RENDER_HEALTH_H
