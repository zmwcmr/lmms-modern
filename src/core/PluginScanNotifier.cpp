/*
 * PluginScanNotifier.cpp - cross-format scan completion notifications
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

#include "PluginScanNotifier.h"

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

namespace lmms
{

namespace
{

using Clock = std::chrono::steady_clock;
constexpr auto progressInterval = std::chrono::milliseconds(100);

} // namespace

PluginScanNotifier& PluginScanNotifier::instance()
{
	// Intentionally leaked: scanner worker threads can finish while other
	// static objects are already being destroyed during shutdown.
	static auto* notifier = new PluginScanNotifier;
	return *notifier;
}

PluginScanNotifier::PluginScanNotifier(QObject* parent) : QObject(parent)
{
	const auto now = Clock::now();
	for (auto& time : m_lastEmit) { time = now; }
}

std::size_t PluginScanNotifier::indexOf(PluginScanFormat format)
{
	return static_cast<std::size_t>(format);
}

void PluginScanNotifier::begin(PluginScanFormat format, int total,
	const QString& phase)
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto& progress = m_progress[indexOf(format)];
		progress = PluginScanProgress{};
		progress.running = true;
		progress.total = std::max(0, total);
		progress.phase = phase;
		m_lastEmit[indexOf(format)] = Clock::now();
	}
	emit scanProgressChanged(static_cast<int>(format));
}

void PluginScanNotifier::setTotal(PluginScanFormat format, int total)
{
	bool emitNow = false;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto& progress = m_progress[indexOf(format)];
		progress.total = std::max(0, total);
		const auto now = Clock::now();
		emitNow = now - m_lastEmit[indexOf(format)] >= progressInterval;
		if (emitNow) { m_lastEmit[indexOf(format)] = now; }
	}
	if (emitNow) { emit scanProgressChanged(static_cast<int>(format)); }
}

void PluginScanNotifier::setPhase(PluginScanFormat format, const QString& phase)
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_progress[indexOf(format)].phase = phase;
	}
	emit scanProgressChanged(static_cast<int>(format));
}

void PluginScanNotifier::advance(PluginScanFormat format, const QString& current)
{
	bool emitNow = false;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto& progress = m_progress[indexOf(format)];
		if (!progress.running) { return; }
		++progress.done;
		if (!current.isEmpty()) { progress.current = current; }
		const auto now = Clock::now();
		emitNow = now - m_lastEmit[indexOf(format)] >= progressInterval
			|| (progress.total > 0 && progress.done >= progress.total);
		if (emitNow) { m_lastEmit[indexOf(format)] = now; }
	}
	if (emitNow) { emit scanProgressChanged(static_cast<int>(format)); }
}

void PluginScanNotifier::finish(PluginScanFormat format, bool cancelled)
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto& progress = m_progress[indexOf(format)];
		progress.running = false;
		progress.cancelled = cancelled;
		progress.finished = true;
		progress.cancelRequested = false;
	}
	emit scanProgressChanged(static_cast<int>(format));
}

void PluginScanNotifier::requestCancel(PluginScanFormat format)
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		auto& progress = m_progress[indexOf(format)];
		if (progress.running) { progress.cancelRequested = true; }
	}
	emit scanProgressChanged(static_cast<int>(format));
}

void PluginScanNotifier::requestCancelAll()
{
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		for (auto& progress : m_progress)
		{
			if (progress.running) { progress.cancelRequested = true; }
		}
	}
	emit scanProgressChanged(-1);
}

bool PluginScanNotifier::isCancellationRequested(PluginScanFormat format) const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	return m_progress[indexOf(format)].cancelRequested;
}

PluginScanProgress PluginScanNotifier::progress(PluginScanFormat format) const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	return m_progress[indexOf(format)];
}

bool PluginScanNotifier::isRunning(PluginScanFormat format) const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	return m_progress[indexOf(format)].running;
}

bool PluginScanNotifier::anyRunning() const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	for (const auto& progress : m_progress)
	{
		if (progress.running) { return true; }
	}
	return false;
}

namespace
{

// Leaked so scanner shutdown handlers stay valid during static destruction.
std::mutex& shutdownMutex()
{
	static auto* mutex = new std::mutex;
	return *mutex;
}

std::vector<std::function<void()>>& shutdownHandlers()
{
	static auto* handlers = new std::vector<std::function<void()>>;
	return *handlers;
}

} // namespace

void PluginScanNotifier::registerShutdownHandler(std::function<void()> handler)
{
	std::lock_guard<std::mutex> lock(shutdownMutex());
	shutdownHandlers().push_back(std::move(handler));
}

void PluginScanNotifier::shutdownScans()
{
	std::vector<std::function<void()>> handlers;
	{
		std::lock_guard<std::mutex> lock(shutdownMutex());
		handlers = shutdownHandlers();
	}
	for (const auto& handler : handlers)
	{
		handler();
	}
}

void PluginScanNotifier::notify(PluginScanFormat format)
{
	// Emitting from a scanner thread is safe: auto connections to GUI
	// receivers are queued onto the receiver's event loop. Do not queue to
	// this object, because scanner threads have no event loop of their own.
	emit scanFinished(static_cast<int>(format));
}

} // namespace lmms
