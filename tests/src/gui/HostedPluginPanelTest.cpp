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

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDomDocument>
#include <QDomElement>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

#include "AutomatableModel.h"
#include "ConfigManager.h"
#include "ControlLayout.h"
#include "ControllerConnection.h"
#include "ControllerConnectionDialog.h"
#include "Engine.h"
#include "MidiController.h"
#include "MidiEvent.h"
#include "Song.h"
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
		QVERIFY(m_workspace.isValid());
		ConfigManager::inst()->setWorkingDir(m_workspace.path());
		ConfigManager::inst()->setValue("app", "configured", "1");
		ConfigManager::inst()->setValue("audioengine", "audiodev",
			"Dummy (no sound output)");
		ConfigManager::inst()->setValue("audioengine", "mididev", "Dummy");
		m_gui = std::make_unique<GuiApplication>();
	}

	void cleanupTestCase() { m_gui.reset(); }

private:
	QTemporaryDir m_workspace;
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

	static QToolButton* parameterGroup(HostedPluginPanel& panel,
		const QStringList& path)
	{
		for (auto* header : panel.findChildren<QToolButton*>(
				QStringLiteral("parameterGroup")))
		{
			if (header->property("groupPath").toStringList() == path)
			{
				return header;
			}
		}
		return nullptr;
	}

	static QWidget* parameterRow(HostedPluginPanel& panel, const QString& name)
	{
		for (auto* row : panel.findChildren<QWidget*>(
				QStringLiteral("parameterRow")))
		{
			if (row->property("parameterName").toString() == name)
			{
				return row;
			}
		}
		return nullptr;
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

	void panelHeightTracksParameterVisibility()
	{
		FloatModel model(0.5f, 0.0f, 1.0f, 0.01f);
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Height test"); };

		QWidget container;
		auto* layout = new QVBoxLayout(&container);
		layout->setContentsMargins(0, 0, 0, 0);
		auto* panel = new HostedPluginPanel(actions, [&] {
			HostedParameterEntry entry;
			entry.name = QStringLiteral("Gain");
			entry.model = &model;
			return std::vector<HostedParameterEntry>{entry};
		}, &container);
		layout->addWidget(panel);
		layout->addStretch(1);
		connect(panel, &HostedPluginPanel::parametersVisibleChanged,
			&container, [layout, panel](bool visible) {
				layout->setStretch(layout->indexOf(panel),
					visible ? 1 : 0);
				layout->setStretch(1, visible ? 0 : 1);
			});
		container.resize(520, 640);
		container.show();
		QApplication::processEvents();

		// Collapsed parameters keep the panel compact at the top instead of
		// stretching its header row or centering it inside the instrument tab.
		const int compactHeight = panel->height();
		QCOMPARE(panel->y(), 0);
		QVERIFY(compactHeight < container.height() / 2);

		panel->setParametersVisible(true);
		layout->activate();
		QApplication::processEvents();
		QCOMPARE(panel->y(), 0);
		QVERIFY(panel->height() > compactHeight + 100);
		QVERIFY(panel->height() >= container.height() - 20);

		panel->setParametersVisible(false);
		layout->activate();
		QApplication::processEvents();
		QCOMPARE(panel->y(), 0);
		QVERIFY(panel->height() <= compactHeight + 20);
	}

	void unitDropdownFollowsHost()
	{
		std::vector<HostedPluginUnit> units = {
			{QStringLiteral("Root"), 0},
			{QStringLiteral("Oscillator"), 1},
			{QStringLiteral("Filter"), 2},
		};
		int current = 0;
		int selected = -1;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("VST3 synth"); };
		actions.units = [&units] { return units; };
		actions.currentUnit = [&current] { return current; };
		actions.selectUnit = [&selected, &current](int id) {
			selected = id;
			current = id;
		};

		HostedPluginPanel panel(actions, nullptr);
		auto* box = panel.findChild<QComboBox*>(
			QStringLiteral("unitCombo"));
		QVERIFY(box != nullptr);
		QVERIFY(!box->isHidden());
		QCOMPARE(box->count(), 3);
		QCOMPARE(box->currentIndex(), 0);

		box->setCurrentIndex(2);
		QCOMPARE(selected, 2);
		current = 1;
		QTRY_COMPARE_WITH_TIMEOUT(box->currentIndex(), 1, 2000);

		units = {
			{QStringLiteral("Root"), 0},
			{QStringLiteral("Lead"), 1},
		};
		QTRY_VERIFY_WITH_TIMEOUT(box->count() == 2, 2000);
		QCOMPARE(box->itemText(1), QStringLiteral("Lead"));
	}

	void lv2ControlLayoutExpandsParameterPanel()
	{
		FloatModel model(0.5f, 0.0f, 1.0f, 0.01f);
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("LV2 synth"); };

		QWidget container;
		auto* layout = new ControlLayout(&container);
		layout->setContentsMargins(0, 0, 0, 0);
		auto* panel = new HostedPluginPanel(actions, [&] {
			HostedParameterEntry entry;
			entry.name = QStringLiteral("Gain");
			entry.model = &model;
			return std::vector<HostedParameterEntry>{entry};
		}, &container);
		panel->setProperty("lmmsControlLayoutFullWidth", true);
		layout->addWidget(panel);
		layout->setControlsVisible(false);
		connect(panel, &HostedPluginPanel::parametersVisibleChanged,
			&container, [layout] { layout->invalidate(); });
		container.resize(520, 640);
		container.show();
		QApplication::processEvents();
		layout->activate();
		QApplication::processEvents();

		const int compactHeight = panel->height();
		QCOMPARE(panel->y(), 0);
		QVERIFY(compactHeight < container.height() / 2);

		panel->setParametersVisible(true);
		layout->activate();
		QApplication::processEvents();
		QCOMPARE(panel->y(), 0);
		QVERIFY(panel->height() > compactHeight + 100);
		QVERIFY(panel->height() >= container.height() - 20);

		panel->setParametersVisible(false);
		layout->activate();
		QApplication::processEvents();
		QCOMPARE(panel->y(), 0);
		QVERIFY(panel->height() <= compactHeight + 20);
	}

	void showsHostIsolationState()
	{
		bool isolated = true;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Hosted plugin"); };
		actions.isProcessIsolated = [&isolated] { return isolated; };
		HostedPluginPanel panel(actions, [] { return std::vector<HostedParameterEntry>{}; });
		panel.show();
		QApplication::processEvents();
		auto* const mode = panel.findChild<QLabel*>(QStringLiteral("hostMode"));
		QVERIFY(mode != nullptr);
		QVERIFY(mode->isVisible());
		QCOMPARE(mode->text(), QStringLiteral("Isolated"));

		isolated = false;
		panel.refresh();
		QCOMPARE(mode->text(), QStringLiteral("In-process"));
		QVERIFY(mode->isVisible());
	}

	void controllerConnectionUpdatesAutomatedMarker()
	{
		FloatModel model(0.5f, 0.0f, 1.0f, 0.01f);
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("MIDI learn"); };
		HostedPluginPanel panel(actions, [&] {
			HostedParameterEntry entry;
			entry.name = QStringLiteral("Gain");
			entry.model = &model;
			entry.automated = false;
			return std::vector<HostedParameterEntry>{entry};
		});
		panel.setParametersVisible(true);
		panel.show();
		QApplication::processEvents();
		auto* marker = panel.findChild<QLabel*>(
			QStringLiteral("parameterAutomated"));
		QVERIFY(marker != nullptr);
		QVERIFY(marker->text().isEmpty());

		model.setControllerConnection(new ControllerConnection(nullptr));
		QCOMPARE(marker->text(), QStringLiteral("A"));
		delete model.controllerConnection();
		model.setControllerConnection(nullptr);
		QVERIFY(marker->text().isEmpty());
	}

	void midiLearnBindsZeroControllerAndPersists()
	{
		FloatModel model(0.5f, 0.0f, 1.0f, 0.01f);
		QSet<QObject*> before;
		for (auto* child : Engine::getSong()->findChildren<QObject*>())
		{
			before.insert(child);
		}
		ControllerConnectionDialog dialog(nullptr, &model);
		MidiController* autoDetect = nullptr;
		for (auto* child : Engine::getSong()->findChildren<QObject*>())
		{
			if (before.contains(child)) { continue; }
			if (auto* midi = dynamic_cast<MidiController*>(child))
			{
				autoDetect = midi;
				break;
			}
		}
		QVERIFY(autoDetect != nullptr);

		// Before a CC arrives, auto-detect must not bind a default CC.
		dialog.selectController();
		QVERIFY(dialog.chosenController() == nullptr);

		// Controller 0 is a valid MIDI CC and must survive the binding check.
		autoDetect->processInEvent(
			MidiEvent(MidiControlChange, 3, 0, 100), TimePos(), 0);
		dialog.selectController();
		auto* chosen = dynamic_cast<MidiController*>(dialog.chosenController());
		QVERIFY(chosen != nullptr);
		QCOMPARE(chosen->name(), QStringLiteral("MIDI ch4 ctrl0"));

		model.setControllerConnection(new ControllerConnection(chosen));
		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		model.saveSettings(document, root, QStringLiteral("param"));
		QVERIFY(!root.firstChildElement(QStringLiteral("connection")).isNull());

		FloatModel restored(0.0f, 0.0f, 1.0f, 0.01f);
		restored.loadSettings(root, QStringLiteral("param"));
		QVERIFY(restored.controllerConnection() != nullptr);
		auto* restoredMidi = dynamic_cast<MidiController*>(
			restored.controllerConnection()->getController());
		QVERIFY(restoredMidi != nullptr);
		QCOMPARE(restoredMidi->name(), QStringLiteral("MIDI ch4 ctrl0"));
	}

	void scaleHintFollowsHostCapabilities()
	{
		bool fixedSize = true;
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Numa Player"); };
		actions.hasEditor = [] { return true; };
		actions.editorScaleHint = [&fixedSize] {
			return fixedSize
				? QStringLiteral("This plugin's GUI has a fixed pixel size "
					"and cannot follow the interface scale.")
				: QString();
		};

		HostedPluginPanel panel(actions, nullptr);
		panel.show();
		QApplication::processEvents();
		auto* hint = panel.findChild<QLabel*>(
			QStringLiteral("editorScaleHint"));
		QVERIFY(hint != nullptr);
		QVERIFY(!hint->isHidden());
		QVERIFY(!hint->text().isEmpty());

		// Replacing the plugin clears the capability; the panel timer must
		// remove the stale warning without requiring a manual refresh.
		fixedSize = false;
		QTRY_VERIFY_WITH_TIMEOUT(hint->isHidden(), 2500);
		QVERIFY(hint->text().isEmpty());
	}

	void parametersGroupByUnitHierarchy()
	{
		FloatModel gainModel(0.5f, 0.0f, 1.0f, 0.01f);
		FloatModel cutoffModel(0.5f, 0.0f, 1.0f, 0.01f);
		FloatModel resonanceModel(0.25f, 0.0f, 1.0f, 0.01f);
		FloatModel attackModel(0.1f, 0.0f, 1.0f, 0.01f);
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Grouped VST3"); };

		HostedPluginPanel panel(actions, [&] {
			std::vector<HostedParameterEntry> entries;
			auto add = [&entries](const QString& name, FloatModel* model,
				const QStringList& path, bool automated) {
				HostedParameterEntry entry;
				entry.name = name;
				entry.model = model;
				entry.groupPath = path;
				entry.automated = automated;
				entries.push_back(std::move(entry));
			};
			add(QStringLiteral("Gain"), &gainModel,
				{QStringLiteral("Oscillator")}, true);
			add(QStringLiteral("Cutoff"), &cutoffModel,
				{QStringLiteral("Filter")}, false);
			add(QStringLiteral("Resonance"), &resonanceModel,
				{QStringLiteral("Filter")}, true);
			add(QStringLiteral("Attack"), &attackModel,
				{QStringLiteral("Filter"), QStringLiteral("Envelope")}, false);
			return entries;
		});
		panel.setParametersVisible(true);
		panel.show();
		QApplication::processEvents();

		QCOMPARE(panel.findChildren<QToolButton*>(
			QStringLiteral("parameterGroup")).size(), 3);
		auto* oscillator = parameterGroup(panel,
			{QStringLiteral("Oscillator")});
		auto* filter = parameterGroup(panel, {QStringLiteral("Filter")});
		auto* envelope = parameterGroup(panel,
			{QStringLiteral("Filter"), QStringLiteral("Envelope")});
		QVERIFY(oscillator != nullptr);
		QVERIFY(filter != nullptr);
		QVERIFY(envelope != nullptr);
		// The nested Envelope section lives inside the Filter section.
		QVERIFY(filter->parentWidget()->isAncestorOf(envelope));

		auto* gainRow = parameterRow(panel, QStringLiteral("Gain"));
		auto* cutoffRow = parameterRow(panel, QStringLiteral("Cutoff"));
		auto* resonanceRow = parameterRow(panel, QStringLiteral("Resonance"));
		auto* attackRow = parameterRow(panel, QStringLiteral("Attack"));
		QVERIFY(gainRow != nullptr);
		QVERIFY(cutoffRow != nullptr);
		QVERIFY(resonanceRow != nullptr);
		QVERIFY(attackRow != nullptr);
		QVERIFY(gainRow->isVisible());
		QVERIFY(cutoffRow->isVisible());
		QVERIFY(attackRow->isVisible());

		// Collapsing a parent also hides its nested child section.
		filter->click();
		QApplication::processEvents();
		QVERIFY(!filter->isChecked());
		QVERIFY(gainRow->isVisible());
		QVERIFY(!cutoffRow->isVisible());
		QVERIFY(!resonanceRow->isVisible());
		QVERIFY(!attackRow->isVisible());
		filter->click();
		QApplication::processEvents();
		QVERIFY(cutoffRow->isVisible());
		QVERIFY(attackRow->isVisible());

		// Searching expands matching groups even when previously collapsed,
		// hides sections without matches, and restores the collapse state.
		filter->click();
		QVERIFY(!filter->isChecked());
		auto* search = panel.findChild<QLineEdit*>();
		QVERIFY(search != nullptr);
		search->setText(QStringLiteral("Attack"));
		QApplication::processEvents();
		QVERIFY(attackRow->isVisible());
		QVERIFY(!gainRow->isVisible());
		QVERIFY(!oscillator->isVisible());
		QVERIFY(filter->isChecked());
		QVERIFY(envelope->isChecked());
		search->clear();
		QApplication::processEvents();
		QVERIFY(!filter->isChecked());
		QVERIFY(!attackRow->isVisible());
		QVERIFY(gainRow->isVisible());

		// Automated-only filtering keeps sections with at least one match and
		// hides sections that contain none.
		QCheckBox* automatedOnly = nullptr;
		for (auto* box : panel.findChildren<QCheckBox*>())
		{
			if (box->text() == QLatin1String("Automated only"))
			{
				automatedOnly = box;
				break;
			}
		}
		QVERIFY(automatedOnly != nullptr);
		filter->click();
		automatedOnly->setChecked(true);
		QApplication::processEvents();
		QVERIFY(gainRow->isVisible());
		QVERIFY(resonanceRow->isVisible());
		QVERIFY(!cutoffRow->isVisible());
		QVERIFY(!attackRow->isVisible());
		QVERIFY(!envelope->isVisible());
	}

	void ungroupedParametersSortByName()
	{
		FloatModel zetaModel(0.5f, 0.0f, 1.0f, 0.01f);
		FloatModel alphaModel(0.5f, 0.0f, 1.0f, 0.01f);
		FloatModel betaModel(0.5f, 0.0f, 1.0f, 0.01f);
		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("VST2"); };

		HostedPluginPanel panel(actions, [&] {
			std::vector<HostedParameterEntry> entries;
			for (const auto& item : {
					std::pair{QStringLiteral("Zeta"), &zetaModel},
					std::pair{QStringLiteral("alpha"), &alphaModel},
					std::pair{QStringLiteral("Beta"), &betaModel}})
			{
				HostedParameterEntry entry;
				entry.name = item.first;
				entry.model = item.second;
				entries.push_back(std::move(entry));
			}
			return entries;
		});
		panel.setParametersVisible(true);
		panel.show();
		QApplication::processEvents();

		QStringList order;
		for (auto* row : panel.findChildren<QWidget*>(
				QStringLiteral("parameterRow")))
		{
			order << row->property("parameterName").toString();
		}
		// Ungrouped formats (VST2 and others without grouping metadata) are
		// sorted case-insensitively by parameter name.
		QCOMPARE(order, (QStringList{QStringLiteral("alpha"),
			QStringLiteral("Beta"), QStringLiteral("Zeta")}));
	}

	void parameterGroupsScreenshot()
	{
		const auto dir = screenshotDir();
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }

		struct DemoParameter
		{
			QString name;
			QStringList groupPath;
			bool automated = false;
			float value = 0.5f;
			QString suffix;
		};
		const std::vector<DemoParameter> demo = {
			{ QStringLiteral("Gain"), {QStringLiteral("Oscillator")},
				false, 0.45f, QStringLiteral(" %") },
			{ QStringLiteral("Detune"), {QStringLiteral("Oscillator")},
				false, 0.50f, QStringLiteral(" ct") },
			{ QStringLiteral("Cutoff"), {QStringLiteral("Filter")},
				true, 0.62f, QStringLiteral(" Hz") },
			{ QStringLiteral("Resonance"), {QStringLiteral("Filter")},
				true, 0.30f, QStringLiteral(" %") },
			{ QStringLiteral("Attack"), {QStringLiteral("Filter"),
				QStringLiteral("Envelope")}, false, 0.20f, QStringLiteral(" ms") },
			{ QStringLiteral("Decay"), {QStringLiteral("Filter"),
				QStringLiteral("Envelope")}, false, 0.40f, QStringLiteral(" ms") },
			{ QStringLiteral("Sustain"), {QStringLiteral("Filter"),
				QStringLiteral("Envelope")}, false, 0.70f, QStringLiteral(" %") },
			{ QStringLiteral("Release"), {QStringLiteral("Filter"),
				QStringLiteral("Envelope")}, true, 0.55f, QStringLiteral(" ms") },
			{ QStringLiteral("Rate"), {QStringLiteral("LFO")},
				true, 0.35f, QStringLiteral(" %") },
			{ QStringLiteral("Depth"), {QStringLiteral("LFO")},
				false, 0.50f, QStringLiteral(" %") },
		};
		std::vector<std::unique_ptr<FloatModel>> models;
		for (const auto& parameter : demo)
		{
			models.push_back(std::make_unique<FloatModel>(
				parameter.value, 0.0f, 1.0f, 0.001f));
		}

		HostedPluginActions actions;
		actions.name = [] { return QStringLiteral("Grouped VST3 Synth"); };
		actions.vendor = [] { return QStringLiteral("LMMS Test"); };
		actions.hasEditor = [] { return true; };
		actions.presetCount = [] { return 3; };
		actions.presetName = [](int index) {
			return QStringList{QStringLiteral("Init"),
				QStringLiteral("Warm pad"), QStringLiteral("Bright lead")}
				.value(index);
		};
		actions.currentPreset = [] { return 1; };
		actions.selectPreset = [](int) {};

		HostedPluginPanel panel(actions, [&] {
			std::vector<HostedParameterEntry> entries;
			for (std::size_t index = 0; index < demo.size(); ++index)
			{
				const auto& parameter = demo[index];
				HostedParameterEntry entry;
				entry.name = parameter.name;
				entry.groupPath = parameter.groupPath;
				entry.model = models[index].get();
				entry.automated = parameter.automated;
				const QString suffix = parameter.suffix;
				entry.format = [suffix](double value) {
					return QString::number(value * 100.0, 'f', 0) + suffix;
				};
				entries.push_back(std::move(entry));
			}
			return entries;
		});
		panel.setParametersVisible(true);
		panel.resize(680, 780);
		panel.show();
		QTest::qWait(200);
		QVERIFY(panel.grab().save(QDir(dir).filePath(
			QStringLiteral("parameter-groups.png"))));

		// A second view shows filtering revealing a match inside a collapsed
		// nested group.
		auto* filter = parameterGroup(panel, {QStringLiteral("Filter")});
		QVERIFY(filter != nullptr);
		filter->click();
		auto* search = panel.findChild<QLineEdit*>();
		QVERIFY(search != nullptr);
		search->setText(QStringLiteral("Attack"));
		panel.resize(680, 320);
		QTest::qWait(100);
		QVERIFY(panel.grab().save(QDir(dir).filePath(
			QStringLiteral("parameter-groups-filtered.png"))));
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
