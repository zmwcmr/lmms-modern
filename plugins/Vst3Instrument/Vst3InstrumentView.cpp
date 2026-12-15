/*
 * Vst3InstrumentView.cpp - view for the VST3 instrument host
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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA.
 *
 */

#include "Vst3InstrumentView.h"

#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QVBoxLayout>

#include "AudioEngine.h"
#include "EditorPlatform.h"
#include "Engine.h"
#include "AutomatableModel.h"
#include "ConfigManager.h"
#include "FileDialog.h"
#include "FontHelper.h"
#include "HostedPluginPanel.h"
#include "Vst3Host.h"
#include "Vst3Instrument.h"

namespace lmms::gui
{

Vst3InstrumentView::Vst3InstrumentView(Instrument* instrument, QWidget* parent) :
	InstrumentView(instrument, parent),
	m_instrument(dynamic_cast<Vst3Instrument*>(instrument))
{
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	HostedPluginActions actions;
	actions.name = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? host->name() : QString();
	};
	actions.vendor = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? host->vendor() : QString();
	};
	actions.location = [this] {
		return m_instrument != nullptr ? m_instrument->file() : QString();
	};
	actions.isProcessIsolated = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr && host->isProcessIsolated();
	};
	actions.hasEditor = [this] {
		// Only offer the editor when one of the backends can host it
		return m_instrument != nullptr && m_instrument->canShowEditor();
	};
	actions.editorHint = [this] {
		// The plugin has an editor, but no backend can present it (e.g. a
		// Wayland session without XWayland or the out-of-process editor)
		if (m_instrument == nullptr || !m_instrument->hasEditor())
		{
			return QString();
		}
		return EditorPlatform::unavailableReason();
	};
	actions.editorScaleHint = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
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
		if (m_instrument != nullptr) { m_instrument->showEditor(this); }
	};
	actions.hideEditor = [this] {
		if (m_instrument != nullptr) { m_instrument->hideEditor(); }
	};
	actions.isEditorVisible = [this] {
		return m_instrument != nullptr && m_instrument->isEditorVisible();
	};
	actions.isBypassed = [this] {
		return m_instrument != nullptr && m_instrument->isBypassed();
	};
	actions.setBypassed = [this](bool bypassed) {
		if (m_instrument != nullptr) { m_instrument->setBypassed(bypassed); }
	};
	actions.outputBuses = [this] {
		std::vector<HostedOutputBus> result;
		auto* host = m_instrument != nullptr
			? m_instrument->HostedInstrument::host() : nullptr;
		if (host != nullptr)
		{
			for (const auto& bus : host->outputBuses())
			{
				result.push_back(
					{bus.name, bus.channels, bus.role == PluginBusRole::Main});
			}
		}
		return result;
	};
	actions.secondaryOutputBus = [this] {
		return m_instrument != nullptr
			? m_instrument->secondaryOutputBus() : -1;
	};
	actions.setSecondaryOutputBus = [this](int bus) {
		if (m_instrument != nullptr) { m_instrument->setSecondaryOutputBus(bus); }
	};
	actions.secondaryOutputGain = [this] {
		return m_instrument != nullptr
			? m_instrument->secondaryOutputGain() : 1.0;
	};
	actions.setSecondaryOutputGain = [this](double gain) {
		if (m_instrument != nullptr) { m_instrument->setSecondaryOutputGain(gain); }
	};
	actions.missingResources = [this] {
		return m_instrument != nullptr
			? m_instrument->missingExternalResources() : QStringList();
	};
	actions.relocateResource = [this](const QString& oldPath,
		const QString& newPath, QString* error) {
		return m_instrument != nullptr
			&& m_instrument->relocateExternalResource(oldPath, newPath, error);
	};
	actions.portabilityReport = [this] {
		QString text;
		auto* pluginHost = m_instrument != nullptr
			? m_instrument->HostedInstrument::host() : nullptr;
		if (pluginHost == nullptr) { return text; }
		const auto state = pluginHost->saveState();
		const auto size = state.primary.size() + state.secondary.size();
		text = tr("Plugin: %1\nLocation: %2\nState size: %3 KiB")
			.arg(m_instrument->displayName())
			.arg(m_instrument->file())
			.arg(QString::number(size / 1024.0, 'f', 1));
		if (size > 4 * 1024 * 1024)
		{
			text += tr("\n\nWarning: the embedded state is large.");
		}
		const auto missing = m_instrument->missingExternalResources();
		if (!missing.isEmpty())
		{
			text += tr("\n\nMissing external files:");
			for (const auto& path : missing) { text += "\n  " + path; }
		}
		return text;
	};
	actions.saveAsDefault = [this](QString* error) {
		return m_instrument != nullptr
			&& m_instrument->saveAsDefault(error);
	};
	actions.storeSnapshot = [this](int slot) {
		return m_instrument != nullptr && m_instrument->storeSnapshot(slot);
	};
	actions.recallSnapshot = [this](int slot) {
		return m_instrument != nullptr && m_instrument->recallSnapshot(slot);
	};
	actions.hasSnapshot = [this](int slot) {
		return m_instrument != nullptr && m_instrument->hasSnapshot(slot);
	};
	actions.units = [this] {
		std::vector<HostedPluginUnit> result;
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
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
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? host->currentUnit() : -1;
	};
	actions.selectUnit = [this](int unitId) {
		if (m_instrument != nullptr) { m_instrument->setUnit(unitId); }
	};
	actions.canReload = [this] {
		return m_instrument != nullptr && !m_instrument->file().isEmpty();
	};
	actions.reload = [this] {
		if (m_instrument != nullptr)
		{
			if (m_panel != nullptr) { m_panel->clearParameters(); }
			m_instrument->reloadPlugin();
			if (m_panel != nullptr) { m_panel->refresh(); }
		}
	};
	actions.hasHostCrash = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr && host->hasHostCrashed();
	};
	actions.hostCrashDetails = [this] {
		return m_instrument != nullptr
			? m_instrument->crashDetails() : QString();
	};
	actions.presetCount = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? host->programCount() : 0;
	};
	actions.presetName = [this](int index) {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		if (host == nullptr || index < 0 || index >= host->programCount())
		{
			return QString();
		}
		return host->programName(index);
	};
	actions.currentPreset = [this] {
		if (m_instrument != nullptr && m_instrument->hasCustomPresetState())
		{
			return -1;
		}
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? host->currentProgram() : -1;
	};
	actions.selectPreset = [this](int index) {
		if (m_instrument != nullptr) { m_instrument->setProgram(index); }
	};
	actions.canOpenPreset = [this] {
		return m_instrument != nullptr && m_instrument->canUsePresetFiles();
	};
	actions.canSavePreset = [this] {
		return m_instrument != nullptr && m_instrument->canUsePresetFiles();
	};
	actions.presetSuffixes = QStringList{QStringLiteral("vstpreset")};
	actions.presetDirectories = [this] {
		QStringList dirs;
		dirs << ConfigManager::inst()->userPresetsDir();
		if (m_instrument != nullptr && !m_instrument->file().isEmpty())
		{
			dirs << QFileInfo(m_instrument->file()).absolutePath();
		}
		return dirs;
	};
	actions.loadPresetAt = [this](const QString& path, QString* error) {
		return m_instrument != nullptr
			&& m_instrument->loadPresetFile(path, error);
	};
	actions.openPreset = [this](QWidget* parent) { openPresetFile(parent); };
	actions.savePreset = [this](QWidget* parent) { savePresetFile(parent); };
	actions.hasHelp = [] { return false; };

	m_panel = new HostedPluginPanel(actions, [this] {
		std::vector<HostedParameterEntry> entries;
		if (m_instrument == nullptr)
		{
			return entries;
		}
		const auto& models = m_instrument->parameterModels();
		std::vector<std::pair<uint32_t, double>> displayValues;
		for (int index = 0; index < models.count(); ++index)
		{
			auto* model = models.model(index);
			if (model == nullptr)
			{
				continue;
			}
			const auto& info = models.parameter(index);
			HostedParameterEntry entry;
			entry.name = info.name;
			entry.unit = info.unit;
			if (auto* host = m_instrument->host())
			{
				entry.groupPath = host->unitPath(info.unitId);
			}
			entry.model = model;
			entry.automated = model->isAutomatedOrControlled();
			const auto id = info.id;
			entry.format = [instrument = m_instrument, id](double value) {
				return instrument != nullptr
					? instrument->parameterDisplayString(id, value) : QString();
			};
			displayValues.emplace_back(id, model->value());
			entries.push_back(std::move(entry));
		}
		// The panel formats every value immediately. Fetch all of them in one
		// request instead of one synchronous round trip per parameter.
		m_instrument->parameterDisplayStrings(displayValues);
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




void Vst3InstrumentView::openPresetFile(QWidget* parent)
{
	if (m_instrument == nullptr)
	{
		return;
	}

	QString directory = ConfigManager::inst()->vstDir();
	if (!m_instrument->file().isEmpty())
	{
		directory = QFileInfo(m_instrument->file()).absolutePath();
	}

	const QString file = FileDialog::getOpenFileName(
			parent != nullptr ? parent : this, tr("Open VST3 preset"),
			directory, tr("VST3 presets (*.vstpreset);;All files (*)"));
	if (file.isEmpty())
	{
		return;
	}

	QString error;
	{
		auto* engine = Engine::audioEngine();
		if (engine != nullptr) { engine->requestChangeInModel(); }
		const bool loaded = m_instrument->loadPresetFile(file, &error);
		if (engine != nullptr) { engine->doneChangeInModel(); }

		if (!loaded)
		{
			QMessageBox::warning(this, tr("VST3 preset"),
					error.isEmpty()
						? tr("The preset could not be loaded.")
						: error);
		}
	}

	if (m_panel != nullptr) { m_panel->refresh(); }
}




void Vst3InstrumentView::savePresetFile(QWidget* parent)
{
	if (m_instrument == nullptr)
	{
		return;
	}

	QString directory = ConfigManager::inst()->vstDir();
	QString name = m_instrument->displayName();
	if (!m_instrument->file().isEmpty())
	{
		directory = QFileInfo(m_instrument->file()).absolutePath();
		if (name.isEmpty())
		{
			name = QFileInfo(m_instrument->file()).completeBaseName();
		}
	}
	if (!name.isEmpty())
	{
		directory += QLatin1Char('/') + name + QStringLiteral(".vstpreset");
	}

	const QString file = QFileDialog::getSaveFileName(
			parent != nullptr ? parent : this, tr("Save VST3 preset"),
			directory, tr("VST3 presets (*.vstpreset)"));
	if (file.isEmpty())
	{
		return;
	}

	QString target = file;
	if (!target.endsWith(QStringLiteral(".vstpreset"), Qt::CaseInsensitive))
	{
		target += QStringLiteral(".vstpreset");
	}

	QString error;
	if (!m_instrument->savePresetFile(target, &error))
	{
		QMessageBox::warning(this, tr("VST3 preset"),
				error.isEmpty()
					? tr("The preset could not be saved.")
					: error);
	}
}




void Vst3InstrumentView::modelChanged()
{
	if (m_panel != nullptr) { m_panel->refresh(); }
}

} // namespace lmms::gui
