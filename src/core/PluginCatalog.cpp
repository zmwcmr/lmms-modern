/*
 * PluginCatalog.cpp - user favorites and recently used plugins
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

#include "PluginCatalog.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "ConfigManager.h"

namespace lmms
{

namespace
{

constexpr auto favoritesAttribute = "favorites";
constexpr auto recentAttribute = "recent";

} // namespace

QString PluginCatalog::keyId(const Key& key)
{
	if (!key.isValid())
	{
		return {};
	}
	QJsonObject object;
	object.insert(QStringLiteral("descriptor"),
		QString::fromUtf8(key.desc->name));
	QJsonObject attributes;
	for (auto it = key.attributes.constBegin();
		it != key.attributes.constEnd(); ++it)
	{
		attributes.insert(it.key(), it.value());
	}
	object.insert(QStringLiteral("attributes"), attributes);
	return QString::fromUtf8(
		QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QStringList PluginCatalog::favoriteIds()
{
	return loadList(favoritesAttribute);
}

QStringList PluginCatalog::recentIds()
{
	return loadList(recentAttribute);
}

bool PluginCatalog::isFavorite(const Key& key)
{
	return isFavoriteId(keyId(key));
}

bool PluginCatalog::isFavoriteId(const QString& id)
{
	return !id.isEmpty() && favoriteIds().contains(id);
}

bool PluginCatalog::isRecentId(const QString& id)
{
	return !id.isEmpty() && recentIds().contains(id);
}

void PluginCatalog::setFavorite(const Key& key, bool favorite)
{
	const QString id = keyId(key);
	if (id.isEmpty()) { return; }
	auto ids = favoriteIds();
	ids.removeAll(id);
	if (favorite) { ids.push_front(id); }
	saveList(favoritesAttribute, ids);
}

void PluginCatalog::recordRecent(const Key& key)
{
	const QString id = keyId(key);
	if (id.isEmpty()) { return; }
	auto ids = recentIds();
	ids.removeAll(id);
	ids.push_front(id);
	while (ids.size() > maxRecent) { ids.removeLast(); }
	saveList(recentAttribute, ids);
}

void PluginCatalog::clearRecent()
{
	saveList(recentAttribute, QStringList());
}

QStringList PluginCatalog::loadList(const char* attribute)
{
	const auto text = ConfigManager::inst()->value(
		QStringLiteral("plugin"), QString::fromLatin1(attribute));
	if (text.isEmpty()) { return {}; }
	const auto document = QJsonDocument::fromJson(text.toUtf8());
	if (!document.isArray()) { return {}; }
	QStringList ids;
	for (const auto& value : document.array())
	{
		if (value.isString() && !value.toString().isEmpty())
		{
			ids << value.toString();
		}
	}
	return ids;
}

void PluginCatalog::saveList(const char* attribute, const QStringList& ids)
{
	QJsonArray array;
	for (const auto& id : ids) { array.append(id); }
	ConfigManager::inst()->setValue(QStringLiteral("plugin"),
		QString::fromLatin1(attribute),
		QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
	ConfigManager::inst()->saveConfigFile();
}

} // namespace lmms
