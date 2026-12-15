/*
 * PluginHostPolicyTest.cpp - unified plugin isolation policy tests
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

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "PluginHostPolicy.h"

using namespace lmms;

namespace
{

constexpr const char* kPolicyEnvironment[] = {
	"LMMS_PLUGIN_HOST_MODE",
	"LMMS_VST3_REMOTE_DSP",
	"LMMS_VST3_EDITOR_LOCAL",
	"LMMS_CLAP_INPROCESS",
	"LMMS_LV2_INPROCESS",
	"LMMS_LV2_REMOTE",
	"LMMS_PLUGIN_DIR",
	"LMMS_VST3_HOST",
	"LMMS_CLAP_HOST",
	"LMMS_LV2_HOST",
};

void clearPolicyEnvironment()
{
	for (const char* name : kPolicyEnvironment)
	{
		qunsetenv(name);
	}
}

} // namespace

class PluginHostPolicyTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		clearPolicyEnvironment();
	}

	void cleanup()
	{
		clearPolicyEnvironment();
	}

	void defaultsToIsolationWhereSupported()
	{
		for (const PluginFormat format : { PluginFormat::Vst2,
			PluginFormat::Vst3, PluginFormat::Clap, PluginFormat::Lv2 })
		{
			const auto decision = PluginHostPolicy::resolve(format);
			QVERIFY(!decision.explicitMode);
			QCOMPARE(decision.source, QStringLiteral("default"));
			if (PluginHostPolicy::supportsIsolation(format))
			{
				QCOMPARE(decision.mode, PluginHostMode::Isolated);
			}
			else
			{
				QVERIFY(PluginHostPolicy::supportsInProcess(format));
				QCOMPARE(decision.mode, PluginHostMode::InProcess);
			}
		}
		QVERIFY(!PluginHostPolicy::supportsInProcess(PluginFormat::Vst2));
		QVERIFY(PluginHostPolicy::supportsInProcess(PluginFormat::Vst3));
		QVERIFY(PluginHostPolicy::supportsInProcess(PluginFormat::Clap));
		QVERIFY(PluginHostPolicy::supportsInProcess(PluginFormat::Lv2));
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Vst2).mode,
			PluginHostMode::Isolated);
	}

	void commonModeOverridesLegacySwitches()
	{
		qputenv("LMMS_PLUGIN_HOST_MODE", "inprocess");
		qputenv("LMMS_VST3_REMOTE_DSP", "1");
		for (const PluginFormat format : { PluginFormat::Vst3,
			PluginFormat::Clap, PluginFormat::Lv2 })
		{
			const auto decision = PluginHostPolicy::resolve(format);
			QCOMPARE(decision.mode, PluginHostMode::InProcess);
			QVERIFY(decision.explicitMode);
			QCOMPARE(decision.source,
				QStringLiteral("LMMS_PLUGIN_HOST_MODE"));
		}
		// VST2 has no in-process path; the common request cannot disable its
		// isolation.
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Vst2).mode,
			PluginHostMode::Isolated);

		qputenv("LMMS_PLUGIN_HOST_MODE", "isolated");
		qputenv("LMMS_CLAP_INPROCESS", "1");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Clap).mode,
			PluginHostMode::Isolated);

		qputenv("LMMS_PLUGIN_HOST_MODE", "auto");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Clap).mode,
			PluginHostMode::InProcess);
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Clap).source,
			QStringLiteral("LMMS_CLAP_INPROCESS"));
	}

	void legacySwitchesMapToUnifiedModes()
	{
		qputenv("LMMS_VST3_REMOTE_DSP", "0");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Vst3).mode,
			PluginHostMode::InProcess);
		qputenv("LMMS_VST3_REMOTE_DSP", "1");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Vst3).mode,
			PluginHostMode::Isolated);
		qputenv("LMMS_VST3_EDITOR_LOCAL", "1");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Vst3).mode,
			PluginHostMode::InProcess);
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Vst3).source,
			QStringLiteral("LMMS_VST3_EDITOR_LOCAL"));
		qunsetenv("LMMS_VST3_EDITOR_LOCAL");
		qunsetenv("LMMS_VST3_REMOTE_DSP");

		qputenv("LMMS_CLAP_INPROCESS", "1");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Clap).mode,
			PluginHostMode::InProcess);
		qunsetenv("LMMS_CLAP_INPROCESS");

		qputenv("LMMS_LV2_INPROCESS", "1");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Lv2).mode,
			PluginHostMode::InProcess);
		qunsetenv("LMMS_LV2_INPROCESS");
		qputenv("LMMS_LV2_REMOTE", "0");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Lv2).mode,
			PluginHostMode::InProcess);
		qputenv("LMMS_LV2_REMOTE", "1");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Lv2).mode,
			PluginHostMode::Isolated);

		// An invalid common value falls through to the legacy switch.
		qputenv("LMMS_PLUGIN_HOST_MODE", "not-a-mode");
		QCOMPARE(PluginHostPolicy::resolve(PluginFormat::Lv2).source,
			QStringLiteral("LMMS_LV2_REMOTE"));
	}

	void helperNamesAreUnified()
	{
		QCOMPARE(PluginHostPolicy::hostExecutableName(PluginFormat::Vst2),
			QStringLiteral("lmms-vst2-host"));
		QCOMPARE(PluginHostPolicy::hostExecutableName(PluginFormat::Vst3),
			QStringLiteral("lmms-vst3-host"));
		QCOMPARE(PluginHostPolicy::hostExecutableName(PluginFormat::Clap),
			QStringLiteral("lmms-clap-host"));
		QCOMPARE(PluginHostPolicy::hostExecutableName(PluginFormat::Lv2),
			QStringLiteral("lmms-lv2-host"));
	}

	void findsHelpersInPluginDirectoryAndHonoursStrictOverride()
	{
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const QString helper = directory.filePath(QStringLiteral("lmms-vst3-host"));
		QFile file(helper);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("#!/bin/sh\n");
		file.close();

		qputenv("LMMS_PLUGIN_DIR", directory.path().toLocal8Bit());
		QCOMPARE(PluginHostPolicy::findHostExecutable(
			QStringLiteral("lmms-vst3-host"), "LMMS_VST3_HOST"),
			helper);

		// An explicit override is strict: a bad path does not silently fall
		// back to a helper in LMMS_PLUGIN_DIR.
		qputenv("LMMS_VST3_HOST", "/nonexistent/lmms-vst3-host");
		QVERIFY(PluginHostPolicy::findHostExecutable(
			QStringLiteral("lmms-vst3-host"), "LMMS_VST3_HOST").isEmpty());

		QTemporaryDir overrideDir;
		QVERIFY(overrideDir.isValid());
		const QString overrideHelper =
			overrideDir.filePath(QStringLiteral("custom-host"));
		QFile overrideFile(overrideHelper);
		QVERIFY(overrideFile.open(QIODevice::WriteOnly));
		overrideFile.write("#!/bin/sh\n");
		overrideFile.close();
		qputenv("LMMS_VST3_HOST", overrideHelper.toLocal8Bit());
		QCOMPARE(PluginHostPolicy::findHostExecutable(
			QStringLiteral("lmms-vst3-host"), "LMMS_VST3_HOST"),
			overrideHelper);
	}
};

QTEST_GUILESS_MAIN(PluginHostPolicyTest)

#include "PluginHostPolicyTest.moc"
