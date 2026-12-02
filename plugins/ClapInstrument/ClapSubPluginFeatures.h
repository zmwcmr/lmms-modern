/*
 * ClapSubPluginFeatures.h - list scanned CLAP classes
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_CLAP_SUBPLUGIN_FEATURES_H
#define LMMS_CLAP_SUBPLUGIN_FEATURES_H

#include "Plugin.h"

namespace lmms
{

class ClapSubPluginFeatures : public Plugin::Descriptor::SubPluginFeatures
{
public:
	explicit ClapSubPluginFeatures(Plugin::Type type) : SubPluginFeatures(type), m_type(type) {}

	void listSubPluginKeys(const Plugin::Descriptor* desc,
		KeyList& keyList) const override;
	QString displayName(const Key& key) const override;
	QString description(const Key& key) const override;
	bool canRescan() const override { return true; }
	void rescan() override;

private:
	Plugin::Type m_type;
};

} // namespace lmms

#endif
