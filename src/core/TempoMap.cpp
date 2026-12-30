/*
 * TempoMap.cpp - piecewise tempo and time signature mapping along the song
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

#include "TempoMap.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lmms
{

namespace
{
constexpr double minBpm = 10.0;
constexpr double maxBpm = 999.0;
constexpr double ticksPerQuarter = DefaultTicksPerBar / 4.0;
constexpr int maxSegments = 100000;
}




TempoMap::TempoMap()
{
	reset();
}




void TempoMap::reset(double bpm, int numerator, int denominator)
{
	m_segments.clear();
	m_segments.push_back(sanitize({0, bpm, numerator, denominator}));
}




void TempoMap::setBase(double bpm, int numerator, int denominator)
{
	const Segment base = sanitize({0, bpm, numerator, denominator});
	if (m_segments.empty())
	{
		m_segments.push_back(base);
	}
	else
	{
		m_segments.front() = base;
	}
}




TempoMap::Segment TempoMap::sanitize(Segment segment)
{
	segment.tick = std::max<tick_t>(0, segment.tick);
	if (!std::isfinite(segment.bpm))
	{
		segment.bpm = 140.0;
	}
	segment.bpm = std::clamp(segment.bpm, minBpm, maxBpm);
	segment.numerator = std::clamp(segment.numerator, 1, 32);
	segment.denominator = std::clamp(segment.denominator, 1, 32);
	return segment;
}




void TempoMap::setSegment(tick_t tick, double bpm, int numerator, int denominator)
{
	Segment segment = sanitize({tick, bpm, numerator, denominator});
	if (segment.tick == 0)
	{
		if (m_segments.empty()) { m_segments.push_back(segment); }
		else { m_segments.front() = segment; }
		return;
	}
	const auto it = std::lower_bound(m_segments.begin(), m_segments.end(),
		segment.tick, [](const Segment& existing, tick_t value)
		{
			return existing.tick < value;
		});
	if (it != m_segments.end() && it->tick == segment.tick)
	{
		*it = segment;
	}
	else if (m_segments.size() < maxSegments)
	{
		m_segments.insert(it, segment);
	}
}




void TempoMap::setTempo(tick_t tick, double bpm)
{
	if (!std::isfinite(bpm))
	{
		return;
	}
	const tick_t clampedTick = std::max<tick_t>(0, tick);
	const Segment current = segmentAt(clampedTick);
	Segment updated = current;
	updated.tick = clampedTick;
	updated.bpm = std::clamp(bpm, minBpm, maxBpm);
	setSegment(clampedTick, updated.bpm, updated.numerator, updated.denominator);
}




void TempoMap::setTimeSignature(tick_t tick, int numerator, int denominator)
{
	const tick_t clampedTick = std::max<tick_t>(0, tick);
	const Segment current = segmentAt(clampedTick);
	setSegment(clampedTick, current.bpm, numerator, denominator);
}




bool TempoMap::removeSegment(tick_t tick)
{
	if (tick <= 0)
	{
		return false;
	}
	const auto it = std::find_if(m_segments.begin(), m_segments.end(),
		[tick](const Segment& segment) { return segment.tick == tick; });
	if (it == m_segments.end())
	{
		return false;
	}
	m_segments.erase(it);
	return true;
}




const TempoMap::Segment& TempoMap::segmentAt(tick_t tick) const
{
	tick_t target = std::max<tick_t>(0, tick);
	const Segment* active = &m_segments.front();
	for (const auto& segment : m_segments)
	{
		if (segment.tick > target) { break; }
		active = &segment;
	}
	return *active;
}




double TempoMap::tempoAt(tick_t tick) const
{
	return segmentAt(tick).bpm;
}




TimeSig TempoMap::timeSignatureAt(tick_t tick) const
{
	const auto& segment = segmentAt(tick);
	return TimeSig(segment.numerator, segment.denominator);
}




tick_t TempoMap::ticksPerBarAt(tick_t tick) const
{
	return TimePos::ticksPerBar(timeSignatureAt(tick));
}




double TempoMap::framesPerTick(double bpm, sample_rate_t sampleRate)
{
	return static_cast<double>(sampleRate) * 60.0
		/ (std::max(1.0, bpm) * ticksPerQuarter);
}




double TempoMap::framesPerTickAt(tick_t tick, sample_rate_t sampleRate) const
{
	return framesPerTick(tempoAt(tick), sampleRate);
}




double TempoMap::framesAtTick(tick_t tick, sample_rate_t sampleRate) const
{
	if (tick <= 0)
	{
		return static_cast<double>(tick) * framesPerTick(m_segments.front().bpm,
			sampleRate);
	}
	double frames = 0.0;
	tick_t previousTick = 0;
	const Segment* active = &m_segments.front();
	for (const auto& segment : m_segments)
	{
		if (segment.tick <= 0) { active = &segment; continue; }
		if (segment.tick >= tick) { break; }
		frames += static_cast<double>(segment.tick - previousTick)
			* framesPerTick(active->bpm, sampleRate);
		previousTick = segment.tick;
		active = &segment;
	}
	frames += static_cast<double>(tick - previousTick)
		* framesPerTick(active->bpm, sampleRate);
	return frames;
}




double TempoMap::secondsAtTick(tick_t tick, sample_rate_t sampleRate) const
{
	if (sampleRate == 0) { return 0.0; }
	return framesAtTick(tick, sampleRate) / static_cast<double>(sampleRate);
}




double TempoMap::tickAtFrames(double frames, sample_rate_t sampleRate) const
{
	if (frames <= 0.0 || sampleRate == 0)
	{
		return 0.0;
	}
	double remaining = frames;
	tick_t previousTick = 0;
	for (std::size_t i = 0; i < m_segments.size(); ++i)
	{
		const auto& active = m_segments[i];
		const double fpt = framesPerTick(active.bpm, sampleRate);
		const bool hasNext = i + 1 < m_segments.size();
		if (!hasNext)
		{
			return static_cast<double>(previousTick)
				+ remaining / std::max(fpt, std::numeric_limits<double>::min());
		}
		const double segmentFrames =
			static_cast<double>(m_segments[i + 1].tick - previousTick) * fpt;
		if (remaining < segmentFrames)
		{
			return static_cast<double>(previousTick)
				+ remaining / std::max(fpt, std::numeric_limits<double>::min());
		}
		remaining -= segmentFrames;
		previousTick = m_segments[i + 1].tick;
	}
	return 0.0;
}




tick_t TempoMap::barTicks(const Segment& segment)
{
	return TimePos::ticksPerBar(TimeSig(segment.numerator, segment.denominator));
}




double TempoMap::barPositionQuartersAt(tick_t tick) const
{
	if (tick <= 0)
	{
		return 0.0;
	}
	double barPosition = 0.0;
	tick_t previousTick = 0;
	const Segment* active = &m_segments.front();
	for (const auto& segment : m_segments)
	{
		if (segment.tick <= 0) { active = &segment; continue; }
		if (segment.tick >= tick) { break; }
		const tick_t barLength = std::max<tick_t>(1, barTicks(*active));
		const tick_t fullBars = (segment.tick - previousTick) / barLength;
		barPosition += static_cast<double>(fullBars)
			* (active->numerator * 4.0 / active->denominator);
		previousTick = segment.tick;
		active = &segment;
	}
	const tick_t barLength = std::max<tick_t>(1, barTicks(*active));
	const tick_t fullBars = (tick - previousTick) / barLength;
	barPosition += static_cast<double>(fullBars)
		* (active->numerator * 4.0 / active->denominator);
	return barPosition;
}




void TempoMap::save(QDomDocument& document, QDomElement& parent) const
{
	QDomElement map = document.createElement(QStringLiteral("tempomap"));
	map.setAttribute(QStringLiteral("version"), 1);
	for (const auto& segment : m_segments)
	{
		QDomElement element = document.createElement(QStringLiteral("segment"));
		element.setAttribute(QStringLiteral("tick"),
			QString::number(static_cast<qlonglong>(segment.tick)));
		element.setAttribute(QStringLiteral("bpm"),
			QString::number(segment.bpm, 'g', 12));
		element.setAttribute(QStringLiteral("numerator"), segment.numerator);
		element.setAttribute(QStringLiteral("denominator"), segment.denominator);
		map.appendChild(element);
	}
	parent.appendChild(map);
}




bool TempoMap::load(const QDomElement& element)
{
	if (element.isNull() || element.tagName() != QStringLiteral("tempomap")
		|| element.attribute(QStringLiteral("version")).toInt() != 1)
	{
		return false;
	}

	std::vector<Segment> loaded;
	loaded.reserve(std::min<std::size_t>(
		static_cast<std::size_t>(element.childNodes().size()),
		static_cast<std::size_t>(maxSegments)));
	for (QDomElement child = element.firstChildElement(QStringLiteral("segment"));
		!child.isNull();
		child = child.nextSiblingElement(QStringLiteral("segment")))
	{
		if (loaded.size() >= maxSegments) { break; }
		bool tickOk = false;
		bool bpmOk = false;
		const qlonglong tick = child.attribute(QStringLiteral("tick"))
			.toLongLong(&tickOk);
		const double bpm = child.attribute(QStringLiteral("bpm"))
			.toDouble(&bpmOk);
		const int numerator = child.attribute(QStringLiteral("numerator"), "4").toInt();
		const int denominator = child.attribute(QStringLiteral("denominator"), "4").toInt();
		if (!tickOk || !bpmOk || tick < 0
			|| tick > std::numeric_limits<tick_t>::max())
		{
			continue;
		}
		loaded.push_back(sanitize({static_cast<tick_t>(tick), bpm,
			numerator, denominator}));
	}
	if (loaded.empty())
	{
		return false;
	}

	std::stable_sort(loaded.begin(), loaded.end(),
		[](const Segment& a, const Segment& b) { return a.tick < b.tick; });
	std::vector<Segment> deduplicated;
	deduplicated.reserve(loaded.size());
	for (const auto& segment : loaded)
	{
		if (!deduplicated.empty() && deduplicated.back().tick == segment.tick)
		{
			deduplicated.back() = segment;
		}
		else
		{
			deduplicated.push_back(segment);
		}
	}
	if (deduplicated.front().tick > 0)
	{
		const Segment base = m_segments.empty()
			? Segment{} : m_segments.front();
		deduplicated.insert(deduplicated.begin(), sanitize(base));
	}
	deduplicated.front().tick = 0;
	m_segments = std::move(deduplicated);
	return true;
}




} // namespace lmms
