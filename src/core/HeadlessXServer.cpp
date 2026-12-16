/*
 * HeadlessXServer.cpp - private Xvfb for headless VST2 renders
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

#include "HeadlessXServer.h"
#include "DataFile.h"
#include <QXmlStreamReader>

#include <cstdio>
#include <memory>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>

#if defined(Q_OS_LINUX)
#	include <X11/Xlib.h>
#endif

namespace lmms
{

namespace
{

#if defined(Q_OS_LINUX)
constexpr int kFirstDisplay = 99;
constexpr int kLastDisplay = 199;

QString displayName(int number)
{
	return QStringLiteral(":%1").arg(number);
}

bool displaySocketExists(int number)
{
	return QFileInfo::exists(
		QStringLiteral("/tmp/.X11-unix/X%1").arg(number))
		|| QFileInfo::exists(QStringLiteral("/tmp/.X%1-lock").arg(number));
}

int freeDisplayNumber()
{
	for (int number = kFirstDisplay; number <= kLastDisplay; ++number)
	{
		if (!displaySocketExists(number))
		{
			return number;
		}
	}
	return -1;
}

QString findXvfb()
{
	const QString override = qEnvironmentVariable("LMMS_XVFB");
	if (!override.isEmpty() && QFileInfo(override).isExecutable())
	{
		return override;
	}
	return QStandardPaths::findExecutable(QStringLiteral("Xvfb"));
}
#endif

bool autoStartEnabled()
{
	const QByteArray value = qgetenv("LMMS_HEADLESS_XVFB");
	return value.isEmpty() || (value != "0" && value.toLower() != "false"
		&& value.toLower() != "no");
}

} // namespace

class HeadlessXServer::Private
{
public:
	QProcess process;
	int displayNumber = -1;
	const QByteArray previousDisplay = qgetenv("DISPLAY");
	std::unique_ptr<QTemporaryDir> authDir;
	QByteArray previousXAuthority;
	bool hadXAuthority = false;
#if defined(Q_OS_LINUX)
	Display* display = nullptr;

	void closeDisplay()
	{
		if (display != nullptr)
		{
			XCloseDisplay(display);
			display = nullptr;
		}
	}
#endif

	void stop()
	{
#if defined(Q_OS_LINUX)
		closeDisplay();
#endif
		if (process.state() != QProcess::NotRunning)
		{
			process.terminate();
			if (!process.waitForFinished(3000))
			{
				process.kill();
				process.waitForFinished(3000);
			}
		}
		if (displayNumber < 0 && !authDir) { return; }
		if (hadXAuthority)
		{
			qputenv("XAUTHORITY", previousXAuthority);
		}
		else
		{
			qunsetenv("XAUTHORITY");
		}
		if (displayNumber >= 0)
		{
			if (previousDisplay.isNull()) { qunsetenv("DISPLAY"); }
			else { qputenv("DISPLAY", previousDisplay); }
			displayNumber = -1;
		}
		hadXAuthority = false;
		previousXAuthority.clear();
		authDir.reset();
	}
};

HeadlessXServer::HeadlessXServer() : d(new Private)
{
}

HeadlessXServer::~HeadlessXServer()
{
	d->stop();
	delete d;
}

bool HeadlessXServer::projectNeedsX11(const QString& projectFile)
{
	QFile file(projectFile);
	if (!QFileInfo(file).isFile() || !file.open(QFile::ReadOnly)) { return false; }
	auto data = file.readAll();
	if (auto expanded = uncompressProject(data); !expanded.isEmpty())
	{
		data = std::move(expanded);
	}

	// Inspect elements and plugin names only. A track label or comment
	// mentioning a VST must not force an otherwise headless render onto X11.
	QXmlStreamReader xml(data);
	while (!xml.atEnd())
	{
		if (xml.readNext() != QXmlStreamReader::StartElement) { continue; }
		auto name = xml.name().toString();
		if (name == QLatin1String("instrument") || name == QLatin1String("effect"))
		{
			name = xml.attributes().value(QLatin1String("name")).toString();
		}
		if (name == QLatin1String("vestige") || name == QLatin1String("vsteffect")
			|| name == QLatin1String("vsteffectcontrols") || name == QLatin1String("vst2")
			|| name == QLatin1String("vst2instrument") || name == QLatin1String("vst2effect"))
		{
			return true;
		}
	}
	return false;
}

bool HeadlessXServer::ensureForProject(const QString& projectFile,
	QString* error)
{
	if (!projectNeedsX11(projectFile))
	{
		return true;
	}

#if defined(Q_OS_LINUX)
	const bool displayWasSet = !qEnvironmentVariableIsEmpty("DISPLAY");
	if (displayWasSet)
	{
		// A stale cookie or a dead server leaves DISPLAY set but unusable.
		Display* probe = XOpenDisplay(nullptr);
		if (probe != nullptr)
		{
			XCloseDisplay(probe);
			return true; // desktop session: X11/XWayland is already there
		}
		qWarning("The X display '%s' is not usable; trying Xvfb for VST2 "
			"plugins", qPrintable(qEnvironmentVariable("DISPLAY")));
	}
#endif

	if (!autoStartEnabled())
	{
		qWarning("VST2 plugins need an X server, but LMMS_HEADLESS_XVFB "
			"disables the automatic Xvfb start");
		return true;
	}

#ifdef Q_OS_LINUX
	const QString xvfb = findXvfb();
	if (xvfb.isEmpty())
	{
		if (error != nullptr)
		{
			*error = displayWasSet
				? QStringLiteral(
					"The DISPLAY environment variable does not point to a "
					"usable X server, and this project contains VST2 "
					"plugins. Fix DISPLAY or install Xvfb "
					"(e.g. 'apt install xvfb').")
				: QStringLiteral(
					"This project contains VST2 plugins, which need an X "
					"server even for headless rendering. Install Xvfb "
					"(e.g. 'apt install xvfb') or set DISPLAY to an X server.");
		}
		return false;
	}

	for (int attempt = 0; attempt < 3; ++attempt)
	{
		const int number = freeDisplayNumber();
		if (number < 0)
		{
			break;
		}
		const QString display = displayName(number);
		QStringList arguments{
			display,
			QStringLiteral("-screen"), QStringLiteral("0"),
			QStringLiteral("1280x800x24"),
			QStringLiteral("-nolisten"), QStringLiteral("tcp"),
		};

		// Prefer a private Xauthority cookie over -ac: a wildcard server on a
		// shared machine would otherwise be reachable by other local users.
		bool authenticated = false;
		const QString xauth = QStandardPaths::findExecutable(
			QStringLiteral("xauth"));
		if (!xauth.isEmpty())
		{
			d->authDir = std::make_unique<QTemporaryDir>();
			if (d->authDir->isValid())
			{
				const QString authFile = d->authDir->filePath(
					QStringLiteral("Xauthority"));
				QString cookie = QUuid::createUuid().toString(
					QUuid::WithoutBraces);
				cookie.remove(QLatin1Char('-'));
				QProcess authProcess;
				authProcess.start(xauth, {
					QStringLiteral("-f"), authFile,
					QStringLiteral("add"), display,
					QStringLiteral("."), cookie,
				});
				if (authProcess.waitForFinished(3000)
					&& authProcess.exitStatus() == QProcess::NormalExit
					&& authProcess.exitCode() == 0)
				{
					arguments << QStringLiteral("-auth") << authFile;
					d->previousXAuthority = qgetenv("XAUTHORITY");
					d->hadXAuthority = true;
					qputenv("XAUTHORITY", authFile.toLocal8Bit());
					authenticated = true;
				}
			}
		}
		if (!authenticated)
		{
			qWarning("xauth is unavailable; starting a private Xvfb without "
				"authentication");
			arguments << QStringLiteral("-ac");
			d->authDir.reset();
		}
		arguments << QStringLiteral("-terminate");
		d->process.setProgram(xvfb);
		d->process.setArguments(arguments);
		d->process.setProcessChannelMode(QProcess::MergedChannels);
		d->process.start();
		if (!d->process.waitForStarted(5000))
		{
			d->stop();
			continue;
		}

		bool ready = false;
		for (int waited = 0; waited < 8000; waited += 50)
		{
			if (d->process.state() == QProcess::NotRunning)
			{
				break;
			}
			if (QFileInfo::exists(
					QStringLiteral("/tmp/.X11-unix/X%1").arg(number)))
			{
				ready = true;
				break;
			}
			QThread::msleep(50);
		}
		if (!ready)
		{
			d->stop();
			continue;
		}

		// Keep one client connection open for the lifetime of the server: if
		// LMMS dies, the kernel closes it and -terminate lets Xvfb exit once
		// the plugin hosts are gone, while a plugin-host crash during normal
		// operation cannot take the server down.
		Display* xdisplay = XOpenDisplay(display.toLatin1().constData());
		if (xdisplay == nullptr)
		{
			d->stop();
			continue;
		}
		d->display = xdisplay;

		qputenv("DISPLAY", display.toLatin1());
		if (!authenticated) { qunsetenv("XAUTHORITY"); }
		d->displayNumber = number;
		std::fprintf(stderr,
			"Starting Xvfb on %s for this project's VST2 plugins\n",
			qPrintable(display));
		return true;
	}

	if (error != nullptr)
	{
		const QString detail = QString::fromLocal8Bit(
			d->process.readAll()).trimmed();
		*error = QStringLiteral(
			"Could not start Xvfb for the VST2 plugins in this project.");
		if (!detail.isEmpty())
		{
			*error += QStringLiteral(" ") + detail.right(400);
		}
	}
	return false;
#else
	Q_UNUSED(error)
	return true; // VST2 hosting on other platforms does not use this path
#endif
}

bool HeadlessXServer::isRunning() const
{
	return d->displayNumber >= 0
		&& d->process.state() != QProcess::NotRunning;
}

} // namespace lmms
