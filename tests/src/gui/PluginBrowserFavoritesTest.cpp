/*
 * PluginBrowserFavoritesTest.cpp - favorites and recent plugin sections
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
#include <QTemporaryDir>

#include <QDir>
#include <QPushButton>
#include <QTreeWidget>

#include "GuiApplication.h"
#include "NotePlayHandle.h"
#include "ConfigManager.h"
#include "EffectSelectDialog.h"
#include "PluginBrowser.h"
#include "PluginCatalog.h"
#include "PluginFactory.h"

using namespace lmms;

class PluginBrowserFavoritesTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		qputenv("LMMS_PLUGIN_DIR",
			QDir(QCoreApplication::applicationDirPath())
				.filePath(QStringLiteral("../plugins")).toLocal8Bit());
		const auto themePath = qEnvironmentVariable("LMMS_THEME_PATH");
		if (!themePath.isEmpty())
		{
			ConfigManager::inst()->setThemeDir(themePath);
			QDir::setSearchPaths("resources", {themePath});
		}
		NotePlayHandleManager::init();
		QVERIFY(m_workspace.isValid());
		ConfigManager::inst()->setWorkingDir(m_workspace.path());
		ConfigManager::inst()->setValue("app", "configured", "1");
		ConfigManager::inst()->setValue("audioengine", "audiodev", "Dummy (no sound output)");
		ConfigManager::inst()->setValue("audioengine", "mididev", "Dummy");
		m_gui = std::make_unique<gui::GuiApplication>();
	}

	void cleanupTestCase()
	{
		PluginCatalog::setFavorite(m_key, false);
		PluginCatalog::clearRecent();
		m_gui.reset();
	}

	void favoritesAndRecentSections()
	{
		const auto descs = getPluginFactory()->descriptors(
			Plugin::Type::Instrument);
		for (const auto desc : descs)
		{
			if (!desc->hidden && desc->subPluginFeatures == nullptr)
			{
				m_key = PluginCatalog::Key(desc, desc->name);
				break;
			}
		}
		if (!m_key.isValid())
		{
			QSKIP("no native instrument plugin available");
		}

		PluginCatalog::setFavorite(m_key, true);
		PluginCatalog::recordRecent(m_key);

		gui::PluginBrowser browser(nullptr);
		browser.resize(380, 720);
		browser.show();
		auto* tree = browser.findChild<QTreeWidget*>();
		QVERIFY(tree != nullptr);
		tree->expandAll();
		QTest::qWait(150);

		const auto findRoot = [tree](const QString& text) {
			for (int index = 0; index < tree->topLevelItemCount(); ++index)
			{
				auto* item = tree->topLevelItem(index);
				if (item->text(0) == text) { return item; }
			}
			return static_cast<QTreeWidgetItem*>(nullptr);
		};
		auto* favorites = findRoot(QStringLiteral("Favorites"));
		auto* recent = findRoot(QStringLiteral("Recently used"));
		QVERIFY(favorites != nullptr);
		QVERIFY(recent != nullptr);
		QVERIFY(favorites->childCount() >= 1);
		QVERIFY(recent->childCount() >= 1);

		const auto dir = qEnvironmentVariable("LMMS_PANEL_SCREENSHOT_DIR");
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }
		QVERIFY(browser.grab().save(QDir(dir).filePath(
			QStringLiteral("plugin-favorites.png"))));
	}

	void effectFavoritesScreenshot()
	{
		const auto dir = qEnvironmentVariable("LMMS_PANEL_SCREENSHOT_DIR");
		if (dir.isEmpty()) { QSKIP("Screenshots not requested"); }
		PluginCatalog::Key effectKey;
		for (const auto desc : getPluginFactory()->descriptors(
			Plugin::Type::Effect))
		{
			if (!desc->hidden && desc->subPluginFeatures == nullptr)
			{
				effectKey = PluginCatalog::Key(desc, desc->name);
				break;
			}
		}
		if (!effectKey.isValid()) { QSKIP("no native effect plugin available"); }
		PluginCatalog::setFavorite(effectKey, true);

		gui::EffectSelectDialog dialog(nullptr);
		dialog.resize(680, 520);
		dialog.show();
		QPushButton* favorites = nullptr;
		for (auto* button : dialog.findChildren<QPushButton*>())
		{
			if (button->text() == QStringLiteral("Favorites"))
			{
				favorites = button;
				break;
			}
		}
		QVERIFY(favorites != nullptr);
		favorites->click();
		QTest::qWait(150);
		QVERIFY(dialog.grab().save(QDir(dir).filePath(
			QStringLiteral("effect-favorites.png"))));
		PluginCatalog::setFavorite(effectKey, false);
	}

private:
	QTemporaryDir m_workspace;
	std::unique_ptr<gui::GuiApplication> m_gui;
	PluginCatalog::Key m_key;
};

QTEST_MAIN(PluginBrowserFavoritesTest)

#include "PluginBrowserFavoritesTest.moc"
