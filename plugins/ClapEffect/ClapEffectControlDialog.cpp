/*
 * ClapEffectControlDialog.cpp - control dialog for the CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapEffectControlDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

#include "ClapEffect.h"
#include "ClapPluginHost.h"
#include "ClapX11Editor.h"
#include "Knob.h"

namespace lmms::gui
{

ClapEffectControlDialog::ClapEffectControlDialog(ClapEffect* effect) :
	EffectControlDialog(effect->controls()),
	m_effect(effect)
{
	setMinimumSize(QSize(480, 360));
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	auto* layout = new QVBoxLayout(this);
	PluginHost* host = m_effect->host();

	const QString name = m_effect->displayName();
	layout->addWidget(new QLabel(name.isEmpty()
		? tr("No CLAP plugin loaded") : tr("Plugin: %1").arg(name), this));

	auto* bypass = new QCheckBox(tr("Bypass"), this);
	bypass->setToolTip(tr(
		"Skip the plugin's DSP while keeping it and its state loaded."));
	bypass->setChecked(m_effect->isBypassed());
	connect(bypass, &QCheckBox::toggled, this,
		[this](bool value) { m_effect->setBypassed(value); });
	layout->addWidget(bypass);

	if (host != nullptr && host->inputBuses().size() > 1)
	{
		layout->addWidget(new QLabel(tr("Sidechain input bus"), this));
		auto* sidechainBox = new QComboBox(this);
		for (int bus = 1;
			bus < static_cast<int>(host->inputBuses().size()); ++bus)
		{
			sidechainBox->addItem(tr("Input %1").arg(bus + 1), bus);
		}
		sidechainBox->setCurrentIndex(std::max(0,
			sidechainBox->findData(m_effect->sidechainBus())));
		connect(sidechainBox,
			QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [this, sidechainBox](int) {
				m_effect->setSidechainBus(sidechainBox->currentData().toInt());
			});
		layout->addWidget(sidechainBox);
	}

	if (auto* local = dynamic_cast<ClapPluginHost*>(host))
	{
		if (local->hasEditor() && ClapX11Editor::isAvailable())
		{
			m_guiButton = new QPushButton(tr("Show GUI"), this);
			m_guiButton->setCheckable(true);
			connect(m_guiButton, &QPushButton::toggled, this,
				[this, local, name](bool show) {
					if (!show)
					{
						if (m_editor != nullptr) { m_editor->close(); }
						return;
					}
					if (m_editor != nullptr && m_editor->isOpen())
					{
						m_editor->raise();
						m_editor->activate();
						return;
					}
					delete m_editor;
					m_editor = new ClapX11Editor(local,
						name.isEmpty() ? tr("CLAP editor") : name,
						[this] {
							if (m_editor != nullptr)
							{
								m_editor->deleteLater();
								m_editor = nullptr;
							}
							if (m_guiButton != nullptr)
							{
								QSignalBlocker blocker(m_guiButton);
								m_guiButton->setChecked(false);
							}
						}, this);
					if (!m_editor->isOpen())
					{
						QSignalBlocker blocker(m_guiButton);
						m_guiButton->setChecked(false);
					}
				});
			layout->addWidget(m_guiButton);
		}
		else
		{
			layout->addWidget(new QLabel(tr("This CLAP plugin has no editor."),
				this));
		}
	}
	else if (host != nullptr)
	{
		m_guiButton = new QPushButton(tr("Show GUI"), this);
		m_guiButton->setCheckable(true);
		connect(m_guiButton, &QPushButton::toggled, this,
			[this, host](bool show) {
				if (!show)
				{
					host->closePluginEditor();
					return;
				}
				QString error;
				if (!host->openPluginEditor(0, &error))
				{
					QMessageBox::warning(this, tr("Plugin GUI"),
						error.isEmpty() ? tr("Could not open the plugin GUI.")
							: error);
					QSignalBlocker blocker(m_guiButton);
					m_guiButton->setChecked(false);
				}
			});
		layout->addWidget(m_guiButton);
	}

	if (m_effect->hostedControls().parameterModels().count() == 0)
	{
		layout->addWidget(new QLabel(tr("No automatable parameters reported."),
			this));
		return;
	}

	const auto& models = m_effect->hostedControls().parameterModels();
	layout->addWidget(new QLabel(tr("Parameters: %1").arg(models.count()), this));

	auto* scrollArea = new QScrollArea(this);
	scrollArea->setWidgetResizable(true);
	auto* parameterWidget = new QWidget(scrollArea);
	auto* grid = new QGridLayout(parameterWidget);
	constexpr int columns = 3;
	const int shown = std::min(models.count(), 64);
	for (int index = 0; index < shown; ++index)
	{
		auto* const parameter = models.model(index);
		if (parameter == nullptr) { continue; }
		const auto& info = models.parameter(index);
		auto* knob = new Knob(KnobType::Bright26, info.name, parameterWidget);
		knob->setModel(parameter);
		knob->setHintText(info.name, info.unit);
		grid->addWidget(knob, index / columns, index % columns, Qt::AlignHCenter);
	}
	if (models.count() > shown)
	{
		grid->addWidget(new QLabel(tr("Showing the first %1 parameters.")
			.arg(shown), parameterWidget), (shown + columns - 1) / columns, 0,
			1, columns);
	}
	scrollArea->setWidget(parameterWidget);
	scrollArea->setMinimumSize(420, 300);
	layout->addWidget(scrollArea);
}

} // namespace lmms::gui
