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

#include <array>
#include <chrono>
#include <functional>
#include <mutex>

#include <QObject>
#include <QString>

#include "PluginScanResult.h"
#include "lmms_export.h"

namespace lmms
{

/*! Progress of one format's scan, shared between scanner threads and the GUI.
 *
 *  Scanners call begin()/setTotal()/advance()/finish() from their worker
 *  thread; the scan manager and the plugin browser read snapshots through
 *  progress() and react to scanProgressChanged().
 */
struct PluginScanProgress
{
	bool running = false;
	bool cancelRequested = false;
	bool cancelled = false;
	//! Finished at least once since the last begin() (success or cancel).
	bool finished = false;
	int done = 0;
	int total = 0;
	QString phase;
	QString current;
};

/*! Delivers scan progress and completion events to the GUI thread.
 *
 *  Format-specific scanners own their snapshots and call notify() after
 *  publishing one. The signals are always queued so a scanner thread never
 *  touches widgets.
 */
class LMMS_EXPORT PluginScanNotifier : public QObject
{
	Q_OBJECT
public:
	static PluginScanNotifier& instance();

	//! Start a job for one format; replaces any previous progress.
	void begin(PluginScanFormat format, int total = 0,
		const QString& phase = QString());
	void setTotal(PluginScanFormat format, int total);
	void setPhase(PluginScanFormat format, const QString& phase);
	//! Mark one item as processed and optionally describe it.
	void advance(PluginScanFormat format, const QString& current = QString());
	//! Finish a job. A cancelled job keeps its partial cache.
	void finish(PluginScanFormat format, bool cancelled = false);

	//! Ask the scanner for this format (or all formats) to stop early.
	void requestCancel(PluginScanFormat format);
	void requestCancelAll();
	bool isCancellationRequested(PluginScanFormat format) const;

	PluginScanProgress progress(PluginScanFormat format) const;
	bool isRunning(PluginScanFormat format) const;
	bool anyRunning() const;

	void notify(PluginScanFormat format);

	//! Register a callback which joins a scanner worker before the audio
	//! engine and song are destroyed. Handlers must be idempotent.
	static void registerShutdownHandler(std::function<void()> handler);
	//! Stop and join all registered scanner workers. Called when the
	//! application and the engine shut down; safe to call more than once.
	static void shutdownScans();

signals:
	void scanFinished(int format);
	void scanProgressChanged(int format);

private:
	explicit PluginScanNotifier(QObject* parent = nullptr);

	static constexpr int formatCount = 4;
	static std::size_t indexOf(PluginScanFormat format);

	mutable std::mutex m_mutex;
	std::array<PluginScanProgress, formatCount> m_progress;
	std::array<std::chrono::steady_clock::time_point, formatCount> m_lastEmit;
};

} // namespace lmms

#endif // LMMS_PLUGIN_SCAN_NOTIFIER_H
