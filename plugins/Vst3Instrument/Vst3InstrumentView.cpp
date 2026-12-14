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
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? host->hostCrashMessage() : QString();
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
	layout->addStretch();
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
