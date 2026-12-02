/*
 * ClapInstrumentView.cpp - view for the CLAP instrument host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapInstrumentView.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QMessageBox>
#include <QVBoxLayout>

#include "AutomatableModel.h"
#include "ConfigManager.h"
#include "ClapInstrument.h"
#include "ClapX11Editor.h"
#include "ClapPluginHost.h"
#include "HostedPluginPanel.h"

namespace lmms::gui
{

ClapInstrumentView::ClapInstrumentView(Instrument* instrument, QWidget* parent) :
	InstrumentView(instrument, parent),
	m_instrument(dynamic_cast<ClapInstrument*>(instrument))
{
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	HostedPluginActions actions;
	actions.name = [this] {
		auto* host = m_instrument != nullptr ? m_instrument->host() : nullptr;
		return host != nullptr ? m_instrument->displayName() : QString();
	};
	actions.vendor = [] { return QStringLiteral("CLAP"); };
	actions.hasEditor = [this] {
		auto* host = m_instrument != nullptr
			? dynamic_cast<ClapPluginHost*>(m_instrument->host()) : nullptr;
		return host != nullptr && host->hasEditor()
			&& ClapX11Editor::isAvailable();
	};
	actions.showEditor = [this] {
		auto* host = m_instrument != nullptr
			? dynamic_cast<ClapPluginHost*>(m_instrument->host()) : nullptr;
		if (host == nullptr) { return; }
		if (m_editor != nullptr && m_editor->isOpen())
		{
			m_editor->raise();
			m_editor->activate();
			return;
		}
		delete m_editor;
		m_editor = new ClapX11Editor(host, m_instrument->displayName(),
			[this] { delete m_editor; m_editor = nullptr; }, this);
	};
	actions.hideEditor = [this] {
		if (m_editor != nullptr) { m_editor->close(); }
	};
	actions.isEditorVisible = [this] {
		return m_editor != nullptr && m_editor->isOpen();
	};
	actions.isBypassed = [this] {
		return m_instrument != nullptr && m_instrument->isBypassed();
	};
	actions.setBypassed = [this](bool bypassed) {
		if (m_instrument != nullptr) { m_instrument->setBypassed(bypassed); }
	};

	m_panel = new HostedPluginPanel(actions, [this] {
		std::vector<HostedParameterEntry> entries;
		if (m_instrument == nullptr) { return entries; }
		const auto& models = m_instrument->parameterModels();
		for (int index = 0; index < models.count(); ++index)
		{
			auto* model = models.model(index);
			if (model == nullptr) { continue; }
			const auto& info = models.parameter(index);
			entries.push_back({info.name, info.unit, model,
				model->isAutomatedOrControlled()});
		}
		return entries;
	}, this);
	layout->addWidget(m_panel);
	layout->addStretch();
	m_panel->refresh();
}

void ClapInstrumentView::modelChanged()
{
	if (m_panel != nullptr) { m_panel->refresh(); }
}

} // namespace lmms::gui
