/*
 * PluginTransportInfo.h - transport state handed to hosted plugins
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

#ifndef LMMS_PLUGIN_TRANSPORT_INFO_H
#define LMMS_PLUGIN_TRANSPORT_INFO_H

#include <QtGlobal>

namespace lmms
{

/**
 * Transport state shared with hosted plugins.
 *
 * Positions are in quarter notes so that every format can convert them to
 * its own unit; `barPositionQuarters` is the start of the bar enclosing
 * `projectTimeQuarters`.
 */
struct PluginTransportInfo
{
	double tempo = 120.0;
	int timeSigNumerator = 4;
	int timeSigDenominator = 4;
	double projectTimeQuarters = 0.0;
	//! Same position in audio frames, for formats that want samples
	qint64 projectTimeSamples = 0;
	//! Frames processed continuously since playback started, ignoring loops
	//! and seeks
	qint64 continuousTimeSamples = 0;
	//! Frame offset inside the current audio block where this state applies
	int sampleOffset = 0;
	double barPositionQuarters = 0.0;
	bool playing = false;
	bool cycleActive = false;
	double cycleStartQuarters = 0.0;
	double cycleEndQuarters = 0.0;
	//! True while the project is rendered offline
	bool offline = false;
};

} // namespace lmms

#endif // LMMS_PLUGIN_TRANSPORT_INFO_H
