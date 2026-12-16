/*
 * ProjectRendererTest.cpp - export tail accounting tests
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

#include "ProjectRenderer.h"

using namespace lmms;

class ProjectRendererTest : public QObject
{
	Q_OBJECT

private slots:
	void tailCounterClampsAtZero()
	{
		QCOMPARE(ProjectRenderer::remainingTailFrames(1000, 256),
			std::int64_t(744));
		QCOMPARE(ProjectRenderer::remainingTailFrames(256, 256),
			std::int64_t(0));
		QCOMPARE(ProjectRenderer::remainingTailFrames(100, 256),
			std::int64_t(0));
		QCOMPARE(ProjectRenderer::remainingTailFrames(0, 256),
			std::int64_t(0));
	}

	void tailCounterNeverWraps()
	{
		// Regression: f_cnt_t is unsigned, so "remaining -= period" used to
		// wrap when the last period was larger than the remaining tail and
		// the export loop never terminated on a non-silent tail.
		std::int64_t remaining = 441000;
		while (remaining > 0)
		{
			remaining = ProjectRenderer::remainingTailFrames(remaining, 256);
			QVERIFY(remaining >= 0);
		}
		QCOMPARE(remaining, std::int64_t(0));
	}
};

QTEST_GUILESS_MAIN(ProjectRendererTest)
#include "ProjectRendererTest.moc"
