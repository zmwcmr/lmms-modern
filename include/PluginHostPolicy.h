/*
 * PluginHostPolicy.h - unified isolation policy for plugin hosts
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

#ifndef LMMS_PLUGIN_HOST_POLICY_H
#define LMMS_PLUGIN_HOST_POLICY_H

#include <QString>

#include "PluginCrashInfo.h"
#include "lmms_export.h"

namespace lmms
{

enum class PluginHostMode
{
	//! The plugin runs in an isolated host process.
	Isolated,
	//! The plugin runs in the LMMS process (explicit debug/escape hatch).
	InProcess,
};

struct PluginHostPolicyDecision
{
	//! Effective mode after applying platform support and overrides.
	PluginHostMode mode = PluginHostMode::Isolated;
	//! True when an environment switch selected the mode explicitly.
	bool explicitMode = false;
	bool isolationSupported = true;
	bool inProcessSupported = true;
	//! Environment variable or "default" that selected the decision.
	QString source = QStringLiteral("default");
};

/*! Single place that decides whether a plugin format is hosted out of
 *  process.
 *
 *  On platforms with host helpers, isolation is the default and there is no
 *  automatic fallback to in-process hosting when a helper is missing or
 *  fails to load: the failure is reported instead, so the user never silently
 *  loses crash containment.
 *
 *  The common override is LMMS_PLUGIN_HOST_MODE=auto|isolated|in-process.
 *  The legacy per-format switches are still honoured when the common
 *  override is auto/unset.
 */
class LMMS_EXPORT PluginHostPolicy
{
public:
	//! Resolve the effective host mode for one format.
	static PluginHostPolicyDecision resolve(PluginFormat format);

	static bool useInProcess(PluginFormat format)
	{
		return resolve(format).mode == PluginHostMode::InProcess;
	}

	static bool supportsIsolation(PluginFormat format);
	static bool supportsInProcess(PluginFormat format);

	static QString hostExecutableName(PluginFormat format);

	/*! Find a plugin host helper executable.
	 *
	 *  An explicit override (for example LMMS_VST3_HOST) is strict: when it
	 *  is set, a missing path is an error instead of falling back to a
	 *  different helper. Without an override, search the plugin directory
	 *  (LMMS_PLUGIN_DIR / "plugins:"), the application directory and its
	 *  plugins/ subdirectory.
	 */
	static QString findHostExecutable(const QString& name,
		const char* overrideEnv = nullptr);
};

} // namespace lmms

#endif // LMMS_PLUGIN_HOST_POLICY_H

