/*
 * ClapPluginHostTest.cpp - in-process CLAP host tests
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

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <thread>

#include "ClapPluginHost.h"
#include "ClapPresetFile.h"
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
	request.isInstrument = false;
	return request;
}

PluginLoadRequest instrumentRequest()
{
	PluginLoadRequest request = effectRequest();
	request.classId = QStringLiteral("org.lmms.fake.instrument");
	request.isInstrument = true;
	return request;
}

} // namespace

class ClapPluginHostTest : public QObject
{
	Q_OBJECT

private slots:
	void loadsEffectAndDescribesBuses()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(effectRequest(), &error), qPrintable(error));
		QVERIFY(host.isLoaded());
		QCOMPARE(host.format(), PluginFormat::Clap);
		QVERIFY(host.capabilities().sampleAccurateParameters);
		QCOMPARE(host.capabilities().parameterKind,
			PluginParameterKind::FlatIndex);

		const auto inputs = host.inputBuses();
		QCOMPARE(inputs.size(), std::size_t(1));
		QCOMPARE(inputs[0].name, QStringLiteral("Input"));
		QCOMPARE(inputs[0].channels, 2);
		QCOMPARE(inputs[0].role, PluginBusRole::Main);
		QVERIFY(!inputs[0].optional);
		const auto outputs = host.outputBuses();
		QCOMPARE(outputs.size(), std::size_t(1));
		QCOMPARE(outputs[0].name, QStringLiteral("Output"));
		QCOMPARE(outputs[0].channels, 2);
		QVERIFY(!outputs[0].isInput);

		const auto& parameters = host.parameters();
		QCOMPARE(parameters.size(), std::size_t(3));
		QCOMPARE(parameters[0].id, 1u);
		QCOMPARE(parameters[0].name, QStringLiteral("Gain"));
		QCOMPARE(parameters[0].min, 0.0);
		QCOMPARE(parameters[0].max, 2.0);
		QCOMPARE(parameters[0].defaultValue, 1.0);
		QVERIFY(parameters[0].automatable);
		QCOMPARE(parameters[1].id, 2u);
		QCOMPARE(parameters[2].id, 3u);
		QCOMPARE(parameters[2].stepCount, 2);

		QCOMPARE(host.latencySamples(), 32);
		QCOMPARE(host.tailSamples(), 64);
		QVERIFY(!host.hasEditor());
		QVERIFY(!host.supportsEmbeddedEditor());
		QVERIFY(!host.supportsFloatingEditor());
		QVERIFY(!host.isPluginEditorOpen());
	}

	void loadsInstrumentClass()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(instrumentRequest(), &error), qPrintable(error));
		QCOMPARE(host.parameters().size(), std::size_t(3));
		host.unload();
		QVERIFY(!host.isLoaded());
		QVERIFY(host.parameters().empty());
	}

	void processesAudioAndAppliesParameters()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(effectRequest(), &error), qPrintable(error));

		QCOMPARE(host.parameterValue(1), 1.0);
		QVERIFY(host.setParameter(1, 0.5));
		QVERIFY(host.setParameter(2, 0.5));
		QCOMPARE(host.parameterValue(1), 0.5);
		QCOMPARE(host.parameterDisplayValue(1, 0.5), QStringLiteral("50 %"));
		QCOMPARE(host.parameterDisplayValue(3, 2.0), QStringLiteral("B"));
		QVERIFY(host.parameterDisplayValue(99, 1.0).isEmpty());

		test::StereoAudioBlock audio;
		auto block = audio.block();
		QVERIFY(host.process(block));
		QCOMPARE(audio.outputLeft[0], 0.25f);
		QCOMPARE(audio.outputRight[0], 0.125f);
		QCOMPARE(audio.outputLeft[63], 0.25f);

		// The queued parameter events are consumed by the first process()
		// call; later blocks keep the plugin's current values.
		test::StereoAudioBlock second;
		QVERIFY(host.process(second.block()));
		QCOMPARE(second.outputLeft[10], 0.25f);
	}

	void reconfiguresAndKeepsParameters()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(effectRequest(), &error), qPrintable(error));
		QVERIFY(host.setParameter(1, 0.5));
		QVERIFY(host.setParameter(2, 0.5));
		test::StereoAudioBlock audio;
		QVERIFY(host.process(audio.block()));
		QCOMPARE(audio.outputLeft[0], 0.25f);

		QVERIFY2(host.reconfigure(96000.0, 128, &error), qPrintable(error));
		QCOMPARE(host.parameterValue(1), 0.5);
		QCOMPARE(host.parameterValue(2), 0.5);
		test::StereoAudioBlock after;
		QVERIFY(host.process(after.block()));
		QCOMPARE(after.outputLeft[0], 0.25f);
		QCOMPARE(after.outputRight[0], 0.125f);

		host.unload();
		QVERIFY(!host.reconfigure(48000.0, 256, &error));
		QVERIFY(!error.isEmpty());
	}

	void closesEditorBeforeUnload()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(instrumentRequest(), &error), qPrintable(error));
		QVERIFY(host.hasEditor());
		QVERIFY(host.openPluginEditor(0, &error));
		QVERIFY(host.isPluginEditorOpen());
		host.unload();
		QVERIFY(!host.isPluginEditorOpen());
		QVERIFY(!host.isLoaded());

		// Reloading through load() takes the same unload path.
		QVERIFY2(host.load(instrumentRequest(), &error), qPrintable(error));
		QVERIFY(host.openPluginEditor(0, &error));
		QVERIFY2(host.load(instrumentRequest(), &error), qPrintable(error));
		QVERIFY(!host.isPluginEditorOpen());
		QVERIFY(host.isLoaded());
	}

	void processesOnAudioThread()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(effectRequest(), &error), qPrintable(error));
		QVERIFY(host.setParameter(1, 0.5));
		QVERIFY(host.setParameter(2, 0.5));

		test::StereoAudioBlock audio;
		bool processed = false;
		// CLAP audio-port queries are main-thread-only. The fake plugin
		// reports no ports if process() asks it from this worker thread.
		std::thread audioThread([&] {
			processed = host.process(audio.block());
		});
		audioThread.join();
		QVERIFY(processed);
		QCOMPARE(audio.outputLeft[0], 0.25f);
		QCOMPARE(audio.outputRight[0], 0.125f);
	}

	void rejectsInvalidRequests()
	{
		ClapPluginHost host;
		QString error;
		PluginLoadRequest request;
		QVERIFY(!host.load(request, &error));
		QVERIFY(!error.isEmpty());
		QVERIFY(!host.isLoaded());

		request = effectRequest();
		request.classId = QStringLiteral("org.lmms.fake.missing");
		error.clear();
		QVERIFY(!host.load(request, &error));
		QVERIFY(!error.isEmpty());
		QVERIFY(!host.isLoaded());
	}

	void roundTripsState()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(effectRequest(), &error), qPrintable(error));
		QVERIFY(host.setParameter(1, 0.5));
		QVERIFY(host.setParameter(2, 0.5));
		test::StereoAudioBlock audio;
		QVERIFY(host.process(audio.block()));

		const auto state = host.saveState(&error);
		QVERIFY2(!state.primary.isEmpty(), qPrintable(error));

		QVERIFY(host.setParameter(1, 1.0));
		test::StereoAudioBlock changed;
		QVERIFY(host.process(changed.block()));
		QCOMPARE(changed.outputLeft[0], 0.5f);

		QVERIFY2(host.loadState(state, &error), qPrintable(error));
		QCOMPARE(host.parameterValue(1), 0.5);
		QCOMPARE(host.parameterValue(2), 0.5);

		test::StereoAudioBlock restored;
		QVERIFY(host.process(restored.block()));
		QCOMPARE(restored.outputLeft[0], 0.25f);
	}

	void rejectsTruncatedState()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(effectRequest(), &error), qPrintable(error));
		PluginStateBlob state;
		state.primary = QByteArray("short");
		QVERIFY(!host.loadState(state, &error));
		QVERIFY(!error.isEmpty());
	}

	void presetFileRoundTrip()
	{
		ClapPluginHost host;
		QString error;
		QVERIFY2(host.load(effectRequest(), &error), qPrintable(error));
		QVERIFY(host.setParameter(1, 0.25));
		QVERIFY(host.setParameter(2, 0.75));
		// Parameter changes reach the plugin during process().
		test::StereoAudioBlock audio;
		QVERIFY(host.process(audio.block()));

		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const QString path = directory.filePath(QStringLiteral("test.clapstate"));
		QVERIFY2(clapPreset::save(&host,
			QStringLiteral("org.lmms.fake.effect"), path, &error),
			qPrintable(error));
		QVERIFY(QFileInfo::exists(path));

		// A fresh instance starts at the defaults, then loads the preset.
		ClapPluginHost fresh;
		QVERIFY2(fresh.load(effectRequest(), &error), qPrintable(error));
		QCOMPARE(fresh.parameterValue(1), 1.0);
		QVERIFY2(clapPreset::load(&fresh,
			QStringLiteral("org.lmms.fake.effect"), path, &error),
			qPrintable(error));
		QCOMPARE(fresh.parameterValue(1), 0.25);
		QCOMPARE(fresh.parameterValue(2), 0.75);

		// A preset made for another CLAP plugin must be refused.
		error.clear();
		QVERIFY(!clapPreset::load(&fresh,
			QStringLiteral("org.lmms.fake.instrument"), path, &error));
		QVERIFY2(!error.isEmpty(), "a foreign preset must explain why");

		// Unrelated files and missing files must fail as well.
		const QString garbagePath =
			directory.filePath(QStringLiteral("garbage.clapstate"));
		{
			QFile garbage(garbagePath);
			QVERIFY(garbage.open(QIODevice::WriteOnly));
			garbage.write("not a preset\n");
		}
		error.clear();
		QVERIFY(!clapPreset::load(&fresh,
			QStringLiteral("org.lmms.fake.effect"), garbagePath, &error));
		QVERIFY(!error.isEmpty());

		error.clear();
		QVERIFY(!clapPreset::load(&fresh,
			QStringLiteral("org.lmms.fake.effect"),
			directory.filePath(QStringLiteral("missing.clapstate")), &error));
		QVERIFY(!error.isEmpty());
	}
};

QTEST_GUILESS_MAIN(ClapPluginHostTest)
#include "ClapPluginHostTest.moc"
