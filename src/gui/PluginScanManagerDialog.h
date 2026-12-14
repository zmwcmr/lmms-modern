/*
 * PluginScanManagerDialog.h - view and edit cached plugin scan results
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

#ifndef LMMS_GUI_PLUGIN_SCAN_MANAGER_DIALOG_H
#define LMMS_GUI_PLUGIN_SCAN_MANAGER_DIALOG_H

#include <memory>
#include <vector>

#include <QDialog>

#include "PluginScanCache.h"
#include "PluginScanResult.h"

class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace lmms::gui
{

/*! Lists every cached plugin scan result and lets the user enable/disable
 *  entries or clear a format's cache. Plugin lists reload the cache on the
 *  next rescan or restart. */
class PluginScanManagerDialog : public QDialog
{
	Q_OBJECT
public:
	explicit PluginScanManagerDialog(QWidget* parent = nullptr);

private:
	void refresh();
	void updateEntry(QTreeWidgetItem* item);
	void clearCurrentFormat();
	void updateProgress();
	void cancelScans();

	QComboBox* m_format = nullptr;
	QTreeWidget* m_tree = nullptr;
	QLabel* m_progressLabel = nullptr;
	QProgressBar* m_progressBar = nullptr;
	QPushButton* m_cancelButton = nullptr;
	std::vector<std::unique_ptr<PluginScanCache>> m_caches;
};

} // namespace lmms::gui

#endif
