/*
 * ClapInstrumentView.cpp - view for the CLAP instrument host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapInstrumentView.h"

#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QVBoxLayout>

#include "AutomatableModel.h"
#include "ConfigManager.h"
#include "ClapInstrument.h"
#include "ClapX11Editor.h"
#include "ClapPluginHost.h"
#include "ClapRemoteHostClient.h"
#include "HostedPluginPanel.h"

namespace lmms::gui
{

ClapInstrumentView::ClapInstrumentView(Instrument* instrument, QWidget* parent) :
	InstrumentView(instrument, parent),
	m_instrument(dynamic_cast<ClapInstrument*>(instrument))
{
	setMinimumWidth(640);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	HostedPluginActions actions;
	actions.name = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? m_instrument->displayName() : QString();
	};
	actions.vendor = [] { return QStringLiteral("CLAP"); };
	actions.location = [this] {
		return m_instrument != nullptr ? m_instrument->filePath() : QString();
	};
	actions.isProcessIsolated = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr && host->isProcessIsolated();
	};
	actions.hasEditor = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		if (host == nullptr) { return false; }
		if (auto* local = dynamic_cast<ClapPluginHost*>(host))
		{
			return local->hasEditor() && ClapX11Editor::isAvailable();
		}
		return true;
	};
	actions.showEditor = [this] {
		if (m_instrument == nullptr) { return; }
		auto* host = m_instrument->host();
		if (auto* local = dynamic_cast<ClapPluginHost*>(host))
		{
			if (m_editor != nullptr && m_editor->isOpen())
			{
				m_editor->raise();
				m_editor->activate();
				return;
			}
			delete m_editor;
			m_editor = new ClapX11Editor(local, m_instrument->displayName(),
				[this] { delete m_editor; m_editor = nullptr; }, this);
			return;
		}
		QString error;
		if (!host->openPluginEditor(0, &error))
		{
			QMessageBox::warning(this, tr("Plugin GUI"),
				error.isEmpty() ? tr("Could not open the plugin GUI.") : error);
		}
	};
	actions.hideEditor = [this] {
		if (m_instrument == nullptr) { return; }
		auto* host = m_instrument->host();
		if (dynamic_cast<ClapPluginHost*>(host) != nullptr)
		{
			if (m_editor != nullptr) { m_editor->close(); }
		}
		else { host->closePluginEditor(); }
	};
	actions.isEditorVisible = [this] {
		if (m_instrument == nullptr) { return false; }
		auto* host = m_instrument->host();
		if (dynamic_cast<ClapPluginHost*>(host) != nullptr)
		{
			return m_editor != nullptr && m_editor->isOpen();
		}
		return host->isPluginEditorOpen();
	};
	actions.isBypassed = [this] {
		return m_instrument != nullptr && m_instrument->isBypassed();
	};
	actions.setBypassed = [this](bool bypassed) {
		if (m_instrument != nullptr) { m_instrument->setBypassed(bypassed); }
	};
	actions.outputBuses = [this] {
		std::vector<HostedOutputBus> result;
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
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
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		if (host == nullptr) { return text; }
		const auto state = host->saveState();
		const auto size = state.primary.size() + state.secondary.size();
		text = tr("Plugin: %1\nLocation: %2\nState size: %3 KiB")
			.arg(m_instrument->displayName())
			.arg(m_instrument->filePath())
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
	actions.canReload = [this] { return m_instrument != nullptr; };
	actions.reload = [this] {
		if (m_instrument == nullptr) { return; }
		if (m_panel != nullptr) { m_panel->clearParameters(); }
		m_instrument->reloadPlugin();
		if (m_panel != nullptr) { m_panel->refresh(); }
	};
	actions.hasHostCrash = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr && host->hasHostCrashed();
	};
	actions.hostCrashDetails = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? host->hostCrashDetails() : QString();
	};
	actions.canOpenPreset = [this] {
		return m_instrument != nullptr && m_instrument->canUsePresetFiles();
	};
	actions.canSavePreset = [this] {
		return m_instrument != nullptr && m_instrument->canUsePresetFiles();
	};
	actions.presetSuffixes = QStringList{QStringLiteral("clapstate")};
	actions.presetDirectories = [this] {
		QStringList dirs;
		dirs << ConfigManager::inst()->userPresetsDir();
		if (m_instrument != nullptr && !m_instrument->filePath().isEmpty())
		{
			dirs << QFileInfo(m_instrument->filePath()).absolutePath();
		}
		return dirs;
	};
	actions.loadPresetAt = [this](const QString& path, QString* error) {
		return m_instrument != nullptr
			&& m_instrument->loadPresetFile(path, error);
	};
	actions.openPreset = [this](QWidget* parent) { openPresetFile(parent); };
	actions.savePreset = [this](QWidget* parent) { savePresetFile(parent); };

	m_panel = new HostedPluginPanel(actions, [this] {
		std::vector<HostedParameterEntry> entries;
		if (m_instrument == nullptr) { return entries; }
		// One round trip for all display strings in the isolated host.
		if (auto* remote =
			dynamic_cast<ClapRemoteHostClient*>(m_instrument->host()))
		{
			remote->loadParameterDisplays();
		}
		const auto& models = m_instrument->parameterModels();
		for (int index = 0; index < models.count(); ++index)
		{
			auto* model = models.model(index);
			if (model == nullptr) { continue; }
			const auto& info = models.parameter(index);
			entries.push_back({info.name, info.unit, info.groupPath, model,
				model->isAutomatedOrControlled(),
				[this, id = info.id](double value) {
					auto* host = m_instrument != nullptr
						? m_instrument->host() : nullptr;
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
				}});
		}
		return entries;
	}, this);
	auto rebuildParameters = [this] {
		if (m_panel != nullptr) { m_panel->clearParameters(); }
		if (m_instrument != nullptr) { m_instrument->initializeModels(); }
		if (m_panel != nullptr) { m_panel->refresh(); }
	};
	if (m_instrument != nullptr)
	{
		if (auto* local = dynamic_cast<ClapPluginHost*>(m_instrument->host()))
		{
			local->setParamsRescanCallback(rebuildParameters);
		}
		if (auto* remote =
			dynamic_cast<ClapRemoteHostClient*>(m_instrument->host()))
		{
			remote->setParamsRescanCallback(rebuildParameters);
		}
	}
	layout->addWidget(m_panel);
	layout->addStretch(1);
	connect(m_panel, &HostedPluginPanel::parametersVisibleChanged, this,
		[layout, panel = m_panel](bool visible) {
			layout->setStretch(layout->indexOf(panel), visible ? 1 : 0);
			layout->setStretch(1, visible ? 0 : 1);
		});
	m_panel->refresh();
}

ClapInstrumentView::~ClapInstrumentView()
{
	if (m_instrument == nullptr) { return; }
	auto* host = m_instrument->host();
	if (auto* local = dynamic_cast<ClapPluginHost*>(host))
	{
		local->setParamsRescanCallback({});
	}
	if (auto* remote = dynamic_cast<ClapRemoteHostClient*>(host))
	{
		remote->setParamsRescanCallback({});
	}
}




void ClapInstrumentView::openPresetFile(QWidget* parent)
{
	if (m_instrument == nullptr) { return; }
	const QString file = QFileDialog::getOpenFileName(
		parent != nullptr ? parent : this, tr("Open CLAP preset"),
		ConfigManager::inst()->userPresetsDir(),
		tr("CLAP presets (*.clapstate);;All files (*)"));
	if (file.isEmpty()) { return; }

	QString error;
	if (!m_instrument->loadPresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("CLAP preset"),
			error.isEmpty() ? tr("The preset could not be loaded.") : error);
	}
	if (m_panel != nullptr) { m_panel->refresh(); }
}




void ClapInstrumentView::savePresetFile(QWidget* parent)
{
	if (m_instrument == nullptr) { return; }
	QString name = m_instrument->displayName();
	if (name.isEmpty()) { name = QStringLiteral("preset"); }
	QString file = ConfigManager::inst()->userPresetsDir()
		+ QLatin1Char('/') + name + QStringLiteral(".clapstate");
	file = QFileDialog::getSaveFileName(parent != nullptr ? parent : this,
		tr("Save CLAP preset"), file, tr("CLAP presets (*.clapstate)"));
	if (file.isEmpty()) { return; }
	if (!file.endsWith(QStringLiteral(".clapstate"), Qt::CaseInsensitive))
	{
		file += QStringLiteral(".clapstate");
	}

	QString error;
	if (!m_instrument->savePresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("CLAP preset"),
			error.isEmpty() ? tr("The preset could not be saved.") : error);
	}
}




void ClapInstrumentView::modelChanged()
{
	if (m_panel != nullptr) { m_panel->refresh(); }
}

} // namespace lmms::gui
