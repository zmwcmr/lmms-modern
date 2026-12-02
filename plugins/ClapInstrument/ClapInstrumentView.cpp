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
		return host != nullptr && host->hasEditor();
	};
	actions.showEditor = [this] {
		auto* host = m_instrument != nullptr
			? dynamic_cast<ClapPluginHost*>(m_instrument->host()) : nullptr;
		if (host != nullptr && m_editorHost != nullptr)
		{
			if (QGuiApplication::platformName() != QLatin1String("xcb"))
			{
				QMessageBox::warning(this, tr("Plugin GUI"),
					tr("CLAP plugin editors require X11 or XWayland."));
				return;
			}
			m_editorHost->setAttribute(Qt::WA_NativeWindow);
			// Realize and map the parent before the plugin embeds into it.
			m_editorHost->show();
			QCoreApplication::processEvents();
			if (host->openEditor(m_editorHost->winId()))
			{
				int width = 0;
				int height = 0;
				const auto key = QStringLiteral("clapeditor/%1")
					.arg(m_instrument->displayName());
				const auto saved = ConfigManager::inst()->value(
					QStringLiteral("plugin"), key).split(QLatin1Char('x'));
				if (host->canResizeEditor() && saved.size() == 2)
				{
					host->resizeEditor(saved[0].toInt(), saved[1].toInt());
				}
				if (host->editorSize(width, height))
				{
					m_editorHost->setMinimumSize(width, height);
				}
				m_editorHost->show();
				m_editorHost->setFocus();
			}
		}
	};
	actions.hideEditor = [this] {
		auto* host = m_instrument != nullptr
			? dynamic_cast<ClapPluginHost*>(m_instrument->host()) : nullptr;
		if (host != nullptr)
		{
			int width = 0;
			int height = 0;
			if (host->editorSize(width, height))
			{
				ConfigManager::inst()->setValue(QStringLiteral("plugin"),
					QStringLiteral("clapeditor/%1").arg(
						m_instrument->displayName()),
					QStringLiteral("%1x%2").arg(width).arg(height));
			}
			host->closeEditor();
		}
		if (m_editorHost != nullptr) { m_editorHost->hide(); }
	};
	actions.isEditorVisible = [this] {
		auto* host = m_instrument != nullptr
			? dynamic_cast<ClapPluginHost*>(m_instrument->host()) : nullptr;
		return host != nullptr && host->isEditorOpen();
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
	m_editorHost = new QWidget(this);
	m_editorHost->setMinimumSize(640, 480);
	m_editorHost->hide();
	layout->addWidget(m_editorHost, 1);
	layout->addStretch();
	m_panel->refresh();
}

void ClapInstrumentView::modelChanged()
{
	if (m_panel != nullptr) { m_panel->refresh(); }
}

} // namespace lmms::gui
