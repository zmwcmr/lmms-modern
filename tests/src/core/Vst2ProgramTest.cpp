/*
 * Vst2ProgramTest.cpp - VST2 program index and program list refresh
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include <QtTest>

#include <QScopeGuard>

#include "Engine.h"
#include "PluginHost.h"
#include "Vst2PluginHost.h"
#include "VstPlugin.h"

using namespace lmms;

class Vst2ProgramTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		Engine::init(true);
	}

	void cleanupTestCase()
	{
		Engine::destroy();
	}

	void programsSyncWithPlugin()
	{
		Vst2PluginHost host;
		PluginLoadRequest request;
		request.path = QStringLiteral(LMMS_FAKE_PROGRAM_VST);
		request.sampleRate = 48000.0;
		request.maxBlockSize = 256;
		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));
		QCOMPARE(host.programCount(), 3);
		QCOMPARE(host.programName(0), QStringLiteral("Init"));
		QCOMPARE(host.programName(1), QStringLiteral("Bass"));
		QCOMPARE(host.currentProgram(), 0);

		QVERIFY(host.setProgram(2));
		QCOMPARE(host.currentProgram(), 2);
		QCOMPARE(host.programName(2), QStringLiteral("Pad"));

		// The plugin changes its program list and calls
		// audioMasterUpdateDisplay; idle updates pull the new names in.
		auto* const plugin = host.nativePlugin();
		QVERIFY(plugin != nullptr);
		for (int attempt = 0; attempt < 40 && host.programCount() < 4;
			++attempt)
		{
			plugin->idleUpdate();
			QTest::qWait(50);
		}
		QCOMPARE(host.programCount(), 4);
		QCOMPARE(host.programName(1), QStringLiteral("Lead"));
		QCOMPARE(host.programName(3), QStringLiteral("Keys"));
		QCOMPARE(host.currentProgram(), 2);

		QVERIFY(host.setProgram(1));
		QCOMPARE(host.currentProgram(), 1);
		host.unload();
	}
};

QTEST_GUILESS_MAIN(Vst2ProgramTest)

#include "Vst2ProgramTest.moc"
