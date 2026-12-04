/*
 * ClapSubPluginFeatures.cpp - list scanned CLAP classes
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapSubPluginFeatures.h"

#include "ClapScan.h"
#include "PluginScanCache.h"

namespace lmms
{

void ClapSubPluginFeatures::listSubPluginKeys(const Plugin::Descriptor* desc,
	KeyList& keyList) const
{
	const auto path = PluginScanCache::defaultCachePath(PluginScanFormat::Clap);
	if (path.isEmpty()) { return; }
	PluginScanCache cache(PluginScanFormat::Clap);
	if (!cache.load(path) || cache.entries().empty())
	{
		// Never dlopen third-party bundles on the GUI thread. The scan runs
		// in the helper process; PluginBrowser reloads when it finishes.
		ClapScanner::instance().requestScan();
		cache.load(path);
	}
	for (const auto& entry : cache.entries())
	{
		if (entry.disabled) { continue; }
		if (m_type == Plugin::Type::Instrument && !entry.isInstrument) { continue; }
		if (m_type == Plugin::Type::Effect && !entry.isEffect) { continue; }
		Key key;
		key.desc = desc;
		key.name = entry.name;
		key.attributes.insert(QStringLiteral("file"), entry.path);
		key.attributes.insert(QStringLiteral("id"), entry.classId);
		keyList.push_back(key);
	}
}

void ClapSubPluginFeatures::rescan()
{
	ClapScanner::instance().requestScan();
}




QString ClapSubPluginFeatures::displayName(const Key& key) const
{
	return key.name.isEmpty() ? key.attributes.value(QStringLiteral("id"))
		: key.name;
}

QString ClapSubPluginFeatures::description(const Key& key) const
{
	return QStringLiteral("CLAP: %1").arg(
		key.attributes.value(QStringLiteral("file")));
}

} // namespace lmms
