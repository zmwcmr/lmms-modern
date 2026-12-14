/*
 * TestAudioBlock.h - small stereo block shared by the hosted plugin tests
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

#ifndef LMMS_TEST_AUDIO_BLOCK_H
#define LMMS_TEST_AUDIO_BLOCK_H

#include <array>

#include "PluginHost.h"

namespace lmms::test
{

//! Two-channel input/output block with stable channel pointers.
struct StereoAudioBlock
{
	static constexpr int frames = 64;
	std::array<float, frames> inputLeft {};
	std::array<float, frames> inputRight {};
	std::array<float, frames> outputLeft {};
	std::array<float, frames> outputRight {};
	float* inputs[2];
	float* outputs[2];

	StereoAudioBlock() :
		inputs {inputLeft.data(), inputRight.data()},
		outputs {outputLeft.data(), outputRight.data()}
	{
		inputLeft.fill(1.0f);
		inputRight.fill(0.5f);
	}

	PluginProcessBlock block()
	{
		return PluginProcessBlock::singleBus(inputs, 2, outputs, 2, frames);
	}
};

} // namespace lmms::test

#endif // LMMS_TEST_AUDIO_BLOCK_H
