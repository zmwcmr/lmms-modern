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

#include "Engine.h"
#include "Song.h"

namespace lmms
{

PluginTransportInfo currentTransportInfo()
{
	Song* const song = Engine::getSong();
	if (song == nullptr)
	{
		return {};
	}
	return song->blockTransportInfo();
}




bool sameTransport(const PluginTransportInfo& a, const PluginTransportInfo& b)
{
	return a.tempo == b.tempo
		&& a.timeSigNumerator == b.timeSigNumerator
		&& a.timeSigDenominator == b.timeSigDenominator
		&& a.projectTimeQuarters == b.projectTimeQuarters
		&& a.projectTimeSamples == b.projectTimeSamples
		&& a.continuousTimeSamples == b.continuousTimeSamples
		&& a.sampleOffset == b.sampleOffset
		&& a.barPositionQuarters == b.barPositionQuarters
		&& a.playing == b.playing
		&& a.cycleActive == b.cycleActive
		&& a.cycleStartQuarters == b.cycleStartQuarters
		&& a.cycleEndQuarters == b.cycleEndQuarters
		&& a.offline == b.offline;
}

} // namespace lmms
