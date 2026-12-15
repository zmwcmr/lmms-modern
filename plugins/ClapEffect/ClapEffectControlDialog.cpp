/*
 * ClapEffectControlDialog.cpp - control dialog for the CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapEffectControlDialog.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>
#include <vector>

#include "ClapEffect.h"
#include "ClapPluginHost.h"
#include "ClapPresetFile.h"
#include "ClapRemoteHostClient.h"
#include "ClapX11Editor.h"
#include "ConfigManager.h"
#include "HostedPluginPanel.h"

namespace lmms::gui
{

ClapEffectControlDialog::ClapEffectControlDialog(ClapEffect* effect) :
	EffectControlDialog(effect->controls()),
	m_effect(effect)
{
	setMinimumSize(QSize(480, 360));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	HostedPluginActions actions;
	actions.name = [this] {
		return m_effect != nullptr ? m_effect->displayName() : QString();
	};
	actions.vendor = [] { return QStringLiteral("CLAP"); };
	actions.location = [this] {
		return m_effect != nullptr ? m_effect->filePath() : QString();
	};
	actions.isProcessIsolated = [this] {
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		return host != nullptr && host->isProcessIsolated();
	};
	actions.hasEditor = [this] {
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		if (host == nullptr) { return false; }
		if (auto* local = dynamic_cast<ClapPluginHost*>(host))
		{
			return local->hasEditor() && ClapX11Editor::isAvailable();
		}
		return true;
	};
	actions.editorHint = [this] {
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		if (auto* local = dynamic_cast<ClapPluginHost*>(host))
		{
			if (local->hasEditor() && !ClapX11Editor::isAvailable())
			{
				return tr("The CLAP editor requires X11 or an XWayland display.");
			}
		}
		return QString();
	};
	actions.showEditor = [this] {
		if (m_effect == nullptr) { return; }
		auto* host = m_effect->host();
		if (auto* local = dynamic_cast<ClapPluginHost*>(host))
		{
			if (m_editor != nullptr && m_editor->isOpen())
			{
				m_editor->raise();
				m_editor->activate();
				return;
			}
			delete m_editor;
			m_editor = new ClapX11Editor(local, m_effect->displayName(),
				[this] { delete m_editor; m_editor = nullptr; }, this);
			return;
		}
		if (host != nullptr)
		{
			QString error;
			if (!host->openPluginEditor(0, &error))
			{
				QMessageBox::warning(this, tr("Plugin GUI"),
					error.isEmpty() ? tr("Could not open the plugin GUI.")
						: error);
			}
		}
	};
	actions.hideEditor = [this] {
		if (m_effect == nullptr) { return; }
		auto* host = m_effect->host();
		if (dynamic_cast<ClapPluginHost*>(host) != nullptr)
		{
			if (m_editor != nullptr) { m_editor->close(); }
		}
		else if (host != nullptr) { host->closePluginEditor(); }
	};
	actions.isEditorVisible = [this] {
		if (m_effect == nullptr) { return false; }
		auto* host = m_effect->host();
		if (dynamic_cast<ClapPluginHost*>(host) != nullptr)
		{
			return m_editor != nullptr && m_editor->isOpen();
		}
		return host != nullptr && host->isPluginEditorOpen();
	};
	actions.isBypassed = [this] {
		return m_effect != nullptr && m_effect->isBypassed();
	};
	actions.setBypassed = [this](bool bypassed) {
		if (m_effect != nullptr) { m_effect->setBypassed(bypassed); }
	};
	actions.inputBuses = [this] {
		std::vector<HostedOutputBus> result;
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		if (host != nullptr)
		{
			for (const auto& bus : host->inputBuses())
			{
				result.push_back(
					{bus.name, bus.channels, bus.role == PluginBusRole::Main});
			}
		}
		return result;
	};
	actions.sidechainBus = [this] {
		return m_effect != nullptr ? m_effect->sidechainBus() : 1;
	};
	actions.setSidechainBus = [this](int bus) {
		if (m_effect != nullptr) { m_effect->setSidechainBus(bus); }
	};
	actions.outputBuses = [this] {
		std::vector<HostedOutputBus> result;
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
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
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		if (host == nullptr || m_effect == nullptr)
		{
			return tr("No CLAP plugin loaded.");
		}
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
	actions.canReload = [this] { return m_effect != nullptr; };
	actions.reload = [this] {
		if (m_effect == nullptr) { return; }
		if (m_panel != nullptr) { m_panel->clearParameters(); }
		m_effect->reloadPlugin();
		if (m_panel != nullptr) { m_panel->refresh(); }
	};
	actions.hasHostCrash = [this] {
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		return host != nullptr && host->hasHostCrashed();
	};
	actions.hostCrashDetails = [this] {
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		return host != nullptr ? host->hostCrashDetails() : QString();
	};
	actions.canOpenPreset = [this] {
		return m_effect != nullptr && m_effect->canUsePresetFiles();
	};
	actions.canSavePreset = [this] {
		return m_effect != nullptr && m_effect->canUsePresetFiles();
	};
	actions.presetSuffixes = QStringList{clapPreset::suffix()};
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
		if (m_effect == nullptr) { return entries; }
		if (auto* remote =
			dynamic_cast<ClapRemoteHostClient*>(m_effect->host()))
		{
			remote->loadParameterDisplays();
		}
		const auto& models = m_effect->hostedControls().parameterModels();
		for (int index = 0; index < models.count(); ++index)
		{
			auto* model = models.model(index);
			if (model == nullptr) { continue; }
			const auto& info = models.parameter(index);
			HostedParameterEntry entry;
			entry.name = info.name;
			entry.unit = info.unit;
			entry.groupPath = info.groupPath;
			entry.model = model;
			entry.automated = model->isAutomatedOrControlled();
			entry.format = [effect = m_effect, id = info.id](double value) {
				auto* host = effect != nullptr ? effect->host() : nullptr;
				if (auto* local = dynamic_cast<ClapPluginHost*>(host))
				{
					return local->parameterDisplayValue(id, value);
				}
				if (auto* remote =
					dynamic_cast<ClapRemoteHostClient*>(host))
				{
					return remote->parameterDisplayValue(id, value);
				}
				return QString();
			};
			entries.push_back(std::move(entry));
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
	auto rescan = [this] {
		if (m_panel != nullptr) { m_panel->clearParameters(); }
		if (m_effect != nullptr) { m_effect->initializeModels(); }
		if (m_panel != nullptr) { m_panel->refresh(); }
	};
	if (m_effect != nullptr)
	{
		auto* host = m_effect->host();
		if (auto* local = dynamic_cast<ClapPluginHost*>(host))
		{
			local->setParamsRescanCallback(rescan);
		}
		if (auto* remote = dynamic_cast<ClapRemoteHostClient*>(host))
		{
			remote->setParamsRescanCallback(rescan);
		}
	}
	m_panel->refresh();
}




ClapEffectControlDialog::~ClapEffectControlDialog()
{
	if (m_effect == nullptr) { return; }
	auto* host = m_effect->host();
	if (auto* local = dynamic_cast<ClapPluginHost*>(host))
	{
		local->setParamsRescanCallback({});
	}
	if (auto* remote = dynamic_cast<ClapRemoteHostClient*>(host))
	{
		remote->setParamsRescanCallback({});
	}
}




void ClapEffectControlDialog::openPresetFile(QWidget* parent)
{
	if (m_effect == nullptr) { return; }
	const QString file = QFileDialog::getOpenFileName(
		parent != nullptr ? parent : this, tr("Open CLAP preset"),
		ConfigManager::inst()->userPresetsDir(),
		tr("CLAP presets (*.clapstate);;All files (*)"));
	if (file.isEmpty()) { return; }
	QString error;
	if (!m_effect->loadPresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("CLAP preset"),
			error.isEmpty() ? tr("The preset could not be loaded.") : error);
		if (m_panel != nullptr) { m_panel->refresh(); }
	}
}




void ClapEffectControlDialog::savePresetFile(QWidget* parent)
{
	if (m_effect == nullptr) { return; }
	QString name = m_effect->displayName();
	if (name.isEmpty()) { name = QStringLiteral("preset"); }
	QString file = ConfigManager::inst()->userPresetsDir()
		+ QLatin1Char('/') + name + QStringLiteral(".clapstate");
	file = QFileDialog::getSaveFileName(
		parent != nullptr ? parent : this, tr("Save CLAP preset"), file,
		tr("CLAP presets (*.clapstate)"));
	if (file.isEmpty()) { return; }
	if (!file.endsWith(QStringLiteral(".clapstate"), Qt::CaseInsensitive))
	{
		file += QStringLiteral(".clapstate");
	}
	QString error;
	if (!m_effect->savePresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("CLAP preset"),
			error.isEmpty() ? tr("The preset could not be saved.") : error);
	}
}

} // namespace lmms::gui
