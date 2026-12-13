/*
 * PluginCatalogTest.cpp - favorites and recently used plugin keys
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

#include <QtTest>

#include "Plugin.h"
#include "PluginCatalog.h"

using namespace lmms;

namespace
{

const Plugin::Descriptor& descriptor()
{
	static const Plugin::Descriptor value{
		"catalogtest", "Catalog Test", "test", "LMMS", 1,
		Plugin::Type::Instrument, nullptr, ""};
	return value;
}

PluginCatalog::Key makeKey(const QString& file, const QString& name)
{
	return PluginCatalog::Key(&descriptor(), name,
		{{QStringLiteral("file"), file}});
}

} // namespace

class PluginCatalogTest : public QObject
{
	Q_OBJECT

private slots:
	void init()
	{
		PluginCatalog::clearRecent();
	}

	void keyIdIgnoresDisplayNameAndAttributeOrder()
	{
		const auto first = PluginCatalog::Key(&descriptor(), "First",
			{{QStringLiteral("file"), QStringLiteral("/a")},
			 {QStringLiteral("class"), QStringLiteral("1")}});
		const auto second = PluginCatalog::Key(&descriptor(), "Renamed",
			{{QStringLiteral("class"), QStringLiteral("1")},
			 {QStringLiteral("file"), QStringLiteral("/a")}});
		QCOMPARE(PluginCatalog::keyId(first), PluginCatalog::keyId(second));
		QVERIFY(PluginCatalog::keyId(first)
			!= PluginCatalog::keyId(makeKey(QStringLiteral("/b"), "B")));
	}

	void favoritesAndRecentsRoundTrip()
	{
		const auto a = makeKey(QStringLiteral("/a"), "A");
		const auto b = makeKey(QStringLiteral("/b"), "B");
		PluginCatalog::setFavorite(a, true);
		QVERIFY(PluginCatalog::isFavorite(a));
		QVERIFY(!PluginCatalog::isFavorite(b));

		PluginCatalog::recordRecent(b);
		PluginCatalog::recordRecent(a);
		QCOMPARE(PluginCatalog::recentIds().mid(0, 2),
			(QStringList{PluginCatalog::keyId(a),
				PluginCatalog::keyId(b)}));

		// Recording again only moves the entry to the front.
		PluginCatalog::recordRecent(b);
		QCOMPARE(PluginCatalog::recentIds().mid(0, 2),
			(QStringList{PluginCatalog::keyId(b),
				PluginCatalog::keyId(a)}));

		PluginCatalog::setFavorite(a, false);
		QVERIFY(!PluginCatalog::isFavorite(a));
	}

	void recentListIsBounded()
	{
		for (int index = 0; index < PluginCatalog::maxRecent + 5; ++index)
		{
			PluginCatalog::recordRecent(makeKey(
				QStringLiteral("/plugin%1").arg(index),
				QStringLiteral("Plugin %1").arg(index)));
		}
		QCOMPARE(PluginCatalog::recentIds().size(),
			PluginCatalog::maxRecent);
		QCOMPARE(PluginCatalog::recentIds().first(),
			PluginCatalog::keyId(makeKey(
				QStringLiteral("/plugin%1").arg(
					PluginCatalog::maxRecent + 4),
				QString())));
	}
};

QTEST_GUILESS_MAIN(PluginCatalogTest)

#include "PluginCatalogTest.moc"
