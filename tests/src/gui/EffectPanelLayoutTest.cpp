#include <QtTest>
#include <QTemporaryDir>

#include <QDir>
#include <QLabel>
#include <QLayout>

#include <memory>

#include "ConfigManager.h"
#include "Effect.h"
#include "EffectControlDialog.h"
#include "EffectControls.h"
#include "FontHelper.h"
#include "Graph.h"
#include "GuiApplication.h"
#include "Knob.h"
#include "LcdSpinBox.h"
#include "LedCheckBox.h"
#include "NotePlayHandle.h"
#include "PixmapButton.h"
#include "PluginFactory.h"

using namespace lmms;
using namespace lmms::gui;

class EffectPanelLayoutTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		auto desktopFont = QApplication::font();
		desktopFont.setPointSize(qEnvironmentVariableIntValue("LMMS_PANEL_TEST_FONT_PT") == 18 ? 18 : 9);
		QApplication::setFont(desktopFont);
		NotePlayHandleManager::init();
		const auto themePath = qEnvironmentVariable("LMMS_THEME_PATH");
		if (!themePath.isEmpty())
		{
			ConfigManager::inst()->setThemeDir(themePath);
			QDir::setSearchPaths("resources", {themePath});
		}
		QVERIFY(m_workspace.isValid());
		ConfigManager::inst()->setWorkingDir(m_workspace.path());
		ConfigManager::inst()->setValue("app", "configured", "1");
		ConfigManager::inst()->setValue("audioengine", "audiodev", "Dummy (no sound output)");
		ConfigManager::inst()->setValue("audioengine", "mididev", "Dummy");
		m_gui = std::make_unique<GuiApplication>();
		m_originalFont = QApplication::font();
	}

	void layout_data()
	{
		QTest::addColumn<QString>("plugin");
		QTest::addColumn<int>("pointSize");
		const int size = qEnvironmentVariableIntValue("LMMS_PANEL_TEST_FONT_PT") == 18 ? 18 : 9;
		for (const auto* plugin : {"delay", "multitapecho", "waveshaper"})
		{
			const auto name = QByteArray(plugin) + '-' + QByteArray::number(size);
			QTest::newRow(name.constData()) << QString::fromLatin1(plugin) << size;
		}
	}

	void layout()
	{
		QFETCH(QString, plugin);
		QFETCH(int, pointSize);

		// Without a plugin directory the factory knows nothing, and asking for
		// the effect would open a modal "plugin not found" box that never
		// closes under the offscreen platform.
		if (getPluginFactory()->pluginInfo(plugin.toUtf8().constData()).isNull())
		{
			QSKIP("Plugin directory not available; set LMMS_PLUGIN_DIR");
		}

		std::unique_ptr<Effect> effect(Effect::instantiate(plugin, nullptr, nullptr));
		QVERIFY2(effect, qPrintable(plugin));
		std::unique_ptr<EffectControlDialog> panel(effect->controls()->createView());
		QVERIFY(panel);
		panel->show();
		QTest::qWait(50);
		if (panel->layout()) { panel->layout()->activate(); }

		const auto graphs = panel->findChildren<Graph*>();
		if (plugin == "multitapecho")
		{
			QCOMPARE(graphs.size(), 2);
			for (const auto* graph : graphs) { QCOMPARE(graph->size(), QSize(204, 105)); }
		}
		if (plugin == "waveshaper")
		{
			QCOMPARE(graphs.size(), 1);
			QCOMPARE(graphs.first()->size(), QSize(204, 205));
		}

		QList<QWidget*> controls;
		for (auto* widget : panel->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
		{
			if (widget->isVisible() && (qobject_cast<Knob*>(widget) || qobject_cast<Graph*>(widget)
				|| qobject_cast<LedCheckBox*>(widget) || qobject_cast<PixmapButton*>(widget)
				|| qobject_cast<LcdSpinBox*>(widget) || qobject_cast<QLabel*>(widget)))
			{
				QVERIFY2(panel->rect().contains(widget->geometry()), qPrintable(widget->accessibleName()));
				controls.append(widget);
			}
		}
		for (int i = 0; i < controls.size(); ++i)
		{
			for (int j = i + 1; j < controls.size(); ++j)
			{
				const auto* a = controls[i];
				const auto* b = controls[j];
				QVERIFY2(!a->geometry().intersects(b->geometry()),
					qPrintable(QString("%1 intersects %2").arg(a->accessibleName(), b->accessibleName())));
			}
		}

		const auto output = qEnvironmentVariable("LMMS_EFFECT_PANEL_SCREENSHOT_DIR");
		if (!output.isEmpty())
		{
			QVERIFY(panel->grab().save(QDir(output).filePath(plugin + '-' + QString::number(pointSize) + ".png")));
		}
	}

	void cleanupTestCase()
	{
		QApplication::setFont(m_originalFont);
		m_gui.reset();
	}

private:
	QTemporaryDir m_workspace;
	std::unique_ptr<GuiApplication> m_gui;
	QFont m_originalFont;
};

QTEST_MAIN(EffectPanelLayoutTest)
#include "EffectPanelLayoutTest.moc"
