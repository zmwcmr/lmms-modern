/*
 * Vst3ProjectTest.cpp - VST3 project save/load round-trip test
 *
 * Copyright (c) 2026 LMMS developers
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

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <utility>

#include <QtTest>

#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>

#include "Engine.h"
#include "HostedInstrument.h"
#include "Instrument.h"
#include "PluginProcessSupervisor.h"
#include "InstrumentTrack.h"
#include "Song.h"
#include "Track.h"
#include "TrackContainerView.h"

namespace
{

constexpr float kTestGain = 0.8f;

QDomElement makeInstrumentTrackElement(QDomDocument& document)
{
	QDomElement track = document.createElement(QStringLiteral("track"));
	track.setAttribute(QStringLiteral("type"),
		static_cast<int>(lmms::Track::Type::Instrument));

	QDomElement instrument = document.createElement(QStringLiteral("instrument"));
	instrument.setAttribute(QStringLiteral("name"),
		QStringLiteral("vst3instrument"));

	QDomElement plugin = document.createElement(QStringLiteral("vst3instrument"));
	plugin.setAttribute(QStringLiteral("file"),
		QStringLiteral(VST3_FAKE_BUNDLE));
	plugin.setAttribute(QStringLiteral("class"),
		QStringLiteral(VST3_FAKE_CLASS));

	QDomElement key = document.createElement(QStringLiteral("key"));
	for (const auto& [name, value] : std::initializer_list<std::pair<const char*, const char*>>{
			{"file", VST3_FAKE_BUNDLE},
			{"class", VST3_FAKE_CLASS}})
	{
		QDomElement attribute = document.createElement(QStringLiteral("attribute"));
		attribute.setAttribute(QStringLiteral("name"), QString::fromLatin1(name));
		attribute.setAttribute(QStringLiteral("value"), QString::fromUtf8(value));
		key.appendChild(attribute);
	}
	plugin.appendChild(key);

	instrument.appendChild(plugin);
	track.appendChild(instrument);
	return track;
}

QDomElement saveInstrumentTrack(lmms::InstrumentTrack* track,
	QDomDocument& document)
{
	document = QDomDocument();
	QDomElement element = document.createElement(QStringLiteral("track"));
	document.appendChild(element);
	track->saveTrackSpecificSettings(document, element, false);
	return element;
}

QDomElement savedVst3Element(const QDomElement& track)
{
	return track.firstChildElement(QStringLiteral("instrument"))
		.firstChildElement(QStringLiteral("vst3instrument"));
}

bool readStateGain(const QDomElement& track, float& gain)
{
	const QDomElement plugin = savedVst3Element(track);
	if (plugin.isNull()
		|| !plugin.hasAttribute(QStringLiteral("componentstate")))
	{
		return false;
	}
	const QByteArray state = QByteArray::fromBase64(
		plugin.attribute(QStringLiteral("componentstate")).toLatin1());
	if (state.size() != static_cast<int>(sizeof(gain)))
	{
		return false;
	}
	std::memcpy(&gain, state.constData(), sizeof(gain));
	return true;
}

QString encodeGain(float gain)
{
	const QByteArray state(reinterpret_cast<const char*>(&gain), sizeof(gain));
	return QString::fromLatin1(state.toBase64());
}

} // namespace

class Vst3ProjectTest : public QObject
{
	Q_OBJECT
private slots:
	void initTestCase()
	{
		// Only expose the VST3 plugin and its base library to the plugin
		// loader; scanning the full build directory would load unrelated
		// plugins and slow the test down.
		static QTemporaryDir pluginDirectory;
		QVERIFY(pluginDirectory.isValid());
		const QDir source(VST3_PLUGIN_DIR);
		for (const auto& name : {
			QStringLiteral("libvst3instrument.so"),
			QStringLiteral("libvst3base.so")})
		{
			QVERIFY2(QFile::link(source.filePath(name),
				pluginDirectory.filePath(name)), qPrintable(name));
		}
		qputenv("LMMS_PLUGIN_DIR", pluginDirectory.path().toLocal8Bit());
		// Keep the test in-process and independent of the helper executable.
		qputenv("LMMS_VST3_REMOTE_DSP", "0");
		lmms::Engine::init(true);
	}

	void cleanupTestCase()
	{
		if (lmms::Engine::getSong() != nullptr)
		{
			lmms::Engine::getSong()->clearProject();
		}
		lmms::Engine::destroy();
	}

	void componentStateSurvivesProjectRoundTrip()
	{
		using namespace lmms;

		Song* const song = Engine::getSong();
		QVERIFY(song != nullptr);
		song->clearProject();

		auto* const track = new InstrumentTrack(song);

		QDomDocument document;
		const QDomElement trackElement = makeInstrumentTrackElement(document);
		track->loadTrackSpecificSettings(trackElement);

		QVERIFY(track->instrument() != nullptr);
		QCOMPARE(track->instrument()->nodeName(), QStringLiteral("vst3instrument"));

		// Replace the fake plugin state with a known gain and load it through
		// the same path used when opening an LMMS project.
		QDomDocument savedDocument;
		QDomElement savedTrack = saveInstrumentTrack(track, savedDocument);
		QDomElement savedPlugin = savedVst3Element(savedTrack);
		QVERIFY(!savedPlugin.isNull());
		QVERIFY(savedPlugin.hasAttribute(QStringLiteral("componentstate")));
		QVERIFY(savedPlugin.hasAttribute(QStringLiteral("controllerstate")));

		savedPlugin.setAttribute(QStringLiteral("componentstate"),
			encodeGain(kTestGain));
		savedPlugin.setAttribute(QStringLiteral("controllerstate"),
			encodeGain(kTestGain));

		track->loadTrackSpecificSettings(savedTrack);
		QCOMPARE(track->instrument()->nodeName(), QStringLiteral("vst3instrument"));

		QDomDocument resavedDocument;
		const QDomElement resavedTrack = saveInstrumentTrack(track, resavedDocument);
		float restoredGain = 0.0f;
		QVERIFY(readStateGain(resavedTrack, restoredGain));
		QVERIFY(std::abs(restoredGain - kTestGain) < 0.001f);

		// Now save and load a complete project and check the state again.
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const QString projectFile = directory.filePath(QStringLiteral("vst3-state.mmp"));
		QVERIFY(song->saveProjectFile(projectFile));
		QVERIFY(QFile::exists(projectFile));

		song->loadProject(projectFile);

		InstrumentTrack* loadedTrack = nullptr;
		for (Track* const candidate : song->tracks())
		{
			auto* const instrumentTrack = dynamic_cast<InstrumentTrack*>(candidate);
			if (instrumentTrack != nullptr && instrumentTrack->instrument() != nullptr
				&& instrumentTrack->instrument()->nodeName()
					== QStringLiteral("vst3instrument"))
			{
				loadedTrack = instrumentTrack;
				break;
			}
		}
		QVERIFY(loadedTrack != nullptr);

		QDomDocument loadedDocument;
		const QDomElement loadedTrackElement = saveInstrumentTrack(
			loadedTrack, loadedDocument);
		QVERIFY(readStateGain(loadedTrackElement, restoredGain));
		QVERIFY(std::abs(restoredGain - kTestGain) < 0.001f);
	}

	void customPresetStateSurvivesProjectRoundTrip()
	{
		using namespace lmms;

		Song* const song = Engine::getSong();
		QVERIFY(song != nullptr);
		song->clearProject();

		auto* const track = new InstrumentTrack(song);
		QDomDocument document;
		const QDomElement trackElement = makeInstrumentTrackElement(document);
		track->loadTrackSpecificSettings(trackElement);

		auto* const instrument =
			dynamic_cast<HostedInstrument*>(track->instrument());
		QVERIFY(instrument != nullptr);

		// A preset file (or an imported state) does not match the program
		// list; the marker must survive saving and reopening the project.
		instrument->setCustomPresetState(true);
		QDomDocument savedDocument;
		const QDomElement savedTrack = saveInstrumentTrack(track, savedDocument);
		QDomElement savedPlugin = savedVst3Element(savedTrack);
		QCOMPARE(savedPlugin.attribute(QStringLiteral("custompreset")),
			QStringLiteral("1"));

		// The custom marker wins even when a stale program index was saved.
		savedPlugin.setAttribute(QStringLiteral("program"),
			QStringLiteral("0"));
		track->loadTrackSpecificSettings(savedTrack);
		auto* const reloaded =
			dynamic_cast<HostedInstrument*>(track->instrument());
		QVERIFY(reloaded != nullptr);
		QVERIFY(reloaded->hasCustomPresetState());

		// Without the marker the saved state belongs to the listed program.
		savedPlugin.removeAttribute(QStringLiteral("custompreset"));
		track->loadTrackSpecificSettings(savedTrack);
		auto* const programState =
			dynamic_cast<HostedInstrument*>(track->instrument());
		QVERIFY(programState != nullptr);
		QVERIFY(!programState->hasCustomPresetState());
	}

	void newTrackKeepsRemoteStateAccessAfterLoading()
	{
		using namespace lmms;

		const QByteArray host = QDir(QStringLiteral(VST3_PLUGIN_DIR))
			.filePath(QStringLiteral("lmms-vst3-host")).toLocal8Bit();
		qputenv("LMMS_VST3_HOST", host);
		qputenv("LMMS_VST3_REMOTE_DSP", "1");
		qputenv("LMMS_VST3_REMOTE_RESTART", "0");
		const auto restoreMode = qScopeGuard([] {
			qputenv("LMMS_VST3_REMOTE_DSP", "0");
			qunsetenv("LMMS_VST3_HOST");
			qunsetenv("LMMS_VST3_REMOTE_RESTART");
		});

		auto* const song = Engine::getSong();
		song->clearProject();
		const auto clearProject = qScopeGuard([song] { song->clearProject(); });
		auto* const track = new InstrumentTrack(song);

		QDomDocument document;
		const auto element = makeInstrumentTrackElement(document);
		const Plugin::Descriptor::SubPluginFeatures::Key key(
			savedVst3Element(element).firstChildElement(QStringLiteral("key")));
		InstrumentLoaderThread loader(nullptr, track, QStringLiteral("vst3instrument"), key);
		loader.start();
		QVERIFY(loader.wait(30000));

		auto* const instrument = track->instrument();
		QVERIFY(instrument != nullptr);
		auto* const supervisor =
			instrument->findChild<PluginProcessSupervisor*>();
		QVERIFY(supervisor != nullptr);
		QVERIFY(supervisor->process() != nullptr);
		QCOMPARE(supervisor->process()->thread(), QThread::currentThread());

		auto plugin = savedVst3Element(element);
		plugin.setAttribute(QStringLiteral("componentstate"), encodeGain(kTestGain));
		plugin.setAttribute(QStringLiteral("controllerstate"), encodeGain(kTestGain));
		instrument->restoreState(plugin);

		QDomDocument savedDocument;
		const auto savedTrack = saveInstrumentTrack(track, savedDocument);
		float gain = 0.0f;
		QVERIFY(readStateGain(savedTrack, gain));
		QVERIFY(std::abs(gain - kTestGain) < 0.001f);
	}

	void missingHostDoesNotFallBackToInProcess()
	{
		using namespace lmms;

		const bool modeWasSet =
			qEnvironmentVariableIsSet("LMMS_PLUGIN_HOST_MODE");
		const QByteArray oldMode = qgetenv("LMMS_PLUGIN_HOST_MODE");
		const bool hostWasSet = qEnvironmentVariableIsSet("LMMS_VST3_HOST");
		const QByteArray oldHost = qgetenv("LMMS_VST3_HOST");
		const auto restore = qScopeGuard([&] {
			if (modeWasSet) { qputenv("LMMS_PLUGIN_HOST_MODE", oldMode); }
			else { qunsetenv("LMMS_PLUGIN_HOST_MODE"); }
			if (hostWasSet) { qputenv("LMMS_VST3_HOST", oldHost); }
			else { qunsetenv("LMMS_VST3_HOST"); }
		});

		// Isolation is selected explicitly but its helper path is invalid.
		// The plugin must fail to load instead of silently using Vst3Host.
		qputenv("LMMS_PLUGIN_HOST_MODE", "isolated");
		qputenv("LMMS_VST3_HOST", "/nonexistent/lmms-vst3-host");
		Song* const song = Engine::getSong();
		QVERIFY(song != nullptr);
		song->clearProject();

		auto* const track = new InstrumentTrack(song);
		QDomDocument document;
		const QDomElement trackElement = makeInstrumentTrackElement(document);
		track->loadTrackSpecificSettings(trackElement);

		auto* const instrument =
			dynamic_cast<HostedInstrument*>(track->instrument());
		QVERIFY(instrument != nullptr);
		QVERIFY(instrument->host() != nullptr);
		QVERIFY(!instrument->host()->isLoaded());
		QCOMPARE(instrument->host()->format(), PluginFormat::Vst3);
		song->clearProject();
	}
};

QTEST_MAIN(Vst3ProjectTest)
#include "Vst3ProjectTest.moc"
