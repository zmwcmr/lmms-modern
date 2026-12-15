/*
 * Vst3EffectControlDialog.cpp - control dialog for the VST3 effect host
 *
 * Copyright (c) 2026 LMMS developers
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA.
 *
 */

#include "Vst3EffectControlDialog.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QVBoxLayout>

#include <utility>
#include <vector>

#include "AudioEngine.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "FileDialog.h"
#include "FontHelper.h"
#include "HostedPluginPanel.h"
#include "Vst3Effect.h"
#include "Vst3EffectControls.h"
#include "Vst3EditorWindow.h"
#include "Vst3Host.h"

namespace lmms::gui
{

Vst3EffectControlDialog::Vst3EffectControlDialog(Vst3EffectControls* controls) :
	EffectControlDialog(controls),
	m_controls(controls),
	m_effect(controls != nullptr ? controls->effect() : nullptr)
{
	setMinimumSize(QSize(480, 360));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	HostedPluginActions actions;
	actions.name = [this] {
		auto* effect = m_effect;
		return effect != nullptr ? effect->displayName() : QString();
	};
	actions.vendor = [this] {
		return m_controls != nullptr ? m_controls->pluginVendor() : QString();
	};
	actions.location = [this] {
		return m_effect != nullptr ? m_effect->filePath() : QString();
	};
	actions.isProcessIsolated = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		return host != nullptr && host->isProcessIsolated();
	};
	actions.hasEditor = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		return host != nullptr && host->hasEditor()
			&& Vst3EditorWindow::isSupported(host);
	};
	actions.editorHint = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		if (host == nullptr || !host->hasEditor()
			|| Vst3EditorWindow::isSupported(host))
		{
			return QString();
		}
		return tr("The VST3 editor requires X11 or an XWayland display.");
	};
	actions.editorScaleHint = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		if (host == nullptr || !host->hasEditor()
			|| gui::pluginUiScale() <= 1.0)
		{
			return QString();
		}
		if (host->editorUsesContentScale() || host->canResizeEditor())
		{
			return QString();
		}
		return tr("This plugin's GUI has a fixed pixel size and cannot "
			"follow the interface scale.");
	};
	actions.showEditor = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		if (host == nullptr || !host->hasEditor()
			|| !Vst3EditorWindow::isSupported(host))
		{
			return;
		}
		if (!m_editorWindow.isNull())
		{
			m_editorWindow->raiseEditor();
			m_editorWindow->activateEditor();
			return;
		}
		m_editorWindow = Vst3EditorWindow::open(host, this,
			m_controls->pluginName());
	};
	actions.hideEditor = [this] {
		if (!m_editorWindow.isNull()) { m_editorWindow->close(); }
	};
	actions.isEditorVisible = [this] {
		return !m_editorWindow.isNull() && m_editorWindow->isVisible();
	};
	actions.canReload = [this] { return m_effect != nullptr; };
	actions.reload = [this] {
		if (m_effect == nullptr) { return; }
		if (m_panel != nullptr) { m_panel->clearParameters(); }
		m_effect->reloadPlugin();
		if (m_controls != nullptr) { m_controls->refreshParameters(); }
		if (m_panel != nullptr) { m_panel->refresh(); }
	};
	actions.hasHostCrash = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		return host != nullptr && host->hasHostCrashed();
	};
	actions.hostCrashDetails = [this] {
		return m_effect != nullptr ? m_effect->crashDetails() : QString();
	};
	actions.isBypassed = [this] {
		return m_controls != nullptr && m_controls->isBypassed();
	};
	actions.setBypassed = [this](bool bypassed) {
		if (m_controls != nullptr) { m_controls->setBypassed(bypassed); }
	};
	actions.inputBuses = [this] {
		std::vector<HostedOutputBus> result;
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		if (host != nullptr)
		{
			for (const auto& bus : host->inputBuses())
			{
				result.push_back({bus.name, bus.channels, bus.isMain});
			}
		}
		return result;
	};
	actions.sidechainBus = [this] {
		return m_controls != nullptr ? m_controls->sidechainBus() : 1;
	};
	actions.setSidechainBus = [this](int bus) {
		if (m_controls != nullptr) { m_controls->setSidechainBus(bus); }
	};
	actions.outputBuses = [this] {
		std::vector<HostedOutputBus> result;
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		if (host != nullptr)
		{
			for (const auto& bus : host->outputBuses())
			{
				result.push_back({bus.name, bus.channels, bus.isMain});
			}
		}
		return result;
	};
	actions.secondaryOutputBus = [this] {
		return m_effect != nullptr ? m_effect->secondaryOutputBus() : 1;
	};
	actions.setSecondaryOutputBus = [this](int bus) {
		if (m_effect != nullptr) { m_effect->setSecondaryOutputBus(bus); }
	};
	actions.secondaryOutputGain = [this] {
		return m_effect != nullptr ? m_effect->secondaryOutputGain() : 1.0;
	};
	actions.setSecondaryOutputGain = [this](double gain) {
		if (m_effect != nullptr) { m_effect->setSecondaryOutputGain(gain); }
	};
	actions.missingResources = [this] {
		return m_effect != nullptr
			? m_effect->missingExternalResources() : QStringList();
	};
	actions.relocateResource = [this](const QString& oldPath,
		const QString& newPath, QString* error) {
		return m_effect != nullptr
			&& m_effect->relocateExternalResource(oldPath, newPath, error);
	};
	actions.portabilityReport = [this] {
		QString text;
		auto* host = m_effect != nullptr
			? m_effect->HostedEffect::host() : nullptr;
		if (host == nullptr || m_effect == nullptr) { return text; }
		const auto state = host->saveState();
		const auto size = state.primary.size() + state.secondary.size();
		text = tr("Plugin: %1\nLocation: %2\nState size: %3 KiB")
			.arg(m_effect->displayName())
			.arg(m_effect->filePath())
			.arg(QString::number(size / 1024.0, 'f', 1));
		if (size > 4 * 1024 * 1024)
		{
			text += tr("\n\nWarning: the embedded state is large.");
		}
		const auto missing = m_effect->missingExternalResources();
		if (!missing.isEmpty())
		{
			text += tr("\n\nMissing external files:");
			for (const auto& path : missing) { text += "\n  " + path; }
		}
		return text;
	};
	actions.saveAsDefault = [this](QString* error) {
		return m_effect != nullptr && m_effect->saveAsDefault(error);
	};
	actions.storeSnapshot = [this](int slot) {
		return m_effect != nullptr && m_effect->storeSnapshot(slot);
	};
	actions.recallSnapshot = [this](int slot) {
		return m_effect != nullptr && m_effect->recallSnapshot(slot);
	};
	actions.hasSnapshot = [this](int slot) {
		return m_effect != nullptr && m_effect->hasSnapshot(slot);
	};
	actions.presetCount = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		return host != nullptr ? host->programCount() : 0;
	};
	actions.presetName = [this](int index) {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		if (host == nullptr || index < 0 || index >= host->programCount())
		{
			return QString();
		}
		return host->programName(index);
	};
	actions.currentPreset = [this] {
		if (m_effect != nullptr && m_effect->hasCustomPresetState())
		{
			return -1;
		}
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		return host != nullptr ? host->currentProgram() : -1;
	};
	actions.selectPreset = [this](int index) {
		if (m_controls != nullptr) { m_controls->setProgram(index); }
	};
	actions.units = [this] {
		std::vector<HostedPluginUnit> result;
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		if (host != nullptr)
		{
			for (const auto& unit : host->units())
			{
				result.push_back({unit.name, unit.id});
			}
		}
		return result;
	};
	actions.currentUnit = [this] {
		auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
		return host != nullptr ? host->currentUnit() : -1;
	};
	actions.selectUnit = [this](int unitId) {
		if (m_controls != nullptr) { m_controls->setUnit(unitId); }
	};
	actions.canOpenPreset = [this] {
		return m_effect != nullptr && m_effect->canUsePresetFiles();
	};
	actions.canSavePreset = [this] {
		return m_effect != nullptr && m_effect->canUsePresetFiles();
	};
	actions.presetSuffixes = QStringList{QStringLiteral("vstpreset")};
	actions.presetDirectories = [this] {
		QStringList dirs;
		dirs << ConfigManager::inst()->userPresetsDir();
		if (m_effect != nullptr && !m_effect->filePath().isEmpty())
		{
			dirs << QFileInfo(m_effect->filePath()).absolutePath();
		}
		return dirs;
	};
	actions.loadPresetAt = [this](const QString& path, QString* error) {
		return m_effect != nullptr
			&& m_effect->loadPresetFile(path, error);
	};
	actions.openPreset = [this](QWidget* parent) { openPresetFile(parent); };
	actions.savePreset = [this](QWidget* parent) { savePresetFile(parent); };
	actions.hasHelp = [] { return false; };

	m_panel = new HostedPluginPanel(actions, [this] {
		std::vector<HostedParameterEntry> entries;
		if (m_controls == nullptr) { return entries; }
		auto* host = m_controls->host();
		const auto& models = m_controls->parameterModels();
		std::vector<std::pair<uint32_t, double>> displayValues;
		for (int index = 0; index < models.count(); ++index)
		{
			auto* model = models.model(index);
			if (model == nullptr) { continue; }
			const auto& info = models.parameter(index);
			HostedParameterEntry entry;
			entry.name = info.name;
			entry.unit = info.unit;
			if (host != nullptr)
			{
				entry.groupPath = host->unitPath(info.unitId);
			}
			entry.model = model;
			entry.automated = model->isAutomatedOrControlled();
			const auto id = info.id;
			entry.format = [host, id](double value) {
				return host != nullptr
					? host->parameterDisplayValue(id, value) : QString();
			};
			displayValues.emplace_back(id, model->value());
			entries.push_back(std::move(entry));
		}
		if (host != nullptr)
		{
			host->parameterDisplayValues(displayValues);
		}
		return entries;
	}, this);
	layout->addWidget(m_panel);
	layout->addStretch(1);
	connect(m_panel, &HostedPluginPanel::parametersVisibleChanged, this,
		[layout, panel = m_panel](bool visible) {
			layout->setStretch(layout->indexOf(panel), visible ? 1 : 0);
			layout->setStretch(1, visible ? 0 : 1);
		});
	m_panel->refresh();
}




void Vst3EffectControlDialog::openPresetFile(QWidget* parent)
{
	if (m_effect == nullptr) { return; }
	QString directory = ConfigManager::inst()->vstDir();
	if (!m_effect->filePath().isEmpty())
	{
		directory = QFileInfo(m_effect->filePath()).absolutePath();
	}
	const QString file = FileDialog::getOpenFileName(
		parent != nullptr ? parent : this, tr("Open VST3 preset"),
		directory, tr("VST3 presets (*.vstpreset);;All files (*)"));
	if (file.isEmpty()) { return; }

	QString error;
	{
		auto* engine = Engine::audioEngine();
		if (engine != nullptr) { engine->requestChangeInModel(); }
		const bool loaded = m_effect->loadPresetFile(file, &error);
		if (engine != nullptr) { engine->doneChangeInModel(); }
		if (!loaded)
		{
			QMessageBox::warning(this, tr("VST3 preset"),
				error.isEmpty()
					? tr("The preset could not be loaded.") : error);
			return;
		}
	}
	if (m_panel != nullptr) { m_panel->refresh(); }
}




void Vst3EffectControlDialog::savePresetFile(QWidget* parent)
{
	if (m_effect == nullptr) { return; }
	QString directory = ConfigManager::inst()->vstDir();
	QString name = m_effect->displayName();
	if (!m_effect->filePath().isEmpty())
	{
		directory = QFileInfo(m_effect->filePath()).absolutePath();
		if (name.isEmpty())
		{
			name = QFileInfo(m_effect->filePath()).completeBaseName();
		}
	}
	if (!name.isEmpty())
	{
		directory += QLatin1Char('/') + name + QStringLiteral(".vstpreset");
	}
	QString file = QFileDialog::getSaveFileName(
		parent != nullptr ? parent : this, tr("Save VST3 preset"),
		directory, tr("VST3 presets (*.vstpreset)"));
	if (file.isEmpty()) { return; }
	if (!file.endsWith(QStringLiteral(".vstpreset"), Qt::CaseInsensitive))
	{
		file += QStringLiteral(".vstpreset");
	}
	QString error;
	if (!m_effect->savePresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("VST3 preset"),
			error.isEmpty()
				? tr("The preset could not be saved.") : error);
	}
}

} // namespace lmms::gui
