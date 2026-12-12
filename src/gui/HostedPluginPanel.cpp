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
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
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

HostedPluginPanel::~HostedPluginPanel() = default;




HostedPluginPanel::HostedPluginPanel(HostedPluginActions actions,
	HostedParameterProvider parameters, QWidget* parent) :
	QWidget(parent),
	m_actions(std::move(actions)),
	m_parameterProvider(std::move(parameters))
{
	setMinimumWidth(360);
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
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
	m_outerLayout->addLayout(infoRow);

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
	m_openButton = new QPushButton(tr("Open..."), this);
	m_openButton->setToolTip(tr("Open a plugin file"));
	presetRow->addWidget(m_openButton);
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
	connect(m_openButton, &QPushButton::clicked, this, [this] {
		if (m_actions.openPlugin) { m_actions.openPlugin(this); }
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
		if ((!m_actions.loadPresetAt || !m_actions.presetDirectories)
			&& !m_actions.loadNamedPreset)
		{
			return;
		}
		QDialog dialog(this);
		dialog.setWindowTitle(tr("Preset browser"));
		dialog.resize(640, 480);
		auto* layout = new QVBoxLayout(&dialog);
		auto* search = new QLineEdit(&dialog);
		search->setPlaceholderText(tr("Filter presets"));
		layout->addWidget(search);
		auto* list = new PresetDropList(&dialog);
		QStringList files;
		const auto named = m_actions.namedPresets
			? m_actions.namedPresets() : QStringList();
		const auto recent = ConfigManager::inst()->value(
			QStringLiteral("plugin"), QStringLiteral("recentpresets"))
			.split(QLatin1Char('|'), Qt::SkipEmptyParts);
		for (const auto& file : recent)
		{
			if (QFileInfo::exists(file)) { files.push_back(file); }
		}
		for (const auto& directory : m_actions.presetDirectories())
		{
			if (directory.isEmpty()) { continue; }
			QDirIterator it(directory,
				{QStringLiteral("*.vstpreset"), QStringLiteral("*.fxp"),
					QStringLiteral("*.fxb")},
				QDir::Files, QDirIterator::Subdirectories);
			while (it.hasNext()) { files.push_back(it.next()); }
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
		connect(list, &QListWidget::customContextMenuRequested, this,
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
					const auto target = QFileInfo(path).absolutePath()
						+ QLatin1Char('/') + name;
					if (QFileInfo::exists(target)) { return; }
					if (QFile::rename(path, target))
					{
						item->setText(name);
						item->setToolTip(target);
						item->setData(Qt::UserRole, target);
					}
				});
				menu.addAction(tr("Delete..."), [item, path] {
					if (QMessageBox::question(item->listWidget(),
						tr("Delete preset"),
						tr("Delete \"%1\"?").arg(QFileInfo(path).fileName()))
						!= QMessageBox::Yes)
					{
						return;
					}
					if (QFile::remove(path)) { delete item; }
				});
				menu.exec(list->viewport()->mapToGlobal(pos));
			});
		auto* dropList = static_cast<PresetDropList*>(list);
		dropList->onDrop = [list](const QStringList& paths) {
			const QString target = ConfigManager::inst()->userPresetsDir();
			QDir().mkpath(target);
			for (const auto& path : paths)
			{
				auto destination = target + QFileInfo(path).fileName();
				if (QFileInfo::exists(destination)) { QFile::remove(destination); }
				if (!QFile::copy(path, destination)) { continue; }
				auto* item = new QListWidgetItem(
					QFileInfo(destination).fileName(), list);
				item->setToolTip(destination);
				item->setData(Qt::UserRole, destination);
			}
		};
		layout->addWidget(list, 1);
		auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open
			| QDialogButtonBox::Close, &dialog);
		layout->addWidget(buttons);
		auto loadSelected = [this, list, &dialog, &recent] {
			auto* item = list->currentItem();
			if (item == nullptr || !m_actions.loadPresetAt) { return; }
			QString error;
			const QString path = item->data(Qt::UserRole).toString();
			if (!m_actions.loadPresetAt(path, &error))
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
			dialog.accept();
		};
		connect(buttons, &QDialogButtonBox::accepted, this, loadSelected);
		connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		connect(list, &QListWidget::itemDoubleClicked, this,
			[loadSelected](QListWidgetItem*) { loadSelected(); });
		connect(search, &QLineEdit::textChanged, this,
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
		refresh();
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
	if (m_parametersWidget->isVisible())
	{
		rebuildParameters();
	}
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
	m_guiButton->setEnabled(hasEditor);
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
	const bool canOpen = m_actions.canOpenPlugin && m_actions.canOpenPlugin();
	m_openButton->setVisible(canOpen);
	const bool canLoadPreset = m_actions.canOpenPreset && m_actions.canOpenPreset();
	m_loadPresetButton->setVisible(canLoadPreset);
	const bool canSavePreset = m_actions.canSavePreset && m_actions.canSavePreset();
	m_savePresetButton->setVisible(canSavePreset);
	m_browsePresetButton->setVisible(m_actions.loadPresetAt != nullptr
		|| m_actions.loadNamedPreset != nullptr);
	const bool hasHelp = m_actions.hasHelp && m_actions.hasHelp();
	m_helpButton->setVisible(hasHelp);
}




void HostedPluginPanel::updatePresets()
{
	const int count = m_actions.presetCount ? m_actions.presetCount() : 0;
	QSignalBlocker blocker(m_presetBox);
	m_presetBox->clear();
	m_presetBox->setVisible(count > 0);
	m_presetLabel->setVisible(count > 0);
	if (count <= 0)
	{
		return;
	}
	for (int index = 0; index < count; ++index)
	{
		m_presetBox->addItem(m_actions.presetName
			? m_actions.presetName(index) : QString::number(index + 1));
	}
	const int current = m_actions.currentPreset ? m_actions.currentPreset() : -1;
	m_presetBox->setCurrentIndex(std::max(0, current));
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
	m_controls.clear();
}




void HostedPluginPanel::rebuildParameters()
{
	clearParameters();

	if (!m_parameterProvider)
	{
		return;
	}

	for (const auto& entry : m_parameterProvider())
	{
		if (entry.model == nullptr)
		{
			continue;
		}

		auto* row = new QWidget;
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
			continue;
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
		automatedLabel->setToolTip(tr("Parameter is automated or controlled"));
		automatedLabel->setMinimumWidth(12);
		rowLayout->addWidget(automatedLabel);

		m_parameterLayout->addWidget(row);
		m_rows.push_back({row, entry.name, entry.automated});
		m_controls.push_back(std::move(control));
	}

	m_parameterLayout->addStretch();
	filterParameters();
}




void HostedPluginPanel::filterParameters()
{
	const QString filter = m_search->text();
	const bool automatedOnly = m_automatedOnly->isChecked();
	for (const auto& row : m_rows)
	{
		const bool visible = (filter.isEmpty()
			|| row.name.contains(filter, Qt::CaseInsensitive))
			&& (!automatedOnly || row.automated);
		row.widget->setVisible(visible);
	}
}

} // namespace lmms::gui
