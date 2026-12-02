#include <QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "AutomatableModel.h"
#include "BarModelEditor.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "GuiApplication.h"
#include "Knob.h"
#include "Fader.h"
#include "ControlHover.h"
#include "embed.h"
#include "LedCheckBox.h"
#include "Oscilloscope.h"
#include "TimeDisplayWidget.h"

class BarModelEditorTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		QVERIFY(m_workspace.isValid());
		qputenv("LMMS_PLUGIN_DIR", QFile::encodeName(m_workspace.path()));
		qputenv("LV2_PATH", QFile::encodeName(m_workspace.path()));
		QDir::setSearchPaths("resources", {QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"))});
		auto* config = lmms::ConfigManager::inst();
		config->setWorkingDir(m_workspace.path());
		config->loadConfigFile(m_workspace.filePath("lmmsrc.xml"));
		config->setValue("app", "configured", "1");
		config->setValue("audioengine", "audiodev", "Dummy (no sound output)");
		config->setValue("audioengine", "mididev", "Dummy");
		m_gui = new lmms::gui::GuiApplication;
	}
	void cleanupTestCase() { delete m_gui; lmms::Engine::destroy(); }

	void positionMapsToModelRange()
	{
		lmms::FloatModel model(0.f, -10.f, 10.f, 0.5f);
		lmms::gui::BarModelEditor editor(QStringLiteral("Gain"), &model);
		editor.resize(114, 24);
		const auto range = editor.valueRect();

		editor.setPosition(QPoint(range.left() - 100, 12));
		QCOMPARE(model.value(), -10.f);
		editor.setPosition(QPoint(range.left() + range.width() / 2, 12));
		QCOMPARE(model.value(), 0.f);
		editor.setPosition(QPoint(range.right() + 100, 12));
		QCOMPARE(model.value(), 10.f);
		QCOMPARE(editor.accessibleName(), QStringLiteral("Gain"));
	}

	void logarithmicPositionUsesModelMapping()
	{
		lmms::FloatModel model(1.f, 1.f, 100.f, 0.01f);
		model.setScaleLogarithmic(true);
		lmms::gui::BarModelEditor editor(QStringLiteral("Frequency"), &model);
		editor.resize(114, 24);
		const auto range = editor.valueRect();
		editor.setPosition(QPoint(range.left() + range.width() / 2, 12));
		QVERIFY(std::abs(model.value() - model.inverseNormValue(0.5f)) < 0.02f);
	}

	void zeroRangeDoesNotChangeValue()
	{
		lmms::FloatModel model(5.f, 5.f, 5.f, 0.f);
		lmms::gui::BarModelEditor editor(QStringLiteral("Fixed"), &model);
		editor.resize(70, 24);
		editor.setPosition(QPoint(30, 12));
		QCOMPARE(model.value(), 5.f);
	}

	void clicksUpdateTheModel()
	{
		lmms::FloatModel model(0.f, 0.f, 100.f, 1.f);
		lmms::gui::BarModelEditor editor(QStringLiteral("Level"), &model);
		editor.resize(114, 24);
		editor.show();
		QTest::mouseClick(&editor, Qt::LeftButton, Qt::NoModifier, QPoint(7, 12));
		QCOMPARE(model.value(), 0.f);
		QTest::mouseClick(&editor, Qt::LeftButton, Qt::NoModifier, QPoint(107, 12));
		QCOMPARE(model.value(), 100.f);
	}

	void knobHoverDoesNotChangeItsValue()
	{
		lmms::FloatModel model{0.5f, 0.f, 1.f, 0.01f};
		lmms::gui::Knob knob{lmms::gui::KnobType::Bright26, nullptr};
		knob.setModel(&model);
		knob.show();
		QCoreApplication::processEvents();
		QEvent leave(QEvent::Leave);
		QApplication::sendEvent(&knob, &leave);
		const auto normal = knob.grab().toImage();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), QPointF(5, 5));
#else
		QEvent enter(QEvent::Enter);
#endif
		QApplication::sendEvent(&knob, &enter);
		QVERIFY(knob.grab().toImage() != normal);
		QCOMPARE(model.value(), 0.5f);
		QApplication::sendEvent(&knob, &leave);
		QCOMPARE(knob.grab().toImage(), normal);
	}

	void clickableDisplaysShowHoverFeedback()
	{
		lmms::gui::Oscilloscope scope{nullptr};
		scope.setActive(false);
		scope.resize(scope.sizeHint());
		scope.show();
		QCoreApplication::processEvents();
		QCOMPARE(scope.cursor().shape(), Qt::PointingHandCursor);
		QEvent leave(QEvent::Leave);
		QApplication::sendEvent(&scope, &leave);
		const auto normal = scope.grab().toImage();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), QPointF(5, 5));
#else
		QEvent enter(QEvent::Enter);
#endif
		QApplication::sendEvent(&scope, &enter);
		QVERIFY(scope.grab().toImage() != normal);
		QApplication::sendEvent(&scope, &leave);
		QCOMPARE(scope.grab().toImage(), normal);

		lmms::gui::TimeDisplayWidget time;
		time.show();
		QCoreApplication::processEvents();
		QCOMPARE(time.cursor().shape(), Qt::PointingHandCursor);
		QApplication::sendEvent(&time, &leave);
		const auto timeNormal = time.grab().toImage();
		QApplication::sendEvent(&time, &enter);
		QVERIFY(time.grab().toImage() != timeNormal);
		QApplication::sendEvent(&time, &leave);
		QCOMPARE(time.grab().toImage(), timeNormal);
	}

	void faderHighlightsOnlyItsHandle()
	{
		lmms::FloatModel model{0.5f, 0.f, 1.f, 0.01f};
		lmms::gui::Fader fader{&model, QStringLiteral("Volume"), nullptr};
		fader.show();
		QCoreApplication::processEvents();
		QEvent leave(QEvent::HoverLeave);
		QApplication::sendEvent(&fader, &leave);
		const auto normal = fader.grab().toImage();
		int firstHandleY = -1;
		int lastHandleY = -1;
		for (int y = 0; y < fader.height(); ++y)
		{
			const QPointF pos(fader.width() / 2, y);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
			QHoverEvent hover(QEvent::HoverMove, pos, pos, QPointF(-1, -1));
#else
			QHoverEvent hover(QEvent::HoverMove, pos, QPointF(-1, -1));
#endif
			QApplication::sendEvent(&fader, &hover);
			if (fader.cursor().shape() == Qt::SizeVerCursor)
			{
				if (firstHandleY < 0) { firstHandleY = y; }
				lastHandleY = y;
			}
		}
		QVERIFY(firstHandleY >= 0);
		const auto handle = lmms::embed::getIconPixmap("fader_knob");
		QCOMPARE(lastHandleY - firstHandleY + 1, lmms::gui::opaquePixmapBounds(handle).height());
		const QPointF pos(fader.width() / 2, (firstHandleY + lastHandleY) / 2);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QHoverEvent hover(QEvent::HoverMove, pos, pos, QPointF(-1, -1));
#else
		QHoverEvent hover(QEvent::HoverMove, pos, QPointF(-1, -1));
#endif
		QApplication::sendEvent(&fader, &hover);
		const auto highlighted = fader.grab().toImage();
		QVERIFY(highlighted != normal);
		for (int y = 0; y < normal.height(); ++y)
		{
			if (y >= firstHandleY - 1 && y <= lastHandleY + 1) { continue; }
			for (int x = 0; x < normal.width(); ++x) { QCOMPARE(highlighted.pixel(x, y), normal.pixel(x, y)); }
		}
		QApplication::sendEvent(&fader, &leave);
		QCOMPARE(fader.grab().toImage(), normal);
		QCOMPARE(model.value(), 0.5f);
		QTest::mousePress(&fader, Qt::LeftButton, Qt::NoModifier, pos.toPoint());
		QCOMPARE(model.value(), 0.5f);
		QTest::mouseRelease(&fader, Qt::LeftButton, Qt::NoModifier, pos.toPoint());
	}

	void ledCheckBoxHighlightsWithoutChangingItsValue()
	{
		lmms::gui::LedCheckBox led{QStringLiteral("Test"), nullptr};
		led.show();
		QCoreApplication::processEvents();
		QEvent leave(QEvent::Leave);
		QApplication::sendEvent(&led, &leave);
		const auto normal = led.grab().toImage();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QEnterEvent enter(QPointF(5, 5), QPointF(5, 5), QPointF(5, 5));
#else
		QEvent enter(QEvent::Enter);
#endif
		QApplication::sendEvent(&led, &enter);
		const auto highlighted = led.grab().toImage();
		QVERIFY(highlighted != normal);
		const auto ledMask = lmms::embed::getIconPixmap("led_off");
		const auto ledSize = lmms::embed::logicalSize(ledMask);
		const int ledY = (led.height() - ledSize.height()) / 2;
		const QRect ledFace = lmms::gui::opaquePixmapBounds(ledMask).translated(0, ledY).adjusted(-1, -1, 1, 1);
		for (int y = 0; y < normal.height(); ++y)
		{
			for (int x = 0; x < normal.width(); ++x)
			{
				if (ledFace.contains(x, y)) { continue; }
				QCOMPARE(highlighted.pixel(x, y), normal.pixel(x, y));
			}
		}
		QApplication::sendEvent(&led, &leave);
		QCOMPARE(led.grab().toImage(), normal);
	}

	void faderTravelAndZeroTickFollowVisibleHandle()
	{
		lmms::FloatModel model{0.f, 0.f, 2.f, 0.001f};
		lmms::gui::Fader fader{&model, QStringLiteral("Volume"), nullptr};
		fader.resize(23, 116);
		fader.setRenderUnityLine(false);
		const auto oldTicks = lmms::ConfigManager::inst()->value("ui", "showfaderticks");
		lmms::ConfigManager::inst()->setValue("ui", "showfaderticks", "1");
		fader.show();
		QCoreApplication::processEvents();
		fader.setZeroTickColor(QColor(255, 0, 255));
		fader.setTickColor(Qt::transparent);

		const auto handleRange = [&fader]() {
			int first = -1, last = -1;
			for (int y = 0; y < fader.height(); ++y)
			{
				const QPointF pos(fader.width() / 2, y);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
				QHoverEvent hover(QEvent::HoverMove, pos, pos, QPointF(-1, -1));
#else
				QHoverEvent hover(QEvent::HoverMove, pos, QPointF(-1, -1));
#endif
				QApplication::sendEvent(&fader, &hover);
				if (fader.cursor().shape() != Qt::SizeVerCursor) { continue; }
				if (first < 0) { first = y; }
				last = y;
			}
			return qMakePair(first, last);
		};
		QCOMPARE(handleRange().second, fader.height() - 1);
		QEvent leave(QEvent::HoverLeave);
		QApplication::sendEvent(&fader, &leave);
		const auto image = fader.grab().toImage();
		int tickY = -1;
		for (int y = 0; y < image.height(); ++y)
		{
			const auto color = image.pixelColor(0, y);
			if (color.red() > 180 && color.blue() > 180 && color.green() < 80) { tickY = y; break; }
		}
		QVERIFY(tickY >= 0);
		model.setValue(1.f);
		const auto unity = handleRange();
		QVERIFY(qAbs((unity.first + unity.second) / 2 - tickY) <= 1);
		model.setValue(2.f);
		QCOMPARE(handleRange().first, 0);
		QApplication::sendEvent(&fader, &leave);
		const auto atMaximum = fader.grab().toImage();
		const auto handleHeight = lmms::gui::opaquePixmapBounds(lmms::embed::getIconPixmap("fader_knob")).height();
		for (int y = handleHeight + 2; y < image.height() - handleHeight - 2; ++y)
		{
			for (int x = 0; x < image.width(); ++x) { QCOMPARE(atMaximum.pixel(x, y), image.pixel(x, y)); }
		}

		model.setValue(1.f);
		QTest::mouseClick(&fader, Qt::LeftButton, Qt::NoModifier, QPoint(fader.width() / 2, 0));
		QCOMPARE(model.value(), 2.f);
		QTest::mouseClick(&fader, Qt::LeftButton, Qt::NoModifier, QPoint(fader.width() / 2, fader.height() - 1));
		QCOMPARE(model.value(), 0.f);
		lmms::ConfigManager::inst()->setValue("ui", "showfaderticks", oldTicks);
	}

private:
	QTemporaryDir m_workspace;
	lmms::gui::GuiApplication* m_gui = nullptr;
};

QTEST_MAIN(BarModelEditorTest)
#include "BarModelEditorTest.moc"
