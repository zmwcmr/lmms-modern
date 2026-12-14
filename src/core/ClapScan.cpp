/*
 * ClapScan.cpp - discover CLAP bundles and their plugin classes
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

#include "ClapScan.h"

#include "PluginScanNotifier.h"

#ifdef LMMS_HAVE_CLAP

#include <algorithm>
#include <dlfcn.h>

#include <clap/clap.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QThread>

#include "PluginScanCache.h"

namespace lmms
{

QStringList clapSearchPaths()
{
	QStringList paths;
	const auto environment = qEnvironmentVariable("CLAP_PATH");
	if (!environment.isEmpty())
	{
		paths << environment.split(QLatin1Char(':'), Qt::SkipEmptyParts);
	}
	paths << QDir::homePath() + QStringLiteral("/.clap");
	paths << QStringLiteral("/usr/lib/clap");
	paths << QStringLiteral("/usr/local/lib/clap");
	paths.removeDuplicates();
	return paths;
}

std::vector<PluginScanEntry> scanClapBundle(const QString& path)
{
	std::vector<PluginScanEntry> entries;
	void* handle = dlopen(path.toUtf8().constData(), RTLD_NOW | RTLD_LOCAL);
	if (handle == nullptr) { return entries; }

	auto* entry = static_cast<const clap_plugin_entry*>(
		dlsym(handle, "clap_entry"));
	if (entry == nullptr || entry->init == nullptr
		|| entry->get_factory == nullptr)
	{
		dlclose(handle);
		return entries;
	}
	if (!entry->init(path.toUtf8().constData()))
	{
		dlclose(handle);
		return entries;
	}

	const auto* factory = static_cast<const clap_plugin_factory*>(
		entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
	if (factory != nullptr && factory->get_plugin_count != nullptr
		&& factory->get_plugin_descriptor != nullptr)
	{
		const uint32_t count = factory->get_plugin_count(factory);
		for (uint32_t index = 0; index < count; ++index)
		{
			const auto* descriptor = factory->get_plugin_descriptor(
				factory, index);
			if (descriptor == nullptr) { continue; }
			PluginScanEntry result;
			result.format = PluginScanFormat::Clap;
			result.path = QFileInfo(path).absoluteFilePath();
			result.classId = QString::fromUtf8(descriptor->id);
			result.uniqueId = result.classId;
			result.name = QString::fromUtf8(descriptor->name);
			result.vendor = QString::fromUtf8(descriptor->vendor);
			result.version = QString::fromUtf8(descriptor->version);
			for (const char* const* feature = descriptor->features;
				feature != nullptr && *feature != nullptr; ++feature)
			{
				const QString value = QString::fromUtf8(*feature);
				if (value == QLatin1String("instrument"))
				{
					result.isInstrument = true;
				}
				else if (value == QLatin1String("audio-effect"))
				{
					result.isEffect = true;
				}
			}
			PluginScanClass clazz;
			clazz.id = result.classId;
			clazz.name = result.name;
			clazz.isInstrument = result.isInstrument;
			result.classes.push_back(std::move(clazz));
			entries.push_back(std::move(result));
		}
	}

	if (entry->deinit != nullptr) { entry->deinit(); }
	dlclose(handle);
	return entries;
}

namespace
{

QString clapScannerExecutable()
{
	const QString override = qEnvironmentVariable("LMMS_CLAP_SCANNER");
	if (!override.isEmpty() && QFileInfo(override).isExecutable())
	{
		return override;
	}
	const QString appDir = QCoreApplication::applicationDirPath();
	QStringList candidates{
		appDir + QStringLiteral("/lmms-clap-scanner"),
		appDir + QStringLiteral("/plugins/lmms-clap-scanner"),
		QStandardPaths::findExecutable(QStringLiteral("lmms-clap-scanner")),
	};
	if (const QByteArray pluginDir = qgetenv("LMMS_PLUGIN_DIR");
		!pluginDir.isEmpty())
	{
		candidates.append(QString::fromLocal8Bit(pluginDir)
			+ QStringLiteral("/lmms-clap-scanner"));
	}
	candidates.append(QFileInfo(QDir(QStringLiteral("plugins:")),
		QStringLiteral("lmms-clap-scanner")).absoluteFilePath());
	for (const auto& candidate : candidates)
	{
		if (!candidate.isEmpty() && QFileInfo(candidate).isExecutable())
		{
			return candidate;
		}
	}
	return {};
}

std::vector<PluginScanEntry> scanClapBundleIsolated(const QString& path, const QString& scanner)
{
	const auto* thread = QThread::currentThread();

	QTemporaryFile output(QDir::tempPath()
		+ QStringLiteral("/lmms-clap-scan-XXXXXX.json"));
	if (!output.open()) { return {}; }
	const QString outputPath = output.fileName();
	output.close();

	QProcess process;
	process.setProgram(scanner);
	process.setArguments({path, QStringLiteral("--output"), outputPath});
	process.setProcessChannelMode(QProcess::SeparateChannels);
	process.start();
	QDeadlineTimer startDeadline(5000);
	while (process.state() == QProcess::Starting && !startDeadline.hasExpired()
		&& !thread->isInterruptionRequested()
		&& !PluginScanNotifier::instance().isCancellationRequested(
			PluginScanFormat::Clap))
	{
		process.waitForStarted(static_cast<int>(std::min<qint64>(100, startDeadline.remainingTime())));
	}

	QDeadlineTimer scanDeadline(30000);
	while (process.state() == QProcess::Running && !scanDeadline.hasExpired()
		&& !thread->isInterruptionRequested()
		&& !PluginScanNotifier::instance().isCancellationRequested(
			PluginScanFormat::Clap))
	{
		process.waitForFinished(static_cast<int>(std::min<qint64>(100, scanDeadline.remainingTime())));
	}
	if (process.state() != QProcess::NotRunning)
	{
		process.kill();
		process.waitForFinished(5000);
		if (!thread->isInterruptionRequested())
		{
			qWarning("CLAP scanner timed out for %s", qPrintable(path));
		}
		return {};
	}
	if (thread->isInterruptionRequested()
		|| PluginScanNotifier::instance().isCancellationRequested(
			PluginScanFormat::Clap))
	{
		return {};
	}
	if (process.exitStatus() != QProcess::NormalExit
		|| process.exitCode() != 0)
	{
		qWarning("CLAP scanner failed for %s: %s", qPrintable(path),
			qPrintable(QString::fromLocal8Bit(process.readAllStandardError())));
		return {};
	}

	QFile file(outputPath);
	if (!file.open(QIODevice::ReadOnly)) { return {}; }
	const auto document = QJsonDocument::fromJson(file.readAll());
	if (!document.isObject()) { return {}; }

	const QString absolutePath = QFileInfo(path).absoluteFilePath();
	std::vector<PluginScanEntry> entries;
	for (const auto& value : document.object().value(
			QStringLiteral("entries")).toArray())
	{
		auto entry = PluginScanEntry::fromJson(value.toObject());
		if (entry.format != PluginScanFormat::Clap
			|| QFileInfo(entry.path).absoluteFilePath() != absolutePath)
		{
			continue;
		}
		entry.path = absolutePath;
		entries.push_back(std::move(entry));
	}
	return entries;
}

} // namespace

std::vector<PluginScanEntry> scanClapBundles()
{
	std::vector<PluginScanEntry> entries;
	const QString scanner = clapScannerExecutable();
	if (scanner.isEmpty())
	{
		qWarning("lmms-clap-scanner was not found; skipping CLAP discovery");
		return entries;
	}

	const auto* thread = QThread::currentThread();
	auto& monitor = PluginScanNotifier::instance();
	monitor.begin(PluginScanFormat::Clap, 0,
		QStringLiteral("Finding CLAP plugins"));

	QStringList bundles;
	for (const auto& directory : clapSearchPaths())
	{
		const QDir dir(directory);
		if (!dir.exists()) { continue; }
		// CLAP bundles are often installed in vendor subdirectories
		// (~/.clap/u-he/...), so a top-level listing misses them.
		QDirIterator it(directory, {QStringLiteral("*.clap")},
			QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
		while (!thread->isInterruptionRequested()
			&& !monitor.isCancellationRequested(PluginScanFormat::Clap)
			&& it.hasNext())
		{
			bundles.push_back(it.next());
		}
	}

	monitor.setTotal(PluginScanFormat::Clap, bundles.size());
	monitor.setPhase(PluginScanFormat::Clap,
		QStringLiteral("Checking CLAP plugins"));
	bool cancelled = false;
	for (const auto& path : bundles)
	{
		if (thread->isInterruptionRequested()
			|| monitor.isCancellationRequested(PluginScanFormat::Clap))
		{
			cancelled = true;
			break;
		}
		auto scanned = scanClapBundleIsolated(path, scanner);
		entries.insert(entries.end(),
			std::make_move_iterator(scanned.begin()),
			std::make_move_iterator(scanned.end()));
		monitor.advance(PluginScanFormat::Clap, QFileInfo(path).fileName());
	}
	monitor.finish(PluginScanFormat::Clap, cancelled);
	return entries;
}

int refreshClapScanCache()
{
	const auto entries = scanClapBundles();
	const auto path = PluginScanCache::defaultCachePath(PluginScanFormat::Clap);
	if (path.isEmpty()) { return 0; }
	PluginScanCache cache(PluginScanFormat::Clap);
	cache.load(path);
	for (const auto& entry : entries) { cache.upsert(entry); }
	cache.save(path);
	return static_cast<int>(entries.size());
}

ClapScanner& ClapScanner::instance()
{
	// Lives for the process lifetime: scanner completion is queued back to
	// this object and may arrive during application shutdown.
	static auto* scanner = new ClapScanner;
	static const bool registered = [] {
		PluginScanNotifier::registerShutdownHandler(
			[] { ClapScanner::instance().shutdown(); });
		return true;
	}();
	Q_UNUSED(registered)
	return *scanner;
}

ClapScanner::ClapScanner(QObject* parent) : QObject(parent)
{
}

void ClapScanner::requestScan()
{
	if (m_stopping || m_scanning.exchange(true, std::memory_order_acq_rel))
	{
		return;
	}
	if (m_thread != nullptr)
	{
		m_thread->wait();
		delete m_thread;
	}
	m_thread = QThread::create([this] {
		const int entries = refreshClapScanCache();
		QMetaObject::invokeMethod(this, [this, entries] {
			m_scanning.store(false, std::memory_order_release);
			if (!m_stopping)
			{
				PluginScanNotifier::instance().notify(PluginScanFormat::Clap);
				emit scanFinished(entries);
			}
		}, Qt::QueuedConnection);
	});
	m_thread->start();
}

void ClapScanner::shutdown()
{
	m_stopping = true;
	if (m_thread != nullptr)
	{
		m_thread->requestInterruption();
		m_thread->wait();
		delete m_thread;
		m_thread = nullptr;
	}
	m_scanning.store(false, std::memory_order_release);
}

} // namespace lmms

#else

namespace lmms
{

QStringList clapSearchPaths()
{
	return {};
}

std::vector<PluginScanEntry> scanClapBundle(const QString&)
{
	return {};
}

std::vector<PluginScanEntry> scanClapBundles()
{
	return {};
}

int refreshClapScanCache()
{
	return 0;
}

ClapScanner& ClapScanner::instance()
{
	static auto* scanner = new ClapScanner;
	static const bool registered = [] {
		PluginScanNotifier::registerShutdownHandler(
			[] { ClapScanner::instance().shutdown(); });
		return true;
	}();
	Q_UNUSED(registered)
	return *scanner;
}

ClapScanner::ClapScanner(QObject* parent) : QObject(parent)
{
}

void ClapScanner::requestScan()
{
	if (!m_stopping) { emit scanFinished(0); }
}

void ClapScanner::shutdown()
{
	m_stopping = true;
	m_scanning.store(false, std::memory_order_release);
}

} // namespace lmms

#endif
