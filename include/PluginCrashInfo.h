/*
 * PluginCrashInfo.h - shared crash report data for hosted plugins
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

#ifndef LMMS_PLUGIN_CRASH_INFO_H
#define LMMS_PLUGIN_CRASH_INFO_H

#include <QDateTime>
#include <QString>

#include "lmms_export.h"

namespace lmms
{

enum class PluginFormat
{
	Vst2,
	Vst3,
	Lv2,
	Clap,
};

//! Where the plugin host was when it reported a crash.
enum class PluginCrashPhase
{
	Unknown,
	Loading,
	Activating,
	Idle,
	Processing,
	SavingState,
	LoadingState,
	Editor,
};

/*! Diagnostic information for one isolated plugin host failure.
 *
 *  The values are filled by the format adapter that owns the child process.
 *  The host wrapper adds the user-facing plugin and owner names, and the
 *  formatter writes the text that the crash dialog and log file show.
 */
struct PluginCrashReport
{
	bool crashed = false;
	PluginFormat format = PluginFormat::Vst2;
	PluginCrashPhase phase = PluginCrashPhase::Unknown;
	QString pluginName;
	QString pluginPath;
	QString ownerName;
	QString hostExecutable;
	qint64 hostPid = 0;
	int exitCode = 0;
	//! Unix signal number when the process was killed by a signal, else 0.
	int signalNumber = 0;
	QDateTime timestamp;
	QString message;
	QString logPath;
};

//! Render a report as copyable multi-line text.
LMMS_EXPORT QString formatPluginCrashReport(const PluginCrashReport& report);
//! Write a report below @p directory (or the LMMS user directory when empty).
//! Returns the log path, or an empty string on failure.
LMMS_EXPORT QString writePluginCrashLog(PluginCrashReport report,
	const QString& directory = {}, QString* error = nullptr);

} // namespace lmms

#endif // LMMS_PLUGIN_CRASH_INFO_H
