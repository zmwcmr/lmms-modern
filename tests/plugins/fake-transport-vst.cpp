/*
 * fake-transport-vst.cpp - minimal VST2 instrument that reports host timing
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

#include <aeffectx.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace
{

audioMasterCallback g_host = nullptr;
AEffect g_effect{};

constexpr intptr_t kTimeMask = kVstPpqPosValid | kVstTempoValid
	| kVstBarsValid | kVstCyclePosValid | kVstTimeSigValid
	| kVstTransportPlaying | kVstTransportCycleActive;

void processReplacing(AEffect*, float** /*inputs*/, float** outputs, int32_t frames)
{
	if (outputs == nullptr)
	{
		return;
	}
	for (int ch = 0; ch < 2; ++ch)
	{
		if (outputs[ch] != nullptr)
		{
			std::memset(outputs[ch], 0, sizeof(float) * frames);
		}
	}

	const VstTimeInfo* time = nullptr;
	intptr_t level = 0;
	if (g_host != nullptr)
	{
		time = reinterpret_cast<const VstTimeInfo*>(g_host(&g_effect,
			audioMasterGetTime, 0, kTimeMask, nullptr, 0.0f));
		level = g_host(&g_effect, audioMasterGetCurrentProcessLevel, 0, 0,
			nullptr, 0.0f);
	}
	if (outputs[0] == nullptr || frames < 13)
	{
		return;
	}
	float* out = outputs[0];
	if (time != nullptr)
	{
		out[0] = static_cast<float>(time->samplePos);
		out[1] = static_cast<float>(time->ppqPos);
		out[2] = static_cast<float>(time->tempo);
		out[3] = static_cast<float>(time->timeSigNumerator);
		out[4] = static_cast<float>(time->timeSigDenominator);
		out[5] = static_cast<float>(time->flags);
		out[6] = static_cast<float>(time->cycleStartPos);
		out[7] = static_cast<float>(time->cycleEndPos);
		out[8] = static_cast<float>(time->barStartPos);
		out[9] = static_cast<float>(time->sampleRate);
	}
	out[10] = static_cast<float>(level);
	out[12] = 4242.0f;
}

intptr_t VST_CALL_CONV dispatcher(AEffect*, int32_t opcode, int32_t,
	intptr_t, void*, float)
{
	switch (opcode)
	{
	case effOpen:
	case effSetSampleRate:
	case effSetBlockSize:
	case effMainsChanged:
	case effEditClose:
		return 0;
	case effGetVstVersion:
		return 2400;
	default:
		return 0;
	}
}

} // namespace

extern "C" __attribute__((visibility("default")))
AEffect* VSTPluginMain(audioMasterCallback host)
{
	g_host = host;
	std::memset(&g_effect, 0, sizeof(g_effect));
	g_effect.magic = kEffectMagic;
	g_effect.dispatcher = dispatcher;
	g_effect.processReplacing = processReplacing;
	g_effect.numPrograms = 0;
	g_effect.numParams = 0;
	g_effect.numInputs = 0;
	g_effect.numOutputs = 2;
	g_effect.flags = effFlagsCanReplacing | effFlagsIsSynth;
	g_effect.uniqueID = 0x54524E53; // 'TRNS'
	return &g_effect;
}
