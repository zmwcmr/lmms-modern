/*
 * Lv2ProcTest.cpp - tests for LV2 processor lifecycle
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

#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>

#include <vector>

#include "AudioDevice.h"
#include "Engine.h"
#include "Instrument.h"
#include "InstrumentTrack.h"
#include "Lv2HostClient.h"
#include "Lv2Proc.h"
#include "Plugin.h"
#include "Song.h"
#include "TrackContainerView.h"

class Lv2ProcTest : public QObject
{
	Q_OBJECT
private:
	lmms::InstrumentTrack* m_track = nullptr;

private slots:
	void initTestCase()
	{
		qputenv("LV2_PATH",
			QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE))
				.absolutePath().toUtf8());
		lmms::Engine::init(true);
		// The track created below is added to the song, so the dummy device
		// would process the same remote client concurrently with the direct
		// processBlock() calls and race on the shared audio segment.
		lmms::Engine::audioEngine()->audioDev()->stopProcessing();
	}

	void cleanupTestCase()
	{
		delete m_track;
		m_track = nullptr;
		lmms::Engine::destroy();
	}

	/*! Instruments imported from the plugin browser are created on a
	 *  short-lived InstrumentLoaderThread. The isolated host must survive
	 *  that thread exiting (regression: PR_SET_PDEATHSIG killed it with
	 *  SIGTERM, so the track went silent and the native UI never opened).
	 */
	void importFromLoaderThreadKeepsHostAlive()
	{
		using namespace lmms;

		auto* song = Engine::getSong();
		QVERIFY(song);
		auto* track = new InstrumentTrack(song);
		m_track = track;

		Plugin::Descriptor::SubPluginFeatures::Key key;
		key.attributes["uri"] =
			QStringLiteral("http://lmms.io/lv2/fake-gain");
		Engine::setDndPluginKey(&key);

		auto* loader = new InstrumentLoaderThread(nullptr, track,
			QStringLiteral("lv2instrument"));
		loader->start();
		QVERIFY(loader->wait(60000));
		delete loader;

		// Let the queued editor request run and the loader thread finish.
		QTest::qWait(500);
		QCoreApplication::processEvents();

		auto* proc = dynamic_cast<Lv2Proc*>(track->instrument());
		QVERIFY(proc != nullptr);
		QVERIFY(proc->isRemote());
		auto* client = proc->remoteClient();
		QVERIFY(client != nullptr);
		QTRY_VERIFY_WITH_TIMEOUT(client->isRunning(), 5000);
		QVERIFY(!client->failed());

		const auto blockSize = client->framesPerBlock();
		QVERIFY(blockSize > 0);
		std::vector<float> inBuf(static_cast<std::size_t>(blockSize), 0.25f);
		std::vector<float> outBuf(static_cast<std::size_t>(blockSize), 0.0f);
		const float* in[2] = { inBuf.data(), inBuf.data() };
		float* out[2] = { outBuf.data(), outBuf.data() };
		// The client pipelines one block: submit, then pump until its result
		// arrives instead of expecting audio from the first call.
		bool processed = false;
		QElapsedTimer pumpTimer;
		pumpTimer.start();
		while (!processed && pumpTimer.elapsed() < 5000)
		{
			processed = client->processBlock(in, out, blockSize);
			if (!processed) { QThread::msleep(1); }
		}
		QVERIFY(processed);
		QVERIFY(client->isRunning());
		// The fake gain passes audio through with a default gain of 0.5.
		QVERIFY(outBuf.back() > 0.0f);

		QElapsedTimer reloadTimer;
		reloadTimer.start();
		proc->reload();
		QVERIFY(proc->remoteClient() != nullptr);
		QTRY_VERIFY_WITH_TIMEOUT(proc->remoteClient()->isRunning(), 5000);
		QVERIFY(reloadTimer.elapsed() < 30000);
	}
};

QTEST_MAIN(Lv2ProcTest)

#include "Lv2ProcTest.moc"
