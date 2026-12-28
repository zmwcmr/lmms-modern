/*
 * DelayLineTest.cpp - tests for the mixer delay line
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

#include <QtTest>

#include "AudioBuffer.h"
#include "DelayLine.h"

using namespace lmms;

class DelayLineTest : public QObject
{
	Q_OBJECT

private slots:
	void delayImpulse()
	{
		AudioBuffer buffer{512, 2};
		auto view = buffer.groupBuffers(0);
		view.sample(0, 0) = 1.0f;
		view.sample(1, 0) = 1.0f;

		DelayLine line;
		line.setDelayFrames(128);
		line.process(view, 512);

		for (f_cnt_t frame = 0; frame < 128; ++frame)
		{
			QCOMPARE(view.sample(0, frame), 0.0f);
			QCOMPARE(view.sample(1, frame), 0.0f);
		}
		QCOMPARE(view.sample(0, 128), 1.0f);
		QCOMPARE(view.sample(1, 128), 1.0f);
		for (f_cnt_t frame = 129; frame < 512; ++frame)
		{
			QCOMPARE(view.sample(0, frame), 0.0f);
		}
	}

	void delayAcrossBlocks_data()
	{
		QTest::addColumn<int>("delay");
		for (int delay : {0, 1, 127, 128, 255, 256, 257, 511, 512, 8191, 8192})
		{
			QTest::newRow(qPrintable(QString::number(delay))) << delay;
		}
	}

	void delayAcrossBlocks()
	{
		QFETCH(int, delay);
		constexpr f_cnt_t block = 256;
		const auto expected = std::min<f_cnt_t>(delay, DelayLine::maxFrames - 1);
		AudioBuffer buffer{block, 2};
		auto view = buffer.groupBuffers(0);
		DelayLine line;
		line.setDelayFrames(delay);
		QCOMPARE(line.delayFrames(), expected);

		// Opposite ramps identify the original frame and channel across two ring wraps.
		for (f_cnt_t start = 0; start <= 2 * DelayLine::maxFrames; start += block)
		{
			for (f_cnt_t i = 0; i < block; ++i)
			{
				const float value = static_cast<float>(start + i + 1);
				view.sample(0, i) = value;
				view.sample(1, i) = -value;
			}
			line.process(view, block);
			for (f_cnt_t i = 0; i < block; ++i)
			{
				const float value = start + i < expected ? 0.0f : static_cast<float>(start + i - expected + 1);
				QCOMPARE(view.sample(0, i), value);
				QCOMPARE(view.sample(1, i), -value);
			}
		}
	}

	void zeroDelayIsPassthrough()
	{
		AudioBuffer buffer{64, 2};
		auto view = buffer.groupBuffers(0);
		for (f_cnt_t frame = 0; frame < 64; ++frame)
		{
			view.sample(0, frame) = static_cast<float>(frame);
			view.sample(1, frame) = static_cast<float>(frame);
		}

		DelayLine line;
		line.setDelayFrames(0);
		line.process(view, 64);

		for (f_cnt_t frame = 0; frame < 64; ++frame)
		{
			QCOMPARE(view.sample(0, frame), static_cast<float>(frame));
		}
	}
};

QTEST_GUILESS_MAIN(DelayLineTest)
#include "DelayLineTest.moc"
