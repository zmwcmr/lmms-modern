/*
 * PluginCrashReport.cpp - formatting and persistence for host crash reports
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

#include "PluginHost.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "ConfigManager.h"

namespace lmms
{

namespace
{

QString pluginFormatName(PluginFormat format)
{
	switch (format)
	{
	case PluginFormat::Vst2: return QStringLiteral("VST2");
	case PluginFormat::Vst3: return QStringLiteral("VST3");
	case PluginFormat::Lv2: return QStringLiteral("LV2");
	case PluginFormat::Clap: return QStringLiteral("CLAP");
	}
	return QStringLiteral("Unknown");
}

QString crashPhaseName(PluginCrashPhase phase)
{
	switch (phase)
	{
	case PluginCrashPhase::Loading: return QStringLiteral("Loading");
	case PluginCrashPhase::Activating: return QStringLiteral("Activating");
	case PluginCrashPhase::Idle: return QStringLiteral("Idle");
	case PluginCrashPhase::Processing: return QStringLiteral("Processing");
	case PluginCrashPhase::SavingState: return QStringLiteral("Saving state");
	case PluginCrashPhase::LoadingState: return QStringLiteral("Loading state");
	case PluginCrashPhase::Editor: return QStringLiteral("Editor");
	case PluginCrashPhase::Unknown: break;
	}
	return QStringLiteral("Unknown");
}

QString signalName(int signalNumber)
{
	switch (signalNumber)
	{
	case 2: return QStringLiteral("SIGINT");
	case 4: return QStringLiteral("SIGILL");
	case 6: return QStringLiteral("SIGABRT");
	case 7: return QStringLiteral("SIGBUS");
	case 8: return QStringLiteral("SIGFPE");
	case 9: return QStringLiteral("SIGKILL");
	case 11: return QStringLiteral("SIGSEGV");
	case 13: return QStringLiteral("SIGPIPE");
	case 15: return QStringLiteral("SIGTERM");
	default: break;
	}
	return {};
}

QString defaultLogDirectory()
{
	const QString override = qEnvironmentVariable("LMMS_PLUGIN_CRASH_DIR");
	if (!override.isEmpty())
	{
		return override;
	}
	if (auto* config = ConfigManager::inst())
	{
		return QDir(config->workingDir()).filePath(
			QStringLiteral("plugin-crashes"));
	}
	return QDir(QDir::homePath()).filePath(
		QStringLiteral("lmms/plugin-crashes"));
}

QString sanitizeForFileName(const QString& text)
{
	QString result;
	result.reserve(text.size());
	for (const QChar character : text)
	{
		if (character.isLetterOrNumber() || character == QLatin1Char('-')
			|| character == QLatin1Char('_'))
		{
			result.append(character);
		}
		else if (character.isSpace())
		{
			result.append(QLatin1Char('-'));
		}
	}
	result = result.left(40).trimmed();
	return result.isEmpty() ? QStringLiteral("plugin") : result;
}

} // namespace




QString formatPluginCrashReport(const PluginCrashReport& report)
{
	QStringList lines;
	lines << QStringLiteral("Plugin: %1").arg(report.pluginName.isEmpty()
		? QStringLiteral("(unknown)") : report.pluginName);
	if (!report.ownerName.isEmpty())
	{
		lines << QStringLiteral("Owner: %1").arg(report.ownerName);
	}
	lines << QStringLiteral("Format: %1").arg(pluginFormatName(report.format));
	if (!report.pluginPath.isEmpty())
	{
		lines << QStringLiteral("Plugin path: %1").arg(report.pluginPath);
	}
	if (!report.hostExecutable.isEmpty() || report.hostPid > 0)
	{
		QString host = report.hostExecutable.isEmpty()
			? QStringLiteral("(unknown host)") : report.hostExecutable;
		if (report.hostPid > 0)
		{
			host += QStringLiteral(" (PID %1)").arg(report.hostPid);
		}
		lines << QStringLiteral("Host: %1").arg(host);
	}
	if (report.signalNumber > 0)
	{
		const QString name = signalName(report.signalNumber);
		lines << QStringLiteral("Exit status: crashed, signal %1%2")
			.arg(report.signalNumber)
			.arg(name.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(name));
	}
	else if (report.exitCode != 0)
	{
		lines << QStringLiteral("Exit status: exited with code %1")
			.arg(report.exitCode);
	}
	else
	{
		lines << QStringLiteral("Exit status: crashed");
	}
	lines << QStringLiteral("Stage: %1").arg(crashPhaseName(report.phase));
	if (report.timestamp.isValid())
	{
		lines << QStringLiteral("Time: %1").arg(report.timestamp.toString(
			QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")));
	}
	if (!report.logPath.isEmpty())
	{
		lines << QStringLiteral("Log: %1").arg(report.logPath);
	}
	if (!report.message.isEmpty())
	{
		lines << QString();
		lines << report.message;
	}
	return lines.join(QLatin1Char('\n'));
}




QString writePluginCrashLog(PluginCrashReport report,
	const QString& directory, QString* error)
{
	QString targetDirectory = directory;
	if (targetDirectory.isEmpty())
	{
		targetDirectory = defaultLogDirectory();
	}
	if (!QDir().mkpath(targetDirectory))
	{
		if (error != nullptr)
		{
			*error = QStringLiteral("Could not create the plugin crash log "
				"directory '%1'").arg(targetDirectory);
		}
		return {};
	}
	const QDateTime timestamp = report.timestamp.isValid()
		? report.timestamp : QDateTime::currentDateTime();
	report.timestamp = timestamp;
	const QString baseName = QStringLiteral("%1-%2-%3")
		.arg(timestamp.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")),
			pluginFormatName(report.format).toLower(),
			sanitizeForFileName(report.pluginName));
	QString path = QDir(targetDirectory).filePath(baseName
		+ QStringLiteral(".log"));
	for (int index = 2; QFileInfo::exists(path) && index < 100; ++index)
	{
		path = QDir(targetDirectory).filePath(
			QStringLiteral("%1-%2.log").arg(baseName).arg(index));
	}
	report.logPath = path;
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		if (error != nullptr)
		{
			*error = QStringLiteral("Could not write '%1': %2")
				.arg(path, file.errorString());
		}
		return {};
	}
	if (file.write(formatPluginCrashReport(report).toUtf8()) < 0)
	{
		if (error != nullptr)
		{
			*error = QStringLiteral("Could not write '%1': %2")
				.arg(path, file.errorString());
		}
		return {};
	}
	return path;
}




void PluginHost::setCrashContext(const QString& pluginName,
	const QString& ownerName)
{
	std::lock_guard<std::mutex> lock(m_crashMutex);
	m_crashPluginName = pluginName;
	m_crashOwnerName = ownerName;
}




PluginCrashReport PluginHost::crashReport() const
{
	std::lock_guard<std::mutex> lock(m_crashMutex);
	return m_crashReport;
}




QString PluginHost::hostCrashDetails() const
{
	hasHostCrashed();
	PluginCrashReport report = crashReport();
	if (!report.crashed)
	{
		return hostCrashMessage().trimmed();
	}
	{
		std::lock_guard<std::mutex> lock(m_crashMutex);
		if (report.pluginName.isEmpty())
		{
			report.pluginName = m_crashPluginName;
		}
		if (report.ownerName.isEmpty())
		{
			report.ownerName = m_crashOwnerName;
		}
	}
	report.format = format();
	if (report.timestamp.isNull())
	{
		report.timestamp = QDateTime::currentDateTime();
	}
	if (report.message.isEmpty())
	{
		report.message = hostCrashMessage();
	}
	return formatPluginCrashReport(report);
}




void PluginHost::recordHostCrash(PluginCrashReport report)
{
	{
		std::lock_guard<std::mutex> lock(m_crashMutex);
		if (m_crashReport.crashed)
		{
			return;
		}
		report.crashed = true;
		report.format = format();
		if (report.pluginName.isEmpty())
		{
			report.pluginName = m_crashPluginName;
		}
		if (report.ownerName.isEmpty())
		{
			report.ownerName = m_crashOwnerName;
		}
		if (report.phase == PluginCrashPhase::Unknown)
		{
			report.phase = crashPhase();
		}
		if (!report.timestamp.isValid())
		{
			report.timestamp = QDateTime::currentDateTime();
		}
		if (report.message.isEmpty())
		{
			report.message = QStringLiteral(
				"The isolated plugin host process stopped unexpectedly.");
		}
		QString error;
		const QString logPath = writePluginCrashLog(report, {}, &error);
		if (!logPath.isEmpty())
		{
			report.logPath = logPath;
		}
		else
		{
			qWarning() << "Could not write the plugin crash log:" << error;
		}
		m_crashReport = report;
	}
}




void PluginHost::clearHostCrashReport()
{
	std::lock_guard<std::mutex> lock(m_crashMutex);
	m_crashReport = PluginCrashReport{};
}

} // namespace lmms
