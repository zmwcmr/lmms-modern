#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QtTest>

#include "ComboBox.h"
#include "Engine.h"
#include "FontHelper.h"
#include "GroupBox.h"
#include "LcdFloatSpinBox.h"
#include "LcdSpinBox.h"
#include "LcdWidget.h"
#include "LedCheckBox.h"
#include "MeterDialog.h"
#include "PixmapButton.h"

class CaptionWidgetsTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase() { lmms::Engine::init(true); }
	void cleanupTestCase() { lmms::Engine::destroy(); }

	void comboFitsLargerFontWithoutChangingExplicitGeometry()
	{
		using namespace lmms::gui;

		const auto originalFont = QApplication::font();
		auto font = originalFont;
		font.setPointSize(9);
		setBaseFont(font);
		QApplication::setFont(font);

		QWidget host;
		QVBoxLayout layout(&host);
		ComboBox combo(&host);
		ComboBox fixedCombo(&host);
		const QString option = QStringLiteral("Gypsy tuning with quickly changing pitches");
		combo.model()->addItem(option);
		combo.setMinimumContentWidth(80);
		fixedCombo.setFixedSize(130, ComboBox::DEFAULT_HEIGHT);
		layout.addWidget(&combo);
		layout.addWidget(&fixedCombo);
		host.show();
		QCoreApplication::processEvents();
		const auto initialSize = combo.size();

		font.setPointSize(16);
		setBaseFont(font);
		QApplication::setFont(font);
		QCoreApplication::processEvents();
		layout.activate();
		const QFontMetrics metrics(adjustedToPixelSize(combo.font(), DEFAULT_FONT_SIZE));
		QVERIFY(combo.height() > initialSize.height());
		QVERIFY(combo.width() > initialSize.width());
		QVERIFY(combo.height() >= metrics.height() + 4);
		QCOMPARE(combo.model()->currentText(), option);
		QCOMPARE(fixedCombo.size(), QSize(130, ComboBox::DEFAULT_HEIGHT));

		setBaseFont(originalFont);
		QApplication::setFont(originalFont);
	}

	void themedComboKeepsItsSplitInteraction()
	{
		using namespace lmms::gui;
		const auto themeDir = QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("resources"), {themeDir});
		QFile style(themeDir + QStringLiteral("/style.css"));
		QVERIFY(style.open(QIODevice::ReadOnly));
		ComboBox combo;
		QVERIFY(!combo.modernStyle()); // Other themes retain the original renderer.
		combo.model()->addItem(QStringLiteral("First"));
		combo.model()->addItem(QStringLiteral("Second"));
		combo.setStyleSheet(QString::fromUtf8(style.readAll()));
		combo.resize(180, 30);
		combo.show();
		QVERIFY(QTest::qWaitForWindowExposed(&combo));
		QVERIFY(combo.modernStyle());
		QTest::mouseClick(&combo, Qt::LeftButton, Qt::NoModifier, QPoint(20, 15));
		QCOMPARE(combo.model()->value(), 1);
		auto* menu = combo.findChild<QMenu*>();
		QVERIFY(menu);
		QVERIFY(!menu->isVisible());
		QTest::mouseClick(&combo, Qt::LeftButton, Qt::NoModifier, QPoint(173, 15));
		QTRY_VERIFY(menu->isVisible());
		QCOMPARE(combo.model()->value(), 1);
		menu->hide();
	}

	void lcdCaptionsUseScaledAuxiliaryFont()
	{
		using namespace lmms::gui;
		const auto originalFont = QApplication::font();
		auto font = originalFont;
		const QString caption = QStringLiteral("Base note frequency");
		font.setPointSize(9);
		setBaseFont(font);
		QApplication::setFont(font);

		LcdWidget integerLcd(3, nullptr);
		integerLcd.setLabel(caption);
		LcdFloatSpinBox fractionalLcd(4, 3);
		fractionalLcd.setLabel(caption);
		const auto initialIntegerSize = integerLcd.size();
		const auto initialFractionalSize = fractionalLcd.sizeHint();
		const auto digitHeight = integerLcd.cellHeight();
		const auto basePixelSize = integerLcd.labelFont().pixelSize();

		font.setPointSize(18);
		setBaseFont(font);
		QApplication::setFont(font);
		QCoreApplication::processEvents();
		const auto captionSize = integerLcd.labelSize(caption);
		const auto pixelSize = integerLcd.labelFont().pixelSize();
		const auto integerSize = integerLcd.size();
		const auto fractionalSize = fractionalLcd.sizeHint();
		const auto scaledDigitHeight = integerLcd.cellHeight();
		setBaseFont(originalFont);
		QApplication::setFont(originalFont);

		QCOMPARE(basePixelSize, AUXILIARY_FONT_SIZE);
		QCOMPARE(pixelSize, 2 * AUXILIARY_FONT_SIZE);
		QCOMPARE(scaledDigitHeight, digitHeight);
		QVERIFY(integerSize.height() > initialIntegerSize.height());
		QVERIFY(fractionalSize.height() > initialFractionalSize.height());
		QVERIFY(integerSize.width() >= captionSize.width());
		QVERIFY(fractionalSize.width() >= captionSize.width());
	}

	void meterKeepsDigitsSeparateWhenToolbarNarrows()
	{
		using namespace lmms::gui;
		const auto themeDir = QDir::cleanPath(QCoreApplication::applicationDirPath()
			+ QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("artwork"), {themeDir});
		QWidget host;
		QHBoxLayout toolbar(&host);
		toolbar.setSizeConstraint(QLayout::SetNoConstraint);
		MeterDialog meter(&host, true);
		QWidget other(&host);
		other.setFixedWidth(100);
		toolbar.addWidget(&meter);
		toolbar.addWidget(&other);
		host.resize(300, 80);
		host.show();
		QCoreApplication::processEvents();

		auto* digits = meter.layout()->itemAt(0)->layout();
		QVERIFY(digits);
		const auto boxes = meter.findChildren<LcdSpinBox*>(QString{}, Qt::FindDirectChildrenOnly);
		QCOMPARE(boxes.size(), 2);
		auto* separator = digits->itemAt(2)->widget();
		QVERIFY(separator);
		for (const int width : {300, 180, 300})
		{
			host.resize(width, 80);
			QCoreApplication::processEvents();
			QVERIFY(meter.width() >= digits->minimumSize().width());
			QVERIFY(meter.rect().contains(boxes.at(0)->geometry()));
			QVERIFY(meter.rect().contains(boxes.at(1)->geometry()));
			QVERIFY(meter.rect().contains(separator->geometry()));
			QVERIFY(boxes.at(0)->geometry().right() < separator->geometry().left());
			QVERIFY(separator->geometry().right() < boxes.at(1)->geometry().left());
		}
	}

	void fitsCaptionsWhenApplicationFontChanges()
	{
		using namespace lmms::gui;

		const auto originalFont = QApplication::font();
		auto appFont = originalFont;
		appFont.setPointSize(9);
		setBaseFont(appFont);
		QApplication::setFont(appFont);

		const QString title = QStringLiteral("ENABLE MIDI OUTPUT");
		GroupBox group(title);
		auto* layout = new QVBoxLayout(&group);
		const int spacing = 7;
		layout->setContentsMargins(8, group.titleBarHeight() + spacing, 8, 8);
		auto* legacy = new LedCheckBox(QStringLiteral("Discard MIDI connections"), &group);
		auto* modern = new LedCheckBox(QStringLiteral("Auto Detect"), &group, {}, LedCheckBox::LedColor::Yellow, false);
		auto* icon = new LedCheckBox(&group);
		layout->addWidget(legacy);
		layout->addWidget(modern);
		layout->addWidget(icon);
		const auto initialTitleHeight = group.titleBarHeight();
		const auto initialLegacySize = legacy->size();
		const auto initialModernSize = modern->size();
		const auto iconSize = icon->size();

		appFont.setPointSize(16);
		setBaseFont(appFont);
		QApplication::setFont(appFont);
		QCoreApplication::processEvents();
		const QFontMetrics titleMetrics(adjustedToPixelSize(group.font(), DEFAULT_FONT_SIZE));
		QVERIFY(group.titleBarHeight() > initialTitleHeight);
		QVERIFY(group.titleBarHeight() >= titleMetrics.height());
		QVERIFY(group.minimumSizeHint().width() >= titleMetrics.horizontalAdvance(title) + group.ledButton()->width());
		QVERIFY(group.minimumSizeHint().width() >= legacy->width() + 16);
		QCOMPARE(layout->contentsMargins().top(), group.titleBarHeight() + spacing);
		QVERIFY(legacy->height() > initialLegacySize.height());
		QVERIFY(legacy->width() > initialLegacySize.width());
		QVERIFY(modern->height() > initialModernSize.height());
		QVERIFY(modern->width() > initialModernSize.width());
		QCOMPARE(icon->size(), iconSize);

		appFont.setPointSize(9);
		setBaseFont(appFont);
		QApplication::setFont(appFont);
		QCoreApplication::processEvents();
		QCOMPARE(group.titleBarHeight(), initialTitleHeight);
		QCOMPARE(layout->contentsMargins().top(), group.titleBarHeight() + spacing);
		QCOMPARE(legacy->size(), initialLegacySize);
		QCOMPARE(modern->size(), initialModernSize);
		setBaseFont(originalFont);
		QApplication::setFont(originalFont);
	}

	void namedButtonsExposeAccessibleNames()
	{
		using namespace lmms::gui;

		PixmapButton button(nullptr, QStringLiteral("Mute"));
		QCOMPARE(button.accessibleName(), QStringLiteral("Mute"));
	}
};

QTEST_MAIN(CaptionWidgetsTest)
#include "CaptionWidgetsTest.moc"
