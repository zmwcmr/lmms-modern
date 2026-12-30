/*
 * TempoMap.h - piecewise tempo and time signature mapping along the song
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

#ifndef LMMS_TEMPO_MAP_H
#define LMMS_TEMPO_MAP_H

#include <QDomDocument>
#include <QDomElement>

#include <vector>

#include "LmmsTypes.h"
#include "TimePos.h"

namespace lmms
{

/*! A sorted set of tempo and time-signature segments.
 *
 *  Every map has a segment at tick 0. Other segments take effect at their
 *  tick and continue until the next segment. Tempo and meter are stored as
 *  separate updates so callers can change one without disturbing the other.
 */
class TempoMap
{
public:
	struct Segment
	{
		tick_t tick = 0;
		double bpm = 140.0;
		int numerator = 4;
		int denominator = 4;
	};

	TempoMap();

	void reset(double bpm = 140.0, int numerator = 4, int denominator = 4);
	void setBase(double bpm, int numerator, int denominator);

	//! Set all fields of the segment starting at tick (inserting if needed).
	void setSegment(tick_t tick, double bpm, int numerator, int denominator);

	//! Change only tempo (or meter) effective from tick onward.
	void setTempo(tick_t tick, double bpm);
	void setTimeSignature(tick_t tick, int numerator, int denominator);

	//! Remove a non-base segment; true only when a segment was removed.
	bool removeSegment(tick_t tick);

	const std::vector<Segment>& segments() const { return m_segments; }
	const Segment& segmentAt(tick_t tick) const;
	double tempoAt(tick_t tick) const;
	TimeSig timeSignatureAt(tick_t tick) const;
	tick_t ticksPerBarAt(tick_t tick) const;

	//! Frames per tick at tick using the active tempo.
	double framesPerTickAt(tick_t tick, sample_rate_t sampleRate) const;

	//! Frames elapsed from tick 0 to tick; includes all earlier segments.
	double framesAtTick(tick_t tick, sample_rate_t sampleRate) const;

	double secondsAtTick(tick_t tick, sample_rate_t sampleRate) const;

	//! Inverse of framesAtTick(); returns a fractional tick position.
	double tickAtFrames(double frames, sample_rate_t sampleRate) const;

	//! Quarter-note position of the start of the current bar at tick.
	double barPositionQuartersAt(tick_t tick) const;

	//! Add a <tempomap> child to parent. Always writes all segments.
	void save(QDomDocument& document, QDomElement& parent) const;

	//! Parse a <tempomap> element. Returns false when the element is invalid.
	bool load(const QDomElement& element);

private:
	static Segment sanitize(Segment segment);
	static double framesPerTick(double bpm, sample_rate_t sampleRate);
	static tick_t barTicks(const Segment& segment);

	std::vector<Segment> m_segments;
};

} // namespace lmms

#endif // LMMS_TEMPO_MAP_H
