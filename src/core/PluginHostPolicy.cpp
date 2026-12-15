/*
 * PluginHostPolicy.cpp - unified isolation policy for plugin hosts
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

#include "PluginHostPolicy.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include "lmmsconfig.h"

namespace lmms
{

namespace
{

enum class RequestedMode
{
	Auto,
	Isolated,
	InProcess,
};

struct Request
{
	RequestedMode mode = RequestedMode::Auto;
	bool explicitMode = false;
	QString source = QStringLiteral("default");
};

bool commonMode(const QString& value, RequestedMode& mode)
{
	const QString normalised = value.trimmed().toLower();
	if (normalised.isEmpty() || normalised == QLatin1String("auto"))
	{
		mode = RequestedMode::Auto;
		return false;
	}
	if (normalised == QLatin1String("isolated")
		|| normalised == QLatin1String("isolate"))
	{
		mode = RequestedMode::Isolated;
		return true;
	}
	if (normalised == QLatin1String("inprocess")
		|| normalised == QLatin1String("in-process")
		|| normalised == QLatin1String("in_process"))
	{
		mode = RequestedMode::InProcess;
		return true;
	}
	return false;
}

void applyVst3Legacy(Request& request)
{
	// Legacy VST3 switches: REMOTE_DSP=0 and the old editor-local escape hatch
	// both selected the in-process host for the whole plugin.
	if (!qEnvironmentVariableIsEmpty("LMMS_VST3_EDITOR_LOCAL"))
	{
		request.mode = RequestedMode::InProcess;
		request.explicitMode = true;
		request.source = QStringLiteral("LMMS_VST3_EDITOR_LOCAL");
		return;
	}
	if (qEnvironmentVariableIsSet("LMMS_VST3_REMOTE_DSP"))
	{
		const QByteArray value = qgetenv("LMMS_VST3_REMOTE_DSP");
		const bool remote = value.isEmpty()
			|| qEnvironmentVariableIntValue("LMMS_VST3_REMOTE_DSP") != 0;
		request.mode = remote ? RequestedMode::Isolated
			: RequestedMode::InProcess;
		request.explicitMode = true;
		request.source = QStringLiteral("LMMS_VST3_REMOTE_DSP");
	}
}

void applyClapLegacy(Request& request)
{
	if (qEnvironmentVariableIsSet("LMMS_CLAP_INPROCESS"))
	{
		request.mode = RequestedMode::InProcess;
		request.explicitMode = true;
		request.source = QStringLiteral("LMMS_CLAP_INPROCESS");
	}
}

void applyLv2Legacy(Request& request)
{
	if (qEnvironmentVariableIsSet("LMMS_LV2_INPROCESS"))
	{
		request.mode = RequestedMode::InProcess;
		request.explicitMode = true;
		request.source = QStringLiteral("LMMS_LV2_INPROCESS");
		return;
	}
	if (qEnvironmentVariableIsSet("LMMS_LV2_REMOTE"))
	{
		const QByteArray value = qgetenv("LMMS_LV2_REMOTE");
		if (!value.isEmpty())
		{
			request.mode = value != "0" ? RequestedMode::Isolated
				: RequestedMode::InProcess;
			request.explicitMode = true;
			request.source = QStringLiteral("LMMS_LV2_REMOTE");
		}
	}
}

Request requestedMode(PluginFormat format)
{
	Request request;
	if (qEnvironmentVariableIsSet("LMMS_PLUGIN_HOST_MODE"))
	{
		RequestedMode common = RequestedMode::Auto;
		const QString value = QString::fromLocal8Bit(
			qgetenv("LMMS_PLUGIN_HOST_MODE"));
		if (commonMode(value, common) && common != RequestedMode::Auto)
		{
			request.mode = common;
			request.explicitMode = true;
			request.source = QStringLiteral("LMMS_PLUGIN_HOST_MODE");
			return request;
		}
	}

	switch (format)
	{
	case PluginFormat::Vst2:
		// VST2 has no in-process host path; it is always isolated.
		break;
	case PluginFormat::Vst3:
		applyVst3Legacy(request);
		break;
	case PluginFormat::Clap:
		applyClapLegacy(request);
		break;
	case PluginFormat::Lv2:
		applyLv2Legacy(request);
		break;
	}
	return request;
}

} // namespace




bool PluginHostPolicy::supportsIsolation(PluginFormat format)
{
	if (format == PluginFormat::Vst2)
	{
		// The VST2 bridge has always been a separate process. Platforms
		// without the helper simply fail to load a VST2 plugin.
		return true;
	}
#ifdef LMMS_BUILD_LINUX
	return true;
#else
	return false;
#endif
}




bool PluginHostPolicy::supportsInProcess(PluginFormat format)
{
	return format != PluginFormat::Vst2;
}




PluginHostPolicyDecision PluginHostPolicy::resolve(PluginFormat format)
{
	const Request request = requestedMode(format);
	PluginHostPolicyDecision decision;
	decision.explicitMode = request.explicitMode;
	decision.source = request.source;
	decision.isolationSupported = supportsIsolation(format);
	decision.inProcessSupported = supportsInProcess(format);

	switch (request.mode)
	{
	case RequestedMode::Isolated:
		decision.mode = PluginHostMode::Isolated;
		break;
	case RequestedMode::InProcess:
		decision.mode = decision.inProcessSupported
			? PluginHostMode::InProcess : PluginHostMode::Isolated;
		break;
	case RequestedMode::Auto:
		if (decision.isolationSupported)
		{
			decision.mode = PluginHostMode::Isolated;
		}
		else if (decision.inProcessSupported)
		{
			decision.mode = PluginHostMode::InProcess;
		}
		else
		{
			decision.mode = PluginHostMode::Isolated;
		}
		break;
	}
	return decision;
}




QString PluginHostPolicy::hostExecutableName(PluginFormat format)
{
	switch (format)
	{
	case PluginFormat::Vst2: return QStringLiteral("lmms-vst2-host");
	case PluginFormat::Vst3: return QStringLiteral("lmms-vst3-host");
	case PluginFormat::Clap: return QStringLiteral("lmms-clap-host");
	case PluginFormat::Lv2: return QStringLiteral("lmms-lv2-host");
	}
	return {};
}




QString PluginHostPolicy::findHostExecutable(const QString& name,
	const char* overrideEnv)
{
	if (overrideEnv != nullptr && *overrideEnv != '\0')
	{
		const QByteArray override = qgetenv(overrideEnv);
		if (!override.isEmpty())
		{
			const QString path = QString::fromLocal8Bit(override);
			return QFileInfo::exists(path) ? path : QString();
		}
	}

	QStringList names{ name };
#ifdef LMMS_BUILD_WIN32
	if (!name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
	{
		names.append(name + QStringLiteral(".exe"));
	}
#endif

	QStringList directories;
	if (const QByteArray pluginDir = qgetenv("LMMS_PLUGIN_DIR");
		!pluginDir.isEmpty())
	{
		directories << QString::fromLocal8Bit(pluginDir);
	}
	const QString searchPath = QFileInfo(
		QDir(QStringLiteral("plugins:")), name).absoluteFilePath();
	if (!searchPath.isEmpty())
	{
		directories << QFileInfo(searchPath).absolutePath();
	}
	if (QCoreApplication::instance() != nullptr)
	{
		const QString appDir = QCoreApplication::applicationDirPath();
		directories << appDir;
		directories << QDir(appDir).filePath(QStringLiteral("plugins"));
	}
	directories.removeDuplicates();

	for (const auto& directory : directories)
	{
		if (directory.isEmpty()) { continue; }
		for (const auto& candidateName : names)
		{
			const QString candidate = QDir(directory).filePath(candidateName);
			if (QFileInfo::exists(candidate))
			{
				return candidate;
			}
		}
	}
	return {};
}

} // namespace lmms
