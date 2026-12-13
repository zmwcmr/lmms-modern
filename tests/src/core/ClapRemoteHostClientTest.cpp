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

#include <QScopeGuard>

#include <csignal>

#include <unistd.h>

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

		ClapRemoteHostClient client;
		QString error;
		QVERIFY2(client.load(effectRequest(), &error), qPrintable(error));
		const auto pid = client.hostProcessId();
		QVERIFY(pid > 0);
		QVERIFY(!client.hasHostCrashed());
		::kill(static_cast<pid_t>(pid), SIGKILL);

		QTRY_VERIFY_WITH_TIMEOUT(client.hasHostCrashed(), 5000);
		QVERIFY(!client.hostCrashMessage().isEmpty());
		client.clearHostCrash();
		QVERIFY(!client.hasHostCrashed());
		client.unload();
	}
};

QTEST_GUILESS_MAIN(ClapRemoteHostClientTest)
#include "ClapRemoteHostClientTest.moc"
