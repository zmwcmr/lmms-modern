/*
 * PluginScanManagerDialog.cpp - view and edit cached plugin scan results
 *
 * Copyright (c) 2026 LMMS contributors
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

#include "PluginScanManagerDialog.h"

#include "ClapScan.h"
#include "ConfigManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace lmms::gui
{

namespace
{

constexpr int formatCount = 4;

PluginScanFormat formatAt(int index)
{
	switch (index)
	{
	case 1: return PluginScanFormat::Vst3;
	case 2: return PluginScanFormat::Lv2;
	case 3: return PluginScanFormat::Clap;
	default: return PluginScanFormat::Vst2;
	}
}

} // namespace




PluginScanManagerDialog::PluginScanManagerDialog(QWidget* parent) :
	QDialog(parent)
{
	setWindowTitle(tr("Plugin scan manager"));
	resize(900, 520);

	auto* layout = new QVBoxLayout(this);
	auto* row = new QHBoxLayout();
	row->addWidget(new QLabel(tr("Format:"), this));
	m_format = new QComboBox(this);
	m_format->addItem(tr("All formats"), -1);
	m_format->addItem(pluginScanFormatName(PluginScanFormat::Vst2), 0);
	m_format->addItem(pluginScanFormatName(PluginScanFormat::Vst3), 1);
	m_format->addItem(pluginScanFormatName(PluginScanFormat::Lv2), 2);
	m_format->addItem(pluginScanFormatName(PluginScanFormat::Clap), 3);
	row->addWidget(m_format);
	auto* refreshButton = new QPushButton(tr("Refresh"), this);
	row->addWidget(refreshButton);
	auto* scanClapButton = new QPushButton(tr("Scan CLAP"), this);
	row->addWidget(scanClapButton);
	auto* rescanButton = new QPushButton(tr("Rescan selected"), this);
	row->addWidget(rescanButton);
	auto* clearButton = new QPushButton(tr("Clear selected format"), this);
	row->addWidget(clearButton);
	row->addStretch();
	layout->addLayout(row);

	m_tree = new QTreeWidget(this);
	m_tree->setColumnCount(6);
	m_tree->setHeaderLabels({tr("Enabled"), tr("Format"), tr("Name"),
		tr("Vendor"), tr("Path"), tr("Status")});
	m_tree->setRootIsDecorated(false);
	m_tree->setAlternatingRowColors(true);
	m_tree->header()->setSectionResizeMode(4, QHeaderView::Stretch);
	layout->addWidget(m_tree, 1);

	auto* safeMode = new QCheckBox(tr(
		"Safe mode: skip plugins whose last scan failed"), this);
	safeMode->setChecked(ConfigManager::inst()->value(
		QStringLiteral("plugin"), QStringLiteral("safemode"),
		QStringLiteral("0")) == QLatin1String("1"));
	connect(safeMode, &QCheckBox::toggled, this, [](bool enabled) {
		ConfigManager::inst()->setValue(QStringLiteral("plugin"),
			QStringLiteral("safemode"), enabled ? QStringLiteral("1")
			: QStringLiteral("0"));
		if (enabled) { qputenv("LMMS_PLUGIN_SAFE_MODE", "1"); }
		else { qunsetenv("LMMS_PLUGIN_SAFE_MODE"); }
	});
	layout->addWidget(safeMode);

	auto* note = new QLabel(tr(
		"Changes are kept in the scan cache. Use \"Rescan plugins\" in the "
		"plugin browser (or restart LMMS) to apply them."), this);
	note->setWordWrap(true);
	layout->addWidget(note);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	for (int index = 0; index < formatCount; ++index)
	{
		m_caches.push_back(std::make_unique<PluginScanCache>(formatAt(index)));
		const auto path = PluginScanCache::defaultCachePath(formatAt(index));
		if (!path.isEmpty()) { m_caches.back()->load(path); }
	}

	connect(m_format, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, [this](int) { refresh(); });
	connect(refreshButton, &QPushButton::clicked, this,
		[this] {
			for (auto& cache : m_caches)
			{
				const auto path = PluginScanCache::defaultCachePath(
					cache->format());
				if (!path.isEmpty()) { cache->load(path); }
			}
			refresh();
		});
	connect(scanClapButton, &QPushButton::clicked, this, [this] {
		refreshClapScanCache();
		const auto path = PluginScanCache::defaultCachePath(
			PluginScanFormat::Clap);
		if (!path.isEmpty() && m_caches.size() > 3)
		{
			m_caches[3]->load(path);
		}
		refresh();
	});
	connect(rescanButton, &QPushButton::clicked, this, [this] {
		bool changed = false;
		for (auto* item : m_tree->selectedItems())
		{
			const int formatIndex = item->data(0, Qt::UserRole).toInt();
			if (formatIndex < 0
				|| formatIndex >= static_cast<int>(m_caches.size()))
			{
				continue;
			}
			auto& cache = *m_caches[static_cast<std::size_t>(formatIndex)];
			changed |= cache.remove(item->data(0, Qt::UserRole + 1).toString(),
				item->data(0, Qt::UserRole + 2).toString());
			const auto path = PluginScanCache::defaultCachePath(cache.format());
			if (!path.isEmpty()) { cache.save(path); }
		}
		Q_UNUSED(changed)
		refresh();
	});
	connect(clearButton, &QPushButton::clicked, this,
		&PluginScanManagerDialog::clearCurrentFormat);
	connect(m_tree, &QTreeWidget::itemChanged, this,
		[this](QTreeWidgetItem* item) { updateEntry(item); });

	refresh();
}




void PluginScanManagerDialog::refresh()
{
	const int filter = m_format->currentData().toInt();
	QSignalBlocker blocker(m_tree);
	m_tree->clear();
	for (auto& cache : m_caches)
	{
		const int formatIndex = static_cast<int>(cache->format());
		if (filter >= 0 && filter != formatIndex) { continue; }
		for (const auto& entry : cache->entries())
		{
			auto* item = new QTreeWidgetItem(m_tree);
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(0, entry.disabled ? Qt::Unchecked : Qt::Checked);
			item->setText(1, pluginScanFormatName(entry.format));
			item->setText(2, entry.name.isEmpty()
				? entry.path.section('/', -1) : entry.name);
			item->setText(3, entry.vendor);
			item->setText(4, entry.path);
			item->setText(5, entry.error.isEmpty() ? tr("OK") : entry.error);
			item->setData(0, Qt::UserRole, formatIndex);
			item->setData(0, Qt::UserRole + 1, entry.path);
			item->setData(0, Qt::UserRole + 2, entry.classId);
		}
	}
}




void PluginScanManagerDialog::updateEntry(QTreeWidgetItem* item)
{
	const int formatIndex = item->data(0, Qt::UserRole).toInt();
	if (formatIndex < 0 || formatIndex >= static_cast<int>(m_caches.size()))
	{
		return;
	}
	auto& cache = *m_caches[static_cast<std::size_t>(formatIndex)];
	cache.setDisabled(item->data(0, Qt::UserRole + 1).toString(),
		item->data(0, Qt::UserRole + 2).toString(),
		item->checkState(0) != Qt::Checked);
	const auto path = PluginScanCache::defaultCachePath(cache.format());
	if (!path.isEmpty()) { cache.save(path); }
}




void PluginScanManagerDialog::clearCurrentFormat()
{
	const int filter = m_format->currentData().toInt();
	for (auto& cache : m_caches)
	{
		const int formatIndex = static_cast<int>(cache->format());
		if (filter >= 0 && filter != formatIndex) { continue; }
		cache->clear();
		const auto path = PluginScanCache::defaultCachePath(cache->format());
		if (!path.isEmpty()) { cache->save(path); }
	}
	refresh();
}

} // namespace lmms::gui
