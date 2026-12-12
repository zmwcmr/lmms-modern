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

private:
	QTemporaryDir m_workspace;
	lmms::gui::GuiApplication* m_gui = nullptr;
};

QTEST_MAIN(BarModelEditorTest)
#include "BarModelEditorTest.moc"
