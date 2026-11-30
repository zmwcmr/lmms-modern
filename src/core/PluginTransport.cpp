/*
 * PluginTransport.cpp - transport state of the current song position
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

#include "PluginTransport.h"

#include <cmath>

#include "Engine.h"
#include "Song.h"
#include "TimePos.h"

namespace lmms
{

PluginTransportInfo currentTransportInfo()
{
	PluginTransportInfo info;

	Song* const song = Engine::getSong();
	if (song == nullptr)
	{
		return info;
	}

	info.tempo = song->getTempo();
	// Song::isPlaying() is false while exporting; plugins still need to know
	// that the transport is running during an offline render.
	info.playing = song->isPlaying() || song->isExporting();
	info.offline = song->isExporting();

	const TimeSig sig(song->getTimeSigModel());
	info.timeSigNumerator = sig.numerator();
	info.timeSigDenominator = sig.denominator();

	// TimePos measures in 4 * 48 ticks per quarter note; the bar length
	// follows the current time signature.
	constexpr double ticksPerQuarter = DefaultTicksPerBar / 4.0;
	const TimePos& pos = song->getPlayPos(song->playMode());
	info.projectTimeQuarters = pos.getTicks() / ticksPerQuarter;
	info.projectTimeSamples = static_cast<qint64>(
		std::llround(pos.getTicks() * Engine::framesPerTick()));
	info.barPositionQuarters =
		pos.getBar() * TimePos::ticksPerBar(sig) / ticksPerQuarter;

	return info;
}




bool sameTransport(const PluginTransportInfo& a, const PluginTransportInfo& b)
{
	return a.tempo == b.tempo
		&& a.timeSigNumerator == b.timeSigNumerator
		&& a.timeSigDenominator == b.timeSigDenominator
		&& a.projectTimeQuarters == b.projectTimeQuarters
		&& a.projectTimeSamples == b.projectTimeSamples
		&& a.barPositionQuarters == b.barPositionQuarters
		&& a.playing == b.playing
		&& a.cycleActive == b.cycleActive
		&& a.cycleStartQuarters == b.cycleStartQuarters
		&& a.cycleEndQuarters == b.cycleEndQuarters
		&& a.offline == b.offline;
}

} // namespace lmms
