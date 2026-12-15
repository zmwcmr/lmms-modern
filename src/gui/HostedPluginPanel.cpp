/*
 * HostedPluginPanel.cpp - shared chrome for hosted instrument views
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 */

#include "HostedPluginPanel.h"

#include "LedCheckBox.h"

#include <algorithm>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMimeData>
#include <QUrl>
#include <QDoubleSpinBox>
#include <QFont>
#include <QComboBox>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "AutomatableModel.h"
#include "ConfigManager.h"
#include "Controls.h"
#include "Model.h"

namespace
{

class PresetDropList : public QListWidget
{
public:
	explicit PresetDropList(QWidget* parent) : QListWidget(parent)
	{
		setAcceptDrops(true);
	}

	std::function<void(const QStringList&)> onDrop;

protected:
	void dragEnterEvent(QDragEnterEvent* event) override
	{
		if (event->mimeData()->hasUrls()) { event->acceptProposedAction(); }
	}

	void dropEvent(QDropEvent* event) override
	{
		QStringList paths;
		for (const auto& url : event->mimeData()->urls())
		{
			if (url.isLocalFile()) { paths.push_back(url.toLocalFile()); }
		}
		if (!paths.isEmpty())
		{
			event->acceptProposedAction();
			if (onDrop) { onDrop(paths); }
		}
	}
};

//! A row that wraps onto a second (or third) line instead of squeezing its
//! buttons until their labels are clipped. The hosted plugin toolbar has to
//! fit into plugin windows that are only a few hundred pixels wide.
class WrappingLayout : public QLayout
{
public:
	explicit WrappingLayout(QWidget* parent = nullptr, int margin = 0, int spacing = 6)
		: QLayout(parent)
	{
		setContentsMargins(margin, margin, margin, margin);
		setSpacing(spacing);
	}

	~WrappingLayout() override
	{
		while (QLayoutItem* item = takeAt(0)) { delete item; }
	}

	void addItem(QLayoutItem* item) override { m_items.append(item); }
	int count() const override { return m_items.size(); }
	QLayoutItem* itemAt(int index) const override { return m_items.value(index); }
	QLayoutItem* takeAt(int index) override
	{
		return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr;
	}

	Qt::Orientations expandingDirections() const override { return {}; }
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override { return doLayout(QRect(0, 0, width, 0), true); }

	void setGeometry(const QRect& rect) override
	{
		QLayout::setGeometry(rect);
		doLayout(rect, false);
	}

	QSize sizeHint() const override { return minimumSize(); }

	QSize minimumSize() const override
	{
		QSize size;
		for (const auto* item : m_items) { size = size.expandedTo(item->minimumSize()); }
		const auto margins = contentsMargins();
		return size + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
	}

private:
	int doLayout(const QRect& rect, bool testOnly) const
	{
		const auto margins = contentsMargins();
		const QRect area = rect.adjusted(margins.left(), margins.top(), -margins.right(), -margins.bottom());
		int x = area.x();
		int y = area.y();
		int lineHeight = 0;
		for (auto* item : m_items)
		{
			if (item->isEmpty()) { continue; }
			const QSize hint = item->sizeHint();
			int nextX = x + hint.width() + spacing();
			if (nextX - spacing() > area.right() + 1 && lineHeight > 0)
			{
				x = area.x();
				y += lineHeight + spacing();
				nextX = x + hint.width() + spacing();
				lineHeight = 0;
			}
			if (!testOnly) { item->setGeometry(QRect(QPoint(x, y), hint)); }
			x = nextX;
			lineHeight = qMax(lineHeight, hint.height());
		}
		return y + lineHeight - rect.y() + margins.bottom();
	}

	QList<QLayoutItem*> m_items;
};

} // namespace


namespace lmms::gui
{

void showPluginCrashDetails(QWidget* parent, const QString& details)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(QObject::tr("Plugin crashed"));
	dialog.resize(720, 440);
	auto* layout = new QVBoxLayout(&dialog);
	auto* text = new QPlainTextEdit(&dialog);
	text->setReadOnly(true);
	text->setPlainText(details.isEmpty()
		? QObject::tr("The isolated plugin host process stopped unexpectedly.")
		: details);
	layout->addWidget(text, 1);
	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	auto* copy = buttons->addButton(QObject::tr("Copy details"),
		QDialogButtonBox::ActionRole);
	QObject::connect(copy, &QPushButton::clicked, &dialog, [text] {
		QApplication::clipboard()->setText(text->toPlainText());
	});
	QObject::connect(buttons, &QDialogButtonBox::rejected,
		&dialog, &QDialog::reject);
	layout->addWidget(buttons);
	dialog.exec();
}




HostedPluginPanel::~HostedPluginPanel() = default;




HostedPluginPanel::HostedPluginPanel(HostedPluginActions actions,
	HostedParameterProvider parameters, QWidget* parent) :
	QWidget(parent),
	m_actions(std::move(actions)),
	m_parameterProvider(std::move(parameters))
{
	setMinimumWidth(360);
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	m_outerLayout = new QVBoxLayout(this);
	m_outerLayout->setContentsMargins(0, 0, 0, 0);
	m_outerLayout->setSpacing(4);

	auto* infoRow = new QHBoxLayout();
	m_title = new QLabel(this);
	QFont titleFont = m_title->font();
	titleFont.setWeight(QFont::DemiBold);
	m_title->setFont(titleFont);
	infoRow->addWidget(m_title, 1);
	m_vendor = new QLabel(this);
	infoRow->addWidget(m_vendor);
	m_hostMode = new QLabel(this);
	m_hostMode->setObjectName(QStringLiteral("hostMode"));
	m_hostMode->setVisible(false);
	infoRow->addWidget(m_hostMode);
	m_outerLayout->addLayout(infoRow);

	m_scaleHint = new QLabel(this);
	m_scaleHint->setObjectName(QStringLiteral("editorScaleHint"));
	m_scaleHint->setWordWrap(true);
	m_scaleHint->setVisible(false);
	{
		QFont hintFont = m_scaleHint->font();
		if (hintFont.pointSizeF() > 0.0)
		{
			hintFont.setPointSizeF(hintFont.pointSizeF() * 0.9);
		}
		m_scaleHint->setFont(hintFont);
	}
	m_outerLayout->addWidget(m_scaleHint);

	// Crash banner: the isolated host died and the plugin is silent. The
	// banner is polled because the crash happens on a watcher/child-process
	// thread; the Reload toolbar button stays the recovery action.
	auto* crashRow = new QHBoxLayout();
	m_crashLabel = new QLabel(this);
	m_crashLabel->setWordWrap(true);
	{
		QFont crashFont = m_crashLabel->font();
		crashFont.setBold(true);
		m_crashLabel->setFont(crashFont);
	}
	m_crashLabel->setText(tr(
		"The plugin host crashed. Audio is silent until you reload it."));
	m_crashLabel->setStyleSheet(QStringLiteral("color: #d9534f;"));
	m_crashLabel->setObjectName(QStringLiteral("hostCrashLabel"));
	m_crashLabel->setVisible(false);
	crashRow->addWidget(m_crashLabel, 1);
	m_crashDetailsButton = new QPushButton(tr("Details..."), this);
	m_crashDetailsButton->setObjectName(QStringLiteral("hostCrashDetails"));
	m_crashDetailsButton->setVisible(false);
	crashRow->addWidget(m_crashDetailsButton);
	m_outerLayout->addLayout(crashRow);
	connect(m_crashDetailsButton, &QPushButton::clicked, this, [this] {
		const QString details = m_actions.hostCrashDetails
			? m_actions.hostCrashDetails().trimmed() : QString();
		showPluginCrashDetails(this, details);
	});
	m_statusTimer = new QTimer(this);
	m_statusTimer->setInterval(500);
	connect(m_statusTimer, &QTimer::timeout, this, [this] {
		updateInfo();
		updatePresets();
		updateUnits();
	});
	m_statusTimer->start();

	// The toolbar holds a lot of short controls; wrap them instead of
	// squashing the labels when the panel is narrow (plugin windows and the
	// instrument tab are often only a few hundred pixels wide).
	auto* toolbar = new WrappingLayout();
	m_guiButton = new LedCheckBox(tr("Plugin GUI"), this, QString(),
		LedCheckBox::LedColor::Green);
	m_guiButton->setToolTip(tr(
		"Open or close the plugin's own window."));
	toolbar->addWidget(m_guiButton);
	m_bypassButton = new LedCheckBox(tr("Bypass"), this, QString(),
		LedCheckBox::LedColor::Red);
	m_bypassButton->setToolTip(tr(
		"Skip the plugin's DSP while keeping it and its state loaded."));
	toolbar->addWidget(m_bypassButton);
	m_routingButton = new QPushButton(tr("Routing..."), this);
	m_routingButton->setToolTip(tr(
		"Choose which plugin output bus feeds the extra mixer output."));
	toolbar->addWidget(m_routingButton);
	m_parametersButton = new QPushButton(tr("Parameters"), this);
	m_parametersButton->setCheckable(true);
	m_parametersButton->setToolTip(tr("Show or hide the automation parameters"));
	toolbar->addWidget(m_parametersButton);
	m_reloadButton = new QPushButton(tr("Reload"), this);
	toolbar->addWidget(m_reloadButton);
	m_snapshotA = new QPushButton(tr("A"), this);
	m_snapshotA->setToolTip(tr("Recall A (Shift-click to store)"));
	toolbar->addWidget(m_snapshotA);
	m_snapshotB = new QPushButton(tr("B"), this);
	m_snapshotB->setToolTip(tr("Recall B (Shift-click to store)"));
	toolbar->addWidget(m_snapshotB);
	m_portabilityButton = new QPushButton(tr("Portability..."), this);
	m_portabilityButton->setToolTip(tr(
		"Show plugin location and saved state size"));
	toolbar->addWidget(m_portabilityButton);
	m_defaultButton = new QPushButton(tr("Default"), this);
	m_defaultButton->setToolTip(tr(
		"Save the current state as the default for new instances"));
	toolbar->addWidget(m_defaultButton);
	m_helpButton = new QPushButton(tr("Help"), this);
	m_helpButton->setCheckable(true);
	toolbar->addWidget(m_helpButton);
	m_outerLayout->addLayout(toolbar);

	auto* presetRow = new QHBoxLayout();
	m_presetLabel = new QLabel(tr("Preset"), this);
	presetRow->addWidget(m_presetLabel);
	m_presetBox = new QComboBox(this);
	m_presetBox->setMinimumContentsLength(18);
	m_presetBox->setSizeAdjustPolicy(
		QComboBox::AdjustToMinimumContentsLengthWithIcon);
	m_presetBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	presetRow->addWidget(m_presetBox, 1);
	m_loadPresetButton = new QPushButton(tr("Load..."), this);
	m_loadPresetButton->setToolTip(tr("Load a preset file"));
	presetRow->addWidget(m_loadPresetButton);
	m_savePresetButton = new QPushButton(tr("Save..."), this);
	m_savePresetButton->setToolTip(tr("Save the current state as a preset file"));
	presetRow->addWidget(m_savePresetButton);
	m_browsePresetButton = new QPushButton(tr("Browse..."), this);
	m_browsePresetButton->setToolTip(tr("Browse and load plugin presets"));
	presetRow->addWidget(m_browsePresetButton);
	m_outerLayout->addLayout(presetRow);

	auto* unitRow = new QHBoxLayout();
	m_unitLabel = new QLabel(tr("Unit"), this);
	unitRow->addWidget(m_unitLabel);
	m_unitBox = new QComboBox(this);
	m_unitBox->setObjectName(QStringLiteral("unitCombo"));
	m_unitBox->setMinimumContentsLength(18);
	m_unitBox->setSizeAdjustPolicy(
		QComboBox::AdjustToMinimumContentsLengthWithIcon);
	m_unitBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	unitRow->addWidget(m_unitBox, 1);
	m_unitLabel->setVisible(false);
	m_unitBox->setVisible(false);
	m_outerLayout->addLayout(unitRow);
	connect(m_unitBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, [this](int index) {
			if (index >= 0 && m_actions.selectUnit)
			{
				m_actions.selectUnit(m_unitBox->itemData(index).toInt());
			}
		});

	m_parametersWidget = new QWidget(this);
	auto* parameterLayout = new QVBoxLayout(m_parametersWidget);
	parameterLayout->setContentsMargins(0, 0, 0, 0);

	auto* filterRow = new QHBoxLayout();
	m_search = new QLineEdit(m_parametersWidget);
	m_search->setPlaceholderText(tr("Filter parameters"));
	filterRow->addWidget(m_search, 1);
	m_automatedOnly = new QCheckBox(tr("Automated only"), m_parametersWidget);
	filterRow->addWidget(m_automatedOnly);
	parameterLayout->addLayout(filterRow);

	auto* scrollArea = new QScrollArea(m_parametersWidget);
	scrollArea->setWidgetResizable(true);
	auto* scrollContent = new QWidget(scrollArea);
	m_parameterLayout = new QVBoxLayout(scrollContent);
	m_parameterLayout->setContentsMargins(0, 0, 0, 0);
	m_parameterLayout->setSpacing(2);
	scrollArea->setWidget(scrollContent);
	parameterLayout->addWidget(scrollArea, 1);
	m_parametersWidget->setVisible(false);
	m_outerLayout->addWidget(m_parametersWidget);
	m_outerLayout->setStretchFactor(m_parametersWidget, 0);

	connect(m_guiButton, &LedCheckBox::toggled, this, [this](bool open) {
		if (open)
		{
			if (m_actions.showEditor) { m_actions.showEditor(); }
		}
		else if (m_actions.hideEditor)
		{
			m_actions.hideEditor();
		}
		updateInfo();
	});
	connect(m_bypassButton, &LedCheckBox::toggled, this, [this](bool bypass) {
		if (m_actions.setBypassed) { m_actions.setBypassed(bypass); }
	});
	connect(m_routingButton, &QPushButton::clicked, this, [this] {
		if ((!m_actions.outputBuses || !m_actions.setSecondaryOutputBus)
			&& (!m_actions.inputBuses || !m_actions.setSidechainBus))
		{
			return;
		}
		QDialog dialog(this);
		dialog.setWindowTitle(tr("Plugin routing"));
		auto* layout = new QVBoxLayout(&dialog);
		auto* busBox = new QComboBox(&dialog);
		if (m_actions.outputBuses && m_actions.setSecondaryOutputBus)
		{
			layout->addWidget(new QLabel(tr("Extra output:"), &dialog));
			busBox->addItem(tr("None"), -1);
			const auto buses = m_actions.outputBuses();
			for (int index = 1; index < static_cast<int>(buses.size()); ++index)
			{
				const auto& bus = buses[static_cast<std::size_t>(index)];
				busBox->addItem(tr("%1 (%2 ch)").arg(bus.name).arg(bus.channels),
					index);
			}
			busBox->setCurrentIndex(std::max(0,
				busBox->findData(m_actions.secondaryOutputBus
					? m_actions.secondaryOutputBus() : -1)));
			layout->addWidget(busBox);
		}

		layout->addWidget(new QLabel(tr("Output gain:"), &dialog));
		auto* gain = new QDoubleSpinBox(&dialog);
		gain->setRange(0.0, 4.0);
		gain->setDecimals(2);
		gain->setSingleStep(0.1);
		gain->setSuffix(tr("x"));
		gain->setValue(m_actions.secondaryOutputGain
			? m_actions.secondaryOutputGain() : 1.0);
		layout->addWidget(gain);

		if (m_actions.inputBuses && m_actions.setSidechainBus)
		{
			const auto inputs = m_actions.inputBuses();
			if (inputs.size() > 1)
			{
				layout->addWidget(new QLabel(tr("Sidechain input bus:"), &dialog));
				auto* sidechainBox = new QComboBox(&dialog);
				for (int index = 1; index < static_cast<int>(inputs.size()); ++index)
				{
					const auto& bus = inputs[static_cast<std::size_t>(index)];
					sidechainBox->addItem(
						tr("%1 (%2 ch)").arg(bus.name).arg(bus.channels), index);
				}
				sidechainBox->setCurrentIndex(std::max(0,
					sidechainBox->findData(m_actions.sidechainBus
						? m_actions.sidechainBus() : 1)));
				connect(sidechainBox,
					QOverload<int>::of(&QComboBox::currentIndexChanged),
					this, [this, sidechainBox](int) {
						if (m_actions.setSidechainBus)
						{
							m_actions.setSidechainBus(
								sidechainBox->currentData().toInt());
						}
					});
				layout->addWidget(sidechainBox);
			}
		}

		auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close,
			&dialog);
		connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		layout->addWidget(buttons);
		connect(busBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
			this, [this, busBox](int) {
				if (m_actions.setSecondaryOutputBus)
				{
					m_actions.setSecondaryOutputBus(
						busBox->currentData().toInt());
				}
			});
		connect(gain, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
			this, [this](double value) {
				if (m_actions.setSecondaryOutputGain)
				{
					m_actions.setSecondaryOutputGain(value);
				}
			});
		dialog.exec();
	});
	for (int slot = 0; slot < 2; ++slot)
	{
		auto* button = slot == 0 ? m_snapshotA : m_snapshotB;
		connect(button, &QPushButton::clicked, this, [this, slot] {
			const bool store = QApplication::keyboardModifiers()
				& Qt::ShiftModifier;
			if (store)
			{
				if (m_actions.storeSnapshot)
				{
					m_actions.storeSnapshot(slot);
				}
			}
			else if (m_actions.recallSnapshot)
			{
				m_actions.recallSnapshot(slot);
			}
			refresh();
		});
	}
	connect(m_portabilityButton, &QPushButton::clicked, this, [this] {
		if (!m_actions.portabilityReport) { return; }
		QDialog dialog(this);
		dialog.setWindowTitle(tr("Portability"));
		dialog.resize(640, 420);
		auto* layout = new QVBoxLayout(&dialog);
		auto* report = new QLabel(m_actions.portabilityReport(), &dialog);
		report->setWordWrap(true);
		layout->addWidget(report);
		QListWidget* missing = nullptr;
		if (m_actions.missingResources && m_actions.relocateResource)
		{
			const auto files = m_actions.missingResources();
			if (!files.isEmpty())
			{
				layout->addWidget(new QLabel(tr("Missing files:"), &dialog));
				missing = new QListWidget(&dialog);
				for (const auto& file : files)
				{
					new QListWidgetItem(file, missing);
				}
				layout->addWidget(missing, 1);
				auto* relocate = new QPushButton(tr("Relocate..."), &dialog);
				connect(relocate, &QPushButton::clicked, this,
					[this, missing, &dialog, report] {
						auto* item = missing->currentItem();
						if (item == nullptr) { return; }
						const auto oldPath = item->text();
						const auto newPath = QFileDialog::getOpenFileName(
							&dialog, tr("Locate missing file"),
							QFileInfo(oldPath).absolutePath(),
							QString(), nullptr, QFileDialog::DontUseNativeDialog);
						if (newPath.isEmpty()) { return; }
						QString error;
						if (!m_actions.relocateResource(oldPath, newPath, &error))
						{
							QMessageBox::warning(&dialog, tr("Portability"),
								error.isEmpty() ? tr("Could not relocate the file.")
								: error);
							return;
						}
						delete item;
						report->setText(m_actions.portabilityReport());
					});
				layout->addWidget(relocate);
			}
		}
		auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close,
			&dialog);
		connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		layout->addWidget(buttons);
		dialog.exec();
	});
	connect(m_defaultButton, &QPushButton::clicked, this, [this] {
		if (!m_actions.saveAsDefault) { return; }
		QString error;
		if (!m_actions.saveAsDefault(&error))
		{
			QMessageBox::warning(this, tr("Default state"),
				error.isEmpty() ? tr("Could not save the default state.")
				: error);
		}
	});
	connect(m_parametersButton, &QPushButton::toggled, this,
		&HostedPluginPanel::setParametersVisible);
	connect(m_reloadButton, &QPushButton::clicked, this, [this] {
		if (m_actions.reload) { m_actions.reload(); }
		refresh();
	});
	connect(m_loadPresetButton, &QPushButton::clicked, this, [this] {
		if (m_actions.openPreset) { m_actions.openPreset(this); }
		refresh();
	});
	connect(m_savePresetButton, &QPushButton::clicked, this, [this] {
		if (m_actions.savePreset) { m_actions.savePreset(this); }
		refresh();
	});
	connect(m_browsePresetButton, &QPushButton::clicked, this, [this] {
		if (showPresetBrowser(this, m_actions)) { refresh(); }
	});
	connect(m_helpButton, &QPushButton::toggled, this, [this](bool show) {
		if (m_actions.showHelp) { m_actions.showHelp(show); }
	});
	connect(m_presetBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, [this](int index) {
			if (index >= 0 && m_actions.selectPreset)
			{
				m_actions.selectPreset(index);
			}
		});
	connect(m_search, &QLineEdit::textChanged, this,
		&HostedPluginPanel::filterParameters);
	connect(m_automatedOnly, &QCheckBox::toggled, this,
		&HostedPluginPanel::filterParameters);

	refresh();
}




void HostedPluginPanel::refresh()
{
	updateInfo();
	updatePresets();
	updateUnits();
	if (m_parametersWidget->isVisible())
	{
		rebuildParameters();
	}
}




bool HostedPluginPanel::showPresetBrowser(QWidget* parent,
	const HostedPluginActions& actions)
{
	// Formats provide any subset of these callbacks: LV2 has named
	// presets but no preset directories, VST2 has files but no named
	// presets. Never call an action that the format did not supply.
	const bool canLoadFiles = actions.loadPresetAt != nullptr;
	if (!canLoadFiles && !actions.loadNamedPreset) { return false; }
	QDialog dialog(parent);
	dialog.setWindowTitle(tr("Preset browser"));
	dialog.resize(640, 480);
	auto* layout = new QVBoxLayout(&dialog);
	auto* search = new QLineEdit(&dialog);
	search->setPlaceholderText(tr("Filter presets"));
	layout->addWidget(search);
	auto* list = new PresetDropList(&dialog);
	QStringList files;
	const auto named = actions.namedPresets
		? actions.namedPresets() : QStringList();
	// Different formats accept different preset files; never offer an
	// .fxp to a VST3 loader (or the reverse) that cannot read it.
	const auto suffixes = actions.presetSuffixes;
	auto acceptsFile = [suffixes](const QString& path) {
		if (suffixes.isEmpty()) { return false; }
		const QString suffix = QFileInfo(path).suffix();
		for (const auto& candidate : suffixes)
		{
			if (suffix.compare(candidate, Qt::CaseInsensitive) == 0)
			{
				return true;
			}
		}
		return false;
	};
	const auto recent = ConfigManager::inst()->value(
		QStringLiteral("plugin"), QStringLiteral("recentpresets"))
		.split(QLatin1Char('|'), Qt::SkipEmptyParts);
	for (const auto& file : recent)
	{
		// Recents are only loadable through the file loader; an LV2-only
		// panel would list files it cannot open.
		if (canLoadFiles && QFileInfo::exists(file) && acceptsFile(file))
		{
			files.push_back(file);
		}
	}
	QStringList nameFilters;
	for (const auto& suffix : suffixes)
	{
		if (!suffix.isEmpty())
		{
			nameFilters << QStringLiteral("*.") + suffix;
		}
	}
	if (actions.presetDirectories && !nameFilters.isEmpty())
	{
		for (const auto& directory : actions.presetDirectories())
		{
			if (directory.isEmpty()) { continue; }
			QDirIterator it(directory, nameFilters, QDir::Files,
				QDirIterator::Subdirectories);
			while (it.hasNext()) { files.push_back(it.next()); }
		}
	}
	files.removeDuplicates();
	files.sort(Qt::CaseInsensitive);
	auto addHeader = [&](const QString& text) {
		auto* header = new QListWidgetItem(text, list);
		header->setFlags(Qt::NoItemFlags);
		auto font = header->font();
		font.setBold(true);
		header->setFont(font);
	};
	if (!named.isEmpty()) { addHeader(tr("Plugin presets")); }
	for (int index = 0; index < named.size(); ++index)
	{
		auto* item = new QListWidgetItem(
			tr("Preset: %1").arg(named[index]), list);
		item->setData(Qt::UserRole, QStringLiteral("preset:%1").arg(index));
	}
	auto favorites = ConfigManager::inst()->value(
		QStringLiteral("plugin"), QStringLiteral("favoritepresets"))
		.split(QLatin1Char('|'), Qt::SkipEmptyParts);
	if (!files.isEmpty() && !named.isEmpty())
	{
		addHeader(tr("Preset files"));
	}
	for (const auto& file : files)
	{
		auto* item = new QListWidgetItem(QFileInfo(file).fileName(), list);
		item->setToolTip(file);
		item->setData(Qt::UserRole, file);
		if (favorites.contains(file)) { item->setText(QStringLiteral("\u2605 ")
			+ item->text()); }
	}
	list->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(list, &QListWidget::customContextMenuRequested, list,
		[list](const QPoint& pos) {
			auto* item = list->itemAt(pos);
			if (item == nullptr) { return; }
			const QString path = item->data(Qt::UserRole).toString();
			if (path.startsWith(QStringLiteral("preset:"))) { return; }
			auto favorites = ConfigManager::inst()->value(
				QStringLiteral("plugin"), QStringLiteral("favoritepresets"))
				.split(QLatin1Char('|'), Qt::SkipEmptyParts);
			QMenu menu(list);
			const bool isFavorite = favorites.contains(path);
			menu.addAction(isFavorite ? tr("Remove from favorites")
				: tr("Add to favorites"), [item, path, favorites,
				isFavorite]() mutable {
				if (isFavorite) { favorites.removeAll(path); }
				else { favorites.push_front(path); }
				ConfigManager::inst()->setValue(QStringLiteral("plugin"),
					QStringLiteral("favoritepresets"),
					favorites.join(QLatin1Char('|')));
				auto text = item->text();
				if (isFavorite && text.startsWith(QStringLiteral("\u2605 ")))
				{
					item->setText(text.mid(2));
				}
				else if (!isFavorite)
				{
					item->setText(QStringLiteral("\u2605 ") + text);
				}
			});
			menu.addSeparator();
			menu.addAction(tr("Rename..."), [item, path] {
				bool ok = false;
				const auto name = QInputDialog::getText(item->listWidget(),
					tr("Rename preset"), tr("File name:"),
					QLineEdit::Normal, QFileInfo(path).fileName(), &ok);
				if (!ok || name.isEmpty()) { return; }
				// Treat the input as a file name, not a path: otherwise
				// ".." or "dir/name" can escape the preset directory.
				if (QFileInfo(name).fileName() != name
					|| name == QLatin1String(".")
					|| name == QLatin1String(".."))
				{
					return;
				}
				// Keep the preset suffix the browser filters on; otherwise the
				// renamed file would silently disappear from the list.
				QString renamed = name;
				const auto suffix = QFileInfo(path).suffix();
				if (!suffix.isEmpty()
					&& !renamed.endsWith(QLatin1Char('.') + suffix,
						Qt::CaseInsensitive))
				{
					renamed += QLatin1Char('.') + suffix;
				}
				const auto target = QFileInfo(path).absolutePath()
					+ QLatin1Char('/') + renamed;
				if (target == path) { return; }
				if (QFileInfo::exists(target)) { return; }
				if (QFile::rename(path, target))
				{
					// Keep favorites and recents pointing at the file
					// instead of letting the old path go stale.
					auto updatedFavorites = ConfigManager::inst()->value(
						QStringLiteral("plugin"),
						QStringLiteral("favoritepresets"))
						.split(QLatin1Char('|'), Qt::SkipEmptyParts);
					const int favorite =
						updatedFavorites.indexOf(path);
					if (favorite >= 0)
					{
						updatedFavorites[favorite] = target;
						ConfigManager::inst()->setValue(
							QStringLiteral("plugin"),
							QStringLiteral("favoritepresets"),
							updatedFavorites.join(QLatin1Char('|')));
					}
					auto updatedRecents = ConfigManager::inst()->value(
						QStringLiteral("plugin"),
						QStringLiteral("recentpresets"))
						.split(QLatin1Char('|'), Qt::SkipEmptyParts);
					const int recentIndex = updatedRecents.indexOf(path);
					if (recentIndex >= 0)
					{
						updatedRecents[recentIndex] = target;
						ConfigManager::inst()->setValue(
							QStringLiteral("plugin"),
							QStringLiteral("recentpresets"),
							updatedRecents.join(QLatin1Char('|')));
					}
					item->setText(favorite >= 0
						? QStringLiteral("\u2605 ") + renamed : renamed);
					item->setToolTip(target);
					item->setData(Qt::UserRole, target);
				}
			});
			menu.addAction(tr("Delete..."), [item, path] {
				auto* listWidget = item->listWidget();
				if (QMessageBox::question(listWidget,
					tr("Delete preset"),
					tr("Delete \"%1\"?").arg(QFileInfo(path).fileName()))
					!= QMessageBox::Yes)
				{
					return;
				}
				// Move to the trash when possible so the file can be restored;
				// fall back to a plain remove on platforms without one.
				bool removed = QFile::moveToTrash(path);
				if (!removed) { removed = QFile::remove(path); }
				if (!removed)
				{
					QMessageBox::warning(listWidget, tr("Delete preset"),
						tr("The preset file could not be deleted."));
					return;
				}
				// Drop stale favorites/recents entries for the removed file.
				for (const auto* key : {"favoritepresets", "recentpresets"})
				{
					const QString attribute = QString::fromLatin1(key);
					auto values = ConfigManager::inst()->value(
						QStringLiteral("plugin"), attribute)
						.split(QLatin1Char('|'), Qt::SkipEmptyParts);
					if (values.removeAll(path) > 0)
					{
						ConfigManager::inst()->setValue(
							QStringLiteral("plugin"), attribute,
							values.join(QLatin1Char('|')));
					}
				}
				delete item;
			});
			menu.exec(list->viewport()->mapToGlobal(pos));
		});
	auto addImportedItem = [list](const QString& destination) {
		for (int row = 0; row < list->count(); ++row)
		{
			if (list->item(row)->data(Qt::UserRole).toString() == destination)
			{
				return;
			}
		}
		QString text = QFileInfo(destination).fileName();
		const auto favorites = ConfigManager::inst()->value(
			QStringLiteral("plugin"), QStringLiteral("favoritepresets"))
			.split(QLatin1Char('|'), Qt::SkipEmptyParts);
		if (favorites.contains(destination))
		{
			text.prepend(QStringLiteral("\u2605 "));
		}
		auto* item = new QListWidgetItem(text, list);
		item->setToolTip(destination);
		item->setData(Qt::UserRole, destination);
	};

	std::function<void(const QStringList&)> importFiles =
		[&dialog, addImportedItem, acceptsFile](const QStringList& paths) {
		const QString targetDir = ConfigManager::inst()->userPresetsDir();
		if (!QDir().mkpath(targetDir))
		{
			QMessageBox::warning(&dialog, tr("Import preset"),
				tr("The user preset folder could not be created."));
			return;
		}
		int failed = 0;
		for (const auto& path : paths)
		{
			if (!acceptsFile(path)) { continue; }
			const QFileInfo source(path);
			if (!source.isFile()) { continue; }
			QString destination = targetDir + source.fileName();
			if (QFileInfo::exists(destination))
			{
				QMessageBox box(QMessageBox::Question, tr("Import preset"),
					tr("\"%1\" already exists in the preset folder.")
						.arg(source.fileName()),
					QMessageBox::NoButton, &dialog);
				box.setInformativeText(tr(
					"Replace the existing file or keep both copies?"));
				auto* replace = box.addButton(tr("Replace"),
					QMessageBox::AcceptRole);
				auto* keepBoth = box.addButton(tr("Keep both"),
					QMessageBox::ActionRole);
				auto* skip = box.addButton(tr("Skip"),
					QMessageBox::RejectRole);
				box.exec();
				if (box.clickedButton() == skip
					|| box.clickedButton() == nullptr)
				{
					continue;
				}
				if (box.clickedButton() == keepBoth)
				{
					const auto suffix = source.suffix();
					const auto base = source.completeBaseName();
					for (int copy = 2; ; ++copy)
					{
						QString candidate = targetDir + base
							+ QStringLiteral(" (") + QString::number(copy)
							+ QLatin1Char(')');
						if (!suffix.isEmpty())
						{
							candidate += QLatin1Char('.') + suffix;
						}
						if (!QFileInfo::exists(candidate))
						{
							destination = candidate;
							break;
						}
					}
				}
				else if (box.clickedButton() == replace)
				{
					QFile::remove(destination);
				}
			}
			if (!QFile::copy(path, destination))
			{
				++failed;
				continue;
			}
			addImportedItem(destination);
		}
		if (failed > 0)
		{
			QMessageBox::warning(&dialog, tr("Import preset"),
				tr("%1 preset file(s) could not be imported.").arg(failed));
		}
	};

	auto* dropList = static_cast<PresetDropList*>(list);
	// Importing files only makes sense for formats with a file loader.
	list->setAcceptDrops(canLoadFiles && !suffixes.isEmpty());
	dropList->onDrop = importFiles;

	layout->addWidget(list, 1);
	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open
		| QDialogButtonBox::Close, &dialog);
	auto* importButton = buttons->addButton(tr("Import..."),
		QDialogButtonBox::ActionRole);
	importButton->setToolTip(tr(
		"Copy preset files into the user preset folder"));
	connect(importButton, &QPushButton::clicked, &dialog, [&] {
		QString filter = tr("All files (*)");
		if (!nameFilters.isEmpty())
		{
			filter = tr("Preset files (%1);;All files (*)")
				.arg(nameFilters.join(QLatin1Char(' ')));
		}
		const auto paths = QFileDialog::getOpenFileNames(&dialog,
			tr("Import presets"), QString(), filter);
		if (!paths.isEmpty()) { importFiles(paths); }
	});
	layout->addWidget(buttons);
	bool loaded = false;
	auto loadSelected = [&] {
		auto* item = list->currentItem();
		if (item == nullptr) { return; }
		const QString path = item->data(Qt::UserRole).toString();
		if (path.startsWith(QStringLiteral("preset:")))
		{
			// Named presets (LV2) are not files; load them by index.
			bool ok = false;
			const int index = path.mid(7).toInt(&ok);
			if (!ok || index < 0) { return; }
			if (actions.selectPreset)
			{
				// Also keeps the preset combo in sync.
				actions.selectPreset(index);
			}
			else if (actions.loadNamedPreset)
			{
				actions.loadNamedPreset(index);
			}
			else
			{
				return;
			}
			loaded = true;
			dialog.accept();
			return;
		}
		if (!actions.loadPresetAt) { return; }
		QString error;
		if (!actions.loadPresetAt(path, &error))
		{
			QMessageBox::warning(&dialog, tr("Preset"),
				error.isEmpty() ? tr("Could not load the preset.") : error);
			return;
		}
		QStringList updated{path};
		for (const auto& previous : recent)
		{
			if (previous != path && updated.size() < 10)
			{
				updated.push_back(previous);
			}
		}
		ConfigManager::inst()->setValue(QStringLiteral("plugin"),
			QStringLiteral("recentpresets"), updated.join(QLatin1Char('|')));
		loaded = true;
		dialog.accept();
	};
	connect(buttons, &QDialogButtonBox::accepted, &dialog, loadSelected);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	connect(list, &QListWidget::itemDoubleClicked, &dialog,
		[loadSelected](QListWidgetItem*) { loadSelected(); });
	connect(search, &QLineEdit::textChanged, &dialog,
		[list](const QString& text) {
			for (int index = 0; index < list->count(); ++index)
			{
				if (!(list->item(index)->flags() & Qt::ItemIsSelectable))
				{
					continue;
				}
				list->item(index)->setHidden(
					!list->item(index)->text().contains(text,
						Qt::CaseInsensitive));
			}
		});
	dialog.exec();
	return loaded;
}




bool HostedPluginPanel::updateCrashStatus()
{
	const bool crashed = m_actions.hasHostCrash && m_actions.hasHostCrash();
	m_crashLabel->setVisible(crashed);
	m_crashDetailsButton->setVisible(
		crashed && m_actions.hostCrashDetails != nullptr);
	m_crashLabel->setToolTip(
		crashed && m_actions.hostCrashDetails
			? m_actions.hostCrashDetails() : QString());
	return crashed;
}




void HostedPluginPanel::updateInfo()
{
	const QString name = m_actions.name ? m_actions.name() : QString();
	const QString vendor = m_actions.vendor ? m_actions.vendor() : QString();
	const QString location = m_actions.location ? m_actions.location() : QString();

	m_title->setText(name.isEmpty() ? tr("No plugin loaded") : name);
	m_title->setToolTip(location);
	m_vendor->setText(vendor.isEmpty() ? QString() : tr("by %1").arg(vendor));
	m_vendor->setVisible(!vendor.isEmpty());

	const bool hasMode = m_actions.isProcessIsolated != nullptr
		&& !name.isEmpty();
	const bool isolated = hasMode && m_actions.isProcessIsolated();
	m_hostMode->setText(isolated ? tr("Isolated") : tr("In-process"));
	m_hostMode->setToolTip(isolated
		? tr("The plugin runs in an isolated helper process.")
		: tr("The plugin runs inside LMMS and is not crash-isolated."));
	m_hostMode->setVisible(hasMode);

	const QString scaleHint = m_actions.editorScaleHint
		? m_actions.editorScaleHint() : QString();
	m_scaleHint->setText(scaleHint);
	m_scaleHint->setVisible(!scaleHint.isEmpty());

	const bool crashed = updateCrashStatus();

	const bool canRoute = (m_actions.outputBuses != nullptr
		&& m_actions.outputBuses().size() > 1)
		|| (m_actions.inputBuses != nullptr
			&& m_actions.inputBuses().size() > 1);
	m_routingButton->setVisible(canRoute);

	m_defaultButton->setVisible(m_actions.saveAsDefault != nullptr);
	m_portabilityButton->setVisible(
		m_actions.portabilityReport != nullptr);

	const bool canSnapshot = m_actions.storeSnapshot != nullptr;
	m_snapshotA->setVisible(canSnapshot);
	m_snapshotB->setVisible(canSnapshot);
	if (canSnapshot && m_actions.hasSnapshot)
	{
		m_snapshotA->setEnabled(m_actions.hasSnapshot(0));
		m_snapshotB->setEnabled(m_actions.hasSnapshot(1));
	}

	const bool canBypass = m_actions.setBypassed != nullptr;
	m_bypassButton->setVisible(canBypass);
	if (canBypass)
	{
		QSignalBlocker blocker(m_bypassButton);
		m_bypassButton->setChecked(
			m_actions.isBypassed && m_actions.isBypassed());
	}

	const bool hasEditor = m_actions.hasEditor && m_actions.hasEditor();
	const bool editorVisible = hasEditor && m_actions.isEditorVisible
		&& m_actions.isEditorVisible();
	m_guiButton->setEnabled(hasEditor && !crashed);
	const QString editorHint = m_actions.editorHint
		? m_actions.editorHint().trimmed() : QString();
	m_guiButton->setToolTip(hasEditor
		? tr("Open or close the plugin's own window.")
		: (editorHint.isEmpty() ? tr("This plugin has no editor.")
								: editorHint));
	{
		QSignalBlocker blocker(m_guiButton);
		m_guiButton->setChecked(editorVisible);
	}

	const bool canReload = m_actions.canReload && m_actions.canReload();
	m_reloadButton->setVisible(canReload);
	const bool canLoadPreset = m_actions.canOpenPreset && m_actions.canOpenPreset();
	m_loadPresetButton->setVisible(canLoadPreset);
	const bool canSavePreset = m_actions.canSavePreset && m_actions.canSavePreset();
	m_savePresetButton->setVisible(canSavePreset);
	m_browsePresetButton->setVisible(m_actions.loadPresetAt != nullptr
		|| m_actions.loadNamedPreset != nullptr);
	m_loadPresetButton->setEnabled(!crashed);
	m_savePresetButton->setEnabled(!crashed);
	m_browsePresetButton->setEnabled(!crashed);
	m_presetBox->setEnabled(!crashed);
	const bool hasHelp = m_actions.hasHelp && m_actions.hasHelp();
	m_helpButton->setVisible(hasHelp);
}




void HostedPluginPanel::updatePresets()
{
	const int count = m_actions.presetCount ? m_actions.presetCount() : 0;
	QSignalBlocker blocker(m_presetBox);
	m_presetBox->setVisible(count > 0);
	m_presetLabel->setVisible(count > 0);
	if (count <= 0)
	{
		if (m_presetBox->count() != 0) { m_presetBox->clear(); }
		m_presetBox->setCurrentIndex(-1);
		return;
	}
	QStringList names;
	names.reserve(count);
	for (int index = 0; index < count; ++index)
	{
		names.push_back(m_actions.presetName
			? m_actions.presetName(index) : QString::number(index + 1));
	}
	bool rebuild = m_presetBox->count() != count;
	if (!rebuild)
	{
		for (int index = 0; index < count; ++index)
		{
			if (m_presetBox->itemText(index) != names[index])
			{
				rebuild = true;
				break;
			}
		}
	}
	if (rebuild)
	{
		m_presetBox->clear();
		m_presetBox->addItems(names);
	}
	const int current = m_actions.currentPreset ? m_actions.currentPreset() : -1;
	// A negative/out-of-range index means the plugin holds a state that does
	// not match any listed preset (for example an LV2 project state). Show no
	// selection rather than pretending the first preset is active.
	const int target = current >= 0 && current < count ? current : -1;
	if (m_presetBox->currentIndex() != target)
	{
		m_presetBox->setCurrentIndex(target);
	}
}




void HostedPluginPanel::updateUnits()
{
	const auto units = m_actions.units ? m_actions.units()
		: std::vector<HostedPluginUnit>{};
	const bool show = units.size() > 1 && m_actions.selectUnit != nullptr;
	m_unitLabel->setVisible(show);
	m_unitBox->setVisible(show);
	if (!show)
	{
		if (m_unitBox->count() != 0) { m_unitBox->clear(); }
		return;
	}
	QSignalBlocker blocker(m_unitBox);
	bool rebuild = m_unitBox->count() != static_cast<int>(units.size());
	if (!rebuild)
	{
		for (int index = 0; index < m_unitBox->count(); ++index)
		{
			const auto& unit = units[static_cast<std::size_t>(index)];
			if (m_unitBox->itemText(index) != unit.name
				|| m_unitBox->itemData(index).toInt() != unit.id)
			{
				rebuild = true;
				break;
			}
		}
	}
	if (rebuild)
	{
		m_unitBox->clear();
		for (const auto& unit : units)
		{
			m_unitBox->addItem(unit.name, unit.id);
		}
	}
	const int current = m_actions.currentUnit ? m_actions.currentUnit() : -1;
	const int target = current >= 0
		? m_unitBox->findData(current) : -1;
	if (m_unitBox->currentIndex() != target)
	{
		m_unitBox->setCurrentIndex(target);
	}
}




void HostedPluginPanel::setParametersVisible(bool visible)
{
	if (m_parametersButton->isChecked() != visible)
	{
		QSignalBlocker blocker(m_parametersButton);
		m_parametersButton->setChecked(visible);
	}
	m_parametersWidget->setVisible(visible);
	m_outerLayout->setStretchFactor(m_parametersWidget, visible ? 1 : 0);
	setSizePolicy(QSizePolicy::Preferred,
		visible ? QSizePolicy::Expanding : QSizePolicy::Fixed);
	updateGeometry();
	if (visible) { rebuildParameters(); }
	emit parametersVisibleChanged(visible);
}




bool HostedPluginPanel::parametersVisible() const
{
	return m_parametersWidget->isVisible();
}




void HostedPluginPanel::clearParameters()
{
	while (auto* item = m_parameterLayout->takeAt(0))
	{
		delete item->widget();
		delete item;
	}
	m_rows.clear();
	m_sections.clear();
	m_controls.clear();
}




void HostedPluginPanel::rebuildParameters()
{
	clearParameters();

	if (!m_parameterProvider)
	{
		return;
	}

	std::vector<HostedParameterEntry> entries;
	for (auto& entry : m_parameterProvider())
	{
		if (entry.model != nullptr)
		{
			entries.push_back(std::move(entry));
		}
	}
	const bool grouped = std::any_of(entries.begin(), entries.end(),
		[](const HostedParameterEntry& entry)
		{
			return !entry.groupPath.isEmpty();
		});
	if (!grouped)
	{
		std::stable_sort(entries.begin(), entries.end(),
			[](const HostedParameterEntry& a, const HostedParameterEntry& b)
			{
				const int insensitive = QString::compare(
					a.name, b.name, Qt::CaseInsensitive);
				if (insensitive != 0)
				{
					return insensitive < 0;
				}
				return QString::compare(a.name, b.name, Qt::CaseSensitive) < 0;
			});
	}

	QHash<QString, ParameterSection*> sectionsByPath;
	const auto addRow = [this](const HostedParameterEntry& entry,
		QVBoxLayout* layout)
	{
		auto* row = new QWidget;
		row->setObjectName(QStringLiteral("parameterRow"));
		row->setProperty("parameterName", entry.name);
		auto* rowLayout = new QHBoxLayout(row);
		rowLayout->setContentsMargins(0, 0, 0, 0);

		auto* nameLabel = new QLabel(entry.name, row);
		nameLabel->setMinimumWidth(150);
		nameLabel->setMaximumWidth(220);
		nameLabel->setToolTip(entry.name);
		rowLayout->addWidget(nameLabel);

		std::unique_ptr<Control> control;
		if (auto* floatModel = dynamic_cast<FloatModel*>(entry.model))
		{
			Q_UNUSED(floatModel)
			control = std::make_unique<KnobControl>(QString(), row);
		}
		else if (dynamic_cast<ComboBoxModel*>(entry.model) != nullptr)
		{
			// ComboBoxModel derives from IntModel; test it first.
			control = std::make_unique<ComboControl>(row);
		}
		else if (auto* intModel = dynamic_cast<IntModel*>(entry.model))
		{
			const int digits = std::max(1, static_cast<int>(
				QString::number(static_cast<int>(intModel->maxValue())).size()));
			control = std::make_unique<LcdControl>(digits, row);
		}
		else if (dynamic_cast<BoolModel*>(entry.model) != nullptr)
		{
			control = std::make_unique<CheckControl>(row);
		}
		if (!control)
		{
			delete row;
			return;
		}
		control->setText(QString());
		control->setModel(entry.model);
		rowLayout->addWidget(control->topWidget(), 1);

		const auto formatter = entry.format;
		auto formatValue = [model = entry.model, formatter](double value)
		{
			const QString text = formatter ? formatter(value) : QString();
			return text.isEmpty()
				? model->displayValue(static_cast<float>(value)) : text;
		};
		auto* valueLabel = new QLabel(
			formatValue(entry.model->value<float>()), row);
		valueLabel->setMinimumWidth(70);
		valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		rowLayout->addWidget(valueLabel);
		QObject::connect(entry.model, &Model::dataChanged, valueLabel,
			[model = entry.model, valueLabel, formatValue] {
				valueLabel->setText(
					formatValue(model->value<float>()));
			});

		auto* automatedLabel = new QLabel(entry.automated ? tr("A") : QString(),
			row);
		automatedLabel->setObjectName(QStringLiteral("parameterAutomated"));
		automatedLabel->setToolTip(tr("Parameter is automated or controlled"));
		automatedLabel->setMinimumWidth(12);
		rowLayout->addWidget(automatedLabel);

		layout->addWidget(row);
		m_rows.push_back({row, entry.name, entry.automated, entry.groupPath});
		m_controls.push_back(std::move(control));
		connect(entry.model, &Model::dataChanged, row,
			[this, model = entry.model, automatedLabel, rowWidget = row] {
				const bool controlled = model->isAutomatedOrControlled();
				automatedLabel->setText(controlled ? tr("A") : QString());
				for (auto& candidate : m_rows)
				{
					if (candidate.widget != rowWidget) { continue; }
					if (candidate.automated != controlled)
					{
						candidate.automated = controlled;
						if (m_automatedOnly->isChecked())
						{
							filterParameters();
						}
					}
					break;
				}
			});
	};

	for (const auto& entry : entries)
	{
		QVBoxLayout* layout = m_parameterLayout;
		QStringList prefix;
		for (const QString& group : entry.groupPath)
		{
			prefix.append(group);
			const QString key = prefix.join(QChar(0x1f));
			auto it = sectionsByPath.constFind(key);
			ParameterSection* section = nullptr;
			if (it == sectionsByPath.constEnd())
			{
				auto created = std::make_unique<ParameterSection>();
				created->path = prefix;
				created->widget = new QWidget;
				auto* sectionLayout = new QVBoxLayout(created->widget);
				sectionLayout->setContentsMargins(0, 0, 0, 0);
				sectionLayout->setSpacing(2);

				auto* toggle = new QToolButton(created->widget);
				toggle->setObjectName(QStringLiteral("parameterGroup"));
				toggle->setProperty("groupName", prefix.last());
				toggle->setProperty("groupPath", prefix);
				toggle->setText(prefix.last());
				toggle->setToolTip(prefix.join(QStringLiteral(" / ")));
				toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
				toggle->setArrowType(Qt::DownArrow);
				toggle->setCheckable(true);
				toggle->setChecked(true);
				toggle->setAutoRaise(true);
				toggle->setSizePolicy(
					QSizePolicy::Expanding, QSizePolicy::Fixed);
				sectionLayout->addWidget(toggle);
				created->toggle = toggle;

				created->content = new QWidget(created->widget);
				created->contentLayout =
					new QVBoxLayout(created->content);
				created->contentLayout->setContentsMargins(
					12, 0, 0, 0);
				created->contentLayout->setSpacing(2);
				sectionLayout->addWidget(created->content);

				layout->addWidget(created->widget);
				section = created.get();
				m_sections.push_back(std::move(created));
				sectionsByPath.insert(key, section);
				connect(toggle, &QToolButton::toggled, this,
					[this, section](bool expanded) {
						section->expanded = expanded;
						section->toggle->setArrowType(expanded
							? Qt::DownArrow : Qt::RightArrow);
						filterParameters();
					});
			}
			else
			{
				section = it.value();
			}
			layout = section->contentLayout;
		}
		addRow(entry, layout);
	}

	m_parameterLayout->addStretch();
	filterParameters();
}




void HostedPluginPanel::filterParameters()
{
	const QString filter = m_search->text();
	const bool automatedOnly = m_automatedOnly->isChecked();
	const bool filterActive = !filter.isEmpty() || automatedOnly;
	const auto setExpanded = [](ParameterSection* section, bool expanded)
	{
		section->expanded = expanded;
		QSignalBlocker blocker(section->toggle);
		section->toggle->setChecked(expanded);
		section->toggle->setArrowType(
			expanded ? Qt::DownArrow : Qt::RightArrow);
	};
	if (filterActive && !m_filterActive)
	{
		// Searching should reveal matching parameters even inside sections the
		// user had collapsed; restore that state when the filter is cleared.
		for (auto& section : m_sections)
		{
			section->expandedBeforeFilter = section->expanded;
			setExpanded(section.get(), true);
		}
	}
	else if (!filterActive && m_filterActive)
	{
		for (auto& section : m_sections)
		{
			setExpanded(section.get(), section->expandedBeforeFilter);
		}
	}
	m_filterActive = filterActive;

	const auto matches = [&](const ParameterRow& row)
	{
		return (filter.isEmpty()
			|| row.name.contains(filter, Qt::CaseInsensitive))
			&& (!automatedOnly || row.automated);
	};
	for (const auto& row : m_rows)
	{
		row.widget->setVisible(matches(row));
	}
	for (auto& section : m_sections)
	{
		bool hasMatch = false;
		for (const auto& row : m_rows)
		{
			if (!matches(row)
				|| row.groupPath.size() < section->path.size())
			{
				continue;
			}
			bool prefixMatch = true;
			for (int index = 0; index < section->path.size(); ++index)
			{
				if (row.groupPath.at(index) != section->path.at(index))
				{
					prefixMatch = false;
					break;
				}
			}
			if (prefixMatch)
			{
				hasMatch = true;
				break;
			}
		}
		section->widget->setVisible(hasMatch);
		section->content->setVisible(hasMatch && section->expanded);
	}
}

} // namespace lmms::gui
