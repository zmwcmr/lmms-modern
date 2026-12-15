/*
 * Lv2ProcView.cpp - base class for Lv2 plugin views
 *
 * Copyright (c) 2018-2026 Johannes Lorenz <jlsf2013$users.sourceforge.net, $=@>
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

#include "Lv2ProcView.h"
#include "DeprecationHelper.h"
#include "FontHelper.h"

#ifdef LMMS_HAVE_LV2

#include <algorithm>
#include <cmath>

#include <QByteArray>

#include <QComboBox>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMdiSubWindow>
#include <QMouseEvent>
#include <QPushButton>
#include <QSignalBlocker>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <lilv/lilv.h>
#include <lv2/atom/atom.h>
#include <lv2/instance-access/instance-access.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/port-props/port-props.h>
#include <lv2/ui/ui.h>

#ifdef LMMS_HAVE_SUIL
#include <suil/suil.h>
#endif

#include "AudioEngine.h"
#include "AutomatableModel.h"
#include "ControlLayout.h"
#include "ConfigManager.h"
#include "Controls.h"
#include "embed.h"
#include "EditorPlatform.h"
#include "EffectControls.h"
#include "Engine.h"
#include "GuiApplication.h"
#include "HostedEffect.h"
#include "HostedInstrument.h"
#include "HostedPluginPanel.h"
#include "lmms_math.h"
#include "Lv2Manager.h"
#include "Lv2Ports.h"
#include "Lv2Proc.h"
#include "Lv2HostClient.h"
#include "MainWindow.h"
#include "SubWindow.h"
#include "X11EditorWindow.h"

#if defined(LMMS_BUILD_LINUX)
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif


namespace lmms::gui
{

namespace
{
#ifdef LMMS_HAVE_SUIL
// UIs occasionally report bogus sizes (0, negative or near UINT_MAX) through
// ui:resize. Clamp them before they reach the plugin, which may assert.
int clampUiDimension(int value, int maximum)
{
	return std::clamp(value, 1, std::max(maximum, 1));
}
#endif

// Temporarily switch the working directory for plugin calls that resolve
// assets relative to the CWD (Zyn Fusion's qml/ and libzest.so).
class CurrentDirGuard
{
public:
	explicit CurrentDirGuard(const QString& dir)
		: m_old(QDir::currentPath())
	{
		if (!dir.isEmpty() && dir != m_old)
		{
			m_changed = QDir::setCurrent(dir);
		}
	}
	~CurrentDirGuard()
	{
		if (m_changed) { QDir::setCurrent(m_old); }
	}
private:
	QString m_old;
	bool m_changed = false;
};
}

#if defined(LMMS_BUILD_LINUX) && defined(LMMS_HAVE_SUIL)
namespace
{
XErrorHandler g_previousXErrorHandler = nullptr;

// Some plugin UIs (Zyn Fusion) look for qml/, font/ and schema/ relative to
// the current directory. Walk up from the bundle until the asset root is
// found; return an empty string for ordinary bundles.
QString findUiDataRoot(const QString& bundleDir)
{
	// Bundle paths are often symlinks into an install tree; resolve them
	// before walking up to the asset root.
	const QString canonical = QFileInfo(bundleDir).canonicalFilePath();
	QDir dir(canonical.isEmpty() ? bundleDir : canonical);
	for (int depth = 0; depth < 4; ++depth)
	{
		if (QFile::exists(dir.filePath(QStringLiteral("qml/MainWindow.qml"))))
		{
			return dir.absolutePath();
		}
		if (!dir.cdUp()) { break; }
	}
	return {};
}

int lmmsXErrorHandler(Display* display, XErrorEvent* event)
{
	if (event->error_code == BadWindow || event->error_code == BadDrawable)
	{
		qWarning() << "Ignoring stale X11 window operation on resource"
			<< static_cast<qulonglong>(event->resourceid)
			<< "(error" << event->error_code << ")";
		return 0;
	}
	return g_previousXErrorHandler
		? g_previousXErrorHandler(display, event)
		: 0;
}


}
#endif


Lv2ProcView::Lv2ProcView(QWidget* meAsWidget, Lv2Proc *proc) :
	ModelGroupView(meAsWidget, proc),
	m_proc(proc),
	m_pluginWidget(meAsWidget),
	m_helpWindowEventFilter(this)
{
	// Destroy the native UI before the plugin instance is shut down.
	if (m_proc)
	{
		m_proc->setViewDetacher([this] {
			destroyUi();
			m_proc = nullptr;
		});
	}
	connectRemoteClient();

	auto btnBox = new QHBoxLayout();
	m_reloadPluginButton = new QPushButton(QObject::tr("Reload Plugin"),
		meAsWidget);
	m_reloadPluginButton->setProperty("lmmsRole", "action");
	m_reloadPluginButton->setToolTip(QObject::tr(
		"Recreate the plugin instance and its native UI"));
	btnBox->addWidget(m_reloadPluginButton, 0);
	QObject::connect(m_reloadPluginButton, &QPushButton::clicked,
		meAsWidget, [this] { reloadPlugin(); });

	if (proc && !proc->presets().empty())
	{
		auto* presetLabel = new QLabel(QObject::tr("Preset:"), meAsWidget);
		m_presetCombo = new QComboBox(meAsWidget);
		m_presetCombo->setSizeAdjustPolicy(
			QComboBox::AdjustToMinimumContentsLengthWithIcon);
		m_presetCombo->setMinimumContentsLength(24);
		m_presetCombo->setSizePolicy(QSizePolicy::Expanding,
			QSizePolicy::Fixed);
		m_presetCombo->setToolTip(QObject::tr(
			"Load a factory preset from the plugin bundle"));
		m_presetCombo->addItem(QObject::tr("Choose preset..."));
		for (const Lv2Proc::Preset& preset : proc->presets())
		{
			m_presetCombo->addItem(preset.label);
		}
		btnBox->addWidget(presetLabel);
		btnBox->addWidget(m_presetCombo, 1);
		QObject::connect(m_presetCombo,
			QOverload<int>::of(&QComboBox::currentIndexChanged),
			meAsWidget,
			[this](int index)
			{
				if (index <= 0 || !m_proc)
				{
					return;
				}
				if (!m_proc->loadPreset(static_cast<std::size_t>(index - 1)))
				{
					qWarning() << "Could not load LV2 preset" << index;
				}
			});
	}

	if (!m_presetCombo) { btnBox->addStretch(); }

	if (hasPluginUi())
	{
		m_toggleUIButton = new QPushButton(QObject::tr("Show GUI"),
			meAsWidget);
		m_toggleUIButton->setProperty("lmmsRole", "toggle");
		m_toggleUIButton->setCheckable(true);
		m_toggleUIButton->setChecked(false);
		m_toggleUIButton->setToolTip(QObject::tr("Open or close the plugin's own interface"));
		btnBox->addWidget(m_toggleUIButton, 0);
	}
	else if (pluginHasUis() && Lv2Manager::wantUi())
	{
		// The plugin has an interface which cannot be presented here (e.g.
		// Wayland without XWayland); explain instead of hiding the button
		m_toggleUIButton = new QPushButton(QObject::tr("Show GUI"),
			meAsWidget);
		m_toggleUIButton->setProperty("lmmsRole", "toggle");
		m_toggleUIButton->setEnabled(false);
		m_toggleUIButton->setToolTip(uiUnavailableHint());
		btnBox->addWidget(m_toggleUIButton, 0);
	}

	meAsWidget->setAcceptDrops(true);

	// note: the lifetime of C++ objects ends after the top expression in the
	// expression syntax tree, so the AutoLilvNode gets freed after the function
	// has been called
	AutoLilvNodes props(lilv_plugin_get_value(proc->getPlugin(),
				uri(LILV_NS_RDFS "comment").get()));
	LILV_FOREACH(nodes, itr, props.get())
	{
		const LilvNode* node = lilv_nodes_get(props.get(), itr);
		auto infoLabel = new QLabel(QString(lilv_node_as_string(node)).trimmed() + "\n");
		infoLabel->setWordWrap(true);
		infoLabel->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);

		m_helpButton = new QPushButton(QObject::tr("Help"));
		m_helpButton->setProperty("lmmsRole", "toggle");
		m_helpButton->setCheckable(true);
		btnBox->addWidget(m_helpButton);

		m_helpWindow = getGUI()->mainWindow()->addWindowedWidget(infoLabel);
		m_helpWindow->setSizePolicy(QSizePolicy::Expanding,
									QSizePolicy::Expanding);
		m_helpWindow->installEventFilter(&m_helpWindowEventFilter);
		m_helpWindow->setAttribute(Qt::WA_DeleteOnClose, false);
		m_helpWindow->hide();

		break;
	}

	if (m_reloadPluginButton || m_toggleUIButton || m_helpButton
		|| m_presetCombo)
	{
		auto* buttonBar = new QWidget(meAsWidget);
		btnBox->setContentsMargins(0, 0, 0, 0);
		// ControlLayout sorts items by object name. This key sorts after the
		// search bar but before regular controls, and requests a full row.
		buttonBar->setObjectName("!lv2ButtonBar");
		buttonBar->setProperty("lmmsControlLayoutFullWidth", true);
		buttonBar->setLayout(btnBox);
		buttonBar->hide();
		if (auto* layout = meAsWidget->layout())
		{
			layout->addWidget(buttonBar);
		}
		else
		{
			auto* vlayout = new QVBoxLayout(meAsWidget);
			vlayout->addWidget(buttonBar);
		}
	}
	else { delete btnBox; }

	class SetupTheWidget : public Lv2Ports::ConstVisitor
	{
	public:
		QWidget* m_parent; // input
		const LilvNode* m_commentUri; // input
		Control* m_control = nullptr; // output
		void visit(const Lv2Ports::Control& port) override
		{
			if (port.m_flow == Lv2Ports::Flow::Input)
			{
				using PortVis = Lv2Ports::Vis;

				switch (port.m_vis)
				{
					case PortVis::Generic:
						m_control = new KnobControl(port.name(), m_parent);
						break;
					case PortVis::Integer:
					{
						sample_rate_t sr = Engine::audioEngine()->outputSampleRate();
						auto pMin = port.min(sr);
						auto pMax = port.max(sr);
						int numDigits = std::max(numDigitsAsInt(pMin), numDigitsAsInt(pMax));
						m_control = new LcdControl(numDigits, m_parent);
						break;
					}
					case PortVis::Enumeration:
						m_control = new ComboControl(m_parent);
						break;
					case PortVis::Toggled:
						m_control = new CheckControl(m_parent);
						break;
				}
				m_control->setText(port.name());

				AutoLilvNodes props(lilv_port_get_value(
					port.m_plugin, port.m_port, m_commentUri));
				LILV_FOREACH(nodes, itr, props.get())
				{
					const LilvNode* nod = lilv_nodes_get(props.get(), itr);
					m_control->topWidget()->setToolTip(lilv_node_as_string(nod));
					break;
				}
			}
		}
	};

	AutoLilvNode commentUri = uri(LILV_NS_RDFS "comment");
	proc->foreach_port(
		[this, &commentUri, &meAsWidget](const Lv2Ports::PortBase* port)
		{
			if(!lilv_port_has_property(port->m_plugin, port->m_port,
										uri(LV2_PORT_PROPS__notOnGUI).get()))
			{
				SetupTheWidget setup;
				setup.m_parent = meAsWidget;
				setup.m_commentUri = commentUri.get();
				port->accept(setup);

				if (setup.m_control)
				{
					addControl(meAsWidget, setup.m_control,
						lilv_node_as_string(lilv_port_get_symbol(
							port->m_plugin, port->m_port)),
						port->name().toUtf8().data(),
						false);
				}
			}
		});

	HostedPluginActions actions;
	actions.name = [this] {
		if (m_proc == nullptr || m_proc->getPlugin() == nullptr)
		{
			return QString();
		}
		return qStringFromPluginNode(m_proc->getPlugin(),
			lilv_plugin_get_name);
	};
	actions.vendor = [this] {
		if (m_proc == nullptr || m_proc->getPlugin() == nullptr)
		{
			return QString();
		}
		return qStringFromPluginNode(m_proc->getPlugin(),
			lilv_plugin_get_author_name);
	};
	actions.location = [this] {
		return m_proc != nullptr ? m_proc->pluginUri() : QString();
	};
	actions.isProcessIsolated = [this] {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->host() != nullptr
				&& instrument->host()->isProcessIsolated();
		}
		if (auto* controls = dynamic_cast<EffectControls*>(m_proc))
		{
			auto* effect = dynamic_cast<HostedEffect*>(controls->effect());
			return effect != nullptr && effect->host() != nullptr
				&& effect->host()->isProcessIsolated();
		}
		return m_proc != nullptr && m_proc->isRemote();
	};
	actions.hasEditor = [this] { return hasPluginUi(); };
	actions.showEditor = [this] { setUiVisible(true); };
	actions.hideEditor = [this] { setUiVisible(false); };
	actions.isEditorVisible = [this] { return m_uiVisible; };
	actions.isBypassed = [this] {
		return m_proc != nullptr && m_proc->hostedPluginBypassed();
	};
	auto hostedEffect = [this]() -> HostedEffect* {
		auto* controls = dynamic_cast<EffectControls*>(m_proc);
		return controls != nullptr
			? dynamic_cast<HostedEffect*>(controls->effect()) : nullptr;
	};
	auto outputBuses = [this, hostedEffect] {
		std::vector<HostedOutputBus> result;
		PluginHost* host = nullptr;
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			host = instrument->host();
		}
		else if (auto* effect = hostedEffect())
		{
			host = effect->host();
		}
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
	actions.outputBuses = outputBuses;
	actions.secondaryOutputBus = [this, hostedEffect] {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->secondaryOutputBus();
		}
		if (auto* effect = hostedEffect())
		{
			return effect->secondaryOutputBus();
		}
		return -1;
	};
	actions.setSecondaryOutputBus = [this, hostedEffect](int bus) {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			instrument->setSecondaryOutputBus(bus);
		}
		else if (auto* effect = hostedEffect())
		{
			effect->setSecondaryOutputBus(bus);
		}
	};
	actions.secondaryOutputGain = [this, hostedEffect] {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->secondaryOutputGain();
		}
		if (auto* effect = hostedEffect())
		{
			return effect->secondaryOutputGain();
		}
		return 1.0;
	};
	actions.setSecondaryOutputGain = [this, hostedEffect](double gain) {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			instrument->setSecondaryOutputGain(gain);
		}
		else if (auto* effect = hostedEffect())
		{
			effect->setSecondaryOutputGain(gain);
		}
	};
	auto missingResources = [this, hostedEffect] {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->missingExternalResources();
		}
		if (auto* effect = hostedEffect())
		{
			return effect->missingExternalResources();
		}
		return QStringList();
	};
	actions.missingResources = missingResources;
	actions.relocateResource = [this, hostedEffect](const QString& oldPath,
		const QString& newPath, QString* error) {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->relocateExternalResource(oldPath, newPath,
				error);
		}
		if (auto* effect = hostedEffect())
		{
			return effect->relocateExternalResource(oldPath, newPath, error);
		}
		return false;
	};
	actions.portabilityReport = [this, hostedEffect, missingResources] {
		PluginHost* host = nullptr;
		QString displayName;
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			host = instrument->host();
			displayName = instrument->displayName();
		}
		else if (auto* effect = hostedEffect())
		{
			host = effect->host();
			displayName = effect->displayName();
		}
		if (host == nullptr) { return QString(); }
		const auto state = host->saveState();
		const auto size = state.primary.size() + state.secondary.size();
		auto text = QObject::tr("Plugin: %1\nLocation: %2\nState size: %3 KiB")
			.arg(displayName)
			.arg(m_proc->pluginUri())
			.arg(QString::number(size / 1024.0, 'f', 1));
		if (size > 4 * 1024 * 1024)
		{
			text += QObject::tr("\n\nWarning: the embedded state is large.");
		}
		const auto missing = missingResources();
		if (!missing.isEmpty())
		{
			text += QObject::tr("\n\nMissing external files:");
			for (const auto& path : missing) { text += "\n  " + path; }
		}
		return text;
	};
	actions.saveAsDefault = [this, hostedEffect](QString* error) {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->saveAsDefault(error);
		}
		if (auto* effect = hostedEffect())
		{
			return effect->saveAsDefault(error);
		}
		return false;
	};
	actions.storeSnapshot = [this, hostedEffect](int slot) {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->storeSnapshot(slot);
		}
		if (auto* effect = hostedEffect())
		{
			return effect->storeSnapshot(slot);
		}
		return false;
	};
	actions.recallSnapshot = [this, hostedEffect](int slot) {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->recallSnapshot(slot);
		}
		if (auto* effect = hostedEffect())
		{
			return effect->recallSnapshot(slot);
		}
		return false;
	};
	actions.hasSnapshot = [this, hostedEffect](int slot) {
		if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
		{
			return instrument->hasSnapshot(slot);
		}
		if (auto* effect = hostedEffect())
		{
			return effect->hasSnapshot(slot);
		}
		return false;
	};
	actions.inputBuses = [this, hostedEffect] {
		std::vector<HostedOutputBus> result;
		auto* effect = hostedEffect();
		auto* host = effect != nullptr ? effect->host() : nullptr;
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
	actions.sidechainBus = [hostedEffect] {
		auto* effect = hostedEffect();
		return effect != nullptr ? effect->sidechainBus() : 1;
	};
	actions.setSidechainBus = [hostedEffect](int bus) {
		if (auto* effect = hostedEffect()) { effect->setSidechainBus(bus); }
	};
	actions.setBypassed = [this](bool bypassed) {
		if (m_proc != nullptr) { m_proc->setHostedPluginBypassed(bypassed); }
	};
	actions.canReload = [] { return true; };
	actions.reload = [this] {
		if (m_panel != nullptr) { m_panel->clearParameters(); }
		reloadPlugin();
		if (m_panel != nullptr) { m_panel->refresh(); }
	};
	actions.hasHostCrash = [this] { return m_remoteCrashed; };
	actions.hostCrashDetails = [this] {
		if (!m_remoteCrashed) { return QString(); }
		if (m_proc != nullptr)
		{
			PluginHost* host = nullptr;
			if (auto* instrument = dynamic_cast<HostedInstrument*>(m_proc))
			{
				host = instrument->host();
			}
			else if (auto* effect = dynamic_cast<HostedEffect*>(m_proc))
			{
				host = effect->host();
			}
			if (host != nullptr && host->hasHostCrashed())
			{
				const QString details = host->hostCrashDetails();
				if (!details.isEmpty()) { return details; }
			}
		}
		return QObject::tr("The isolated LV2 host process died. "
			"The plugin is silent until it is reloaded.");
	};
	actions.namedPresets = [this] {
		QStringList names;
		if (m_proc != nullptr)
		{
			for (const auto& preset : m_proc->presets())
			{
				names << preset.label;
			}
		}
		return names;
	};
	actions.loadNamedPreset = [this](int index) {
		if (m_proc != nullptr)
		{
			m_proc->loadPreset(static_cast<std::size_t>(index));
		}
	};
	actions.presetCount = [this] {
		return m_proc != nullptr
			? static_cast<int>(m_proc->presets().size()) : 0;
	};
	actions.presetName = [this](int index) {
		if (m_proc == nullptr || index < 0
			|| static_cast<std::size_t>(index) >= m_proc->presets().size())
		{
			return QString();
		}
		return m_proc->presets()[static_cast<std::size_t>(index)].label;
	};
	actions.currentPreset = [this] {
		return m_proc != nullptr ? m_proc->presetIndex() : -1;
	};
	actions.selectPreset = [this](int index) {
		if (m_proc == nullptr || index < 0)
		{
			return;
		}
		if (!m_proc->loadPreset(static_cast<std::size_t>(index)))
		{
			qWarning() << "Could not load LV2 preset" << index;
		}
		if (m_panel != nullptr) { m_panel->refresh(); }
	};
	actions.hasHelp = [this] { return m_helpWindow != nullptr; };
	actions.showHelp = [this](bool show) { toggleHelp(show); };

	m_panel = new HostedPluginPanel(actions, [this] {
		std::vector<HostedParameterEntry> entries;
		if (m_proc == nullptr)
		{
			return entries;
		}
		m_proc->foreach_port([&entries](const Lv2Ports::PortBase* port) {
			if (port->m_flow != Lv2Ports::Flow::Input)
			{
				return;
			}
			const auto* control = Lv2Ports::dcast<Lv2Ports::Control>(port);
			if (control == nullptr || !control->m_connectedModel)
			{
				return;
			}
			QString name = port->name();
			if (name.isEmpty() && port->m_port != nullptr)
			{
				const LilvNode* symbol =
					lilv_port_get_symbol(port->m_plugin, port->m_port);
				if (symbol != nullptr)
				{
					name = QString::fromUtf8(lilv_node_as_string(symbol));
				}
			}
			HostedParameterEntry entry;
			entry.name = name;
			entry.unit = control->unit();
			entry.model = control->m_connectedModel.get();
			entry.automated =
				control->m_connectedModel->isAutomatedOrControlled();
			if (!entry.unit.isEmpty())
			{
				auto* model = entry.model;
				const QString unit = entry.unit;
				entry.format = [model, unit](double value)
				{
					return model->displayValue(static_cast<float>(value))
						+ ' ' + unit;
				};
			}
			entries.push_back(std::move(entry));
		});
		return entries;
	}, meAsWidget);
	addFullWidthWidget(m_panel);
	QObject::connect(m_panel, &HostedPluginPanel::parametersVisibleChanged,
		meAsWidget, [meAsWidget] {
			if (auto* layout = meAsWidget->layout())
			{
				layout->invalidate();
			}
			meAsWidget->updateGeometry();
		});
	setControlsVisible(false);
	m_panel->refresh();
}




Lv2ProcView::~Lv2ProcView()
{
	if (m_proc)
	{
		m_proc->setViewDetacher(nullptr);
		m_proc = nullptr;
	}
	destroyUi();
	closeHelpWindow();
}




bool Lv2ProcView::hasPluginUi() const
{
#ifdef LMMS_HAVE_SUIL
	if (!m_proc || !Lv2Manager::wantUi())
	{
		return false;
	}

	if (Lv2Manager::pluginUiIsUnstable(m_proc->pluginUri())
		&& !qEnvironmentVariableIsSet("LMMS_ENABLE_UNSTABLE_LV2_UI"))
	{
		return false;
	}

	if (EditorPlatform::preferredPresentation() != EditorPresentation::X11Window)
	{
		return false;
	}

	LilvUIs* uis = m_proc->getUis();
	if (!uis)
	{
		return false;
	}

	AutoLilvNode hostType = uri(LV2_UI__X11UI);
	LILV_FOREACH(uis, it, uis)
	{
		const LilvUI* ui = lilv_uis_get(uis, it);
		const LilvNode* uiType = nullptr;
		if (lilv_ui_is_supported(ui, suil_ui_supported, hostType.get(), &uiType))
		{
			return true;
		}
	}
#endif // LMMS_HAVE_SUIL
	return false;
}




bool Lv2ProcView::pluginHasUis() const
{
	if (!m_proc)
	{
		return false;
	}
	LilvUIs* uis = m_proc->getUis();
	return uis != nullptr && lilv_uis_size(uis) > 0;
}




QString Lv2ProcView::uiUnavailableHint() const
{
#ifdef LMMS_HAVE_SUIL
	if (!m_proc)
	{
		return QObject::tr("No plugin selected.");
	}
	if (!Lv2Manager::wantUi())
	{
		return QObject::tr("Plugin interfaces are disabled in the settings.");
	}
	if (Lv2Manager::pluginUiIsUnstable(m_proc->pluginUri())
		&& !qEnvironmentVariableIsSet("LMMS_ENABLE_UNSTABLE_LV2_UI"))
	{
		return QObject::tr("The interface of this plugin is known to be "
			"unstable, so LMMS does not open it. Set "
			"LMMS_ENABLE_UNSTABLE_LV2_UI=1 to try it anyway.");
	}
	if (EditorPlatform::preferredPresentation() != EditorPresentation::X11Window)
	{
		return EditorPlatform::unavailableReason();
	}
	return QObject::tr("This plugin has no interface that LMMS can display.");
#else
	return QObject::tr("LMMS was built without suil, so plugin "
		"interfaces are not available.");
#endif
}




void Lv2ProcView::createUi()
{
#ifdef LMMS_HAVE_SUIL
	if (m_uiInstance || !m_proc || !hasPluginUi())
	{
		return;
	}

	if (m_proc->isRemote())
	{
		createRemoteUi();
		return;
	}

	LilvUIs* uis = m_proc->getUis();
	AutoLilvNode hostType = uri(LV2_UI__X11UI);
	const LilvUI* ui = nullptr;
	const LilvNode* uiType = nullptr;
	LILV_FOREACH(uis, it, uis)
	{
		const LilvUI* candidate = lilv_uis_get(uis, it);
		const LilvNode* candidateType = nullptr;
		if (lilv_ui_is_supported(candidate, suil_ui_supported, hostType.get(), &candidateType))
		{
			ui = candidate;
			uiType = candidateType;
			break;
		}
	}

	if (!ui)
	{
		return;
	}

	Lv2Manager* mgr = Engine::getLv2Manager();
	AutoLilvNode fixedSize = uri(LV2_UI__fixedSize);
	AutoLilvNodes fixedSizeNodes = mgr->findNodes(
		lilv_ui_get_uri(ui), fixedSize.get(), nullptr);
	m_uiResizable = !fixedSizeNodes
		|| lilv_nodes_size(fixedSizeNodes.get()) == 0;

#if defined(LMMS_BUILD_LINUX)
	if (g_previousXErrorHandler == nullptr)
	{
		g_previousXErrorHandler = XSetErrorHandler(lmmsXErrorHandler);
	}
#endif

	WId parentId = 0;
#if defined(LMMS_BUILD_LINUX)
	// The UI always opens as a standalone X11/XWayland window. Embedding it
	// in a Qt widget was removed: the plugin UIs take `instance-access`, and
	// the isolated host will run the UI in the plugin process anyway.
	m_x11Window = new X11EditorWindow(m_pluginWidget);
	X11EditorWindow::Options x11Options;
	x11Options.title = qStringFromPluginNode(m_proc->getPlugin(),
		lilv_plugin_get_name);
	x11Options.x = 100;
	x11Options.y = 100;
	x11Options.width = 900;
	x11Options.height = 700;
	x11Options.borderWidth = 1;
	x11Options.screenBorderColors = true;
	if (!m_x11Window->open(x11Options))
	{
		qWarning() << "Could not create an X11 window for the LV2 UI";
		delete m_x11Window;
		m_x11Window = nullptr;
		return;
	}
	m_x11Window->closeRequested = [this] { setUiVisible(false); };
	m_x11Window->destroyed = [this] {
		QTimer::singleShot(0, m_pluginWidget, [this] { destroyUi(); });
	};
	m_x11Window->resized = [this](int width, int height) {
		onWindowResized(width, height);
	};
	parentId = static_cast<WId>(m_x11Window->window());
#else
	return;
#endif

	if (parentId == 0)
	{
		qWarning() << "Could not create a native window for the LV2 UI";
		destroyUi();
		return;
	}

	m_uiHost = suil_host_new(
		[](void* handle, uint32_t port, uint32_t size, uint32_t protocol, const void* buffer)
		{
			static_cast<Lv2ProcView*>(handle)->writeToPlugin(port, size, protocol, buffer);
		},
		[](void* handle, const char* symbol) -> uint32_t
		{
			return static_cast<Lv2ProcView*>(handle)->indexOfPort(symbol);
		},
		nullptr, nullptr);
	if (!m_uiHost)
	{
		qWarning() << "Could not create the LV2 UI host";
		destroyUi();
		return;
	}

	suil_host_set_touch_func(m_uiHost,
		[](void* handle, uint32_t port, bool grabbed)
		{
			static_cast<Lv2ProcView*>(handle)->touchPort(port, grabbed);
		});

	m_parentFeature = LV2_Feature{
		LV2_UI__parent,
		reinterpret_cast<void*>(static_cast<uintptr_t>(parentId))
	};
	m_instanceFeature = LV2_Feature{
		LV2_INSTANCE_ACCESS_URI,
		const_cast<void*>(lilv_instance_get_handle(
			m_proc->getInstanceForInstanceFeatureOnly()))
	};
	m_dataFeature = LV2_Feature{
		LV2_DATA_ACCESS_URI,
		m_proc->extdataFeature()
	};
	m_resize.handle = this;
	m_resize.ui_resize = [](LV2UI_Handle handle, int width, int height) -> int
	{
		return static_cast<Lv2ProcView*>(handle)->resizeUiRequest(width, height);
	};
	m_resizeFeature = LV2_Feature{LV2_UI__resize, &m_resize};

	// Hand the plugin the interface scale when it supports it. A UI that
	// honours ui:scaleFactor renders a larger canvas; UIs that ignore it keep
	// their natural size (same as VST2). LMMS_PLUGIN_UI_SCALE can override.
	m_uiScale = static_cast<float>(
		gui::pluginUiScale("LMMS_LV2_UI_SCALE"));
	m_uiSampleRate = static_cast<float>(
		Engine::audioEngine()->outputSampleRate());
	const LV2_URID floatType = mgr->uridMap().map(LV2_ATOM__Float);
	m_uiOptions[0] = LV2_Options_Option{
		LV2_OPTIONS_INSTANCE, 0,
		mgr->uridMap().map(LV2_UI__scaleFactor),
		sizeof(float), floatType, &m_uiScale
	};
	m_uiOptions[1] = LV2_Options_Option{
		LV2_OPTIONS_INSTANCE, 0,
		mgr->uridMap().map(LV2_PARAMETERS__sampleRate),
		sizeof(float), floatType, &m_uiSampleRate
	};
	m_uiOptions[2] = LV2_Options_Option{
		LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr
	};
	m_uiOptionsFeature = LV2_Feature{LV2_OPTIONS__options, m_uiOptions};

	const LV2_Feature* features[] = {
		&m_parentFeature,
		&m_instanceFeature,
		&m_dataFeature,
		&m_resizeFeature,
		&m_uiOptionsFeature,
		m_proc->mapFeature(),
		m_proc->unmapFeature(),
		nullptr
	};

	AutoLilvPtr<char> bundlePath(lilv_file_uri_parse(
		lilv_node_as_uri(lilv_ui_get_bundle_uri(ui)), nullptr));
	AutoLilvPtr<char> binaryPath(lilv_file_uri_parse(
		lilv_node_as_uri(lilv_ui_get_binary_uri(ui)), nullptr));

	// Zyn Fusion loads qml/ and libzest.so relative to the working directory.
	// Switch to its asset root while the UI is created and updated.
	const QString dataRoot = findUiDataRoot(
		QString::fromLocal8Bit(bundlePath.get()));
	m_uiDataRoot = dataRoot;
	CurrentDirGuard cwdGuard(m_uiDataRoot);

	m_uiInstance = suil_instance_new(
		m_uiHost,
		this,
		LV2_UI__X11UI,
		m_proc->pluginUri(),
		lilv_node_as_uri(lilv_ui_get_uri(ui)),
		uiType ? lilv_node_as_uri(uiType) : LV2_UI__X11UI,
		bundlePath.get(),
		binaryPath.get(),
		features);

	if (!m_uiInstance)
	{
		qWarning() << "Could not instantiate the LV2 UI for"
			<< m_proc->pluginUri();
		destroyUi();
		return;
	}

	// UIs that expose opts:interface (Surge XT, ZynAddSubFX, ...) take the
	// scale through its set() function instead of the instantiation options.
	const auto* options = static_cast<const LV2_Options_Interface*>(
		suil_instance_extension_data(m_uiInstance, LV2_OPTIONS__interface));
	if (options != nullptr)
	{
		if (options->set != nullptr)
		{
			float factor = m_uiScale;
			LV2_Options_Option scaleOptions[2] = {
				{LV2_OPTIONS_INSTANCE, 0,
					mgr->uridMap().map(LV2_UI__scaleFactor),
					sizeof(float), mgr->uridMap().map(LV2_ATOM__Float),
					&factor},
				{LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr}
			};
			options->set(suil_instance_get_handle(m_uiInstance),
				scaleOptions);
		}
	}

	// DrumGizmo and other UIs request their natural size from inside
	// suil_instance_new(), before m_uiInstance existed. Apply that request now;
	// otherwise the UI stays at the 1x1 size of its initial X11 window.
	if (m_pendingUiWidth > 0 && m_pendingUiHeight > 0)
	{
		const int width = m_pendingUiWidth;
		const int height = m_pendingUiHeight;
		m_pendingUiWidth = 0;
		m_pendingUiHeight = 0;
		applyUiResize(width, height);
	}

	m_uiShow = static_cast<const LV2UI_Show_Interface*>(
		suil_instance_extension_data(m_uiInstance, LV2_UI__showInterface));
	if (m_uiShow && m_uiShow->show)
	{
		m_uiShow->show(suil_instance_get_handle(m_uiInstance));
	}
	// Repeat after show(): some UIs (ZynAddSubFX) only apply the scale once
	// their window exists.
	if (const auto* options = static_cast<const LV2_Options_Interface*>(
			suil_instance_extension_data(m_uiInstance,
				LV2_OPTIONS__interface)))
	{
		if (options->set != nullptr)
		{
			float factor = m_uiScale;
			LV2_Options_Option scaleOptions[2] = {
				{LV2_OPTIONS_INSTANCE, 0,
					mgr->uridMap().map(LV2_UI__scaleFactor),
					sizeof(float), mgr->uridMap().map(LV2_ATOM__Float),
					&factor},
				{LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr}
			};
			options->set(suil_instance_get_handle(m_uiInstance),
				scaleOptions);
		}
	}

	m_proc->connectToPluginEvents();

	resizeUiToPlugin();
	QTimer::singleShot(200, m_pluginWidget, [this] { resizeUiToPlugin(); });
	QTimer::singleShot(1000, m_pluginWidget, [this] { resizeUiToPlugin(); });

	m_uiTimer = new QTimer(m_pluginWidget);
	QObject::connect(m_uiTimer, &QTimer::timeout, m_pluginWidget, [this] {
		updateUi();
	});
	m_uiTimer->start(33);
	m_uiVisible = true;
#endif // LMMS_HAVE_SUIL
}




void Lv2ProcView::createRemoteUi()
{
	auto* client = m_proc ? m_proc->remoteClient() : nullptr;
	if (client == nullptr)
	{
		return;
	}

	const float scale = static_cast<float>(
		gui::pluginUiScale("LMMS_LV2_UI_SCALE"));
	if (!client->showUi(scale))
	{
		qWarning() << "Could not show the remote LV2 UI";
		return;
	}

	m_uiVisible = true;
	if (!m_uiTimer)
	{
		m_uiTimer = new QTimer(m_pluginWidget);
		QObject::connect(m_uiTimer, &QTimer::timeout, m_pluginWidget,
			[this] { updateUi(); });
		m_uiTimer->start(100);
	}
	updateToggleButton();
}




void Lv2ProcView::connectRemoteClient()
{
	auto* client = m_proc ? m_proc->remoteClient() : nullptr;
	if (!client)
	{
		return;
	}

	// Lv2ProcView is not a QObject; use the hosting widget as context so the
	// connections die with the plugin view.
	QObject::connect(client, &Lv2HostClient::crashed, m_pluginWidget,
		[this] { onRemoteCrashed(); });
	QObject::connect(client, &Lv2HostClient::uiClosed, m_pluginWidget,
		[this] { onRemoteUiClosed(); });
}




void Lv2ProcView::onRemoteCrashed()
{
	m_remoteCrashed = true;
	destroyUi();
	updateToggleButton();
	if (m_panel != nullptr) { m_panel->refresh(); }
}




void Lv2ProcView::onRemoteUiClosed()
{
	m_uiVisible = false;
	updateToggleButton();
}




void Lv2ProcView::reloadPlugin()
{
	if (!m_proc)
	{
		return;
	}

	const bool wasVisible = m_uiVisible;
	destroyUi();
	m_remoteCrashed = false;
	m_proc->reload();
	connectRemoteClient();

	if (wasVisible)
	{
		createUi();
	}
	updateToggleButton();
	if (m_panel != nullptr) { m_panel->refresh(); }
}




void Lv2ProcView::destroyUi()
{
#ifdef LMMS_HAVE_SUIL
	if (m_proc && m_proc->isRemote())
	{
		if (auto* client = m_proc->remoteClient())
		{
			client->destroyUi();
		}
		if (m_uiTimer)
		{
			m_uiTimer->stop();
			delete m_uiTimer;
			m_uiTimer = nullptr;
		}
		m_uiVisible = false;
		updateToggleButton();
		return;
	}

	CurrentDirGuard cwdGuard(m_uiDataRoot);
	if (m_proc)
	{
		m_proc->setUiActive(false);
	}
	m_uiVisible = false;

	if (m_uiShow && m_uiShow->hide && m_uiInstance)
	{
		m_uiShow->hide(suil_instance_get_handle(m_uiInstance));
	}
	m_uiShow = nullptr;
	m_uiResizable = true;
	m_pendingUiWidth = 0;
	m_pendingUiHeight = 0;
	m_lastUiWidth = 0;
	m_lastUiHeight = 0;

	if (m_uiTimer)
	{
		m_uiTimer->stop();
		delete m_uiTimer;
		m_uiTimer = nullptr;
	}
	if (m_uiInstance)
	{
		suil_instance_free(m_uiInstance);
		m_uiInstance = nullptr;
	}
	if (m_uiHost)
	{
		suil_host_free(m_uiHost);
		m_uiHost = nullptr;
	}
#if defined(LMMS_BUILD_LINUX)
	if (m_x11Window)
	{
		m_x11Window->close();
		delete m_x11Window;
		m_x11Window = nullptr;
	}
#endif
	updateToggleButton();
#endif // LMMS_HAVE_SUIL
}




void Lv2ProcView::resizeUiToPlugin()
{
#ifdef LMMS_HAVE_SUIL
	if (!m_uiInstance)
	{
		return;
	}

#if defined(LMMS_BUILD_LINUX)
	if (m_x11Window && m_x11Window->isOpen())
	{
		Display* dpy = static_cast<Display*>(m_x11Window->display());
		XWindowAttributes attr{};
		const auto widget = reinterpret_cast<uintptr_t>(
			suil_instance_get_widget(m_uiInstance));
		if (widget
			&& XGetWindowAttributes(dpy, static_cast<::Window>(widget), &attr)
			&& attr.width > 0 && attr.height > 0)
		{
			int widgetWidth = attr.width;
			int widgetHeight = attr.height;
			// Some UIs are still 1x1 until the host applies the size they
			// requested from inside suil_instance_new().
			if ((widgetWidth <= 1 || widgetHeight <= 1)
				&& m_lastUiWidth > 1 && m_lastUiHeight > 1)
			{
				widgetWidth = m_lastUiWidth;
				widgetHeight = m_lastUiHeight;
				resizePluginChild(widgetWidth, widgetHeight);
			}
			// Keep the outer window on screen even if the plugin asks for a
			// larger size. Resizable UIs are told to use the clamped size.
			const int maxWidth =
				std::max(m_x11Window->displayWidth() - 80, 320);
			const int maxHeight =
				std::max(m_x11Window->displayHeight() - 120, 240);
			const int windowWidth = std::min(widgetWidth, maxWidth);
			const int windowHeight = std::min(widgetHeight, maxHeight);
			if (qEnvironmentVariableIsSet("LMMS_LV2_UI_DIAGNOSTICS"))
			{
				qWarning("[lv2-ui] widget %dx%d -> window %dx%d",
					widgetWidth, widgetHeight, windowWidth, windowHeight);
			}
			m_x11Window->resize(windowWidth, windowHeight);
			if (m_uiResizable
				&& (windowWidth != widgetWidth || windowHeight != widgetHeight))
			{
				resizePluginChild(windowWidth, windowHeight);
			}
			m_lastUiWidth = windowWidth;
			m_lastUiHeight = windowHeight;

			if (!m_uiResizable)
			{
				m_x11Window->setFixedSize(windowWidth, windowHeight);
			}
		}
		return;
	}
#endif // LMMS_BUILD_LINUX
#endif // LMMS_HAVE_SUIL
}




int Lv2ProcView::resizeUiRequest(int width, int height)
{
#ifdef LMMS_HAVE_SUIL
	if (width <= 0 || height <= 0)
	{
		return 1;
	}

	// Some UIs request a size from inside suil_instance_new(). Remember it and
	// apply it once the instance exists; the initial X11 window is only 1x1.
	if (!m_uiInstance)
	{
		m_pendingUiWidth = width;
		m_pendingUiHeight = height;
		return 0;
	}

	// Ignore the notification a UI sends after the host already applied its
	// requested size; otherwise host and UI keep resizing each other.
	if (width == m_lastUiWidth && height == m_lastUiHeight)
	{
		return 0;
	}

	if (QThread::currentThread() != m_pluginWidget->thread())
	{
		QMetaObject::invokeMethod(m_pluginWidget,
			[this, width, height] { applyUiResize(width, height); },
			Qt::QueuedConnection);
		return 0;
	}

	applyUiResize(width, height);
	return 0;
#else
	Q_UNUSED(width);
	Q_UNUSED(height);
	return 1;
#endif
}




void Lv2ProcView::applyUiResize(int width, int height)
{
#if defined(LMMS_BUILD_LINUX) && defined(LMMS_HAVE_SUIL)
	if (m_x11Window && m_x11Window->isOpen())
	{
		const QSize applied =
			m_x11Window->resizeClamped(width, height, 80, 120);
		if (qEnvironmentVariableIsSet("LMMS_LV2_UI_DIAGNOSTICS"))
		{
			qWarning("[lv2-ui] ui_resize requested %dx%d, applied %dx%d",
				width, height, applied.width(), applied.height());
		}
		m_lastUiWidth = applied.width();
		m_lastUiHeight = applied.height();
		return;
	}
#else
	Q_UNUSED(width);
	Q_UNUSED(height);
#endif
}




#if defined(LMMS_BUILD_LINUX) && defined(LMMS_HAVE_SUIL)
void Lv2ProcView::onWindowResized(int width, int height)
{
	if (!m_x11Window || !m_uiInstance)
	{
		return;
	}
	if (width <= 0 || height <= 0
		|| (width == m_lastUiWidth && height == m_lastUiHeight))
	{
		return;
	}
	if (m_uiResizable)
	{
		resizePluginChild(width, height);
	}
	else if (m_lastUiWidth > 0 && m_lastUiHeight > 0)
	{
		m_x11Window->resize(m_lastUiWidth, m_lastUiHeight);
	}
}


void Lv2ProcView::resizePluginChild(int width, int height)
{
	if (!m_uiInstance)
	{
		return;
	}
	width = clampUiDimension(width, 16384);
	height = clampUiDimension(height, 16384);
	bool ownDisplay = false;
	Display* dpy = m_x11Window
		? static_cast<Display*>(m_x11Window->display()) : nullptr;
	if (!dpy)
	{
		dpy = XOpenDisplay(nullptr);
		ownDisplay = true;
	}
	if (!dpy)
	{
		return;
	}
	const auto widget = reinterpret_cast<::Window>(
		suil_instance_get_widget(m_uiInstance));
	if (widget && (!m_x11Window || widget != m_x11Window->window()))
	{
		XResizeWindow(dpy, widget, static_cast<unsigned>(width),
			static_cast<unsigned>(height));
		XFlush(dpy);
	}
	m_lastUiWidth = width;
	m_lastUiHeight = height;
	if (ownDisplay) { XCloseDisplay(dpy); }
}
#endif


void Lv2ProcView::touchPort(uint32_t portIndex, bool grabbed)
{
	Q_UNUSED(portIndex);
	Q_UNUSED(grabbed);
}




void Lv2ProcView::updateUi()
{
#ifdef LMMS_HAVE_SUIL
	if (m_proc && m_proc->isRemote())
	{
		if (auto* client = m_proc->remoteClient())
		{
			client->poll();
			if (m_uiVisible && !client->isUiOpen())
			{
				m_uiVisible = false;
			}
		}
		updateToggleButton();
		return;
	}

	if (!m_uiInstance || !m_proc)
	{
		return;
	}

	CurrentDirGuard cwdGuard(m_uiDataRoot);

	for (auto& event : m_proc->takeUiEvents())
	{
		suil_instance_port_event(m_uiInstance, event.index,
			static_cast<uint32_t>(event.data.size()), event.protocol,
			event.data.empty() ? nullptr : event.data.data());
	}

	for (std::size_t i = 0; i < m_proc->portNum(); ++i)
	{
		const auto* port = m_proc->port(i);
		if (!port || port->m_type != Lv2Ports::Type::Control)
		{
			continue;
		}

		const auto* ctrl = Lv2Ports::dcast<Lv2Ports::Control>(port);
		if (!ctrl)
		{
			continue;
		}

		float value = ctrl->m_val;
		suil_instance_port_event(m_uiInstance, static_cast<uint32_t>(i),
			sizeof(float), 0, &value);
	}

	const auto* idle = static_cast<const LV2UI_Idle_Interface*>(
		suil_instance_extension_data(m_uiInstance, LV2_UI__idleInterface));
	if (idle && idle->idle)
	{
		if (idle->idle(suil_instance_get_handle(m_uiInstance)) != 0
			&& m_uiVisible)
		{
			// The UI closed itself. Keep the instance alive so it can be
			// reopened with the Show GUI button.
			setUiVisible(false);
		}
	}
#endif // LMMS_HAVE_SUIL
}




void Lv2ProcView::writeToPlugin(uint32_t portIndex, uint32_t bufferSize,
	uint32_t protocol, const void* buffer)
{
	if (m_proc)
	{
		m_proc->writeUiEvent(portIndex, protocol, bufferSize, buffer);
	}
}




uint32_t Lv2ProcView::indexOfPort(const char* symbol)
{
	if (!m_proc || !symbol)
	{
		return LV2UI_INVALID_PORT_INDEX;
	}

	const auto id = m_proc->getIdOfPort(symbol);
	return id == static_cast<std::size_t>(-1)
		? LV2UI_INVALID_PORT_INDEX
		: static_cast<uint32_t>(id);
}




void Lv2ProcView::toggleUI()
{
#ifdef LMMS_HAVE_SUIL
	if (m_uiInstance)
	{
		// Keep the native UI instance alive and only hide/show it. Some UIs
		// (e.g. Pianoteq) do not survive repeated destruction/re-creation.
		setUiVisible(!m_uiVisible);
	}
	else
	{
		createUi();
	}

	updateToggleButton();
#endif
}




void Lv2ProcView::setUiVisible(bool visible)
{
#ifdef LMMS_HAVE_SUIL
	if (m_proc && m_proc->isRemote())
	{
		if (m_uiVisible == visible)
		{
			return;
		}
		if (auto* client = m_proc->remoteClient())
		{
			if (visible)
			{
				client->showUi(static_cast<float>(
					gui::pluginUiScale("LMMS_LV2_UI_SCALE")));
			}
			else
			{
				client->hideUi();
			}
		}
		m_uiVisible = visible;
		updateToggleButton();
		return;
	}

	if (!m_uiInstance || m_uiVisible == visible)
	{
		return;
	}
	m_uiVisible = visible;

	if (m_uiShow)
	{
		if (visible && m_uiShow->show)
		{
			m_uiShow->show(suil_instance_get_handle(m_uiInstance));
		}
		else if (!visible && m_uiShow->hide)
		{
			m_uiShow->hide(suil_instance_get_handle(m_uiInstance));
		}
	}

#if defined(LMMS_BUILD_LINUX)
	if (m_x11Window && m_x11Window->isOpen())
	{
		if (visible)
		{
			m_x11Window->show();
			resizeUiToPlugin();
		}
		else
		{
			m_x11Window->hide();
		}
		updateToggleButton();
		return;
	}
#endif

	updateToggleButton();
#endif // LMMS_HAVE_SUIL
}


void Lv2ProcView::updateToggleButton()
{
	if (!m_toggleUIButton)
	{
		return;
	}
	if (m_remoteCrashed)
	{
		m_toggleUIButton->setEnabled(false);
		m_toggleUIButton->setText(QObject::tr("Plugin crashed"));
		m_toggleUIButton->setToolTip(QObject::tr(
			"Use Reload Plugin to recreate the isolated host"));
		return;
	}
	const bool available = hasPluginUi();
	m_toggleUIButton->setEnabled(available);
	m_toggleUIButton->setText(QObject::tr("Show GUI"));
	m_toggleUIButton->setToolTip(available
		? QObject::tr("Open or close the plugin's own interface")
		: uiUnavailableHint());
	QSignalBlocker blocker(m_toggleUIButton);
	m_toggleUIButton->setChecked(m_uiVisible);
}




void Lv2ProcView::toggleHelp(bool visible)
{
	if (m_helpWindow)
	{
		if (visible) { m_helpWindow->show(); m_helpWindow->raise(); }
		else { m_helpWindow->hide(); }
	}
}




void Lv2ProcView::closeHelpWindow()
{
	if (m_helpWindow) { m_helpWindow->close(); }
}




void Lv2ProcView::modelChanged(Lv2Proc *proc)
{
	// reconnect models
	if (m_toggleUIButton)
	{
		QSignalBlocker blocker(m_toggleUIButton);
#ifdef LMMS_HAVE_SUIL
		m_toggleUIButton->setChecked(m_uiInstance != nullptr);
#else
		m_toggleUIButton->setChecked(m_uiVisible);
#endif
	}

	ModelGroupView::modelChanged(proc);
}




AutoLilvNode Lv2ProcView::uri(const char *uriStr)
{
	return Engine::getLv2Manager()->uri(uriStr);
}




void Lv2ProcView::onHelpWindowClosed()
{
	m_helpButton->setChecked(true);
}




HelpWindowEventFilter::HelpWindowEventFilter(Lv2ProcView* viewBase) :
	m_procView(viewBase) {}



bool HelpWindowEventFilter::eventFilter(QObject* , QEvent* event)
{
	if (event->type() == QEvent::Close) {
		m_procView->m_helpButton->setChecked(false);
		return true;
	}
	return false;
}


} // namespace lmms::gui


#endif // LMMS_HAVE_LV2
