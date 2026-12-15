/*
 * Lv2PresetTest.cpp - tests for LV2 factory presets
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

#include <QtTest>

#include <QDomDocument>
#include <QDomElement>

#include "AutomatableModel.h"
#include "Engine.h"
#include "Lv2Manager.h"
#include "Lv2Proc.h"

using namespace lmms;

class Lv2PresetTest : public QObject
{
	Q_OBJECT
private slots:
	void initTestCase()
	{
		// Unit tests for the Lv2Proc model layer; exercise the explicit
		// in-process path instead of starting an isolated host.
		qputenv("LMMS_LV2_INPROCESS", "1");
		Engine::init(true);
	}

	void cleanupTestCase()
	{
		Engine::destroy();
		qunsetenv("LMMS_LV2_INPROCESS");
	}

	void testFactoryPresets()
	{
		const QString uri = qEnvironmentVariable("LMMS_TEST_LV2_PRESET_URI",
			QStringLiteral("http://drobilla.net/plugins/mda/Piano"));
		if (!Engine::getLv2Manager()->getPlugin(uri))
		{
			QSKIP("the LV2 preset test plugin is not installed");
		}
		const QByteArray uriUtf8 = uri.toUtf8();

		Model parent(nullptr);
		Lv2Proc proc(&parent, uriUtf8.constData());
		QVERIFY2(!proc.presets().empty(), "no factory presets found");

		float before = -1.0f;
		proc.foreach_model([&before](const std::string& name,
			const ModelGroup::ModelInfo& info)
			{
				if (name == "env_decay")
				{
					before = info.m_model->value<float>();
				}
			});

		// Prefer mda Piano's known preset, otherwise take the first one.
		std::size_t presetIndex = 0;
		for (std::size_t i = 0; i < proc.presets().size(); ++i)
		{
			if (proc.presets()[i].label.contains("Compressed Piano"))
			{
				presetIndex = i;
				break;
			}
		}
		QVERIFY(proc.loadPreset(presetIndex));

		// Only mda Piano exposes this port; other plugins just check that
		// the preset was applied and remembered.
		if (before >= 0.0f)
		{
			float after = -1.0f;
			proc.foreach_model([&after](const std::string& name,
				const ModelGroup::ModelInfo& info)
				{
					if (name == "env_decay")
					{
						after = info.m_model->value<float>();
					}
				});
			QVERIFY2(after >= 0.0f, "env_decay model missing");
			QVERIFY2(qAbs(after - 0.902f) < 0.002f,
				qPrintable(QString("env_decay = %1").arg(after)));
			QVERIFY(qAbs(after - before) > 0.001f);
		}

		// The selected preset is remembered and survives a save/load cycle.
		QCOMPARE(proc.presetIndex(), static_cast<int>(presetIndex));
		QDomDocument doc;
		auto root = doc.createElement(QStringLiteral("test"));
		doc.appendChild(root);
		proc.saveSettings(doc, root);
		QCOMPARE(root.attribute(QStringLiteral("presetindex")),
			QString::number(presetIndex));
		QCOMPARE(root.attribute(QStringLiteral("preseturi")),
			proc.presets()[presetIndex].uri);

		Model parent2(nullptr);
		Lv2Proc restored(&parent2, uriUtf8.constData());
		QCOMPARE(restored.presetIndex(), -1);
		restored.loadSettings(root);
		QCOMPARE(restored.presetIndex(), static_cast<int>(presetIndex));

		// The URI must win over a stale index: preset lists can be reordered
		// when the plugin bundle is updated.
		if (proc.presets().size() > 1)
		{
			const std::size_t wrongIndex =
				(presetIndex + 1) % proc.presets().size();
			root.setAttribute(QStringLiteral("presetindex"),
				QString::number(wrongIndex));
			restored.loadSettings(root);
			QCOMPARE(restored.presetIndex(), static_cast<int>(presetIndex));
		}
	}
};

QTEST_GUILESS_MAIN(Lv2PresetTest)
#include "Lv2PresetTest.moc"
