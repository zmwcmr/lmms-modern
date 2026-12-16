/*
 * Vst2PluginHostTest.cpp - contract test for the VST2 PluginHost adapter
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

#include <cmath>
#include <vector>

#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "Engine.h"
#include "PluginHost.h"
#include "Vst2PluginHost.h"
#include "VstPlugin.h"

using namespace lmms;

class Vst2PluginHostTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		m_pluginPath = qEnvironmentVariable("LMMS_TEST_VST2_PLUGIN");
		if (m_pluginPath.isEmpty())
		{
			QSKIP("set LMMS_TEST_VST2_PLUGIN to a VST2 .so to run this test");
		}
		Engine::init(true);
		m_initialized = true;
	}

	void cleanupTestCase()
	{
		if (m_initialized)
		{
			Engine::destroy();
		}
	}

	void loadProcessAndState()
	{
		Vst2PluginHost host;

		PluginLoadRequest request;
		request.path = m_pluginPath;
		request.sampleRate = 48000.0;
		request.maxBlockSize = 256;
		request.isInstrument = true;

		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));
		QVERIFY(host.isLoaded());
		QCOMPARE(host.format(), PluginFormat::Vst2);
		QVERIFY(!host.parameters().empty());
		for (const auto& bus : host.inputBuses())
		{
			QCOMPARE(bus.role, PluginBusRole::Main);
			QVERIFY(bus.channels > 0);
		}
		const auto outputBuses = host.outputBuses();
		QCOMPARE(outputBuses.size(), 1u);
		QCOMPARE(outputBuses[0].channels, 2);
		QCOMPARE(outputBuses[0].role, PluginBusRole::Main);

		const uint32_t id = host.parameters().front().id;
		QVERIFY(host.setParameter(id, 0.5));
		QVERIFY(std::abs(host.parameterValue(id) - 0.5) < 0.001);

		constexpr int frames = 256;
		std::vector<float> outL(frames, 0.0f);
		std::vector<float> outR(frames, 0.0f);
		float* outputs[2] = { outL.data(), outR.data() };

		PluginProcessBlock block;
		block.inputs = nullptr;
		block.outputs = outputs;
		block.inputChannels = 0;
		block.outputChannels = 2;
		block.frames = frames;
		// The first call submits a block. Only a subsequent call can collect it.
		QVERIFY(!host.process(block));
		bool received = false;
		QTRY_VERIFY_WITH_TIMEOUT(received || (received = host.process(block)), 3000);

		const auto saved = host.saveState(&error);
		QVERIFY2(!saved.primary.isEmpty(), qPrintable(error));
		QVERIFY2(host.loadState(saved, &error), qPrintable(error));

		host.unload();
		QVERIFY(!host.isLoaded());
	}

	void presetFileRoundTrip()
	{
		Vst2PluginHost host;
		PluginLoadRequest request;
		request.path = m_pluginPath;
		request.sampleRate = 48000.0;
		request.maxBlockSize = 256;
		request.isInstrument = true;
		QString error;
		QVERIFY2(host.load(request, &error), qPrintable(error));

		auto* plugin = host.nativePlugin();
		QVERIFY(plugin != nullptr);

		QTemporaryDir directory;
		QVERIFY(directory.isValid());

		// A saved preset must be reported as saved and load again.
		const QString fxp = directory.filePath(QStringLiteral("roundtrip.fxp"));
		QVERIFY2(plugin->savePresetFile(fxp, &error), qPrintable(error));
		QVERIFY(QFileInfo::exists(fxp));
		error.clear();
		QVERIFY2(plugin->loadPresetFile(fxp, &error), qPrintable(error));
		QVERIFY(!QFileInfo::exists(fxp + QStringLiteral(".tmp")));

		// A file name containing both separators must not confuse the
		// program-name extraction in the plugin process.
		const QString mixed =
			directory.filePath(QStringLiteral("mixed\\name.fxp"));
		error.clear();
		QVERIFY2(plugin->savePresetFile(mixed, &error), qPrintable(error));
		QVERIFY(QFileInfo::exists(mixed));
		QVERIFY(!QFileInfo::exists(mixed + QStringLiteral(".tmp")));
		error.clear();
		QVERIFY2(plugin->loadPresetFile(mixed, &error), qPrintable(error));

		// Unwritable destinations fail with a reason and no temp file.
		error.clear();
		QVERIFY(!plugin->savePresetFile(
			QStringLiteral("/proc/lmms-nonexistent/test.fxp"), &error));
		QVERIFY(!error.isEmpty());

		// A preset for another plugin must fail with a reason instead of
		// being silently accepted.
		const QString foreign = directory.filePath(QStringLiteral("foreign.fxp"));
		{
			QFile file(foreign);
			QVERIFY(file.open(QIODevice::WriteOnly));
			QDataStream stream(&file);
			stream.setByteOrder(QDataStream::LittleEndian);
			stream << quint32(0x4B6E6343); // chunkMagic "CcnK"
			stream << quint32(0);
			stream << quint32(0x6B437846); // fxMagic "FxCk"
			stream << quint32(1);
			stream << quint32(0xDEADBEEF); // fxID of another plugin
			stream << quint32(0);
			stream << quint32(0);
			stream.writeRawData(QByteArray(28, '\0').constData(), 28);
			QCOMPARE(file.size(), qint64(56));
		}
		error.clear();
		QVERIFY(!plugin->loadPresetFile(foreign, &error));
		QVERIFY2(!error.isEmpty(), "a rejected preset must explain why");

		error.clear();
		QVERIFY(!plugin->loadPresetFile(
			directory.filePath(QStringLiteral("missing.fxp")), &error));
		QVERIFY(!error.isEmpty());

		host.unload();
	}

private:
	QString m_pluginPath;
	bool m_initialized = false;
};

QTEST_GUILESS_MAIN(Vst2PluginHostTest)

#include "Vst2PluginHostTest.moc"
