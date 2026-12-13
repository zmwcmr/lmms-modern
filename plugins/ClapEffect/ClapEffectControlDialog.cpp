/*
 * ClapEffectControlDialog.cpp - control dialog for the CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapEffectControlDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "ClapEffect.h"
#include "ClapPluginHost.h"
#include "ClapPresetFile.h"
#include "ClapRemoteHostClient.h"
#include "ClapX11Editor.h"
#include "ConfigManager.h"
#include "HostedPluginPanel.h"
#include "Knob.h"
#include "Model.h"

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
		if (m_effect == nullptr) { return; }
		m_effect->reloadPlugin();
		clearParameterWidgets();
		rebuildParameters();
		updateCrashStatus();
	});
	connect(m_crashDetailsButton, &QPushButton::clicked, this, [this] {
		auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
		const QString details = host != nullptr ? host->hostCrashMessage() : QString();
		QMessageBox::warning(this, tr("Plugin crashed"),
			details.isEmpty()
				? tr("The isolated plugin host process stopped unexpectedly.")
				: details);
	});
	m_statusTimer = new QTimer(this);
	m_statusTimer->setInterval(1000);
	connect(m_statusTimer, &QTimer::timeout, this,
		[this] { updateCrashStatus(); });
	m_statusTimer->start();

	auto* toolbar = new QHBoxLayout();
	auto* snapshotA = new QPushButton(tr("A"), this);
	auto* snapshotB = new QPushButton(tr("B"), this);
	snapshotA->setToolTip(tr("Recall A (Shift-click to store)"));
	snapshotB->setToolTip(tr("Recall B (Shift-click to store)"));
	auto* portability = new QPushButton(tr("Portability..."), this);
	toolbar->addWidget(snapshotA);
	toolbar->addWidget(snapshotB);
	toolbar->addWidget(portability);
	toolbar->addStretch();
	layout->addLayout(toolbar);
	connect(snapshotA, &QPushButton::clicked, this, [this](bool) {
		if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
		{
			storeSnapshot(0);
		}
		else { recallSnapshot(0); }
	});
	connect(snapshotB, &QPushButton::clicked, this, [this](bool) {
		if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
		{
			storeSnapshot(1);
		}
		else { recallSnapshot(1); }
	});
	connect(portability, &QPushButton::clicked, this, [this] {
		auto* effectHost = m_effect->host();
		QString text = tr("No CLAP plugin loaded.");
		if (effectHost != nullptr)
		{
			const auto state = effectHost->saveState();
			const auto size = state.primary.size() + state.secondary.size();
			text = tr("Plugin: %1\nLocation: %2\nState size: %3 KiB")
				.arg(m_effect->displayName())
				.arg(m_effect->filePath())
				.arg(QString::number(size / 1024.0, 'f', 1));
			if (size > 4 * 1024 * 1024)
			{
				text += tr("\n\nWarning: the embedded state is large.");
			}
		}
		QMessageBox::information(this, tr("Portability"), text);
	});

	auto* bypass = new QCheckBox(tr("Bypass"), this);
	bypass->setToolTip(tr(
		"Skip the plugin's DSP while keeping it and its state loaded."));
	bypass->setChecked(m_effect->isBypassed());
	connect(bypass, &QCheckBox::toggled, this,
		[this](bool value) { m_effect->setBypassed(value); });
	layout->addWidget(bypass);

	auto* presetRow = new QHBoxLayout();
	presetRow->addWidget(new QLabel(tr("Preset"), this));
	auto* loadButton = new QPushButton(tr("Load..."), this);
	auto* saveButton = new QPushButton(tr("Save..."), this);
	auto* browseButton = new QPushButton(tr("Browse..."), this);
	loadButton->setToolTip(tr("Load a CLAP preset file"));
	saveButton->setToolTip(tr("Save the current state as a CLAP preset"));
	browseButton->setToolTip(tr("Browse and load CLAP presets"));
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

	if (m_effect->supportsMultiOutput() && host != nullptr)
	{
		auto* outputRow = new QHBoxLayout();
		outputRow->addWidget(new QLabel(tr("Extra output"), this));
		auto* outputBox = new QComboBox(this);
		const auto buses = host->outputBuses();
		for (int bus = 1; bus < static_cast<int>(buses.size()); ++bus)
		{
			outputBox->addItem(tr("Bus %1").arg(bus + 1), bus);
		}
		outputBox->setCurrentIndex(std::max(0,
			outputBox->findData(m_effect->secondaryOutputBus())));
		connect(outputBox,
			QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [this, outputBox](int) {
				m_effect->setSecondaryOutputBus(
					outputBox->currentData().toInt());
			});
		outputRow->addWidget(outputBox, 1);
		outputRow->addWidget(new QLabel(tr("Gain"), this));
		auto* gain = new QDoubleSpinBox(this);
		gain->setRange(0.0, 4.0);
		gain->setSingleStep(0.1);
		gain->setValue(m_effect->secondaryOutputGain());
		connect(gain, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
			this, [this](double value) {
				m_effect->setSecondaryOutputGain(value);
			});
		outputRow->addWidget(gain);
		layout->addLayout(outputRow);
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

	m_parameterCount = new QLabel(this);
	layout->addWidget(m_parameterCount);

	auto* scrollArea = new QScrollArea(this);
	scrollArea->setWidgetResizable(true);
	m_parameterWidget = new QWidget(scrollArea);
	m_parameterGrid = new QGridLayout(m_parameterWidget);
	scrollArea->setWidget(m_parameterWidget);
	scrollArea->setMinimumSize(420, 300);
	layout->addWidget(scrollArea);
	rebuildParameters();

	auto rescan = [this] {
		clearParameterWidgets();
		if (m_effect != nullptr) { m_effect->initializeModels(); }
		rebuildParameters();
	};
	if (auto* local = dynamic_cast<ClapPluginHost*>(host))
	{
		local->setParamsRescanCallback(rescan);
	}
	if (auto* remote = dynamic_cast<ClapRemoteHostClient*>(host))
	{
		remote->setParamsRescanCallback(rescan);
	}
	updateCrashStatus();
}




void ClapEffectControlDialog::updateCrashStatus()
{
	auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
	const bool crashed = host != nullptr && host->hasHostCrashed();
	m_crashLabel->setVisible(crashed);
	m_crashReloadButton->setVisible(crashed);
	m_crashDetailsButton->setVisible(crashed);
	m_crashLabel->setToolTip(crashed ? host->hostCrashMessage() : QString());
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




void ClapEffectControlDialog::openPresetFile()
{
	if (m_effect == nullptr) { return; }
	const QString file = QFileDialog::getOpenFileName(this,
		tr("Open CLAP preset"), ConfigManager::inst()->userPresetsDir(),
		tr("CLAP presets (*.clapstate);;All files (*)"));
	if (file.isEmpty()) { return; }

	QString error;
	if (!m_effect->loadPresetFile(file, &error))
	{
		QMessageBox::warning(this, tr("CLAP preset"),
			error.isEmpty() ? tr("The preset could not be loaded.") : error);
		return;
	}
	rebuildParameters();
}




void ClapEffectControlDialog::savePresetFile()
{
	if (m_effect == nullptr) { return; }
	QString name = m_effect->displayName();
	if (name.isEmpty()) { name = QStringLiteral("preset"); }
	QString file = ConfigManager::inst()->userPresetsDir()
		+ QLatin1Char('/') + name + QStringLiteral(".clapstate");
	file = QFileDialog::getSaveFileName(this, tr("Save CLAP preset"), file,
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




void ClapEffectControlDialog::browsePresets()
{
	if (m_effect == nullptr) { return; }
	HostedPluginActions actions;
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
		return m_effect != nullptr && m_effect->loadPresetFile(path, error);
	};
	if (HostedPluginPanel::showPresetBrowser(this, actions))
	{
		rebuildParameters();
	}
}




void ClapEffectControlDialog::clearParameterWidgets()
{
	if (m_parameterGrid == nullptr) { return; }
	while (QLayoutItem* item = m_parameterGrid->takeAt(0))
	{
		if (QWidget* widget = item->widget()) { delete widget; }
		delete item;
	}
}




void ClapEffectControlDialog::rebuildParameters()
{
	if (m_effect == nullptr || m_parameterGrid == nullptr) { return; }
	clearParameterWidgets();
	const auto& models = m_effect->hostedControls().parameterModels();
	if (m_parameterCount != nullptr)
	{
		m_parameterCount->setText(tr("Parameters: %1").arg(models.count()));
	}
	if (models.count() == 0)
	{
		m_parameterGrid->addWidget(new QLabel(
			tr("No automatable parameters reported."), m_parameterWidget),
			0, 0);
		return;
	}
	if (auto* remote = dynamic_cast<ClapRemoteHostClient*>(m_effect->host()))
	{
		remote->loadParameterDisplays();
	}
	constexpr int columns = 3;
	const int shown = std::min(models.count(), 64);
	for (int index = 0; index < shown; ++index)
	{
		auto* const parameter = models.model(index);
		if (parameter == nullptr) { continue; }
		const auto& info = models.parameter(index);
		auto* cell = new QWidget(m_parameterWidget);
		auto* cellLayout = new QVBoxLayout(cell);
		cellLayout->setContentsMargins(0, 0, 0, 0);
		cellLayout->setSpacing(2);
		auto* knob = new Knob(KnobType::Bright26, info.name, cell);
		knob->setModel(parameter);
		knob->setHintText(info.name, info.unit);
		auto* valueLabel = new QLabel(
			formatValue(info.id, parameter->value()), cell);
		valueLabel->setAlignment(Qt::AlignHCenter);
		QObject::connect(parameter, &Model::dataChanged, valueLabel,
			[this, parameter, valueLabel, id = info.id] {
				valueLabel->setText(
					formatValue(id, parameter->value()));
			});
		cellLayout->addWidget(knob, 0, Qt::AlignHCenter);
		cellLayout->addWidget(valueLabel, 0, Qt::AlignHCenter);
		m_parameterGrid->addWidget(cell, index / columns, index % columns,
			Qt::AlignHCenter);
	}
	if (models.count() > shown)
	{
		m_parameterGrid->addWidget(new QLabel(
			tr("Showing the first %1 parameters.").arg(shown),
			m_parameterWidget), (shown + columns - 1) / columns, 0, 1,
			columns);
	}
}




void ClapEffectControlDialog::storeSnapshot(int slot)
{
	if (m_effect == nullptr || slot < 0 || slot > 1) { return; }
	auto* host = m_effect->host();
	if (host == nullptr) { return; }
	const auto state = host->saveState();
	m_snapshotPrimary[slot] = state.primary;
	m_snapshotSecondary[slot] = state.secondary;
	m_hasSnapshot[slot] = true;
}




void ClapEffectControlDialog::recallSnapshot(int slot)
{
	if (m_effect == nullptr || slot < 0 || slot > 1
		|| !m_hasSnapshot[slot])
	{
		return;
	}
	auto* host = m_effect->host();
	if (host == nullptr) { return; }
	PluginStateBlob state;
	state.primary = m_snapshotPrimary[slot];
	state.secondary = m_snapshotSecondary[slot];
	host->loadState(state);
	m_effect->hostedControls().parameterModels().refreshFromHost();
}




QString ClapEffectControlDialog::formatValue(uint32_t id, double value)
{
	auto* host = m_effect != nullptr ? m_effect->host() : nullptr;
	if (auto* local = dynamic_cast<ClapPluginHost*>(host))
	{
		return local->parameterDisplayValue(id, value);
	}
	if (auto* remote = dynamic_cast<ClapRemoteHostClient*>(host))
	{
		return remote->parameterDisplayValue(id, value);
	}
	return {};
}

} // namespace lmms::gui
