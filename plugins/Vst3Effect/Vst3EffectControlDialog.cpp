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
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

#include "AutomatableModel.h"
#include "Knob.h"
#include "Vst3EffectControls.h"
#include "Vst3EditorWindow.h"
#include "Vst3Host.h"

namespace lmms::gui
{

Vst3EffectControlDialog::Vst3EffectControlDialog(Vst3EffectControls* controls) :
	EffectControlDialog(controls)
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
				controls->host(), this, controls->pluginName(),
				[controls](uint32_t id, double value) {
					controls->setParameterValue(id, value);
				});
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
		connect(unitBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [controls, unitBox](int index) {
				controls->setUnit(unitBox->itemData(index).toInt());
			});
		layout->addWidget(unitBox);
	}

}

} // namespace lmms::gui
