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

#include <mutex>
#include <utility>
#include <vector>

namespace lmms
{

PluginScanNotifier& PluginScanNotifier::instance()
{
	// Intentionally leaked: scanner worker threads can finish while other
	// static objects are already being destroyed during shutdown.
	static auto* notifier = new PluginScanNotifier;
	return *notifier;
}

PluginScanNotifier::PluginScanNotifier(QObject* parent) : QObject(parent)
{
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
