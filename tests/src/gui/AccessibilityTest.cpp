/*
 * AccessibilityTest.cpp - accessible names of the custom controls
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

#include <QDir>
#include <QDialog>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QtTest>

#include "AccessibleNameSync.h"
#include "AutomatableSlider.h"
#include "ComboBox.h"
#include "Engine.h"
#include "KeyboardFocusTracker.h"
#include "LcdWidget.h"
#include "LedCheckBox.h"
#include "LmmsPalette.h"
#include "LmmsStyle.h"

using namespace lmms;
using namespace lmms::gui;

class AccessibilityTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		// The widgets below own journalling models and load theme artwork.
		QDir::setSearchPaths(QStringLiteral("resources"), {QDir::cleanPath(
			QCoreApplication::applicationDirPath() + QStringLiteral("/../../data/themes/default"))});
		Engine::init(true);

		m_style = new LmmsStyle;
		QApplication::setStyle(m_style);
		m_palette = new LmmsPalette(nullptr, m_style);
		QApplication::setPalette(m_palette->palette());
	}

	void cleanupTestCase()
	{
		Engine::destroy();
		QDir::setSearchPaths(QStringLiteral("resources"), {});
	}

	void sliderUsesItsName()
	{
		AutomatableSlider slider(nullptr, QStringLiteral("Volume"));
		QCOMPARE(slider.accessibleName(), QStringLiteral("Volume"));
	}

	void sliderFallsBackToTheModelName()
	{
		AutomatableSlider slider(nullptr);
		auto* model = new IntModel(0, 0, 100, nullptr, QStringLiteral("Panning"));
		slider.setModel(model);
		QCOMPARE(slider.accessibleName(), QStringLiteral("Panning"));
	}

	void comboBoxUsesItsName()
	{
		ComboBox combo(nullptr, QStringLiteral("Slice snap"));
		QCOMPARE(combo.accessibleName(), QStringLiteral("Slice snap"));
	}

	void lcdUsesItsLabel()
	{
		LcdWidget lcd(3, nullptr);
		lcd.setLabel(QStringLiteral("TEMPO"));
		QCOMPARE(lcd.accessibleName(), QStringLiteral("TEMPO"));
	}

	void tooltipBecomesTheAccessibleName()
	{
		// A tooltip set before the filter is installed must still reach the
		// accessible name once the widget is shown.
		QLabel label(QStringLiteral("Track"));
		label.setToolTip(QStringLiteral("Track settings"));

		AccessibleNameSync sync;
		qApp->installEventFilter(&sync);
		QEvent show(QEvent::Show);
		QApplication::sendEvent(&label, &show);
		qApp->removeEventFilter(&sync);

		QCOMPARE(label.accessibleName(), QStringLiteral("Track settings"));
	}

	void trackerMarksKeyboardFocusOnly()
	{
		QWidget widget;
		KeyboardFocusTracker tracker;
		qApp->installEventFilter(&tracker);

		QFocusEvent tab(QEvent::FocusIn, Qt::TabFocusReason);
		QApplication::sendEvent(&widget, &tab);
		QVERIFY(widget.property(KeyboardFocusTracker::propertyName).toBool());

		QFocusEvent mouse(QEvent::FocusIn, Qt::MouseFocusReason);
		QApplication::sendEvent(&widget, &mouse);
		QVERIFY(!widget.property(KeyboardFocusTracker::propertyName).toBool());

		QFocusEvent backtab(QEvent::FocusIn, Qt::BacktabFocusReason);
		QApplication::sendEvent(&widget, &backtab);
		QVERIFY(widget.property(KeyboardFocusTracker::propertyName).toBool());

		qApp->removeEventFilter(&tracker);
	}

	void stylesheetDistinguishesDefaultAndKeyboardFocus()
	{
		QFile file(QDir::searchPaths(QStringLiteral("resources")).first() + "/style.css");
		QVERIFY(file.open(QIODevice::ReadOnly));
		const QString previousStyleSheet = qApp->styleSheet();
		qApp->setStyleSheet(QString::fromUtf8(file.readAll()));
		KeyboardFocusTracker tracker;
		qApp->installEventFilter(&tracker);

		QDialog dialog;
		QVBoxLayout layout(&dialog);
		QPushButton button(QStringLiteral("Recover"));
		QSpinBox spin;
		spin.setRange(0, 200);
		spin.setValue(100);
		layout.addWidget(&button);
		layout.addWidget(&spin);
		button.setDefault(true);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		dialog.activateWindow();
		button.setFocus(Qt::OtherFocusReason);
		QApplication::processEvents();
		QCOMPARE(greenPixels(button.grab().toImage()), 0);

		QTest::keyClick(&button, Qt::Key_Tab);
		QTRY_VERIFY(spin.hasFocus());
		QVERIFY(spin.property(KeyboardFocusTracker::propertyName).toBool());
		QVERIFY2(greenPixels(spin.grab().toImage()) > 0, "keyboard focus must paint a green border");

		button.setFocus(Qt::OtherFocusReason);
		QTest::mouseClick(&spin, Qt::LeftButton, Qt::NoModifier, QPoint(10, spin.height() / 2));
		QTRY_VERIFY(spin.hasFocus());
		QVERIFY(!spin.property(KeyboardFocusTracker::propertyName).toBool());
		QCOMPARE(greenPixels(spin.grab().toImage()), 0);

		qApp->removeEventFilter(&tracker);
		qApp->setStyleSheet(previousStyleSheet);
	}

	void focusRingIsDrawnForKeyboardFocusOnly()
	{
		QPushButton button(QStringLiteral("OK"));
		button.resize(80, 28);
		button.show();
		QVERIFY(QTest::qWaitForWindowExposed(&button));
		button.activateWindow();
		button.setFocus();
		QTRY_VERIFY(button.hasFocus());

		button.setProperty(KeyboardFocusTracker::propertyName, false);
		QApplication::processEvents();
		// The ring fades out, so sample only after the animation has finished.
		QTest::qWait(200);
		const QImage plain = button.grab().toImage();

		button.setProperty(KeyboardFocusTracker::propertyName, true);
		QApplication::processEvents();
		const QImage focused = button.grab().toImage();

		QCOMPARE(greenPixels(plain), 0);
		QVERIFY2(greenPixels(focused) > 0, "the keyboard focus ring must be painted");
	}

	void customPaintedButtonShowsTheKeyboardRing()
	{
		QWidget host;
		auto* layout = new QVBoxLayout(&host);
		auto* led = new LedCheckBox(QStringLiteral("Discard MIDI connections"), &host,
			QString(), LedCheckBox::LedColor::Green, false);
		layout->addWidget(led);
		host.show();
		QVERIFY(QTest::qWaitForWindowExposed(&host));
		QApplication::setActiveWindow(&host);

		led->setProperty(KeyboardFocusTracker::propertyName, true);
		led->setFocus();
		QApplication::processEvents();
		QCOMPARE(QApplication::focusWidget(), led);
		const QImage focused = led->grab().toImage();
		QVERIFY2(greenPixels(focused) > 0, "a self-painted button must show the keyboard ring");

		led->setProperty(KeyboardFocusTracker::propertyName, false);
		QApplication::processEvents();
		// The ring fades out, so sample only after the animation has finished.
		QTest::qWait(200);
		const QImage plain = led->grab().toImage();
		QCOMPARE(greenPixels(plain), 0);
	}

	void explicitNameIsNotOverwritten()
	{
		QLabel label(QStringLiteral("Track"));
		label.setAccessibleName(QStringLiteral("TripleOscillator"));
		label.setToolTip(QStringLiteral("Track settings"));

		AccessibleNameSync sync;
		qApp->installEventFilter(&sync);
		QEvent show(QEvent::Show);
		QApplication::sendEvent(&label, &show);
		qApp->removeEventFilter(&sync);

		QCOMPARE(label.accessibleName(), QStringLiteral("TripleOscillator"));
	}

private:
	//! Number of pixels that look like the accent-coloured focus ring.
	static int greenPixels(const QImage& image)
	{
		int count = 0;
		for (int y = 0; y < image.height(); ++y)
		{
			for (int x = 0; x < image.width(); ++x)
			{
				const QColor pixel = image.pixelColor(x, y);
				// Ignore the semi-transparent tail of the fade-out animation;
				// only a fully painted ring counts as "drawn".
				if (pixel.alpha() < 200) { continue; }
				if (pixel.green() > 120 && pixel.green() > pixel.red() + 40
					&& pixel.green() > pixel.blue() + 40)
				{
					++count;
				}
			}
		}
		return count;
	}

	LmmsStyle* m_style = nullptr;
	LmmsPalette* m_palette = nullptr;
};

QTEST_MAIN(AccessibilityTest)
#include "AccessibilityTest.moc"
