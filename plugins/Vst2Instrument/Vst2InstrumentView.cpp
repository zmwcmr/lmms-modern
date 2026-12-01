/*
 * Vst2InstrumentView.cpp - view for the VST2 instrument host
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

#include "Vst2InstrumentView.h"

#include <memory>

#include <QCoreApplication>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QThread>
#include <QVBoxLayout>

#include "AudioEngine.h"
#include "ConfigManager.h"
#include "EditorPlatform.h"
#include "Engine.h"
#include "FileDialog.h"
#include "HostedPluginPanel.h"
#include "Vst2HostedInstrument.h"
#include "Vst2PluginHost.h"
#include "VstPlugin.h"

namespace lmms::gui
{

Vst2InstrumentView::Vst2InstrumentView(Instrument* instrument, QWidget* parent) :
	InstrumentView(instrument, parent),
	m_instrument(dynamic_cast<Vst2HostedInstrument*>(instrument))
{
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	HostedPluginActions actions;
	actions.name = [this] {
		auto* p = plugin();
		return p != nullptr ? p->name() : QString();
	};
	actions.vendor = [this] {
		auto* p = plugin();
		return p != nullptr ? p->vendorString() : QString();
	};
	actions.location = [this] {
		return m_instrument != nullptr ? m_instrument->file() : QString();
	};
	actions.hasEditor = [this] {
		auto* p = plugin();
		return p != nullptr && p->hasEditorSupport();
	};
	actions.canOpenPreset = [this] {
		return m_instrument != nullptr && m_instrument->canUsePresetFiles();
	};
	actions.canSavePreset = [this] {
		return m_instrument != nullptr && m_instrument->canUsePresetFiles();
	};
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
		return m_instrument != nullptr && m_instrument->loadPresetFile(path, error);
	};
	actions.openPreset = [this](QWidget* parent) { openPresetFile(parent); };
	actions.savePreset = [this](QWidget* parent) { savePresetFile(parent); };
	actions.editorHint = [] {
		// The child process needs an X11/XWayland window for the editor;
		// otherwise a missing editor simply means the plugin has none
		if (EditorPlatform::preferredPresentation()
				!= EditorPresentation::Unavailable)
		{
			return QString();
		}
		return EditorPlatform::unavailableReason();
	};
	actions.showEditor = [this] {
		if (m_instrument != nullptr) { m_instrument->showEditor(); }
	};
	actions.hideEditor = [this] {
		if (m_instrument != nullptr) { m_instrument->hideEditor(); }
	};
	actions.isEditorVisible = [this] {
		return m_instrument != nullptr && m_instrument->isEditorVisible();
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
		return m_instrument != nullptr ? m_instrument->secondaryOutputBus() : -1;
	};
	actions.setSecondaryOutputBus = [this](int bus) {
		if (m_instrument != nullptr) { m_instrument->setSecondaryOutputBus(bus); }
	};
	actions.secondaryOutputGain = [this] {
		return m_instrument != nullptr ? m_instrument->secondaryOutputGain() : 1.0;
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
		auto* host = m_instrument != nullptr
			? m_instrument->host() : nullptr;
		if (host == nullptr) { return text; }
		const auto state = host->saveState();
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
	actions.isBypassed = [this] {
		return m_instrument != nullptr && m_instrument->isBypassed();
	};
	actions.setBypassed = [this](bool bypassed) {
		if (m_instrument != nullptr) { m_instrument->setBypassed(bypassed); }
	};
	actions.canReload = [this] {
		return m_instrument != nullptr && !m_instrument->file().isEmpty();
	};
	actions.reload = [this] {
		if (m_instrument != nullptr)
		{
			if (m_panel != nullptr) { m_panel->clearParameters(); }
			m_instrument->reloadPlugin();
		}
	};
	actions.presetCount = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->vst2Host() : nullptr;
		return host != nullptr ? host->programCount() : 0;
	};
	actions.presetName = [this](int index) {
		auto* host = m_instrument != nullptr ? m_instrument->vst2Host() : nullptr;
		return host != nullptr ? host->programName(index) : QString();
	};
	actions.currentPreset = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->vst2Host() : nullptr;
		return host != nullptr ? host->currentProgram() : -1;
	};
	actions.selectPreset = [this](int index) {
		auto* host = m_instrument != nullptr ? m_instrument->vst2Host() : nullptr;
		if (host != nullptr) { host->setProgram(index); }
	};
	actions.canOpenPlugin = [] { return true; };
	actions.openPlugin = [this](QWidget* parent) { openPluginFile(parent); };
	actions.hasHelp = [] { return false; };

	m_panel = new HostedPluginPanel(actions, [this] {
		std::vector<HostedParameterEntry> entries;
		if (m_instrument == nullptr)
		{
			return entries;
		}
		// One round trip for all display strings; the formatter below updates a
		// single parameter when it changes
		if (auto* p = plugin()) { p->loadParameterDisplays(); }

		const auto& models = m_instrument->parameterModels();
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
			VstPlugin* const vst = plugin();
			auto cache = std::make_shared<QString>();
			auto lastValue = std::make_shared<double>(0.0);
			auto firstFormat = std::make_shared<bool>(true);
			if (vst != nullptr)
			{
				const auto& displays = vst->allParameterDisplays();
				if (id < displays.size()) { *cache = displays[id]; }
				if (!info.unit.isEmpty())
				{
					if (!cache->isEmpty()) { *cache += ' '; }
					*cache += info.unit;
				}
			}
			entry.format = [vst, id, cache, lastValue, firstFormat,
				unit = info.unit](double value)
			{
				if (vst == nullptr) { return QString(); }
				if (*firstFormat)
				{
					*firstFormat = false;
					*lastValue = value;
					return *cache;
				}
				if (value == *lastValue) { return *cache; }
				if (QThread::currentThread() == QCoreApplication::instance()
						->thread())
				{
					// Cheap enough for a user gesture, never from audio
					vst->updateParameterDisplay(static_cast<int>(id));
				}
				const auto& displays = vst->allParameterDisplays();
				QString text = id < displays.size() ? displays[id] : QString();
				if (!unit.isEmpty())
				{
					if (!text.isEmpty()) { text += ' '; }
					text += unit;
				}
				*cache = text;
				*lastValue = value;
				return text;
			};
			entries.push_back(std::move(entry));
		}
		return entries;
	}, this);
	layout->addWidget(m_panel);
	layout->addStretch();
	m_panel->refresh();
}




VstPlugin* Vst2InstrumentView::plugin() const
{
	return m_instrument != nullptr ? m_instrument->nativePlugin() : nullptr;
}




void Vst2InstrumentView::modelChanged()
{
	if (m_panel != nullptr) { m_panel->refresh(); }
}




void Vst2InstrumentView::openPresetFile(QWidget* parent)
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
			parent != nullptr ? parent : this, tr("Open VST2 preset"),
			directory, tr("VST plugin presets (*.fxp *.fxb);;All files (*)"));
	if (file.isEmpty())
	{
		return;
	}

	QString error;
	if (!m_instrument->loadPresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("VST2 preset"),
				error.isEmpty()
					? tr("The preset could not be loaded.")
					: error);
	}

	if (m_panel != nullptr) { m_panel->refresh(); }
}




void Vst2InstrumentView::savePresetFile(QWidget* parent)
{
	if (m_instrument == nullptr)
	{
		return;
	}

	QString directory = ConfigManager::inst()->vstDir();
	QString name;
	if (auto* p = plugin())
	{
		name = p->currentProgramName();
	}
	if (name.isEmpty())
	{
		name = m_instrument->displayName();
	}
	if (!m_instrument->file().isEmpty())
	{
		directory = QFileInfo(m_instrument->file()).absolutePath();
	}
	if (!name.isEmpty())
	{
		directory += QLatin1Char('/') + name + QStringLiteral(".fxp");
	}

	const QString file = QFileDialog::getSaveFileName(
			parent != nullptr ? parent : this, tr("Save VST2 preset"),
			directory, tr("VST plugin presets (*.fxp *.fxb)"));
	if (file.isEmpty())
	{
		return;
	}

	QString target = file;
	if (!target.endsWith(QStringLiteral(".fxp"), Qt::CaseInsensitive)
			&& !target.endsWith(QStringLiteral(".fxb"), Qt::CaseInsensitive))
	{
		target += QStringLiteral(".fxp");
	}

	QString error;
	if (!m_instrument->savePresetFile(target, &error))
	{
		QMessageBox::warning(this, tr("VST2 preset"),
				error.isEmpty()
					? tr("The preset could not be saved.")
					: error);
	}
}




void Vst2InstrumentView::openPluginFile(QWidget* parent)
{
	if (m_instrument == nullptr)
	{
		return;
	}

	FileDialog dialog(parent != nullptr ? parent : this,
		tr("Open VST2 plugin"));
	QStringList types;
#if defined(LMMS_BUILD_WIN32)
	types << tr("VST2 files (*.dll)");
#elif defined(LMMS_BUILD_LINUX)
#	if defined(LMMS_HAVE_VST_32) || defined(LMMS_HAVE_VST_64)
	types << tr("All VST2 files (*.dll *.so)")
		<< tr("Windows VST2 files (*.dll)");
#	endif
	types << tr("Linux VST2 files (*.so)");
#endif
	dialog.setNameFilters(types);

	const QString current = m_instrument->file();
	if (!current.isEmpty())
	{
		dialog.setDirectory(QFileInfo(current).absolutePath());
		dialog.selectFile(QFileInfo(current).fileName());
	}
	else
	{
		dialog.setDirectory(ConfigManager::inst()->vstDir());
	}

	if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
	{
		return;
	}

	if (m_panel != nullptr) { m_panel->clearParameters(); }
	if (auto* engine = Engine::audioEngine())
	{
		engine->requestChangeInModel();
	}
	const bool loaded = m_instrument->openFile(dialog.selectedFiles().first());
	if (auto* engine = Engine::audioEngine())
	{
		engine->doneChangeInModel();
	}

	if (loaded)
	{
		if (m_instrument != nullptr) { m_instrument->showEditor(); }
	}
	if (m_panel != nullptr) { m_panel->refresh(); }
	if (!loaded)
	{
		QMessageBox::warning(this, tr("VST2 plugin"),
			tr("The selected VST2 plugin could not be loaded."));
	}
}

} // namespace lmms::gui
