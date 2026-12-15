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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA.
 *
 */

#include "Vst3EffectControlDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "AutomatableModel.h"
#include "ConfigManager.h"
#include "HostedPluginPanel.h"
#include "Knob.h"
#include "Vst3Effect.h"
#include "Vst3EffectControls.h"
#include "Vst3EditorWindow.h"
#include "Vst3Host.h"

namespace lmms::gui
{

Vst3EffectControlDialog::Vst3EffectControlDialog(Vst3EffectControls* controls) :
	EffectControlDialog(controls),
	m_controls(controls)
{
	setMinimumSize(QSize(480, 360));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	auto* layout = new QVBoxLayout(this);

	const auto name = controls->pluginName().isEmpty()
		? tr("No VST3 plugin loaded")
		: controls->pluginName();
	layout->addWidget(new QLabel(tr("Plugin: %1").arg(name), this));

	if (!controls->pluginVendor().isEmpty())
	{
		layout->addWidget(new QLabel(tr("Vendor: %1").arg(controls->pluginVendor()), this));
	}

	auto* crashRow = new QHBoxLayout();
	m_crashLabel = new QLabel(this);
	m_crashLabel->setWordWrap(true);
	{
		QFont font = m_crashLabel->font();
		font.setBold(true);
		m_crashLabel->setFont(font);
	}
	m_crashLabel->setStyleSheet(QStringLiteral("color: #d9534f;"));
	m_crashLabel->setText(tr(
		"The plugin host crashed. Audio is silent until you reload it."));
	m_crashLabel->setVisible(false);
	crashRow->addWidget(m_crashLabel, 1);
	m_crashReloadButton = new QPushButton(tr("Reload"), this);
	m_crashReloadButton->setVisible(false);
	crashRow->addWidget(m_crashReloadButton);
	m_crashDetailsButton = new QPushButton(tr("Details..."), this);
	m_crashDetailsButton->setVisible(false);
	crashRow->addWidget(m_crashDetailsButton);
	layout->addLayout(crashRow);
	connect(m_crashReloadButton, &QPushButton::clicked, this, [this] {
		auto* effect = m_controls != nullptr ? m_controls->effect() : nullptr;
		if (effect == nullptr) { return; }
		effect->reloadPlugin();
		m_controls->refreshParameters();
		refreshProgramUnit();
		updateCrashStatus();
	});
	connect(m_crashDetailsButton, &QPushButton::clicked, this, [this] {
		auto* effect = m_controls != nullptr
			? m_controls->effect() : nullptr;
		const QString details = effect != nullptr
			? effect->crashDetails() : QString();
		showPluginCrashDetails(this, details);
	});
	m_statusTimer = new QTimer(this);
	m_statusTimer->setInterval(1000);
	connect(m_statusTimer, &QTimer::timeout, this, [this] {
		updateCrashStatus();
		refreshProgramUnit();
	});
	m_statusTimer->start();

	auto* presetRow = new QHBoxLayout();
	presetRow->addWidget(new QLabel(tr("Preset"), this));
	auto* loadButton = new QPushButton(tr("Load..."), this);
	auto* saveButton = new QPushButton(tr("Save..."), this);
	auto* browseButton = new QPushButton(tr("Browse..."), this);
	loadButton->setToolTip(tr("Load a VST3 preset file"));
	saveButton->setToolTip(tr("Save the current state as a VST3 preset"));
	browseButton->setToolTip(tr("Browse and load VST3 presets"));
	presetRow->addWidget(loadButton);
	presetRow->addWidget(saveButton);
	presetRow->addWidget(browseButton);
	presetRow->addStretch();
	layout->addLayout(presetRow);
	connect(loadButton, &QPushButton::clicked, this,
		[this] { openPresetFile(); });
	connect(saveButton, &QPushButton::clicked, this,
		[this] { savePresetFile(); });
	connect(browseButton, &QPushButton::clicked, this,
		[this] { browsePresets(); });

	if (controls->host() != nullptr && controls->host()->inputBuses().size() > 1)
	{
		layout->addWidget(new QLabel(tr("Sidechain input bus"), this));
		auto* sidechainBox = new QComboBox(this);
		for (int bus = 1;
			bus < static_cast<int>(controls->host()->inputBuses().size()); ++bus)
		{
			sidechainBox->addItem(tr("Input %1").arg(bus + 1), bus);
		}
		sidechainBox->setCurrentIndex(std::max(0,
			sidechainBox->findData(controls->sidechainBus())));
		connect(sidechainBox,
			QOverload<int>::of(&QComboBox::currentIndexChanged),
			controls, [controls, sidechainBox](int) {
				controls->setSidechainBus(
					sidechainBox->currentData().toInt());
			});
		layout->addWidget(sidechainBox);
	}

	auto* bypass = new QCheckBox(tr("Bypass"), this);
	bypass->setToolTip(tr(
		"Skip the plugin's DSP while keeping it and its state loaded."));
	bypass->setChecked(controls->isBypassed());
	connect(bypass, &QCheckBox::toggled, controls,
		&Vst3EffectControls::setBypassed);
	layout->addWidget(bypass);

	if (auto* host = controls->host(); host != nullptr && host->hasEditor())
	{
		m_guiButton = new QPushButton(tr("Show GUI"), this);
		m_guiButton->setCheckable(true);
		const bool editorSupported = Vst3EditorWindow::isSupported(host);
		m_guiButton->setEnabled(editorSupported);
		if (!editorSupported)
		{
			m_guiButton->setToolTip(
				tr("The VST3 editor requires X11 or an XWayland display."));
		}
		connect(m_guiButton, &QPushButton::toggled, this,
			[this, controls](bool show) {
			if (!show)
			{
				if (m_editorWindow != nullptr)
				{
					m_editorWindow->close();
				}
				return;
			}
			if (m_editorWindow != nullptr)
			{
				m_editorWindow->raiseEditor();
				m_editorWindow->activateEditor();
				return;
			}
			auto* window = Vst3EditorWindow::open(
				controls->host(), this, controls->pluginName());
			m_editorWindow = window;
			connect(window, &QObject::destroyed, this, [this] {
				if (m_guiButton != nullptr)
				{
					QSignalBlocker blocker(m_guiButton);
					m_guiButton->setChecked(false);
				}
			});
		});
		layout->addWidget(m_guiButton);
	}
	else
	{
		layout->addWidget(new QLabel(tr("This VST3 plugin has no editor."), this));
	}

	const auto& models = controls->parameterModels();
	if (models.count() == 0)
	{
		layout->addWidget(new QLabel(tr("No automatable parameters reported."), this));
	}
	else
	{
		layout->addWidget(new QLabel(tr("Parameters: %1")
			.arg(models.count()), this));

		auto* scrollArea = new QScrollArea(this);
		scrollArea->setWidgetResizable(true);
		auto* parameterWidget = new QWidget(scrollArea);
		auto* grid = new QGridLayout(parameterWidget);
		const int shown = std::min(models.count(), 64);
		for (int index = 0; index < shown; ++index)
		{
			auto* const parameter = models.model(index);
			if (parameter == nullptr)
			{
				continue;
			}
			const auto& info = models.parameter(index);
			auto* knob = new Knob(KnobType::Bright26, info.name, parameterWidget);
			knob->setModel(parameter);
			knob->setHintText(info.name, info.unit);
			constexpr int columns = 3;
			grid->addWidget(knob, index / columns, index % columns, Qt::AlignHCenter);
		}
		if (models.count() > shown)
		{
			grid->addWidget(new QLabel(tr("Showing the first %1 parameters.")
				.arg(shown), parameterWidget), (shown + 2) / 3, 0, 1, 3);
		}
		scrollArea->setWidget(parameterWidget);
		scrollArea->setMinimumSize(420, 300);
		layout->addWidget(scrollArea);
	}

	if (auto* host = controls->host(); host != nullptr && host->programCount() > 1)
	{
		layout->addWidget(new QLabel(tr("Program"), this));
		auto* programBox = new QComboBox(this);
		for (int index = 0; index < host->programCount(); ++index)
		{
			programBox->addItem(host->programName(index));
		}
		programBox->setCurrentIndex(std::max(0, host->currentProgram()));
		m_programBox = programBox;
		connect(programBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [controls](int index) { controls->setProgram(index); });
		layout->addWidget(programBox);

		auto* browse = new QPushButton(tr("Browse programs..."), this);
		connect(browse, &QPushButton::clicked, this, [this, controls, host] {
			QDialog dialog(this);
			dialog.setWindowTitle(tr("Preset browser"));
			dialog.resize(420, 360);
			auto* dialogLayout = new QVBoxLayout(&dialog);
			auto* list = new QListWidget(&dialog);
			for (int index = 0; index < host->programCount(); ++index)
			{
				new QListWidgetItem(host->programName(index), list);
			}
			dialogLayout->addWidget(list, 1);
			auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open
				| QDialogButtonBox::Close, &dialog);
			dialogLayout->addWidget(buttons);
			auto load = [controls, list, &dialog] {
				const int index = list->currentRow();
				if (index < 0) { return; }
				controls->setProgram(index);
				dialog.accept();
			};
			connect(buttons, &QDialogButtonBox::accepted, this, load);
			connect(buttons, &QDialogButtonBox::rejected, &dialog,
				&QDialog::reject);
			connect(list, &QListWidget::itemDoubleClicked, this,
				[load](QListWidgetItem*) { load(); });
			dialog.exec();
			refreshProgramUnit();
		});
		layout->addWidget(browse);
	}

	if (auto* host = controls->host(); host != nullptr && host->units().size() > 1)
	{
		layout->addWidget(new QLabel(tr("Unit"), this));
		auto* unitBox = new QComboBox(this);
		for (const auto& unit : host->units())
		{
			unitBox->addItem(unit.name, unit.id);
		}
		unitBox->setCurrentIndex(std::max(0,
			unitBox->findData(host->currentUnit())));
		m_unitBox = unitBox;
		connect(unitBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [controls, unitBox](int index) {
				controls->setUnit(unitBox->itemData(index).toInt());
			});
		layout->addWidget(unitBox);
	}

	refreshProgramUnit();
	updateCrashStatus();
}




void Vst3EffectControlDialog::updateCrashStatus()
{
	auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
	const bool crashed = host != nullptr && host->hasHostCrashed();
	m_crashLabel->setVisible(crashed);
	m_crashReloadButton->setVisible(crashed);
	m_crashDetailsButton->setVisible(crashed);
	m_crashLabel->setToolTip(crashed ? host->hostCrashMessage() : QString());
}




void Vst3EffectControlDialog::refreshProgramUnit()
{
	auto* effect = m_controls != nullptr ? m_controls->effect() : nullptr;
	auto* host = m_controls != nullptr ? m_controls->host() : nullptr;
	if (effect == nullptr || host == nullptr)
	{
		return;
	}
	// A custom preset state (loaded file or project state) matches no
	// listed program, so show the boxes as unselected.
	const bool custom = effect->hasCustomPresetState();
	if (m_programBox != nullptr)
	{
		QSignalBlocker blocker(m_programBox);
		const int count = host->programCount();
		QStringList names;
		for (int index = 0; index < count; ++index)
		{
			names.push_back(host->programName(index));
		}
		bool rebuild = m_programBox->count() != count;
		if (!rebuild)
		{
			for (int index = 0; index < count; ++index)
			{
				if (m_programBox->itemText(index) != names[index])
				{
					rebuild = true;
					break;
				}
			}
		}
		if (rebuild)
		{
			m_programBox->clear();
			m_programBox->addItems(names);
		}
		const int current = host->currentProgram();
		m_programBox->setCurrentIndex(custom || current < 0 || current >= count
			? -1 : current);
	}
	if (m_unitBox != nullptr)
	{
		QSignalBlocker blocker(m_unitBox);
		m_unitBox->setCurrentIndex(custom ? -1
			: std::max(0, m_unitBox->findData(host->currentUnit())));
	}
}




void Vst3EffectControlDialog::openPresetFile()
{
	auto* effect = m_controls != nullptr ? m_controls->effect() : nullptr;
	if (effect == nullptr) { return; }
	const QString file = QFileDialog::getOpenFileName(this,
		tr("Open VST3 preset"), ConfigManager::inst()->userPresetsDir(),
		tr("VST3 presets (*.vstpreset);;All files (*)"));
	if (file.isEmpty()) { return; }

	QString error;
	if (!effect->loadPresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("VST3 preset"),
			error.isEmpty() ? tr("The preset could not be loaded.") : error);
		return;
	}
	m_controls->refreshParameters();
	refreshProgramUnit();
}




void Vst3EffectControlDialog::savePresetFile()
{
	auto* effect = m_controls != nullptr ? m_controls->effect() : nullptr;
	if (effect == nullptr) { return; }
	QString name = m_controls->pluginName();
	if (name.isEmpty()) { name = QStringLiteral("preset"); }
	QString file = ConfigManager::inst()->userPresetsDir()
		+ QLatin1Char('/') + name + QStringLiteral(".vstpreset");
	file = QFileDialog::getSaveFileName(this, tr("Save VST3 preset"), file,
		tr("VST3 presets (*.vstpreset)"));
	if (file.isEmpty()) { return; }
	if (!file.endsWith(QStringLiteral(".vstpreset"), Qt::CaseInsensitive))
	{
		file += QStringLiteral(".vstpreset");
	}

	QString error;
	if (!effect->savePresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("VST3 preset"),
			error.isEmpty() ? tr("The preset could not be saved.") : error);
	}
}




void Vst3EffectControlDialog::browsePresets()
{
	auto* effect = m_controls != nullptr ? m_controls->effect() : nullptr;
	if (effect == nullptr) { return; }
	HostedPluginActions actions;
	actions.presetSuffixes = QStringList{QStringLiteral("vstpreset")};
	actions.presetDirectories = [effect] {
		QStringList dirs;
		dirs << ConfigManager::inst()->userPresetsDir();
		if (!effect->filePath().isEmpty())
		{
			dirs << QFileInfo(effect->filePath()).absolutePath();
		}
		return dirs;
	};
	actions.loadPresetAt = [effect](const QString& path, QString* error) {
		return effect->loadPresetFile(path, error);
	};
	if (HostedPluginPanel::showPresetBrowser(this, actions))
	{
		m_controls->refreshParameters();
		refreshProgramUnit();
	}
}




} // namespace lmms::gui
