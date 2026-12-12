#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QStyleOptionComboBox>
#include <QVBoxLayout>
#include <QtTest>

#include "DropDownInteraction.h"
#include "KeyboardFocusTracker.h"

class DropDownInteractionTest : public QObject
{
	Q_OBJECT

private slots:
	void mouseDismissalKeepsNormalBorderAndKeyboardFocusRemainsVisible()
	{
		const auto themeDir = QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("resources"), {themeDir});
		QFile style(themeDir + QStringLiteral("/style.css"));
		QVERIFY(style.open(QIODevice::ReadOnly));
		lmms::gui::DropDownInteraction dropdown;
		lmms::gui::KeyboardFocusTracker focusTracker;
		qApp->installEventFilter(&dropdown);
		qApp->installEventFilter(&focusTracker);
		QWidget host;
		host.setStyleSheet(QString::fromUtf8(style.readAll()));
		QVBoxLayout layout(&host);
		QPushButton previous(QStringLiteral("Previous"));
		QComboBox combo;
		QLabel outside(QStringLiteral("Outside"));
		combo.addItems({QStringLiteral("First"), QStringLiteral("Second")});
		layout.addWidget(&previous);
		layout.addWidget(&combo);
		layout.addWidget(&outside);
		host.resize(220, 140);
		host.show();
		QVERIFY(QTest::qWaitForWindowExposed(&host));
		host.activateWindow();
		previous.setFocus(Qt::OtherFocusReason);
		QCursor::setPos(host.mapToGlobal(QPoint(2, 2)));
		QTest::qWait(50);
		const auto normal = combo.grab().toImage();
		const auto borderPixel = [&combo](const QImage& image) {
			const qreal dpr = image.devicePixelRatio();
			return image.pixelColor(qRound(combo.width() * dpr / 2), 0);
		};

		QTest::mouseClick(&combo, Qt::LeftButton);
		QTRY_VERIFY(combo.view()->isVisible());
		// QTest sends synthetic clicks directly to widgets rather than through
		// the window system's popup grab, so close it as Qt does on an outside click.
		combo.hidePopup();
		QTest::mouseClick(&outside, Qt::LeftButton);
		QTRY_VERIFY(!combo.view()->isVisible());
		QCursor::setPos(host.mapToGlobal(QPoint(2, 2)));
		QTest::qWait(50);
		QCOMPARE(borderPixel(combo.grab().toImage()), borderPixel(normal));

		previous.setFocus(Qt::OtherFocusReason);
		if (QGuiApplication::platformName().startsWith(QStringLiteral("offscreen")))
		{
			// The offscreen plugin has no window activation, so Tab traversal
			// cannot move the focus widget. The Xvfb/xcb lane covers this.
			QSKIP("keyboard focus traversal needs a window system");
		}
		QTest::keyClick(&previous, Qt::Key_Tab);
		QTRY_VERIFY(combo.hasFocus());
		QVERIFY(combo.property("lmmsKeyboardFocus").toBool());
		QCOMPARE(borderPixel(combo.grab().toImage()), QColor("#0bd556"));
	}

	void defaultThemeStylesCombosOutsideSettings()
	{
		const auto themeDir = QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("resources"), {themeDir});
		QFile style(themeDir + QStringLiteral("/style.css"));
		QVERIFY(style.open(QIODevice::ReadOnly));
		lmms::gui::DropDownInteraction filter;
		qApp->installEventFilter(&filter);
		QComboBox combo;
		combo.addItems({QStringLiteral("Outside settings"), QStringLiteral("Second")});
		combo.setStyleSheet(QString::fromUtf8(style.readAll()));
		combo.resize(200, 32);
		combo.show();
		QVERIFY(QTest::qWaitForWindowExposed(&combo));
		QStyleOptionComboBox option;
		option.initFrom(&combo);
		const QRect textRect = combo.style()->subControlRect(QStyle::CC_ComboBox, &option,
			QStyle::SC_ComboBoxEditField, &combo);
		QVERIFY(textRect.height() >= combo.fontMetrics().height());
		QCOMPARE(combo.palette().color(QPalette::Button), QColor("#2b3035"));
		QVERIFY(!combo.style()->styleHint(QStyle::SH_ComboBox_Popup, &option, &combo));
		QTest::mouseClick(&combo, Qt::LeftButton);
		QTRY_VERIFY(combo.view()->isVisible());
		QTest::keyClick(combo.view(), Qt::Key_Down);
		QTRY_COMPARE(combo.view()->currentIndex().row(), 1);
		QCOMPARE(combo.currentIndex(), 0);
		const auto second = combo.view()->visualRect(combo.model()->index(1, 0)).center();
		QTest::mouseClick(combo.view()->viewport(), Qt::LeftButton, Qt::NoModifier, second);
		QTRY_COMPARE(combo.currentIndex(), 1);
	}

	void opensAndSelectsOnSeparateClicks()
	{
		lmms::gui::DropDownInteraction filter;
		qApp->installEventFilter(&filter);
		QComboBox combo;
		combo.addItems({"First", "Second", "Third"});
		combo.resize(180, 30);
		combo.show();
		QTest::mousePress(&combo, Qt::LeftButton);
		QVERIFY(!combo.view()->isVisible());
		QTest::mouseRelease(&combo, Qt::LeftButton);
		QTRY_VERIFY(combo.view()->isVisible());
		QCOMPARE(combo.currentIndex(), 0);
		const auto second = combo.view()->visualRect(combo.model()->index(1, 0)).center();
		QVERIFY(combo.view()->viewport()->rect().contains(second));
		QMouseEvent strayRelease(QEvent::MouseButtonRelease, QPointF(second),
			QPointF(combo.view()->viewport()->mapToGlobal(second)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
		QCoreApplication::sendEvent(combo.view()->viewport(), &strayRelease);
		QCOMPARE(combo.currentIndex(), 0);
		QTest::mouseClick(combo.view()->viewport(), Qt::LeftButton, Qt::NoModifier, second);
		QTRY_COMPARE(combo.currentIndex(), 1);
	}

	void wheelDoesNotChangeClosedCombo()
	{
		lmms::gui::DropDownInteraction filter;
		qApp->installEventFilter(&filter);
		QComboBox combo;
		combo.addItems({"First", "Second"});
		combo.show();
		combo.setFocus();
		QWheelEvent wheel(QPointF(10, 10), QPointF(10, 10), QPoint{}, QPoint(0, -120),
			Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
		QCoreApplication::sendEvent(&combo, &wheel);
		QVERIFY(!wheel.isAccepted());
		QCOMPARE(combo.currentIndex(), 0);
		QTest::keyClick(&combo, Qt::Key_Down);
		QCOMPARE(combo.currentIndex(), 1);
	}

	void instantMenuWaitsForRelease()
	{
		lmms::gui::DropDownInteraction filter;
		qApp->installEventFilter(&filter);
		QToolButton button;
		QMenu menu(&button);
		menu.addAction("First");
		button.setMenu(&menu);
		button.setPopupMode(QToolButton::InstantPopup);
		button.show();
		QSignalSpy opened(&menu, &QMenu::aboutToShow);
		connect(&menu, &QMenu::aboutToShow, &menu, [&menu] { QTimer::singleShot(0, &menu, &QMenu::hide); });
		QTest::mousePress(&button, Qt::LeftButton);
		QCOMPARE(opened.count(), 0);
		QTest::mouseRelease(&button, Qt::LeftButton);
		QTRY_COMPARE(opened.count(), 1);
	}

	void splitButtonKeepsItsPrimaryAction()
	{
		lmms::gui::DropDownInteraction filter;
		qApp->installEventFilter(&filter);
		QToolButton button;
		button.resize(120, 36);
		QMenu menu(&button);
		menu.addAction("First");
		button.setMenu(&menu);
		button.setPopupMode(QToolButton::MenuButtonPopup);
		button.show();
		QSignalSpy opened(&menu, &QMenu::aboutToShow);
		QSignalSpy clicked(&button, &QToolButton::clicked);
		connect(&menu, &QMenu::aboutToShow, &menu, [&menu] { QTimer::singleShot(0, &menu, &QMenu::hide); });
		QTest::mouseClick(&button, Qt::LeftButton, Qt::NoModifier, QPoint(10, 18));
		QCOMPARE(clicked.count(), 1);
		QCOMPARE(opened.count(), 0);
		const QPoint arrow(button.width() - 4, 18);
		QTest::mousePress(&button, Qt::LeftButton, Qt::NoModifier, arrow);
		QCOMPARE(opened.count(), 0);
		QTest::mouseRelease(&button, Qt::LeftButton, Qt::NoModifier, arrow);
		QTRY_COMPARE(opened.count(), 1);
		QCOMPARE(clicked.count(), 1);
	}
};

QTEST_MAIN(DropDownInteractionTest)
#include "DropDownInteractionTest.moc"
