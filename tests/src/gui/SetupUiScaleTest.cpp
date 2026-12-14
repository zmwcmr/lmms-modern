#include <QFile>
#include <QDir>
#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStyleOptionComboBox>
#include <QStyleOptionSlider>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

#include "ConfigManager.h"
#include "AudioEngine.h"
#include "Engine.h"
#include "InlineValueEditor.h"
#include "MainWindow.h"
#include "SetupDialog.h"
#include "TabBar.h"
#include "UiScale.h"

class SetupUiScaleTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		QVERIFY(m_temporary.isValid());
		m_configPath = m_temporary.filePath("lmmsrc.xml");
		QFile config(m_configPath);
		QVERIFY(config.open(QIODevice::WriteOnly));
		config.write("<lmms version=\"1.3.0\" configversion=\"3\"><app configured=\"1\"/>"
			"<audioengine audiodev=\"Dummy (no sound output)\" mididev=\"Dummy\"/><ui uiscale=\"0\"/></lmms>");
		config.close();
		lmms::ConfigManager::inst()->loadConfigFile(m_configPath);
		lmms::Engine::init(true);
	}

	void selectionIsSavedOnlyOnAccept()
	{
		{
			lmms::gui::SetupDialog dialog;
			auto* scale = dialog.findChild<QSpinBox*>("uiScaleSpinBox");
			QVERIFY(scale);
			QCOMPARE(scale->minimum(), 49);
			QCOMPARE(scale->maximum(), 200);
			auto* warning = dialog.findChild<QLabel*>("restartWarning");
			QVERIFY(warning);
			QVERIFY(warning->isHidden());
			QCOMPARE(scale->value(), 49);
			scale->setValue(50);
			QVERIFY(!warning->isHidden());
			dialog.reject();
			QCOMPARE(lmms::gui::readUiScalePercent(m_configPath), 0);
		}
		{
			lmms::gui::SetupDialog dialog;
			auto* scale = dialog.findChild<QSpinBox*>("uiScaleSpinBox");
			QVERIFY(scale);
			scale->setValue(137);
			QVERIFY(QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection));
			QCOMPARE(lmms::gui::readUiScalePercent(m_configPath), 137);
		}
		lmms::gui::SetupDialog reopened;
		auto* scale = reopened.findChild<QSpinBox*>("uiScaleSpinBox");
		QVERIFY(scale);
		QCOMPARE(scale->value(), 137);
		scale->setValue(scale->minimum());
		QVERIFY(QMetaObject::invokeMethod(&reopened, "accept", Qt::DirectConnection));
		QCOMPARE(lmms::gui::readUiScalePercent(m_configPath), 0);
	}

	void pagesKeepTheirSizeAndControlsFit()
	{
		lmms::gui::SetupDialog dialog;
		const auto themeDir = QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("resources"), {themeDir});
		QFile style(themeDir + QStringLiteral("/style.css"));
		QVERIFY(style.open(QIODevice::ReadOnly));
		dialog.setStyleSheet(QString::fromUtf8(style.readAll()));
		QFont font = dialog.font();
		font.setPointSizeF(font.pointSizeF() * 1.5);
		dialog.setFont(font);
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		QCoreApplication::processEvents();
		QVERIFY(dialog.findChild<QSpinBox*>("uiScaleSpinBox")->isVisible());
		auto* tabs = dialog.findChild<lmms::gui::TabBar*>();
		QVERIFY(tabs);
		const QSize initialSize = dialog.size();
		for (int tab = 0; tab < 5; ++tab)
		{
			tabs->setActiveTab(tab);
			QCoreApplication::processEvents();
			QCOMPARE(dialog.size(), initialSize);
		}

		tabs->setActiveTab(2);
		QCoreApplication::processEvents();
		auto* interfaces = static_cast<QComboBox*>(nullptr);
		for (auto* combo : dialog.findChildren<QComboBox*>())
		{
			if (combo->findText(QStringLiteral("SDL"), Qt::MatchContains) >= 0)
			{
				interfaces = combo;
				break;
			}
		}
		if (!interfaces) { QSKIP("SDL audio support is not built"); }
		const int sdl = interfaces->findText(QStringLiteral("SDL"), Qt::MatchContains);
		interfaces->setCurrentIndex(sdl);
		QVERIFY(QMetaObject::invokeMethod(&dialog, "audioInterfaceChanged", Qt::DirectConnection,
			Q_ARG(QString, interfaces->currentText())));
		QCoreApplication::processEvents();
		QCOMPARE(dialog.size(), initialSize);
		for (auto* group : dialog.findChildren<QGroupBox*>())
		{
			if (!group->isVisible() || !group->title().contains(QStringLiteral("SDL"))) { continue; }
			const auto combos = group->findChildren<QComboBox*>();
			QCOMPARE(combos.size(), 2);
			for (auto* combo : combos)
			{
				QStyleOptionComboBox option;
				option.initFrom(combo);
				const QRect textRect = combo->style()->subControlRect(QStyle::CC_ComboBox, &option,
					QStyle::SC_ComboBoxEditField, combo);
				QVERIFY(textRect.height() >= combo->fontMetrics().height());
			}
			return;
		}
		QFAIL("SDL settings group was not shown");
	}

	void settingsSlidersFollowControlGestures()
	{
		lmms::gui::SetupDialog dialog;
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		auto* tabs = dialog.findChild<lmms::gui::TabBar*>();
		QVERIFY(tabs);
		auto sliderFor = [&dialog](const QString& title) -> QSlider* {
			for (auto* group : dialog.findChildren<QGroupBox*>())
			{
				if (group->title() == title) { return group->findChild<QSlider*>(); }
			}
			return nullptr;
		};
		tabs->setActiveTab(1);
		QCoreApplication::processEvents();
		auto* autosave = sliderFor(QStringLiteral("Autosave"));
		QVERIFY(autosave);
		QStyleOptionSlider option;
		option.initFrom(autosave);
		option.orientation = autosave->orientation();
		option.minimum = autosave->minimum();
		option.maximum = autosave->maximum();
		option.sliderPosition = autosave->sliderPosition();
		option.sliderValue = autosave->value();
		const auto handle = autosave->style()->subControlRect(QStyle::CC_Slider, &option,
			QStyle::SC_SliderHandle, autosave);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QHoverEvent hover(QEvent::HoverMove, handle.center(), handle.center(), QPointF(-1, -1));
#else
		QHoverEvent hover(QEvent::HoverMove, handle.center(), QPointF(-1, -1));
#endif
		QApplication::sendEvent(autosave, &hover);
		QCOMPARE(autosave->cursor().shape(), Qt::SizeHorCursor);
		autosave->setValue(17);
		QTest::mouseClick(autosave, Qt::MiddleButton);
		QCOMPARE(autosave->value(), lmms::gui::MainWindow::DEFAULT_SAVE_INTERVAL_MINUTES);

		tabs->setActiveTab(2);
		QCoreApplication::processEvents();
		auto* sample = sliderFor(QStringLiteral("Sample rate"));
		auto* buffer = sliderFor(QStringLiteral("Buffer size"));
		QVERIFY(sample);
		QVERIFY(buffer);
		sample->setValue(3);
		QTest::mouseClick(sample, Qt::MiddleButton);
		QCOMPARE(sample->value(), 0);
		QTest::mouseDClick(sample, Qt::LeftButton);
		auto* editor = dialog.findChild<lmms::gui::InlineValueEditor*>();
		QVERIFY(editor);
		editor->setText(QStringLiteral("47000"));
		QTest::keyClick(editor, Qt::Key_Return);
		QCOMPARE(sample->value(), 1); // nearest supported rate is 48000 Hz
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		buffer->setValue(8);
		QWheelEvent wheel(QPointF(5, 5), QPointF(5, 5), QPoint(), QPoint(0, 120),
			Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
			, Qt::MouseEventNotSynthesized
#endif
		);
		QApplication::sendEvent(buffer, &wheel);
		QCOMPARE(buffer->value(), 16); // advance past the buffer-size snapping boundary
		QTest::mouseDClick(buffer, Qt::LeftButton);
		editor = dialog.findChild<lmms::gui::InlineValueEditor*>();
		QVERIFY(editor);
		editor->setText(QStringLiteral("1000"));
		QTest::keyClick(editor, Qt::Key_Return);
		QCOMPARE(buffer->value(), 32); // 1000 frames rounds to 1024
		QTest::mouseClick(buffer, Qt::MiddleButton);
		QCOMPARE(buffer->value(), int(lmms::DEFAULT_AUDIO_BUFFER_SIZE / 32));
	}

	void pathEntriesMatchSettingsFields()
	{
		lmms::gui::SetupDialog dialog;
		const auto themeDir = QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("resources"), {themeDir});
		QFile style(themeDir + QStringLiteral("/style.css"));
		QVERIFY(style.open(QIODevice::ReadOnly));
		dialog.setStyleSheet(QString::fromUtf8(style.readAll()));
		QFont font = dialog.font();
		font.setPointSizeF(font.pointSizeF() * 1.5);
		dialog.setFont(font);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		auto* tabs = dialog.findChild<lmms::gui::TabBar*>();
		QVERIFY(tabs);
		tabs->setActiveTab(4);
		QCoreApplication::processEvents();

		int paths = 0;
		for (auto* field : dialog.findChildren<QLineEdit*>())
		{
			if (!field->property("lmmsPathField").toBool()) { continue; }
			++paths;
			auto* group = qobject_cast<QGroupBox*>(field->parentWidget());
			QVERIFY(group);
			auto* browse = group->findChild<QPushButton*>();
			QVERIFY(browse);
			QCOMPARE(field->accessibleName(), group->title());
			QVERIFY(!browse->accessibleName().isEmpty());
			QVERIFY(field->height() >= field->fontMetrics().height() + 6);
			QCOMPARE(browse->height(), field->height());
			QCOMPARE(field->palette().color(QPalette::Base), QColor("#1f2329"));
		}
		QVERIFY(paths >= 6);
	}

	void cleanupTestCase() { lmms::Engine::destroy(); }

private:
	QTemporaryDir m_temporary;
	QString m_configPath;
};

QTEST_MAIN(SetupUiScaleTest)
#include "SetupUiScaleTest.moc"
