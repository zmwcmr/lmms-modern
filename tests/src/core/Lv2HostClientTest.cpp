/*
 * Lv2HostClientTest.cpp - tests for the LV2 host child transport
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

#include <csignal>

#include <QElapsedTimer>
#include <QFileInfo>
#include <QCoreApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <lilv/lilv.h>

#include <QScopeGuard>

#include <cmath>
#include <cstring>
#include <memory>
#include <vector>
#include <thread>
#include <atomic>

#include "Lv2HostClient.h"
#include "Lv2HostProtocol.h"
#include "Lv2UridMap.h"
#include "PluginTransportInfo.h"
#include "TestAudioBlock.h"

using namespace lmms;

namespace
{

constexpr f_cnt_t BlockSize = 256;
constexpr const char* GainUri = "http://lmms.io/lv2/fake-gain";

void fillRamp(std::vector<float>& buffer, float scale)
{
	for (std::size_t i = 0; i < buffer.size(); ++i)
	{
		buffer[i] = scale * static_cast<float>(i) / static_cast<float>(buffer.size());
	}
}

/*! In-process reference instance of the fake gain plugin. */
struct Reference
{
	LilvWorld* world = nullptr;
	LilvInstance* instance = nullptr;
	std::unique_ptr<UridMap> m_urids;
	float gain = 0.5f;

	~Reference()
	{
		if (instance != nullptr) { lilv_instance_free(instance); }
		if (world != nullptr) { lilv_world_free(world); }
	}

	bool create()
	{
		world = lilv_world_new();
		lilv_world_load_all(world);
		LilvNode* uri = lilv_new_uri(world, GainUri);
		const LilvPlugins* plugins = lilv_world_get_all_plugins(world);
		const LilvPlugin* plugin = nullptr;
		// lilv_plugins_get_by_uri crashes on an empty plugin set in lilv 0.28.
		LILV_FOREACH(plugins, it, plugins)
		{
			const LilvPlugin* candidate = lilv_plugins_get(plugins, it);
			if (lilv_node_equals(lilv_plugin_get_uri(candidate), uri))
			{
				plugin = candidate;
				break;
			}
		}
		lilv_node_free(uri);
		if (plugin == nullptr) { return false; }
		m_urids = std::make_unique<UridMap>();
		LV2_Feature mapFeature{ LV2_URID__map, m_urids->mapFeature() };
		LV2_Feature unmapFeature{ LV2_URID__unmap, m_urids->unmapFeature() };
		const LV2_Feature* features[] = { &mapFeature, &unmapFeature, nullptr };
		instance = lilv_plugin_instantiate(plugin, 44100, features);
		return instance != nullptr;
	}
};


/*! Submit one block and pump the asynchronous pipeline until the result of
 *  that block arrives. */
bool processOneBlock(Lv2HostClient& client,
	const float* const* in, float* const* out, f_cnt_t frames,
	int timeoutMs = 5000)
{
	if (!client.waitForIdle(timeoutMs))
	{
		return false;
	}

	// Submit the requested block; its result is one reply away.
	client.processBlock(in, out, frames);

	std::vector<float> silence(static_cast<std::size_t>(frames), 0.0f);
	const float* silentIn[2] = { silence.data(), silence.data() };
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < timeoutMs)
	{
		if (!client.isRunning())
		{
			return false;
		}
		if (client.processBlock(silentIn, out, frames))
		{
			return true;
		}
		QThread::msleep(1);
	}
	return false;
}

} // namespace

class Lv2HostClientTest : public QObject
{
	Q_OBJECT

private slots:
	void echoesInputBlock();
	void survivesChildKill();
	void secondInstanceKeepsItsAudioAfterPeerDies();
	void hostDeathWhileRenderingIsContained();
	void slowHostDoesNotBlockRealtimePath();
	void malformedProtocolBlobsAreRejected();
	void messageAccessorsAreBoundsChecked();
	void matchesInProcessGain();
	void forwardsMidiEvents();
	void forwardsTransportPosition();
	void lateSaveReply();
	void stateRoundTrip();
	void dspCrashIsContained();
	void uiCrashIsContained();
	//! Manual UI audit: LMMS_LV2_UI_AUDIT_URI=<uri> opens the child UI for 15 s.
	void uiSmoke();
};




void Lv2HostClientTest::echoesInputBlock()
{
	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QStringLiteral("--echo"), 44100, BlockSize, 15000),
		qPrintable(client.errorString()));
	QVERIFY(client.isRunning());
	QCOMPARE(client.framesPerBlock(), BlockSize);

	std::vector<float> inLeft(BlockSize);
	std::vector<float> inRight(BlockSize);
	std::vector<float> outLeft(BlockSize, -1.0f);
	std::vector<float> outRight(BlockSize, -1.0f);
	fillRamp(inLeft, 1.0f);
	fillRamp(inRight, -2.0f);

	const float* in[2] = { inLeft.data(), inRight.data() };
	float* out[2] = { outLeft.data(), outRight.data() };

	QVERIFY(processOneBlock(client, in, out, BlockSize));

	for (f_cnt_t i = 0; i < BlockSize; ++i)
	{
		QCOMPARE(outLeft[i], inLeft[i]);
		QCOMPARE(outRight[i], inRight[i]);
	}

	client.stop();
	QVERIFY(!client.isRunning());
}




void Lv2HostClientTest::survivesChildKill()
{
#ifndef Q_OS_UNIX
	QSKIP("The crash test needs POSIX signals");
#endif
	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QStringLiteral("--echo"), 44100, BlockSize, 15000),
		qPrintable(client.errorString()));

	const qint64 pid = client.processId();
	QVERIFY(pid > 0);
	QCOMPARE(QProcess::execute(QStringLiteral("kill"),
		{ QStringLiteral("-9"), QString::number(pid) }), 0);

	// The block must fail quickly instead of hanging on a dead child.
	std::vector<float> buffer(BlockSize);
	const float* in[2] = { buffer.data(), buffer.data() };
	std::vector<float> outLeft(BlockSize, 0.5f);
	std::vector<float> outRight(BlockSize, 0.5f);
	float* out[2] = { outLeft.data(), outRight.data() };

	QElapsedTimer timer;
	timer.start();
	QVERIFY(!client.processBlock(in, out, BlockSize));
	QVERIFY2(timer.elapsed() < 1000, "processBlock() blocked on a dead child");

	// A failed block must not leak the previous content.
	QCOMPARE(outLeft[0], 0.0f);
	QCOMPARE(outRight[BlockSize - 1], 0.0f);

	QTRY_VERIFY_WITH_TIMEOUT(!client.isRunning(), 5000);
	QVERIFY(!client.errorString().isEmpty());
	QVERIFY(client.hasCrashed());
	QVERIFY(client.exitedByCrash());
	QCOMPARE(client.lastExitCode(), SIGKILL);
	QCOMPARE(client.crashPhase(), PluginCrashPhase::Processing);
	QVERIFY(client.processId() > 0);
	QVERIFY(!client.hostExecutable().isEmpty());
	client.stop();
}


void Lv2HostClientTest::secondInstanceKeepsItsAudioAfterPeerDies()
{
#ifndef Q_OS_UNIX
	QSKIP("The crash test needs POSIX signals");
#endif
	qputenv("LV2_PATH", QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE)).absolutePath().toUtf8());
	using test::StereoAudioBlock;
	Lv2HostClient victim;
	Lv2HostClient healthy;
	for (auto* client : {&victim, &healthy})
	{
		QVERIFY2(client->start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
			QString::fromUtf8(GainUri), 48000, StereoAudioBlock::frames, 15000), qPrintable(client->errorString()));
		QVERIFY(client->processId() > 0);
	}
	const auto healthyPid = healthy.processId();
	QVERIFY(victim.processId() != healthyPid);

	StereoAudioBlock a;
	StereoAudioBlock b;
	QVERIFY(processOneBlock(victim, a.inputs, a.outputs, a.frames));
	QCOMPARE(a.outputLeft.front(), 0.5f);
	QVERIFY(!healthy.processBlock(b.inputs, b.outputs, b.frames));
	auto ready = [&healthy] {
		healthy.poll();
		return !healthy.blockPending();
	};
	for (int i = 0; i < 3; ++i)
	{
		if (i == 1)
		{
			const auto pid = victim.processId();
			QVERIFY(victim.isRunning() && pid > 0);
			QCOMPARE(QProcess::execute(QStringLiteral("kill"),
				{QStringLiteral("-9"), QString::number(pid)}), 0);
			QTRY_VERIFY_WITH_TIMEOUT(!victim.isRunning(), 5000);
			QVERIFY(!victim.processBlock(a.inputs, a.outputs, a.frames));
			QCOMPARE(a.outputLeft.front(), 0.0f);
			QCOMPARE(a.outputRight.back(), 0.0f);
		}
		// Poll between simulated callbacks. Never resubmit a missing block to make it pass.
		QTRY_VERIFY_WITH_TIMEOUT(ready(), 5000);
		const float left = b.inputLeft.front() * 0.5f;
		const float right = b.inputRight.front() * 0.5f;
		b.inputLeft.fill(-left);
		b.inputRight.fill(right);
		QVERIFY(healthy.processBlock(b.inputs, b.outputs, b.frames));
		QCOMPARE(healthy.processId(), healthyPid);
		for (int frame = 0; frame < b.frames; ++frame)
		{
			QCOMPARE(b.outputLeft[frame], left);
			QCOMPARE(b.outputRight[frame], right);
		}
	}
	QVERIFY(healthy.isRunning());
	QVERIFY(!healthy.hasCrashed());
}


void Lv2HostClientTest::hostDeathWhileRenderingIsContained()
{
#ifndef Q_OS_UNIX
	QSKIP("The crash test needs POSIX signals");
#endif
	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE))
			.absolutePath().toUtf8());

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QStringLiteral("http://lmms.io/lv2/fake-gain"), 44100, BlockSize,
		15000),
		qPrintable(client.errorString()));

	const qint64 pid = client.processId();
	QVERIFY(pid > 0);

	// Drive processBlock from a second thread like the audio engine does.
	// The GUI thread keeps pumping events so QProcess notifiers are dispatched
	// while the audio thread notices the dead host.
	std::vector<float> input(BlockSize, 0.5f);
	std::vector<float> left(BlockSize), right(BlockSize);
	const float* in[2] = { input.data(), input.data() };
	float* out[2] = { left.data(), right.data() };
	std::atomic<bool> stop { false };
	std::thread render([&] {
		while (!stop.load(std::memory_order_relaxed))
		{
			if (!client.processBlock(in, out, BlockSize))
			{
				break;
			}
		}
	});

	QTest::qWait(50);
	QCOMPARE(QProcess::execute(QStringLiteral("kill"),
		{ QStringLiteral("-9"), QString::number(pid) }), 0);
	for (int i = 0; i < 20; ++i)
	{
		QTest::qWait(10);
	}
	// Keep pumping events after the host is gone: this is where the GUI
	// dispatcher used to crash on a QSocketNotifier the audio thread had
	// corrupted.
	QTest::qWait(150);
	stop.store(true, std::memory_order_relaxed);
	render.join();

	QVERIFY(!client.isRunning());
	client.stop();
}


void Lv2HostClientTest::slowHostDoesNotBlockRealtimePath()
{
	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE))
			.absolutePath().toUtf8());
	const auto delayGuard = qScopeGuard([] { qunsetenv("FAKE_LV2_GAIN_DELAY_MS"); });
	qputenv("FAKE_LV2_GAIN_DELAY_MS", "40");

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QString::fromUtf8(GainUri), 44100, BlockSize, 15000),
		qPrintable(client.errorString()));

	std::vector<float> input(BlockSize, 0.5f);
	std::vector<float> left(BlockSize), right(BlockSize);
	const float* in[2] = { input.data(), input.data() };
	float* out[2] = { left.data(), right.data() };

	QElapsedTimer timer;
	timer.start();
	QVERIFY(!client.processBlock(in, out, BlockSize));
	QVERIFY2(timer.elapsed() < 25, "submitting a block waited for the plugin");

	timer.restart();
	QVERIFY(!client.processBlock(in, out, BlockSize));
	QVERIFY2(timer.elapsed() < 25, "realtime processBlock() waited for a slow host");

	bool gotResult = false;
	QElapsedTimer total;
	total.start();
	while (total.elapsed() < 2000)
	{
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		timer.restart();
		const bool ready = client.processBlock(in, out, BlockSize);
		QVERIFY2(timer.elapsed() < 25, "realtime processBlock() waited for a slow host");
		if (ready)
		{
			gotResult = true;
			break;
		}
		QThread::msleep(1);
	}
	QVERIFY2(gotResult, "the slow host never returned a block");

	// The plugin applies its 0.5 gain; it must not return silence or stale data.
	for (f_cnt_t i = 0; i < BlockSize; ++i)
	{
		QVERIFY(std::abs(left[i] - 0.25f) < 1e-4f);
	}

	client.stop();
}


void Lv2HostClientTest::malformedProtocolBlobsAreRejected()
{
	using namespace lmms::lv2host;

	QVERIFY(decodeMidiEvents({}).empty());
	QVERIFY(decodeControlValues({}).empty());
	TransportData transport;
	QVERIFY(!decodeTransport({}, transport));
	transport.tempo = 123.0;
	transport.projectTimeQuarters = 5.25;
	transport.barPositionQuarters = 3.5;
	transport.cycleStartQuarters = 0.5;
	transport.cycleEndQuarters = 2.5;
	transport.projectTimeSamples = 12345;
	transport.continuousTimeSamples = 54321;
	transport.timeSigNumerator = 7;
	transport.timeSigDenominator = 8;
	transport.playing = 1;
	transport.cycleActive = 1;
	transport.offline = 1;
	transport.sampleOffset = 37;
	const std::string encodedTransport = encodeTransport(transport);
	TransportData decodedTransport;
	QVERIFY(decodeTransport(encodedTransport, decodedTransport));
	QCOMPARE(decodedTransport.projectTimeSamples, transport.projectTimeSamples);
	QCOMPARE(decodedTransport.continuousTimeSamples,
		transport.continuousTimeSamples);
	QCOMPARE(decodedTransport.sampleOffset, transport.sampleOffset);
	QCOMPARE(decodedTransport.timeSigNumerator, 7);
	QVERIFY(!decodeTransport(
		encodedTransport.substr(0, encodedTransport.size() - 1),
		decodedTransport));

	// A peer-controlled count must not reserve gigabytes before the first
	// truncated event is noticed.
	std::string blob(sizeof(uint32_t), '\0');
	const uint32_t hugeCount = 0xffffffffu;
	std::memcpy(blob.data(), &hugeCount, sizeof(hugeCount));
	QVERIFY(decodeMidiEvents(blob).empty());
	QVERIFY(decodeControlValues(blob).empty());

	const std::vector<MidiEventData> events {
		{ 12, { 0x90, 60, 100 } },
		{ 0, { 0x80, 60, 0 } },
	};
	const auto roundTrip = decodeMidiEvents(encodeMidiEvents(events));
	QCOMPARE(roundTrip.size(), events.size());
	QCOMPARE(roundTrip[0].frame, events[0].frame);
	QCOMPARE(roundTrip[1].frame, events[1].frame);
	QVERIFY(roundTrip[0].data == events[0].data);
	QVERIFY(roundTrip[1].data == events[1].data);

	// A declared event body longer than the remaining blob stops decoding.
	blob.resize(3 * sizeof(uint32_t) + 1);
	const uint32_t one = 1;
	const uint32_t frame = 0;
	const uint32_t size = 16;
	std::memcpy(blob.data(), &one, sizeof(one));
	std::memcpy(blob.data() + 4, &frame, sizeof(frame));
	std::memcpy(blob.data() + 8, &size, sizeof(size));
	QVERIFY(decodeMidiEvents(blob).empty());
}


void Lv2HostClientTest::messageAccessorsAreBoundsChecked()
{
	RemotePluginBase::message m(lv2host::IdReady);
	m.addInt(42);
	m.addFloat(0.25f);
	m.addString("payload");
	QCOMPARE(m.getInt(0), 42);
	QCOMPARE(m.getFloat(1), 0.25f);
	QVERIFY(m.getString(2) == "payload");
	QCOMPARE(m.getInt(3), 0);
	QCOMPARE(m.getFloat(3), 0.0f);
	QVERIFY(m.getString(3).empty());
	QCOMPARE(m.getInt(-1), 0);
	QCOMPARE(m.getFloat(-1), 0.0f);
	QVERIFY(m.getString(-1).empty());
}


void Lv2HostClientTest::matchesInProcessGain()
{
	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE))
			.absolutePath().toUtf8());

	Reference reference;
	QVERIFY2(reference.create(), "could not load the fake gain plugin in-process");

	std::vector<float> inLeft(BlockSize);
	std::vector<float> inRight(BlockSize);
	fillRamp(inLeft, 1.0f);
	fillRamp(inRight, -0.5f);

	std::vector<float> refLeft(BlockSize, 0.0f);
	std::vector<float> refRight(BlockSize, 0.0f);
	lilv_instance_connect_port(reference.instance, 0, inLeft.data());
	lilv_instance_connect_port(reference.instance, 1, inRight.data());
	lilv_instance_connect_port(reference.instance, 2, refLeft.data());
	lilv_instance_connect_port(reference.instance, 3, refRight.data());
	lilv_instance_connect_port(reference.instance, 4, &reference.gain);
	lilv_instance_activate(reference.instance);
	lilv_instance_run(reference.instance, BlockSize);

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QString::fromUtf8(GainUri), 44100, BlockSize, 15000),
		qPrintable(client.errorString()));

	// The child reports the five ports of the fake plugin.
	const auto& ports = client.ports();
	QCOMPARE(ports.size(), std::size_t{5});
	int gainPort = -1;
	for (const auto& port : ports)
	{
		if (port.symbol == QStringLiteral("gain"))
		{
			gainPort = port.index;
			QCOMPARE(port.kind, QStringLiteral("control"));
			QVERIFY(port.isInput);
			QCOMPARE(port.defaultValue, 0.5f);
			QCOMPARE(port.minValue, 0.0f);
			QCOMPARE(port.maxValue, 1.0f);
		}
	}
	QVERIFY2(gainPort >= 0, "the gain control port was not reported");

	std::vector<float> outLeft(BlockSize);
	std::vector<float> outRight(BlockSize);
	const float* in[2] = { inLeft.data(), inRight.data() };
	float* out[2] = { outLeft.data(), outRight.data() };

	QVERIFY(processOneBlock(client, in, out, BlockSize));
	for (f_cnt_t i = 0; i < BlockSize; ++i)
	{
		QVERIFY(std::abs(outLeft[i] - refLeft[i]) < 1e-6f);
		QVERIFY(std::abs(outRight[i] - refRight[i]) < 1e-6f);
	}

	// A control change must reach the plugin at the next block.
	QVERIFY(client.setControlValue(gainPort, 0.25f));
	reference.gain = 0.25f;
	lilv_instance_run(reference.instance, BlockSize);
	QVERIFY(processOneBlock(client, in, out, BlockSize));
	for (f_cnt_t i = 0; i < BlockSize; ++i)
	{
		QVERIFY(std::abs(outLeft[i] - refLeft[i]) < 1e-6f);
		QVERIFY(std::abs(outRight[i] - refRight[i]) < 1e-6f);
	}

	client.stop();
}


void Lv2HostClientTest::forwardsMidiEvents()
{
	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_MIDI_BUNDLE))
			.absolutePath().toUtf8());

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QStringLiteral("http://lmms.io/lv2/fake-midi"), 44100, BlockSize, 15000),
		qPrintable(client.errorString()));
	QCOMPARE(client.ports().size(), std::size_t{6});

	client.setMidiEvents({
		lv2host::MidiEventData{32, {0x90, 60, 100}},
		lv2host::MidiEventData{192, {0x80, 60, 0}},
	});

	std::vector<float> buffer(BlockSize, 0.0f);
	const float* in[2] = { buffer.data(), buffer.data() };
	float* out[2] = { buffer.data(), buffer.data() };
	QVERIFY(processOneBlock(client, in, out, BlockSize));

	const auto& output = client.midiOutput();
	QCOMPARE(output.size(), std::size_t{2});
	QCOMPARE(output[0].frame, 32u);
	QCOMPARE(output[1].frame, 192u);
	QVERIFY(output[0].data == std::vector<uint8_t>({ 0x90, 60, 100 }));
	QVERIFY(output[1].data == std::vector<uint8_t>({ 0x80, 60, 0 }));

	// Events belong to one block; the next block must not repeat them.
	client.setMidiEvents({});
	QVERIFY(processOneBlock(client, in, out, BlockSize));
	QVERIFY(client.midiOutput().empty());

	client.stop();
}


void Lv2HostClientTest::forwardsTransportPosition()
{
	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_TRANSPORT_BUNDLE))
			.absolutePath().toUtf8());

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QStringLiteral("http://lmms.io/lv2/fake-transport"), 44100,
		BlockSize, 15000), qPrintable(client.errorString()));
	QCOMPARE(client.ports().size(), std::size_t{6});
	int freeWheelingPort = -1;
	for (const auto& port : client.ports())
	{
		if (port.symbol == QStringLiteral("freewheeling"))
		{
			freeWheelingPort = port.index;
		}
	}
	QVERIFY(freeWheelingPort >= 0);

	PluginTransportInfo info;
	info.tempo = 123.0;
	info.timeSigNumerator = 7;
	info.timeSigDenominator = 8;
	info.projectTimeQuarters = 5.25;
	info.barPositionQuarters = 3.5;
	info.projectTimeSamples = 12345;
	info.continuousTimeSamples = 54321;
	info.sampleOffset = 37;
	info.playing = true;
	info.cycleActive = true;
	info.cycleStartQuarters = 0.5;
	info.cycleEndQuarters = 2.5;
	client.setTransport(info);
	QVERIFY(client.setControlValue(freeWheelingPort, 1.0f));

	std::vector<float> silence(BlockSize, 0.0f);
	std::vector<float> outLeft(BlockSize, 0.0f);
	std::vector<float> outRight(BlockSize, 0.0f);
	const float* in[2] = { silence.data(), silence.data() };
	float* outPtr[2] = { outLeft.data(), outRight.data() };
	QVERIFY(processOneBlock(client, in, outPtr, BlockSize));

	QVERIFY2(std::abs(outLeft[12] - 4242.0f) < 0.01f,
		qPrintable(QStringLiteral("out[0]=%1 out[1]=%2 out[12]=%3")
			.arg(outLeft[0]).arg(outLeft[1]).arg(outLeft[12])));
	QVERIFY(std::abs(outLeft[0] - 12345.0f) < 0.5f);
	QVERIFY(std::abs(outLeft[1] - 5.25f) < 0.001f);
	QVERIFY(std::abs(outLeft[2] - 1.75f) < 0.001f);
	QVERIFY(std::abs(outLeft[3] - 123.0f) < 0.01f);
	QVERIFY(std::abs(outLeft[4] - 1.0f) < 0.001f);
	QVERIFY(std::abs(outLeft[5] - 8.0f) < 0.01f);
	QVERIFY(std::abs(outLeft[6] - 7.0f) < 0.01f);
	QVERIFY(std::abs(outLeft[7] - 1.0f) < 0.01f);
	QVERIFY(std::abs(outLeft[8] - 37.0f) < 0.01f);
	QVERIFY(std::abs(outLeft[9] - 1.0f) < 0.01f);
	QVERIFY(std::abs(outLeft[10] - 1.0f) < 0.01f);
	QCOMPARE(static_cast<int>(std::lround(outLeft[11])), 8);

	// The given control value is honored even when a plugin marks the port
	// with the freeWheeling designation.
	info.sampleOffset = 0;
	QVERIFY(client.trySetTransport(info));
	QVERIFY(client.setControlValue(freeWheelingPort, 0.0f));
	QVERIFY(processOneBlock(client, in, outPtr, BlockSize));
	QVERIFY(std::abs(outLeft[8]) < 0.01f);
	QVERIFY(std::abs(outLeft[9]) < 0.01f);

	client.stop();
}


void Lv2HostClientTest::lateSaveReply()
{
	qputenv("LV2_PATH", QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE)).absolutePath().toUtf8());
	qputenv("FAKE_LV2_SLOW_SAVE", "1");
	const auto restore = qScopeGuard([] { qunsetenv("FAKE_LV2_SLOW_SAVE"); });
	QTemporaryDir first, second;
	QVERIFY(first.isValid() && second.isValid());
	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QString::fromUtf8(GainUri), 44100, BlockSize, 15000), qPrintable(client.errorString()));
	QVERIFY(!client.saveState(first.path(), 5));
	QVERIFY(client.saveState(second.path()));
	QVERIFY(QFileInfo::exists(second.filePath("state.ttl")));
}


void Lv2HostClientTest::stateRoundTrip()
{
	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_GAIN_BUNDLE))
			.absolutePath().toUtf8());

	QTemporaryDir stateDir;
	QVERIFY(stateDir.isValid());

	{
		Lv2HostClient client;
		QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
			QString::fromUtf8(GainUri), 44100, BlockSize, 15000),
			qPrintable(client.errorString()));

		int gainPort = -1;
		for (const auto& port : client.ports())
		{
			if (port.symbol == QStringLiteral("gain")) { gainPort = port.index; }
		}
		QVERIFY(gainPort >= 0);
		QVERIFY(client.setControlValue(gainPort, 0.25f));

		std::vector<float> buffer(BlockSize, 0.0f);
		const float* in[2] = { buffer.data(), buffer.data() };
		float* out[2] = { buffer.data(), buffer.data() };
		QVERIFY(processOneBlock(client, in, out, BlockSize));

		QVERIFY2(client.saveState(stateDir.path()),
			"could not save the plugin state in the child");
	}

	{
		Lv2HostClient client;
		QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
			QString::fromUtf8(GainUri), 44100, BlockSize, 15000),
			qPrintable(client.errorString()));

		QVERIFY2(client.restoreState(stateDir.path()),
			"could not restore the plugin state in the child");

		int gainPort = -1;
		for (const auto& port : client.ports())
		{
			if (port.symbol == QStringLiteral("gain")) { gainPort = port.index; }
		}
		QVERIFY(gainPort >= 0);
		QVERIFY(client.controlValues().size() > static_cast<std::size_t>(gainPort));
		QCOMPARE(client.controlValues()[gainPort], 0.25f);

		std::vector<float> in(BlockSize);
		std::vector<float> out(BlockSize, 0.0f);
		fillRamp(in, 1.0f);
		const float* inPtr[2] = { in.data(), in.data() };
		float* outPtr[2] = { out.data(), out.data() };
		QVERIFY(processOneBlock(client, inPtr, outPtr, BlockSize));
		for (f_cnt_t i = 0; i < BlockSize; ++i)
		{
			QVERIFY(std::abs(out[i] - in[i] * 0.25f) < 1e-6f);
		}
	}
}


void Lv2HostClientTest::dspCrashIsContained()
{
	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_CRASH_DSP_BUNDLE))
			.absolutePath().toUtf8());

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QStringLiteral("http://lmms.io/lv2/fake-crash-dsp"), 48000, BlockSize,
		15000),
		qPrintable(client.errorString()));
	QVERIFY(client.isRunning());

	std::vector<float> buffer(BlockSize, 0.0f);
	const float* in[2] = { buffer.data(), buffer.data() };
	float* out[2] = { buffer.data(), buffer.data() };

	// The child aborts in run(); the host must report a failed block instead
	// of blocking or crashing the test process.
	QVERIFY(!client.processBlock(in, out, BlockSize));
	QTRY_VERIFY_WITH_TIMEOUT(!client.isRunning(), 5000);
	QVERIFY(!client.errorString().isEmpty());
	client.stop();
}




void Lv2HostClientTest::uiCrashIsContained()
{
	if (qEnvironmentVariableIsEmpty("DISPLAY"))
	{
		QSKIP("needs an X11 or XWayland display for the child UI");
	}

	qputenv("LV2_PATH",
		QFileInfo(QString::fromUtf8(LMMS_FAKE_LV2_CRASH_UI_BUNDLE))
			.absolutePath().toUtf8());

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QStringLiteral("http://lmms.io/lv2/fake-crash-ui"), 48000, BlockSize,
		15000),
		qPrintable(client.errorString()));
	QVERIFY(client.showUi(1.0f));

	// The UI aborts in its instantiate callback. The child dies, the host must
	// stay alive and report the failure.
	QTRY_VERIFY_WITH_TIMEOUT(!client.isRunning(), 8000);

	std::vector<float> buffer(BlockSize, 0.0f);
	const float* in[2] = { buffer.data(), buffer.data() };
	float* out[2] = { buffer.data(), buffer.data() };
	QVERIFY(!client.processBlock(in, out, BlockSize));
	client.stop();
}




void Lv2HostClientTest::uiSmoke()
{
	const QByteArray uri = qgetenv("LMMS_LV2_UI_AUDIT_URI");
	if (uri.isEmpty())
	{
		QSKIP("set LMMS_LV2_UI_AUDIT_URI to open a plugin UI");
	}

	Lv2HostClient client;
	QVERIFY2(client.start(QStringLiteral(LMMS_LV2_HOST_EXECUTABLE),
		QString::fromUtf8(uri), 48000, BlockSize, 30000),
		qPrintable(client.errorString()));
	QVERIFY(client.showUi(1.0f));

	std::vector<float> silence(BlockSize, 0.0f);
	const float* in[2] = { silence.data(), silence.data() };
	float* out[2] = { silence.data(), silence.data() };

	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < 15000)
	{
		client.processBlock(in, out, BlockSize);
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		QThread::msleep(30);
	}

	client.destroyUi();
	client.stop();
}


QTEST_GUILESS_MAIN(Lv2HostClientTest)
#include "Lv2HostClientTest.moc"
