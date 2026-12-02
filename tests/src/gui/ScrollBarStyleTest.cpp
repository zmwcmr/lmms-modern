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
#include <QStyleOptionButton>
#include <QtTest>

#include "LmmsPalette.h"
#include "LmmsStyle.h"
#include "ControlHover.h"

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

	void checkboxAndRadioHoverKeepsTheirState()
	{
		const auto render = [this](QStyle::PrimitiveElement element, QStyle::State state) {
			QImage image(20, 20, QImage::Format_ARGB32_Premultiplied);
			image.fill(Qt::transparent);
			QPainter painter(&image);
			QStyleOptionButton option;
			option.rect = image.rect();
			option.state = state;
			m_style->drawPrimitive(element, &option, &painter);
			return image;
		};
		for (auto element : {QStyle::PE_IndicatorCheckBox, QStyle::PE_IndicatorRadioButton})
		{
			for (auto state : {QStyle::State_Off, QStyle::State_On, QStyle::State_NoChange})
			{
				const auto enabled = QStyle::State_Enabled | state;
				const auto normal = render(element, enabled);
				const auto hovered = render(element, enabled | QStyle::State_MouseOver);
				QVERIFY(normal != hovered);
				const QRect core(3, 3, 14, 14);
				for (int y = 0; y < normal.height(); ++y)
				{
					for (int x = 0; x < normal.width(); ++x)
					{
						if (!core.contains(x, y)) { QCOMPARE(hovered.pixel(x, y), normal.pixel(x, y)); }
					}
				}
				QCOMPARE(render(element, state), render(element, state | QStyle::State_MouseOver));
				QCOMPARE(render(element, enabled | QStyle::State_Sunken),
					render(element, enabled | QStyle::State_Sunken | QStyle::State_MouseOver));
			}
		}
	}

	void sharedHoverOverlayUsesFifteenPercentWhite()
	{
		QImage image(24, 24, QImage::Format_ARGB32_Premultiplied);
		image.fill(QColor(32, 40, 48));
		QPainter painter(&image);
		drawControlHover(painter, image.rect(), 3);
		painter.end();
		const auto blend = [](int base) { return qRound((base * 217.0 + 255 * 38.0) / 255.0); };
		QCOMPARE(image.pixelColor(12, 12), QColor(blend(32), blend(40), blend(48)));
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
