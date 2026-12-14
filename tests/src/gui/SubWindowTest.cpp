#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <QMdiArea>
#include <QProxyStyle>
#include <QScopeGuard>
#include <QScrollBar>
#include <QVariantAnimation>
#include <QtTest>

#include "ConfigManager.h"
#include "Engine.h"
#include "LmmsStyle.h"
#include "RoundedCorners.h"
#include "SubWindow.h"

class SubWindowTestStyle : public QProxyStyle
{
public:
	explicit SubWindowTestStyle(int duration) : m_duration(duration) {}

	int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
		QStyleHintReturn* result) const override
	{
		return hint == SH_Widget_Animation_Duration
			? m_duration : QProxyStyle::styleHint(hint, option, widget, result);
	}

private:
	int m_duration;
};

class SubWindowTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		lmms::Engine::init(true);
		QApplication::setStyle(new SubWindowTestStyle(100));
		lmms::ConfigManager::inst()->setValue("ui", "animations", "1");
	}

	void cleanupTestCase() { lmms::Engine::destroy(); }

	void blendsWorkspaceAndOverlappingWindowCorners()
	{
		QWidget root;
		root.resize(260, 180);
		root.setObjectName("root");
		root.setStyleSheet("#root { background: red; } #workspace { background: blue; }"
			"#lower { background: yellow; } #upper { background: #00ff00; }");
		QWidget workspace(&root);
		workspace.setObjectName("workspace");
		workspace.setGeometry(16, 16, 220, 140);
		QWidget lower(&workspace);
		lower.setObjectName("lower");
		lower.setGeometry(32, 16, 90, 100);
		QWidget upper(&workspace);
		upper.setObjectName("upper");
		upper.setGeometry(48, 32, 90, 100);
		lmms::gui::setRoundedCorners(workspace, 8, QRect(0, 0, 208, 140));
		lmms::gui::setRoundedCorners(upper, 8);
		root.show();
		QCoreApplication::processEvents();

		const auto image = root.grab().toImage();
		const auto scale = image.devicePixelRatio();
		const auto hasBlend = [&](const QRect& logicalRect, auto predicate) {
			const QRect pixels = QRectF(QPointF(logicalRect.topLeft()) * scale,
				QSizeF(logicalRect.size()) * scale).toAlignedRect();
			for (int y = pixels.top(); y <= pixels.bottom(); ++y)
			{
				for (int x = pixels.left(); x <= pixels.right(); ++x)
				{
					if (predicate(image.pixelColor(x, y))) { return true; }
				}
			}
			return false;
		};
		const auto redAndBlue = [](const QColor& color) { return color.red() > 0 && color.blue() > 0; };
		QVERIFY(hasBlend(QRect(16, 16, 8, 8), redAndBlue));
		QVERIFY(hasBlend(QRect(216, 16, 8, 8), redAndBlue));
		QVERIFY(hasBlend(QRect(64, 48, 8, 8), [](const QColor& color) {
			return color.green() == 255 && color.red() > 0 && color.red() < 255;
		}));
	}

	void fillsInteriorCornersWithTheSurfaceColour()
	{
		QWidget root;
		root.resize(120, 120);
		root.setObjectName("root");
		root.setStyleSheet("#root { background: red; } #inner { background: #00ff00; }");
		QWidget inner(&root);
		inner.setObjectName("inner");
		inner.setGeometry(16, 16, 88, 88);
		const QColor surface("#123456");
		lmms::gui::setRoundedCorners(inner, 8, {}, surface);
		root.show();
		QCoreApplication::processEvents();

		const auto image = root.grab().toImage();
		const auto scale = image.devicePixelRatio();
		const auto pixels = QRectF(QPointF(16, 16) * scale,
			QSizeF(88, 88) * scale).toAlignedRect();
		// The first pixel of the inner widget sits outside the rounded outline.
		// It must carry the surface colour instead of the red root showing
		// through a transparent corner.
		QCOMPARE(image.pixelColor(pixels.topLeft()).name(), surface.name());
	}

	void animatesActivation()
	{
		QMdiArea area;
		auto* window = new lmms::gui::SubWindow(&area);
		window->setWidget(new QWidget);
		area.addSubWindow(window);
		window->show();
		area.show();
		QCoreApplication::processEvents();

		area.setActiveSubWindow(window);
		QCoreApplication::processEvents();
		auto* animation = window->findChild<QVariantAnimation*>();
		QVERIFY(animation);
		QCOMPARE(animation->state(), QAbstractAnimation::Running);
		QTRY_VERIFY(!window->findChild<QVariantAnimation*>());
	}

	void neonActivationReachesFullBrightnessBeforeFading()
	{
		constexpr auto marker = "_lmms_activeTitleMarkerColor";
		const auto original = qApp->property(marker);
		const auto restoreMarker = qScopeGuard([&] { qApp->setProperty(marker, original); });
		qApp->setProperty(marker, QColor("#18ed72"));

		QMdiArea area;
		auto* window = new lmms::gui::SubWindow(&area);
		window->setWidget(new QWidget);
		area.addSubWindow(window);
		window->show();
		area.show();
		QCoreApplication::processEvents();

		area.setActiveSubWindow(window);
		auto* attack = window->findChild<QVariantAnimation*>();
		QVERIFY(attack);
		QCOMPARE(attack->duration(), 140);
		attack->setCurrentTime(20);

		area.setActiveSubWindow(nullptr);
		QCOMPARE(attack->state(), QAbstractAnimation::Running);
		attack->setCurrentTime(140);
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

		auto* fade = window->findChild<QVariantAnimation*>();
		QVERIFY(fade);
		QCOMPARE(fade->duration(), 500);
		fade->setCurrentTime(40);
		QCOMPARE(fade->currentValue().toDouble(), 1.0);
		fade->setCurrentTime(100);
		QVERIFY(fade->currentValue().toDouble() < 1.0);
	}

	void reservesTitleSpaceAtLargeFontSize()
	{
		const auto originalFont = QApplication::font();
		auto largeFont = originalFont;
		largeFont.setPointSize(18);
		QApplication::setFont(largeFont);
		QApplication::setStyle(new lmms::gui::LmmsStyle);

		QMdiArea area;
		auto* window = new lmms::gui::SubWindow(&area);
		auto* content = new QWidget;
		content->setWindowTitle("Song Editor");
		window->setWidget(content);
		area.addSubWindow(window);
		area.show();
		window->show();
		QCoreApplication::processEvents();

		const auto* title = window->findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly);
		const int titleBottom = title ? title->geometry().bottom() : -1;
		const int contentTop = content->y();
		const int titleBarHeight = window->titleBarHeight();

		qApp->setStyleSheet({});
		QApplication::setStyle(new SubWindowTestStyle(100));
		QApplication::setFont(originalFont);

		QVERIFY(titleBarHeight > 24);
		QVERIFY(titleBottom >= 0);
		QVERIFY(titleBottom < contentTop);
		QVERIFY(contentTop >= titleBarHeight);
	}

	void titleButtonsActOnFirstPress()
	{
		QMdiArea area;
		area.resize(800, 600);

		auto makeWindow = [&area](const QString& title, int x) {
			auto* window = new lmms::gui::SubWindow(&area);
			auto* content = new QWidget;
			content->setWindowTitle(title);
			window->setWidget(content);
			area.addSubWindow(window);
			window->setGeometry(x, 20, 300, 200);
			window->show();
			return window;
		};

		area.show();
		auto* first = makeWindow("A", 10);
		auto* second = makeWindow("B", 400);
		QCoreApplication::processEvents();
		area.setActiveSubWindow(first);
		QCoreApplication::processEvents();
		QCOMPARE(area.activeSubWindow(), first);

		QPushButton* maximize = nullptr;
		for (auto* candidate : second->findChildren<QPushButton*>())
		{
			if (candidate->toolTip() == "Maximize") { maximize = candidate; }
		}
		QVERIFY(maximize);

		// Only press: in the real application the release never reaches the
		// title button because the press activates the sub-window and clears
		// Qt's mouse grab.
		QTest::mousePress(maximize, Qt::LeftButton);
		QCoreApplication::processEvents();

		QVERIFY(second->isWorkspaceMaximized());
		QCOMPARE(area.activeSubWindow(), second);
	}

	void convertsQtMaximizeToWorkspaceMaximize()
	{
		QMdiArea area;
		area.resize(800, 600);
		auto* window = new lmms::gui::SubWindow(&area);
		window->setWidget(new QWidget);
		area.addSubWindow(window);
		window->setGeometry(10, 10, 300, 200);
		area.show();
		window->show();
		QCoreApplication::processEvents();

		// Anybody (a window manager, a project file, Qt's own event filter on a
		// detached child) may ask for Qt's MDI maximize. It must never stick,
		// because it moves the system icon and buttons into the menu bar.
		window->showMaximized();
		QTRY_VERIFY(!window->isMaximized());
		QVERIFY(window->isWorkspaceMaximized());
		QCOMPARE(window->geometry(), area.viewport()->rect());

		// Restoring still returns to the geometry the window had before.
		window->setWorkspaceMaximized(false);
		QCOMPARE(window->size(), QSize(300, 200));
	}

	void keepsWorkspaceMaximizeAfterDetachAndClose()
	{
		QMdiArea area;
		area.resize(800, 600);
		auto* window = new lmms::gui::SubWindow(&area);
		auto* content = new QWidget;
		content->setWindowTitle("Song Editor");
		window->setWidget(content);
		area.addSubWindow(window);
		window->setGeometry(10, 10, 300, 200);
		area.show();
		window->show();
		QCoreApplication::processEvents();

		window->setWorkspaceMaximized(true);
		QTRY_VERIFY(window->isWorkspaceMaximized());

		window->detach();
		QVERIFY(content->isWindow());

		// Closing a detached window attaches it again (default detach behaviour).
		content->close();
		QTRY_VERIFY(!window->isDetached());
		QVERIFY(!window->isMaximized());
		QVERIFY(window->isWorkspaceMaximized());
		QCOMPARE(window->geometry(), area.viewport()->rect());

		// The geometry from before the maximize is still the restore target.
		window->setWorkspaceMaximized(false);
		QCOMPARE(window->size(), QSize(300, 200));
	}

	void hidesScrollBarsWhileWorkspaceMaximized()
	{
		QMdiArea area;
		area.resize(800, 600);
		area.setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		area.setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

		auto makeWindow = [&area](int x, int y) {
			auto* window = new lmms::gui::SubWindow(&area);
			window->setWidget(new QWidget);
			area.addSubWindow(window);
			window->setGeometry(x, y, 300, 200);
			window->show();
			return window;
		};

		auto* window = makeWindow(10, 10);
		// A second window far outside the workspace keeps the scroll bars alive.
		makeWindow(2000, 1500);
		area.show();
		QCoreApplication::processEvents();
		QTRY_VERIFY(area.horizontalScrollBar()->maximum() > 0);

		window->setWorkspaceMaximized(true);
		QCoreApplication::processEvents();

		// Nothing outside the maximized window may be reachable by scrolling.
		QCOMPARE(area.horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
		QCOMPARE(area.verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
		QCOMPARE(area.horizontalScrollBar()->maximum(), 0);
		QCOMPARE(area.verticalScrollBar()->maximum(), 0);
		area.verticalScrollBar()->setValue(100);
		QCOMPARE(area.verticalScrollBar()->value(), 0);

		window->setWorkspaceMaximized(false);
		QTRY_COMPARE(area.horizontalScrollBarPolicy(), Qt::ScrollBarAsNeeded);
		QCOMPARE(area.verticalScrollBarPolicy(), Qt::ScrollBarAsNeeded);
		QTRY_VERIFY(area.horizontalScrollBar()->maximum() > 0);
	}

	void pinsWorkspaceMaximizedWindowToTheWorkspace()
	{
		QMdiArea area;
		area.resize(800, 600);
		auto* window = new lmms::gui::SubWindow(&area);
		window->setWidget(new QWidget);
		area.addSubWindow(window);
		window->setGeometry(10, 10, 300, 200);
		area.show();
		window->show();
		QCoreApplication::processEvents();

		window->setWorkspaceMaximized(true);
		QTRY_VERIFY(window->isWorkspaceMaximized());
		const QRect workspace = area.viewport()->rect();

		// Dragging or resizing the frame must not reveal anything behind it.
		window->move(300, 250);
		QCoreApplication::processEvents();
		QCOMPARE(window->geometry(), workspace);

		window->resize(200, 150);
		QCoreApplication::processEvents();
		QCOMPARE(window->geometry(), workspace);
	}

	void togglesStayOnTop()
	{
		QMdiArea area;
		area.resize(800, 600);
		auto* window = new lmms::gui::SubWindow(&area);
		window->setWidget(new QWidget);
		area.addSubWindow(window);
		window->setGeometry(10, 10, 300, 200);
		area.show();
		window->show();
		QCoreApplication::processEvents();

		QVERIFY(!window->staysOnTop());
		window->setStaysOnTop(true);
		QVERIFY(window->staysOnTop());
		QVERIFY(window->windowFlags().testFlag(Qt::WindowStaysOnTopHint));

		// A detached window carries the flag over to the top-level child.
		window->detach();
		QVERIFY(window->widget()->windowFlags().testFlag(Qt::WindowStaysOnTopHint));

		window->setStaysOnTop(false);
		QVERIFY(!window->staysOnTop());
	}

	void doubleClickOnMaximizedTitleBarRestores()
	{
		QMdiArea area;
		area.resize(800, 600);
		auto* window = new lmms::gui::SubWindow(&area);
		window->setWidget(new QWidget);
		area.addSubWindow(window);
		window->setGeometry(10, 10, 300, 200);
		area.show();
		window->show();
		QCoreApplication::processEvents();

		window->setWorkspaceMaximized(true);
		QTRY_VERIFY(window->isWorkspaceMaximized());

		const QPoint titlePos(150, window->titleBarHeight() / 2);
		QMouseEvent doubleClick(QEvent::MouseButtonDblClick, titlePos, window->mapToGlobal(titlePos),
			Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(window, &doubleClick);
		QCoreApplication::processEvents();

		QVERIFY(!window->isWorkspaceMaximized());
		QVERIFY(!window->isMaximized());
		QCOMPARE(window->size(), QSize(300, 200));
	}

	void leavesContentButtonsAlone()
	{
		// Only QMdiSubWindow's own chrome buttons carry the qt_mdi_ prefix, so the
		// scan must stay shallow. A recursive findChildren() walk also enters the
		// content tree, which can be mid-destruction when a cleared project moves
		// focus out of an editor window: QObjectPrivate::deleteChildren() leaves a
		// null in the child slot it is deleting, and the walk dereferenced it.
		// That is what crashed New, New from template and Open recent.
		QMdiArea area;
		auto* window = new lmms::gui::SubWindow(&area);
		auto* content = new QWidget;
		auto* contentButton = new QPushButton(content);
		contentButton->setObjectName("qt_mdi_content_button");
		contentButton->show();
		window->setWidget(content);
		area.addSubWindow(window);
		area.show();
		window->show();
		QCoreApplication::processEvents();

		area.setActiveSubWindow(window);
		QCoreApplication::processEvents();
		QVERIFY(contentButton->isVisible());
	}

	void respectsDisabledAnimations()
	{
		QApplication::setStyle(new SubWindowTestStyle(0));
		QMdiArea area;
		auto* window = new lmms::gui::SubWindow(&area);
		window->setWidget(new QWidget);
		area.addSubWindow(window);
		window->show();
		area.show();
		QCoreApplication::processEvents();

		area.setActiveSubWindow(window);
		QCoreApplication::processEvents();
		QVERIFY(!window->findChild<QVariantAnimation*>());
		QApplication::setStyle(new SubWindowTestStyle(100));
	}
};

QTEST_MAIN(SubWindowTest)
#include "SubWindowTest.moc"
