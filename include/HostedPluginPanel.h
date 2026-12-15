/*
 * HostedPluginPanel.h - shared chrome for hosted instrument views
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

#ifndef LMMS_GUI_HOSTED_PLUGIN_PANEL_H
#define LMMS_GUI_HOSTED_PLUGIN_PANEL_H

#include <functional>
#include <memory>
#include <vector>

#include <QString>
#include <QStringList>
#include <QWidget>
#include "lmms_export.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace lmms
{

class AutomatableModel;

namespace gui
{

class Control;
class LedCheckBox;

//! One parameter exposed by a hosted plugin for the shared parameter drawer.
struct HostedParameterEntry
{
	QString name;
	QString unit;
	//! Enclosing group names, e.g. the VST3 unit hierarchy. Empty entries are
	//! top-level; a non-empty path nests one collapsible section per name.
	QStringList groupPath;
	AutomatableModel* model = nullptr;
	bool automated = false;
	//! Formats the model value the way the plugin displays it; empty falls
	//! back to the plain model value
	std::function<QString(double)> format;
};

//! Format-specific actions used by the shared panel.
//! One plugin output bus shown by the routing dialog.
struct HostedOutputBus
{
	QString name;
	int channels = 0;
	bool main = false;
};

//! One selectable program/unit group exposed by the plugin.
struct HostedPluginUnit
{
	QString name;
	int id = -1;
};

struct HostedPluginActions
{
	//! Layout note: plugin modules pass this struct to HostedPluginPanel in
	//! the main executable. Any change here requires rebuilding every plugin
	//! module (clapinstrument, clapeffect, vst2instrument, ...), otherwise the
	//! field offsets no longer match and callbacks are invoked with the wrong
	//! type.
	std::function<QString()> name;
	std::function<QString()> vendor;
	std::function<QString()> location;
	//! True when the adapter currently hosts the plugin out of process.
	std::function<bool()> isProcessIsolated;
	//! Optional VST3-style unit hierarchy selector.
	std::function<std::vector<HostedPluginUnit>()> units;
	std::function<int()> currentUnit;
	std::function<void(int)> selectUnit;
	std::function<bool()> hasEditor;
	//! Explanation when an editor exists but cannot be presented here
	std::function<QString()> editorHint;
	//! Non-empty when the plugin GUI cannot follow the interface scale
	std::function<QString()> editorScaleHint;
	std::function<void()> showEditor;
	std::function<void()> hideEditor;
	std::function<bool()> isEditorVisible;
	std::function<bool()> canReload;
	std::function<void()> reload;
	//! Non-empty when the isolated plugin host crashed and the plugin is silent
	std::function<bool()> hasHostCrash;
	//! Human-readable crash reason shown by the Details button
	std::function<QString()> hostCrashDetails;
	//! Per-plugin DSP bypass, keeping the plugin state loaded
	std::function<bool()> isBypassed;
	std::function<void(bool)> setBypassed;
	//! Per-plugin output routing of the extra mixer output
	std::function<std::vector<HostedOutputBus>()> outputBuses;
	std::function<int()> secondaryOutputBus;
	std::function<void(int)> setSecondaryOutputBus;
	std::function<double()> secondaryOutputGain;
	std::function<void(double)> setSecondaryOutputGain;
	//! Input buses and the bus receiving the mixer sidechain
	std::function<std::vector<HostedOutputBus>()> inputBuses;
	std::function<int()> sidechainBus;
	std::function<void(int)> setSidechainBus;
	std::function<int()> presetCount;
	std::function<QString(int)> presetName;
	std::function<int()> currentPreset;
	std::function<void(int)> selectPreset;
	//! Preset files (VST3 `.vstpreset`, VST2 `.fxp/.fxb`, CLAP `.clapstate`)
	std::function<bool()> canOpenPreset;
	std::function<void(QWidget*)> openPreset;
	std::function<bool()> canSavePreset;
	std::function<void(QWidget*)> savePreset;
	//! Unified preset browser: directories to scan and a loader
	std::function<QStringList()> presetDirectories;
	std::function<bool(const QString&, QString*)> loadPresetAt;
	//! File suffixes (without the leading dot) that loadPresetAt accepts;
	//! also used to filter recent presets and drag-and-drop imports
	QStringList presetSuffixes = {QStringLiteral("vstpreset"),
		QStringLiteral("fxp"), QStringLiteral("fxb")};
	//! Named presets that are not files (LV2 lilv presets)
	std::function<QStringList()> namedPresets;
	std::function<void(int)> loadNamedPreset;
	//! Session A/B state snapshots (Shift-click stores)
	std::function<bool(int)> storeSnapshot;
	std::function<bool(int)> recallSnapshot;
	std::function<bool(int)> hasSnapshot;
	std::function<bool(QString*)> saveAsDefault;
	//! Human-readable state/portability report
	std::function<QString()> portabilityReport;
	std::function<QStringList()> missingResources;
	std::function<bool(const QString&, const QString&, QString*)>
		relocateResource;
	std::function<bool()> hasHelp;
	std::function<void(bool)> showHelp;
};

using HostedParameterProvider =
	std::function<std::vector<HostedParameterEntry>()>;

/*! Shared information/toolbar/parameter drawer for VST2, VST3 and LV2.
 *
 *  The panel intentionally has no format knowledge. Views supply callbacks and
 *  a parameter provider; the plugin's own GUI is the primary editor, while the
 *  parameter drawer stays collapsed until the user asks for it.
 */
//! Show a crash report with selectable text and a Copy details button.
LMMS_EXPORT void showPluginCrashDetails(QWidget* parent, const QString& details);

class LMMS_EXPORT HostedPluginPanel : public QWidget
{
	Q_OBJECT
public:
	HostedPluginPanel(HostedPluginActions actions,
		HostedParameterProvider parameters, QWidget* parent = nullptr);
	~HostedPluginPanel() override;

	void refresh();
	//! Drop parameter widgets before the instrument deletes their models.
	void clearParameters();
	void setParametersVisible(bool visible);
	bool parametersVisible() const;

	/*! Shared preset browser used by the panel and by format-specific
	 *  dialogs (for example the CLAP effect). Returns true when a preset was
	 *  loaded, so the caller can refresh its widgets.
	 */
	static bool showPresetBrowser(QWidget* parent,
		const HostedPluginActions& actions);

signals:
	void parametersVisibleChanged(bool visible);

private:
	struct ParameterRow
	{
		QWidget* widget = nullptr;
		QString name;
		bool automated = false;
		QStringList groupPath;
	};

	struct ParameterSection
	{
		QWidget* widget = nullptr;
		QWidget* content = nullptr;
		QVBoxLayout* contentLayout = nullptr;
		QToolButton* toggle = nullptr;
		QStringList path;
		bool expanded = true;
		bool expandedBeforeFilter = true;
	};

	void rebuildParameters();
	void filterParameters();
	void updatePresets();
	void updateUnits();
	void updateInfo();
	bool updateCrashStatus();

	HostedPluginActions m_actions;
	HostedParameterProvider m_parameterProvider;

	QVBoxLayout* m_outerLayout = nullptr;
	QLabel* m_title = nullptr;
	QLabel* m_vendor = nullptr;
	QLabel* m_hostMode = nullptr;
	QLabel* m_scaleHint = nullptr;
	QLabel* m_crashLabel = nullptr;
	QPushButton* m_crashDetailsButton = nullptr;
	QTimer* m_statusTimer = nullptr;
	LedCheckBox* m_guiButton = nullptr;
	LedCheckBox* m_bypassButton = nullptr;
	QPushButton* m_routingButton = nullptr;
	QPushButton* m_parametersButton = nullptr;
	QPushButton* m_reloadButton = nullptr;
	QPushButton* m_loadPresetButton = nullptr;
	QPushButton* m_savePresetButton = nullptr;
	QPushButton* m_browsePresetButton = nullptr;
	QPushButton* m_snapshotA = nullptr;
	QPushButton* m_snapshotB = nullptr;
	QPushButton* m_defaultButton = nullptr;
	QPushButton* m_portabilityButton = nullptr;
	QPushButton* m_helpButton = nullptr;
	QLabel* m_presetLabel = nullptr;
	QComboBox* m_presetBox = nullptr;
	QLabel* m_unitLabel = nullptr;
	QComboBox* m_unitBox = nullptr;
	QWidget* m_parametersWidget = nullptr;
	QLineEdit* m_search = nullptr;
	QCheckBox* m_automatedOnly = nullptr;
	QVBoxLayout* m_parameterLayout = nullptr;
	std::vector<ParameterRow> m_rows;
	std::vector<std::unique_ptr<ParameterSection>> m_sections;
	std::vector<std::unique_ptr<Control>> m_controls;
	bool m_filterActive = false;
};

} // namespace gui

} // namespace lmms

#endif // LMMS_GUI_HOSTED_PLUGIN_PANEL_H
