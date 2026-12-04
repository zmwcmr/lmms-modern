/*
 * PluginScanNotifier.h - cross-format scan completion notifications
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
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 */

#ifndef LMMS_PLUGIN_SCAN_NOTIFIER_H
#define LMMS_PLUGIN_SCAN_NOTIFIER_H

#include <functional>

#include <QObject>

#include "PluginScanResult.h"
#include "lmms_export.h"

namespace lmms
{

/*! Delivers scan-completion events from scanner threads to the GUI thread.
 *
 *  Format-specific scanners own their snapshots and call notify() after
 *  publishing one. The signal is always queued so a scanner thread never
 *  touches widgets.
 */
class LMMS_EXPORT PluginScanNotifier : public QObject
{
	Q_OBJECT
public:
	static PluginScanNotifier& instance();

	void notify(PluginScanFormat format);

	//! Register a callback which joins a scanner worker before the audio
	//! engine and song are destroyed. Handlers must be idempotent.
	static void registerShutdownHandler(std::function<void()> handler);
	//! Stop and join all registered scanner workers. Called when the
	//! application and the engine shut down; safe to call more than once.
	static void shutdownScans();

signals:
	void scanFinished(int format);

private:
	explicit PluginScanNotifier(QObject* parent = nullptr);
};

} // namespace lmms

#endif // LMMS_PLUGIN_SCAN_NOTIFIER_H
