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

#ifdef LMMS_HAVE_CLAP

#include <dlfcn.h>

#include <clap/clap.h>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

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

std::vector<PluginScanEntry> scanClapBundles()
{
	std::vector<PluginScanEntry> entries;
	for (const auto& directory : clapSearchPaths())
	{
		const QDir dir(directory);
		if (!dir.exists()) { continue; }
		// CLAP bundles are often installed in vendor subdirectories
		// (~/.clap/u-he/...), so a top-level listing misses them.
		QDirIterator it(directory, {QStringLiteral("*.clap")},
			QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			const QString path = it.next();
			auto scanned = scanClapBundle(path);
			entries.insert(entries.end(),
				std::make_move_iterator(scanned.begin()),
				std::make_move_iterator(scanned.end()));
		}
	}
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

} // namespace lmms

#endif
