/*
 * AutomatableSliderTest.cpp - wheel and middle-click behaviour of sliders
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

#include <QMouseEvent>
#include <QWheelEvent>
#include <QtTest>

#include "AutomatableSlider.h"
#include "Engine.h"

using namespace lmms::gui;
using lmms::IntModel;

namespace
{

void scroll(AutomatableSlider& slider, int steps, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
	const QPoint angle = steps > 0 ? QPoint(0, 120) : QPoint(0, -120);
	for (int i = 0; i < qAbs(steps); ++i)
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QWheelEvent event(QPointF(5, 5), QPointF(5, 5), QPoint(), angle,
			Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
#else
		QWheelEvent event(QPointF(5, 5), QPointF(5, 5), QPoint(), angle,
			Qt::NoButton, modifiers, Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized);
#endif
		QApplication::sendEvent(&slider, &event);
	}
}

void middleClick(AutomatableSlider& slider)
{
	QMouseEvent press(QEvent::MouseButtonPress, QPointF(5, 5), Qt::MiddleButton,
		Qt::MiddleButton, Qt::NoModifier);
	QApplication::sendEvent(&slider, &press);
	QMouseEvent release(QEvent::MouseButtonRelease, QPointF(5, 5), Qt::MiddleButton,
		Qt::NoButton, Qt::NoModifier);
	QApplication::sendEvent(&slider, &release);
}

} // namespace

class AutomatableSliderTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		// Models are journalling objects and need the project journal.
		lmms::Engine::init(true);
	}

	void cleanupTestCase()
	{
		lmms::Engine::destroy();
	}

	void wheelCoversTheRangeInHundredSteps()
	{
		AutomatableSlider slider(nullptr);
		auto* model = new IntModel(0, 0, 100, nullptr, QStringLiteral("test"));
		slider.setModel(model);

		scroll(slider, 1);
		QCOMPARE(model->value(), 1);

		scroll(slider, -1);
		QCOMPARE(model->value(), 0);
	}

	void shiftScrollsCoarse()
	{
		AutomatableSlider slider(nullptr);
		auto* model = new IntModel(0, 0, 100, nullptr, QStringLiteral("test"));
		slider.setModel(model);

		scroll(slider, 1, Qt::ShiftModifier);
		QCOMPARE(model->value(), 10);
	}

	void controlScrollsFine()
	{
		AutomatableSlider slider(nullptr);
		auto* model = new IntModel(0, 0, 1000, nullptr, QStringLiteral("test"));
		slider.setModel(model);

		scroll(slider, 1);
		QCOMPARE(model->value(), 10);

		model->setValue(0);
		scroll(slider, 1, Qt::ControlModifier);
		QCOMPARE(model->value(), 1);
	}

	void middleClickResetsToInitValue()
	{
		AutomatableSlider slider(nullptr);
		auto* model = new IntModel(0, 0, 100, nullptr, QStringLiteral("test"));
		model->setInitValue(42.f);
		slider.setModel(model);

		model->setValue(80);
		middleClick(slider);
		QCOMPARE(model->value(), 42);
	}
};

QTEST_MAIN(AutomatableSliderTest)
#include "AutomatableSliderTest.moc"
