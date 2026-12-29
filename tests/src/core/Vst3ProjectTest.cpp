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

#include "EffectChain.h"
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

QDomElement docKey(QDomDocument& document, const QString& bundle,
	const QString& classId = QStringLiteral(VST3_FAKE_CLASS))
{
	QDomElement key = document.createElement(QStringLiteral("key"));
	QDomElement fileAttribute = document.createElement(QStringLiteral("attribute"));
	fileAttribute.setAttribute(QStringLiteral("name"), QStringLiteral("file"));
	fileAttribute.setAttribute(QStringLiteral("value"), bundle);
	key.appendChild(fileAttribute);
	QDomElement classAttribute = document.createElement(QStringLiteral("attribute"));
	classAttribute.setAttribute(QStringLiteral("name"), QStringLiteral("class"));
	classAttribute.setAttribute(QStringLiteral("value"), classId);
	key.appendChild(classAttribute);
	return key;
}

QDomElement makeInstrumentTrackElement(QDomDocument& document,
	const QString& bundle = QStringLiteral(VST3_FAKE_BUNDLE),
	float gain = -1.0f)
{
	QDomElement track = document.createElement(QStringLiteral("track"));
	track.setAttribute(QStringLiteral("type"),
		static_cast<int>(lmms::Track::Type::Instrument));

	QDomElement instrument = document.createElement(QStringLiteral("instrument"));
	instrument.setAttribute(QStringLiteral("name"),
		QStringLiteral("vst3instrument"));

	QDomElement plugin = document.createElement(QStringLiteral("vst3instrument"));
	plugin.setAttribute(QStringLiteral("file"), bundle);
	plugin.setAttribute(QStringLiteral("class"),
		QStringLiteral(VST3_FAKE_CLASS));
	if (gain >= 0.0f)
	{
		const QByteArray state(reinterpret_cast<const char*>(&gain), sizeof(gain));
		const QString encoded = QString::fromLatin1(state.toBase64());
		plugin.setAttribute(QStringLiteral("componentstate"), encoded);
		plugin.setAttribute(QStringLiteral("controllerstate"), encoded);
	}

	QDomElement key = docKey(document, bundle);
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

bool readPluginGain(const QDomElement& plugin, float& gain)
{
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

bool readStateGain(const QDomElement& track, float& gain)
{
	QDomElement plugin = savedVst3Element(track);
	if (plugin.isNull())
	{
		plugin = track.elementsByTagName(QStringLiteral("vst3instrument"))
			.at(0).toElement();
	}
	return readPluginGain(plugin, gain);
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
			QStringLiteral("libvst3effect.so"),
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

	void missingPluginStateSurvivesReinstall()
	{
		using namespace lmms;
		Song* const song = Engine::getSong();
		QVERIFY(song != nullptr);
		song->clearProject();

		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const QString pluginPath = directory.filePath(QStringLiteral("reinstalled.vst3"));
		QDomDocument document;
		const QDomElement trackElement =
			makeInstrumentTrackElement(document, pluginPath, kTestGain);
		auto* const track = new InstrumentTrack(song);
		track->loadTrackSpecificSettings(trackElement);
		QVERIFY(track->instrument() != nullptr);
		QCOMPARE(track->instrument()->nodeName(), QStringLiteral("vst3instrument"));
		QVERIFY(!track->instrument()->isPluginLoaded());

		const QString savedPath = directory.filePath(QStringLiteral("missing.mmp"));
		QVERIFY(song->saveProjectFile(savedPath));
		QFile savedFile(savedPath);
		QVERIFY(savedFile.open(QIODevice::ReadOnly));
		QDomDocument savedDocument;
		QVERIFY(savedDocument.setContent(&savedFile));
		const QDomElement savedRoot = savedDocument.documentElement();
		float savedGain = 0.0f;
		QVERIFY2(readStateGain(savedRoot, savedGain),
			"VST3 state was dropped when the plugin bundle was missing");
		QVERIFY(std::abs(savedGain - kTestGain) < 0.001f);

		// Reinstall the plugin at the same path and reopen the saved copy.
		QVERIFY(QFile::link(QStringLiteral(VST3_FAKE_BUNDLE), pluginPath));
		song->clearProject();
		song->loadProject(savedPath);
		InstrumentTrack* loadedTrack = nullptr;
		for (Track* const candidate : song->tracks())
		{
			if (auto* const instrumentTrack =
				dynamic_cast<InstrumentTrack*>(candidate))
			{
				loadedTrack = instrumentTrack;
				break;
			}
		}
		QVERIFY(loadedTrack != nullptr);
		QVERIFY(loadedTrack->instrument() != nullptr);
		QCOMPARE(loadedTrack->instrument()->nodeName(),
			QStringLiteral("vst3instrument"));
		QVERIFY(loadedTrack->instrument()->isPluginLoaded());

		QDomDocument resavedDocument;
		const QDomElement resavedTrack =
			saveInstrumentTrack(loadedTrack, resavedDocument);
		float restoredGain = 0.0f;
		QVERIFY(readStateGain(resavedTrack, restoredGain));
		QVERIFY(std::abs(restoredGain - savedGain) < 0.001f);
		song->clearProject();
	}

	void failedStateSavePreservesProject()
	{
		using namespace lmms;
		Song* const song = Engine::getSong();
		QVERIFY(song != nullptr);
		song->clearProject();

		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		auto* const track = new InstrumentTrack(song);
		QDomDocument document;
		track->loadTrackSpecificSettings(makeInstrumentTrackElement(document));
		QVERIFY(track->instrument() != nullptr);
		QVERIFY(track->instrument()->isPluginLoaded());

		const QString target = directory.filePath(QStringLiteral("target.mmp"));
		QVERIFY(song->saveProjectFile(target));
		QFile before(target);
		QVERIFY(before.open(QIODevice::ReadOnly));
		const QByteArray original = before.readAll();
		before.close();
		QVERIFY(!original.isEmpty());

		const bool wasSet = qEnvironmentVariableIsSet("LMMS_FAKE_VST3_FAIL_STATE");
		const QByteArray oldValue = qgetenv("LMMS_FAKE_VST3_FAIL_STATE");
		const auto restore = qScopeGuard([&] {
			if (wasSet) { qputenv("LMMS_FAKE_VST3_FAIL_STATE", oldValue); }
			else { qunsetenv("LMMS_FAKE_VST3_FAIL_STATE"); }
		});
		qputenv("LMMS_FAKE_VST3_FAIL_STATE", "1");
		QVERIFY(!song->saveProjectFile(target));
		QVERIFY(song->pluginSaveFailed());
		QFile after(target);
		QVERIFY(after.open(QIODevice::ReadOnly));
		QCOMPARE(after.readAll(), original);
		song->clearProject();
	}

	void missingEffectStateSurvivesReinstall()
	{
		using namespace lmms;
		Song* const song = Engine::getSong();
		QVERIFY(song != nullptr);
		song->clearProject();
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const QString pluginPath = directory.filePath(QStringLiteral("reinstalled-fx.vst3"));

		QDomDocument effectDoc;
		QDomElement chain = effectDoc.createElement(QStringLiteral("fxchain"));
		chain.setAttribute(QStringLiteral("numofeffects"), QStringLiteral("1"));
		effectDoc.appendChild(chain);
		QDomElement effect = effectDoc.createElement(QStringLiteral("effect"));
		effect.setAttribute(QStringLiteral("name"), QStringLiteral("vst3effect"));
		effect.setAttribute(QStringLiteral("file"), pluginPath);
		effect.setAttribute(QStringLiteral("class"),
			QStringLiteral(VST3_FAKE_EFFECT_CLASS));
		effect.setAttribute(QStringLiteral("componentstate"), encodeGain(kTestGain));
		effect.setAttribute(QStringLiteral("controllerstate"), encodeGain(kTestGain));
		effect.appendChild(docKey(effectDoc, pluginPath,
			QStringLiteral(VST3_FAKE_EFFECT_CLASS)));
		chain.appendChild(effect);

		EffectChain missingChain(nullptr);
		missingChain.loadSettings(chain);
		QDomDocument savedDoc;
		QDomElement savedChain = savedDoc.createElement(QStringLiteral("fxchain"));
		savedDoc.appendChild(savedChain);
		missingChain.saveSettings(savedDoc, savedChain);
		const QDomElement savedEffect =
			savedChain.firstChildElement(QStringLiteral("effect"));
		QVERIFY(!savedEffect.isNull());
		QCOMPARE(savedEffect.attribute(QStringLiteral("name")),
			QStringLiteral("vst3effect"));
		float savedGain = 0.0f;
		QVERIFY2(readPluginGain(savedEffect, savedGain),
			"VST3 effect state was dropped when the plugin bundle was missing");
		QVERIFY(std::abs(savedGain - kTestGain) < 0.001f);

		QVERIFY(QFile::link(QStringLiteral(VST3_FAKE_BUNDLE), pluginPath));
		EffectChain loadedChain(nullptr);
		loadedChain.loadSettings(savedChain);
		QDomDocument resavedDoc;
		QDomElement resavedChain = resavedDoc.createElement(QStringLiteral("fxchain"));
		resavedDoc.appendChild(resavedChain);
		loadedChain.saveSettings(resavedDoc, resavedChain);
		const QDomElement resavedEffect =
			resavedChain.firstChildElement(QStringLiteral("effect"));
		float restoredGain = 0.0f;
		QVERIFY(readPluginGain(resavedEffect, restoredGain));
		QVERIFY(std::abs(restoredGain - savedGain) < 0.001f);
		loadedChain.clear();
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
