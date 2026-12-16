/*
 * SampleThumbnailCacheTest.cpp - tests for the waveform thumbnail cache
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
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */

#include <QtTest>

#include <vector>

#include "SampleBuffer.h"
#include "SampleFrame.h"
#include "SampleThumbnailCache.h"

using namespace lmms;

class SampleThumbnailCacheTest : public QObject
{
	Q_OBJECT

private slots:
	void compressClampsTheLastWindow();
};

void SampleThumbnailCacheTest::compressClampsTheLastWindow()
{
	// 3321 = 830 * 4 + 1. The last ceil((out + 1) * factor) window rounds to
	// 3322, one element past the end of the 3321-peak thumbnail.
	constexpr f_cnt_t frameCount = 3321;
	std::vector<SampleFrame> frames(frameCount);
	for (f_cnt_t i = 0; i < frameCount; ++i)
	{
		const auto value = static_cast<sample_t>(i % 100);
		frames[i].setLeft(value);
		frames[i].setRight(value);
	}

	const SampleBuffer buffer(frames, 44100);
	const SampleThumbnailCache cache(buffer);
	const auto* thumbnail = cache.nearestThumbnailForWidth(830);
	QVERIFY(thumbnail != nullptr);
	QCOMPARE(thumbnail->size(), f_cnt_t{830});

	// The final window covers frames 3316..3320, i.e. values 16..20.
	const auto& last = (*thumbnail)[829];
	QCOMPARE(last.min, 16.0f);
	QCOMPARE(last.max, 20.0f);
}

QTEST_GUILESS_MAIN(SampleThumbnailCacheTest)
#include "SampleThumbnailCacheTest.moc"
