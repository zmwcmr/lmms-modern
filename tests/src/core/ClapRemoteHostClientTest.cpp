/*
 * ClapRemoteHostClientTest.cpp - out-of-process CLAP client tests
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

#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <csignal>

#include <unistd.h>

#include "ClapPluginHost.h"
#include "ClapRemoteHostClient.h"
#include "TestAudioBlock.h"

using namespace lmms;

namespace
{

PluginLoadRequest effectRequest()
{
	PluginLoadRequest request;
	request.path = QStringLiteral(LMMS_FAKE_CLAP_BUNDLE);
	request.classId = QStringLiteral("org.lmms.fake.effect");
	request.sampleRate = 48000.0;
	request.maxBlockSize = 256;
	return request;
}

} // namespace

class ClapRemoteHostClientTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		qputenv("LMMS_CLAP_HOST", QByteArrayLiteral(LMMS_TEST_CLAP_HOST));
		qunsetenv("LMMS_CLAP_INPROCESS");
		qunsetenv("LMMS_CLAP_REMOTE_RESTART");
	}

	void refreshesLatencyAfterRestart()
	{
		qputenv("LMMS_FAKE_CLAP_LATENCY", "1");
		const auto restore = qScopeGuard([] { qunsetenv("LMMS_FAKE_CLAP_LATENCY"); });
		ClapRemoteHostClient client;
		QString error;
		QVERIFY2(client.load(effectRequest(), &error), qPrintable(error));
		QCOMPARE(client.latencySamples(), 32);
		PluginTransportInfo transport;
		transport.offline = true;
		client.setTransport(transport);
		test::StereoAudioBlock audio;
		QTRY_VERIFY_WITH_TIMEOUT((client.process(audio.block()),
			client.latencySamples() == 96 + test::StereoAudioBlock::frames), 3000);
	}

	void processesAndRestoresState()
	{
		ClapRemoteHostClient client;
		QString error;
		QVERIFY2(client.load(effectRequest(), &error), qPrintable(error));
		QVERIFY(client.isLoaded());
		QCOMPARE(client.parameters().size(), std::size_t(3));
		QCOMPARE(client.latencySamples(), 32);
		QCOMPARE(client.parameterValue(1), 1.0);
		QCOMPARE(client.parameterDisplayValue(3, 2.0), QStringLiteral("B"));

		QVERIFY(client.setParameter(1, 0.5));
		QVERIFY(client.setParameter(2, 0.5));

		// The out-of-process DSP host is pipelined: process() submits a block
		// and returns the previous one. Render twice per measurement, with the
		// transport in offline mode so the completion is awaited.
		PluginTransportInfo transport;
		transport.offline = true;
		client.setTransport(transport);
		const auto render = [&client](test::StereoAudioBlock& audio) {
			client.process(audio.block());
			return client.process(audio.block());
		};

		test::StereoAudioBlock audio;
		QVERIFY(render(audio));
		QCOMPARE(audio.outputLeft[0], 0.25f);
		QCOMPARE(audio.outputRight[0], 0.125f);
		QCOMPARE(audio.outputLeft[test::StereoAudioBlock::frames - 1], 0.25f);

		const auto state = client.saveState(&error);
		QVERIFY2(!state.primary.isEmpty(), qPrintable(error));
		QVERIFY(client.setParameter(1, 1.0));
		test::StereoAudioBlock changed;
		QVERIFY(render(changed));
		QCOMPARE(changed.outputLeft[0], 0.5f);

		QVERIFY2(client.loadState(state, &error), qPrintable(error));
		QCOMPARE(client.parameterValue(1), 0.5);
		QCOMPARE(client.parameterValue(2), 0.5);
		test::StereoAudioBlock restored;
		QVERIFY(render(restored));
		QCOMPARE(restored.outputLeft[0], 0.25f);

		client.unload();
		QVERIFY(!client.isLoaded());
	}

	void reconfiguresWithoutRestartingHost()
	{
		ClapRemoteHostClient client;
		QString error;
		QVERIFY2(client.load(effectRequest(), &error), qPrintable(error));
		const auto pid = client.hostProcessId();
		QVERIFY(pid > 0);
		QVERIFY(client.setParameter(1, 0.5));
		QVERIFY(client.setParameter(2, 0.5));

		PluginTransportInfo transport;
		transport.offline = true;
		client.setTransport(transport);
		test::StereoAudioBlock before;
		client.process(before.block());
		QVERIFY(client.process(before.block()));
		QCOMPARE(before.outputLeft[0], 0.25f);

		QVERIFY2(client.reconfigure(96000.0, 128, &error), qPrintable(error));
		QCOMPARE(client.hostProcessId(), pid);
		QCOMPARE(client.parameterValue(1), 0.5);
		QCOMPARE(client.parameterValue(2), 0.5);
		test::StereoAudioBlock after;
		client.process(after.block());
		QVERIFY(client.process(after.block()));
		QCOMPARE(after.outputLeft[0], 0.25f);
		QCOMPARE(after.outputRight[0], 0.125f);
		client.unload();
	}

	void rejectsUnknownClass()
	{
		ClapRemoteHostClient client;
		auto request = effectRequest();
		request.classId = QStringLiteral("org.lmms.fake.missing");
		QString error;
		QVERIFY(!client.load(request, &error));
		QVERIFY(!error.isEmpty());
		QVERIFY(!client.isLoaded());
	}

	void crashIsReported()
	{
		// Keep the crash state observable instead of letting the watchdog
		// restart the host before the test can look at it.
		qputenv("LMMS_CLAP_REMOTE_RESTART", "0");
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_CLAP_REMOTE_RESTART");
		});

		QTemporaryDir logDirectory;
		QVERIFY(logDirectory.isValid());
		qputenv("LMMS_PLUGIN_CRASH_DIR", logDirectory.path().toUtf8());
		const auto restoreLogDirectory = qScopeGuard([] {
			qunsetenv("LMMS_PLUGIN_CRASH_DIR");
		});

		ClapRemoteHostClient client;
		QString error;
		QVERIFY2(client.load(effectRequest(), &error), qPrintable(error));
		const auto pid = client.hostProcessId();
		QVERIFY(pid > 0);
		QVERIFY(!client.hasHostCrashed());
		::kill(static_cast<pid_t>(pid), SIGKILL);

		QTRY_VERIFY_WITH_TIMEOUT(client.hasHostCrashed(), 5000);
		QVERIFY(!client.hostCrashMessage().isEmpty());
		const PluginCrashReport report = client.crashReport();
		QVERIFY(report.crashed);
		QCOMPARE(report.format, PluginFormat::Clap);
		QCOMPARE(report.hostPid, pid);
		QCOMPARE(report.signalNumber, SIGKILL);
		QCOMPARE(report.phase, PluginCrashPhase::Idle);
		QVERIFY(!report.logPath.isEmpty());
		QVERIFY(QFileInfo::exists(report.logPath));
		const QString details = client.hostCrashDetails();
		QVERIFY(details.contains(QStringLiteral("Format: CLAP")));
		QVERIFY(details.contains(QStringLiteral("signal 9 (SIGKILL)")));
		client.clearHostCrash();
		QVERIFY(!client.hasHostCrashed());
		client.unload();
	}

	void policySelectsIsolatedUnlessExplicitlyInProcess()
	{
		const bool modeWasSet =
			qEnvironmentVariableIsSet("LMMS_PLUGIN_HOST_MODE");
		const QByteArray oldMode = qgetenv("LMMS_PLUGIN_HOST_MODE");
		const bool hostWasSet = qEnvironmentVariableIsSet("LMMS_CLAP_HOST");
		const QByteArray oldHost = qgetenv("LMMS_CLAP_HOST");
		const auto restore = qScopeGuard([&] {
			if (modeWasSet) { qputenv("LMMS_PLUGIN_HOST_MODE", oldMode); }
			else { qunsetenv("LMMS_PLUGIN_HOST_MODE"); }
			if (hostWasSet) { qputenv("LMMS_CLAP_HOST", oldHost); }
			else { qunsetenv("LMMS_CLAP_HOST"); }
		});

		qputenv("LMMS_PLUGIN_HOST_MODE", "isolated");
		qputenv("LMMS_CLAP_HOST", "/nonexistent/lmms-clap-host");
		auto isolated = makeClapPluginHost(1);
		QVERIFY(dynamic_cast<ClapRemoteHostClient*>(isolated.get()) != nullptr);
		QString error;
		QVERIFY(!isolated->load(effectRequest(), &error));
		QVERIFY(!error.isEmpty());

		qputenv("LMMS_PLUGIN_HOST_MODE", "inprocess");
		auto local = makeClapPluginHost(1);
		QVERIFY(dynamic_cast<ClapPluginHost*>(local.get()) != nullptr);
		QVERIFY(dynamic_cast<ClapRemoteHostClient*>(local.get()) == nullptr);
	}
};

QTEST_GUILESS_MAIN(ClapRemoteHostClientTest)
#include "ClapRemoteHostClientTest.moc"
