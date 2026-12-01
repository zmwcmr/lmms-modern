/*
 * ScrollBarStyleTest.cpp - scroll bars painted by LmmsStyle
 *
 * Copyright (c) 2026 LMMS Developers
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

#include <cstdio>

#include <QDir>
#include <QScrollBar>
#include <QtTest>

#include "LmmsPalette.h"
#include "LmmsStyle.h"

using namespace lmms::gui;

class ScrollBarStyleTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		const auto themeDir = QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("resources"), {themeDir});

		m_style = new LmmsStyle;
		QApplication::setStyle(m_style);
		m_palette = new LmmsPalette(nullptr, m_style);
		QApplication::setPalette(m_palette->palette());
	}

	void cleanupTestCase()
	{
		QDir::setSearchPaths(QStringLiteral("resources"), {});
	}

	void reportsTheThemeMetrics()
	{
		QCOMPARE(QApplication::style()->pixelMetric(QStyle::PM_ScrollBarExtent), 12);
		QCOMPARE(QApplication::style()->pixelMetric(QStyle::PM_ScrollBarSliderMin), 24);
	}

	void paintsHandleAndArrows()
	{
		const QColor groove = QApplication::palette().color(QPalette::Window);
		const QColor handle = themeColor("_lmms_scrollHandle");
		QVERIFY(groove.isValid());
		QVERIFY(handle.isValid());

		QScrollBar bar(Qt::Vertical);
		bar.setRange(0, 100);
		bar.setValue(30);
		bar.resize(12, 120);
		bar.show();
		QApplication::processEvents();

		const QImage image = bar.grab().toImage();
		const qreal dpr = image.devicePixelRatio();
		const int centreX = image.width() / 2;

		// Count painted rows in the groove between the two button cells: the
		// rounded corners blend, so compare against the groove instead of the
		// exact handle colour.
		const int buttonCell = qRound(12 * dpr);
		int handleRows = 0;
		for (int y = buttonCell; y < image.height() - buttonCell; ++y)
		{
			if (image.pixelColor(centreX, y) != groove) { ++handleRows; }
		}
		QVERIFY2(handleRows >= qRound(24 * dpr), "the handle must be at least the minimum length");

		bool arrowPainted = false;
		for (int y = 0; y < qRound(12 * dpr) && !arrowPainted; ++y)
		{
			for (int x = 0; x < image.width(); ++x)
			{
				const QColor pixel = image.pixelColor(x, y);
				if (pixel != groove && pixel != handle) { arrowPainted = true; break; }
			}
		}
		QVERIFY2(arrowPainted, "the top button must contain an arrow");
	}

	void drawsNoHandleWithoutARange()
	{
		const QColor handle = themeColor("_lmms_scrollHandle");

		QScrollBar bar(Qt::Vertical);
		bar.setRange(0, 0);
		bar.resize(12, 120);
		bar.show();
		QApplication::processEvents();

		const QImage image = bar.grab().toImage();
		for (int y = 0; y < image.height(); ++y)
		{
			QVERIFY2(image.pixelColor(image.width() / 2, y) != handle,
				"a scroll bar without a range must not draw a handle");
		}
	}

private:
	static QColor themeColor(const char* key)
	{
		return qApp->property(key).value<QColor>();
	}

	LmmsStyle* m_style = nullptr;
	LmmsPalette* m_palette = nullptr;
};

QTEST_MAIN(ScrollBarStyleTest)
#include "ScrollBarStyleTest.moc"
