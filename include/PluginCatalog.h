/*
 * PluginCatalog.h - user favorites and recently used plugins
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 */

#ifndef LMMS_PLUGIN_CATALOG_H
#define LMMS_PLUGIN_CATALOG_H

#include <QString>
#include <QStringList>

#include "Plugin.h"
#include "lmms_export.h"

namespace lmms
{

/*! Favorites and recently used plugin keys, stored in the user config.
 *
 *  A key ID only contains the descriptor name and the key attributes, not
 *  the display name: renaming a plugin or re-scanning it must keep the
 *  favorite marker. Only the GUI thread calls these helpers.
 */
class LMMS_EXPORT PluginCatalog
{
public:
	using Key = Plugin::Descriptor::SubPluginFeatures::Key;

	static constexpr int maxRecent = 12;

	//! Stable identifier for a sub-plugin key.
	static QString keyId(const Key& key);
	//! Stable identifiers for the current favorites, newest first.
	static QStringList favoriteIds();
	//! Stable identifiers for recently used plugins, newest first.
	static QStringList recentIds();
	static bool isFavorite(const Key& key);
	static bool isFavoriteId(const QString& id);
	static bool isRecentId(const QString& id);
	static void setFavorite(const Key& key, bool favorite);
	static void recordRecent(const Key& key);
	static void clearRecent();

private:
	static QStringList loadList(const char* attribute);
	static void saveList(const char* attribute, const QStringList& ids);
};

} // namespace lmms

#endif // LMMS_PLUGIN_CATALOG_H
