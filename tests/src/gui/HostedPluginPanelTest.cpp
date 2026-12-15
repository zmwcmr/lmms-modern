/*
 * HostedPluginPanelTest.cpp - regression tests for the shared panel chrome
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 */

#include <functional>
#include <memory>

#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include "ConfigManager.h"
#include "Effect.h"
#include "EffectControlDialog.h"
#include "EffectControls.h"
#include "GuiApplication.h"
#include "HostedPluginPanel.h"
#include "NotePlayHandle.h"
#include "PluginCrashInfo.h"
#include "PluginFactory.h"

using namespace lmms;
using namespace lmms::gui;

class HostedPluginPanelTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		// Render like the real application: the panel and its dialogs are
		// styled by GuiApplication and the configured theme.
		NotePlayHandleManager::init();
		const auto themePath = qEnvironmentVariable("LMMS_THEME_PATH");
		if (!themePath.isEmpty())
		{
			ConfigManager::inst()->setThemeDir(themePath);
			QDir::setSearchPaths("resources", {themePath});
		}
		ConfigManager::inst()->setValue("app", "configured", "1");
		ConfigManager::inst()->setValue("audioengine", "audiodev",
			"Dummy (no sound output)");
		ConfigManager::inst()->setValue("audioengine", "mididev", "Dummy");
		m_gui = std::make_unique<GuiApplication>();
	}

	void cleanupTestCase() { m_gui.reset(); }

private:
	std::unique_ptr<GuiApplication> m_gui;

	static QString screenshotDir()
	{
		return qEnvironmentVariable("LMMS_PANEL_SCREENSHOT_DIR");
	}

private slots:

	//! Clicks the panel's Browse button and hands the modal dialog to
	//! \a inspect while it is open. The callback must close the dialog.
	static bool openBrowser(HostedPluginPanel& panel,
		const std::function<void(QDialog*)>& inspect)
	{
		QPushButton* browse = nullptr;
		for (auto* button : panel.findChildren<QPushButton*>())
		{
			if (button->text() == QLatin1String("Browse..."))
			{
				browse = button;
				break;
			}
		}
		if (browse == nullptr) { return false; }

		bool handled = false;
		QTimer pump;
		connect(&pump, &QTimer::timeout, &panel, [&] {
			auto* dialog = qobject_cast<QDialog*>(
				QApplication::activeModalWidget());
			if (dialog == nullptr) { return; }
			handled = true;
			inspect(dialog);
			// The callback is expected to accept or reject already.
			if (dialog->isVisible()) { dialog->reject(); }
		});
		pump.start(10);
		browse->click();
		pump.stop();
		return handled;
	}

	static QListWidgetItem* findItem(QListWidget* list, const QVariant& data)
	{
		for (int row = 0; row < list->count(); ++row)
		{
			if (list->item(row)->data(Qt::UserRole) == data)
			{
				return list->item(row);
			}
		}
		return nullptr;
	}

	static void clickOpen(QDialog* dialog)
	{
		auto* box = dialog->findChild<QDialogButtonBox*>();
		QVERIFY(box != nullptr);
		if (auto* open = box->button(QDialogButtonBox::Open))
		{
			open->click();
		}
		else
		{
			dialog->accept();
		}
	}

	void crashBannerFollowsHostStatus()
	{
		bool crashed = false;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Crashed"); };
		actions.canReload = [] { return true; };
		actions.reload = [] {};
		actions.hasHostCrash = [&crashed] { return crashed; };
		actions.hostCrashDetails = [] {
			return QStringLiteral("The isolated host died.");
		};

		HostedPluginPanel panel(actions, nullptr);
		auto* label = panel.findChild<QLabel*>(QStringLiteral("hostCrashLabel"));
		auto* details =
			panel.findChild<QPushButton*>(QStringLiteral("hostCrashDetails"));
		QVERIFY(label != nullptr);
		QVERIFY(details != nullptr);
		QVERIFY(label->isHidden());
		QVERIFY(details->isHidden());

		// The panel polls the host state; no explicit refresh is needed.
		crashed = true;
		QTRY_VERIFY_WITH_TIMEOUT(!label->isHidden(), 2500);
		QVERIFY(!details->isHidden());
		QCOMPARE(label->toolTip(), QStringLiteral("The isolated host died."));

		crashed = false;
		QTRY_VERIFY_WITH_TIMEOUT(label->isHidden(), 2500);
		QVERIFY(details->isHidden());
	}

	void crashDetailsAreCopyable()
	{
		const QString report = QStringLiteral(
			"Plugin: Test Synth\nFormat: VST3\nStage: Processing");
		bool inspected = false;
		QTimer pump;
		connect(&pump, &QTimer::timeout, &pump, [&] {
			auto* dialog = qobject_cast<QDialog*>(
				QApplication::activeModalWidget());
			if (dialog == nullptr) { return; }
			inspected = true;
			auto* text = dialog->findChild<QPlainTextEdit*>();
			QVERIFY(text != nullptr);
			QVERIFY(text->isReadOnly());
			QCOMPARE(text->toPlainText(), report);
			QPushButton* copy = nullptr;
			for (auto* button : dialog->findChildren<QPushButton*>())
			{
				if (button->text() == QLatin1String("Copy details"))
				{
					copy = button;
					break;
				}
			}
			QVERIFY(copy != nullptr);
			copy->click();
			QCOMPARE(QApplication::clipboard()->text(), report);
			dialog->reject();
		});
		pump.start(10);
		showPluginCrashDetails(nullptr, report);
		pump.stop();
		QVERIFY(inspected);
	}

	void programDropdownFollowsHostChanges()
	{
		QStringList programs = { QStringLiteral("Init"),
			QStringLiteral("Bass"), QStringLiteral("Pad") };
		int current = 0;
		int selected = -1;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Programs"); };
		actions.presetCount = [&programs] {
			return static_cast<int>(programs.size());
		};
		actions.presetName = [&programs](int index) {
			return programs.value(index);
		};
		actions.currentPreset = [&current] { return current; };
		actions.selectPreset = [&selected](int index) { selected = index; };

		HostedPluginPanel panel(actions, nullptr);
		auto* box = panel.findChild<QComboBox*>();
		QVERIFY(box != nullptr);
		QCOMPARE(box->count(), 3);
		QCOMPARE(box->currentIndex(), 0);

		// A MIDI program change updates the host state; the panel timer picks
		// it up without a manual refresh.
		current = 2;
		QTRY_COMPARE_WITH_TIMEOUT(box->currentIndex(), 2, 2000);

		// A plugin-side program list change replaces the entries and moves the
		// selection to the new current program.
		programs = QStringList{ QStringLiteral("Init"),
			QStringLiteral("Lead"), QStringLiteral("Pad"),
			QStringLiteral("Keys") };
		current = 1;
		QTRY_VERIFY_WITH_TIMEOUT(box->count() == 4, 2000);
		QCOMPARE(box->itemText(1), QStringLiteral("Lead"));
		QCOMPARE(box->currentIndex(), 1);

		box->setCurrentIndex(3);
		QCOMPARE(selected, 3);
	}

	void namedPresetsOnly()
	{
		// LV2: named presets, no preset directories and no file loader. This
		// used to call the missing presetDirectories action and abort.
		int selected = -1;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Named"); };
		actions.namedPresets = [] {
			return QStringList{QStringLiteral("First"), QStringLiteral("Second")};
		};
		actions.loadNamedPreset = [](int) { QFAIL("selectPreset should win"); };
		actions.selectPreset = [&selected](int index) { selected = index; };

		HostedPluginPanel panel(actions, nullptr);
		QStringList shown;
		const bool handled = openBrowser(panel, [&](QDialog* dialog) {
			QCOMPARE(dialog->windowTitle(), QStringLiteral("Preset browser"));
			auto* list = dialog->findChild<QListWidget*>();
			QVERIFY(list != nullptr);
			// No file loader: dropping a file here could not be loaded.
			QVERIFY(!list->acceptDrops());
			for (int row = 0; row < list->count(); ++row)
			{
				shown << list->item(row)->text();
			}
			auto* item = findItem(list, QStringLiteral("preset:1"));
			QVERIFY(item != nullptr);
			list->setCurrentItem(item);
			clickOpen(dialog);
		});
		QVERIFY(handled);
		// The named group and its entries come first; recent preset files
		// from the user's configuration may follow.
		QCOMPARE(shown.mid(0, 3), (QStringList{QStringLiteral("Plugin presets"),
			QStringLiteral("Preset: First"), QStringLiteral("Preset: Second")}));
		QCOMPARE(selected, 1);
	}

	void namedPresetsWithoutSelect()
	{
		// Only the named loader is available: it must be used directly.
		int loaded = -1;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Named"); };
		actions.namedPresets = [] { return QStringList{QStringLiteral("Only")}; };
		actions.loadNamedPreset = [&loaded](int index) { loaded = index; };

		HostedPluginPanel panel(actions, nullptr);
		const bool handled = openBrowser(panel, [](QDialog* dialog) {
			auto* list = dialog->findChild<QListWidget*>();
			QVERIFY(list != nullptr);
			auto* item = findItem(list, QStringLiteral("preset:0"));
			QVERIFY(item != nullptr);
			list->setCurrentItem(item);
			clickOpen(dialog);
		});
		QVERIFY(handled);
		QCOMPARE(loaded, 0);
	}

	void filePresets()
	{
		// VST2: preset files in scanned directories.
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const QString path = directory.filePath(QStringLiteral("010-Test.fxp"));
		{
			QFile file(path);
			QVERIFY(file.open(QIODevice::WriteOnly));
			file.write("preset");
		}

		QString loaded;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Files"); };
		actions.presetDirectories = [&directory] {
			return QStringList{directory.path()};
		};
		actions.loadPresetAt = [&loaded](const QString& file, QString*) {
			loaded = file;
			return true;
		};

		HostedPluginPanel panel(actions, nullptr);
		const bool handled = openBrowser(panel, [&](QDialog* dialog) {
			auto* list = dialog->findChild<QListWidget*>();
			QVERIFY(list != nullptr);
			auto* item = findItem(list, path);
			QVERIFY2(item != nullptr, "preset file not listed");
			list->setCurrentItem(item);
			clickOpen(dialog);
		});
		QVERIFY(handled);
		QCOMPARE(loaded, path);
	}

	void unmatchedPresetShowsNoSelection()
	{
		// A loaded project state does not correspond to any preset; showing
		// the first entry would claim a preset is active.
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Programs"); };
		actions.presetCount = [] { return 2; };
		actions.presetName = [](int index) { return QString::number(index); };
		actions.currentPreset = [] { return -1; };

		HostedPluginPanel panel(actions, nullptr);
		auto* box = panel.findChild<QComboBox*>();
		QVERIFY(box != nullptr);
		QCOMPARE(box->count(), 2);
		QCOMPARE(box->currentIndex(), -1);
	}

	void formatSuffixesFilter()
	{
		// A VST2 loader must not be offered .vstpreset files (and the reverse
		// for VST3). Only the suffixes the format declares may be listed.
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const QString fxp = directory.filePath(QStringLiteral("010-Test.fxp"));
		const QString vstpreset =
			directory.filePath(QStringLiteral("020-Other.vstpreset"));
		for (const auto& path : {fxp, vstpreset})
		{
			QFile file(path);
			QVERIFY(file.open(QIODevice::WriteOnly));
			file.write("preset");
		}

		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Files"); };
		actions.presetSuffixes = QStringList{QStringLiteral("fxp")};
		actions.presetDirectories = [&directory] {
			return QStringList{directory.path()};
		};
		actions.loadPresetAt = [](const QString&, QString*) { return true; };

		HostedPluginPanel panel(actions, nullptr);
		QStringList listed;
		const bool handled = openBrowser(panel, [&](QDialog* dialog) {
			auto* list = dialog->findChild<QListWidget*>();
			QVERIFY(list != nullptr);
			for (int row = 0; row < list->count(); ++row)
			{
				listed << list->item(row)->text();
			}
			QVERIFY(findItem(list, fxp) != nullptr);
			QVERIFY(findItem(list, vstpreset) == nullptr);
			dialog->reject();
		});
		QVERIFY(handled);
		QVERIFY(listed.contains(QStringLiteral("010-Test.fxp")));
		QVERIFY(!listed.contains(QStringLiteral("020-Other.vstpreset")));
	}

	void fileLoaderWithoutDirectories()
	{
		// A file loader with no directory scanner must open the browser
		// instead of dereferencing the missing action.
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Partial"); };
		actions.loadPresetAt = [](const QString&, QString*) { return true; };
		actions.presetDirectories = nullptr;

		HostedPluginPanel panel(actions, nullptr);
		bool opened = false;
		const bool handled = openBrowser(panel, [&](QDialog* dialog) {
			opened = true;
			dialog->reject();
		});
		QVERIFY(handled);
		QVERIFY(opened);
	}

	void crashDetailsScreenshot()
	{
		const auto dir = screenshotDir();
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }

		PluginCrashReport report;
		report.crashed = true;
		report.format = PluginFormat::Vst3;
		report.phase = PluginCrashPhase::Processing;
		report.pluginName = QStringLiteral("Surge XT");
		report.pluginPath = QStringLiteral("/usr/lib/vst3/Surge XT.vst3");
		report.ownerName = QStringLiteral("Synth 1");
		report.hostExecutable = QStringLiteral("/usr/bin/lmms-vst3-host");
		report.hostPid = 12345;
		report.signalNumber = 11;
		report.timestamp = QDateTime(QDate(2026, 12, 15), QTime(14, 32, 11));
		report.message = QStringLiteral(
			"The VST3 DSP host process stopped unexpectedly. "
			"The plugin is silent until it is reloaded.");
		report.logPath = QStringLiteral(
			"/home/user/lmms/plugin-crashes/20261215-143211-000-vst3-Surge-XT.log");
		const QString details = formatPluginCrashReport(report);

		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Surge XT"); };
		actions.vendor = [] { return QStringLiteral("Surge Synth Team"); };
		actions.hasEditor = [] { return true; };
		actions.canReload = [] { return true; };
		actions.reload = [] {};
		actions.hasHostCrash = [] { return true; };
		actions.hostCrashDetails = [details] { return details; };
		actions.presetCount = [] { return 3; };
		actions.presetName = [](int index) {
			return QStringList{QStringLiteral("Factory: Init"),
				QStringLiteral("Factory: Bass"),
				QStringLiteral("Factory: Pad")}.value(index);
		};
		actions.currentPreset = [] { return 0; };
		actions.selectPreset = [](int) {};

		HostedPluginPanel panel(actions, nullptr);
		panel.resize(680, 190);
		panel.show();
		QTest::qWait(200);
		QVERIFY(panel.grab().save(QDir(dir).filePath(
			QStringLiteral("crash-banner.png"))));

		bool handled = false;
		QTimer pump;
		connect(&pump, &QTimer::timeout, &pump, [&] {
			auto* dialog = qobject_cast<QDialog*>(
				QApplication::activeModalWidget());
			if (dialog == nullptr) { return; }
			handled = true;
			QTest::qWait(150);
			dialog->grab().save(QDir(dir).filePath(
				QStringLiteral("crash-details.png")));
			dialog->reject();
		});
		pump.start(10);
		showPluginCrashDetails(&panel, details);
		pump.stop();
		QVERIFY(handled);
	}

	void presetBrowserScreenshot()
	{
		const auto dir = screenshotDir();
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }

		QTemporaryDir presets;
		QVERIFY(presets.isValid());
		for (const auto* name : {"010-Arpeggio1.fxp", "020-Warm pad.fxp",
				"030-Split bass.fxp"})
		{
			QFile file(presets.filePath(QString::fromLatin1(name)));
			QVERIFY(file.open(QIODevice::WriteOnly));
			file.write("preset");
		}

		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Demo synth"); };
		actions.namedPresets = [] {
			return QStringList{QStringLiteral("Arpeggios: 0001-Arpeggio1"),
				QStringLiteral("Bass: 0001-Analog bass"),
				QStringLiteral("Brass: 0001-Ensemble")};
		};
		actions.loadNamedPreset = [](int) {};
		actions.presetDirectories = [&presets] {
			return QStringList{presets.path()};
		};
		actions.loadPresetAt = [](const QString&, QString*) { return true; };
		actions.presetSuffixes = QStringList{QStringLiteral("fxp")};

		HostedPluginPanel panel(actions, nullptr);
		const bool handled = openBrowser(panel, [dir](QDialog* dialog) {
			QTest::qWait(100);
			if (auto* list = dialog->findChild<QListWidget*>())
			{
				list->setCurrentRow(1);
			}
			QTest::qWait(50);
			dialog->grab().save(QDir(dir).filePath(
				QStringLiteral("preset-browser.png")));
			dialog->reject();
		});
		QVERIFY(handled);
	}

	void presetPanelScreenshot()
	{
		const auto dir = screenshotDir();
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }

		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Demo synth"); };
		actions.vendor = [] { return QStringLiteral("Example Audio"); };
		actions.hasEditor = [] { return true; };
		actions.presetCount = [] { return 3; };
		actions.presetName = [](int index) {
			return QStringList{QStringLiteral("Arpeggios: 0001-Arpeggio1"),
				QStringLiteral("Bass: 0001-Analog bass"),
				QStringLiteral("Brass: 0001-Ensemble")}.value(index);
		};
		actions.currentPreset = [] { return 0; };
		actions.selectPreset = [](int) {};
		actions.namedPresets = [] {
			return QStringList{QStringLiteral("Arpeggios: 0001-Arpeggio1")};
		};
		actions.loadNamedPreset = [](int) {};
		actions.canOpenPreset = [] { return true; };
		actions.canSavePreset = [] { return true; };
		actions.openPreset = [](QWidget*) {};
		actions.savePreset = [](QWidget*) {};

		HostedPluginPanel panel(actions, nullptr);
		panel.resize(680, 120);
		panel.show();
		QTest::qWait(150);
		QVERIFY(panel.grab().save(QDir(dir).filePath(
			QStringLiteral("preset-panel.png"))));
	}

	void vst3EffectPresetRowScreenshot()
	{
		const auto dir = screenshotDir();
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }
		const auto bundle = qEnvironmentVariable("LMMS_TEST_VST3_PLUGIN");
		if (bundle.isEmpty()) { QSKIP("set LMMS_TEST_VST3_PLUGIN"); }
		const auto info = getPluginFactory()->pluginInfo("vst3effect");
		if (info.isNull()) { QSKIP("vst3effect plugin not available"); }
		// Keep the test in one process instead of spawning the DSP host.
		qputenv("LMMS_VST3_REMOTE_DSP", "0");

		Plugin::Descriptor::SubPluginFeatures::Key key(info.descriptor,
			QStringLiteral("Fake VST3 Effect"),
			{{QStringLiteral("file"), bundle},
				{QStringLiteral("class"),
					QStringLiteral("112233445566778899aabbccddee0002")}});
		std::unique_ptr<Effect> effect(
			Effect::instantiate(QStringLiteral("vst3effect"), nullptr, &key));
		QVERIFY(effect != nullptr);
		std::unique_ptr<EffectControlDialog> dialog(
			effect->controls()->createView());
		QVERIFY(dialog != nullptr);
		dialog->resize(560, 480);
		dialog->show();
		QTest::qWait(300);
		QVERIFY(dialog->grab().save(QDir(dir).filePath(
			QStringLiteral("vst3-effect-preset.png"))));
	}

	void clapEffectPresetRowScreenshot()
	{
		const auto dir = screenshotDir();
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }
		const auto pluginPath = qEnvironmentVariable("LMMS_TEST_CLAP_PLUGIN");
		if (pluginPath.isEmpty()) { QSKIP("set LMMS_TEST_CLAP_PLUGIN"); }
		const auto info = getPluginFactory()->pluginInfo("clapeffect");
		if (info.isNull()) { QSKIP("clapeffect plugin not available"); }

		Plugin::Descriptor::SubPluginFeatures::Key key(info.descriptor,
			QStringLiteral("Fake CLAP Effect"),
			{{QStringLiteral("file"), pluginPath},
				{QStringLiteral("id"), QStringLiteral("org.lmms.fake.effect")}});
		std::unique_ptr<Effect> effect(
			Effect::instantiate(QStringLiteral("clapeffect"), nullptr, &key));
		QVERIFY(effect != nullptr);
		std::unique_ptr<EffectControlDialog> dialog(
			effect->controls()->createView());
		QVERIFY(dialog != nullptr);
		dialog->resize(560, 480);
		dialog->show();
		QTest::qWait(300);
		QVERIFY(dialog->grab().save(QDir(dir).filePath(
			QStringLiteral("clap-effect-preset.png"))));
	}
};

QTEST_MAIN(HostedPluginPanelTest)
#include "HostedPluginPanelTest.moc"
