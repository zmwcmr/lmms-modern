/*
 * SfizzPlayerTest.cpp - tests for the SFZ Player plugin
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

#include <QDataStream>
#include <QDir>
#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>

#include <type_traits>
#include <utility>

#include "AudioEngine.h"
#include "AutomatableModel.h"
#include "AutomationClip.h"
#include "AutomationTrack.h"
#include "Engine.h"
#include "Instrument.h"
#include "InstrumentTrack.h"
#include "MidiEvent.h"
#include "Piano.h"
#include "Plugin.h"
#include "PathUtil.h"
#include "PluginFactory.h"
#include "ProjectJournal.h"

#include "Sfizz.h"
#include "SfzCcDefaults.h"
#include "SfzUi.h"
#include "Song.h"
#include "TimePos.h"

using namespace lmms;

// The panel binds both knobs to models of the instrument. Knobs are
// FloatModel views, so a model of another type leaves them without a model and
// crashes as soon as the panel is painted.
static_assert(std::is_same_v<decltype(std::declval<SfizzInstrument&>().gainModel()),
		FloatModel&>);
static_assert(std::is_same_v<decltype(std::declval<SfizzInstrument&>().voicesModel()),
		FloatModel&>);

namespace
{

bool writeTextFile(const QString& path, const QByteArray& content)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) { return false; }
	return file.write(content) == content.size();
}

//! Write a minimal 16 bit mono WAV file which sfizz can load
bool writeTestSample(const QString& path)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly)) { return false; }

	constexpr int frameCount = 4410; // 0.1 s at 44.1 kHz
	constexpr int sampleRate = 44100;
	constexpr int dataSize = frameCount * 2;

	auto write32 = [&file](quint32 value) {
		char bytes[4] = {
			static_cast<char>(value & 0xff),
			static_cast<char>((value >> 8) & 0xff),
			static_cast<char>((value >> 16) & 0xff),
			static_cast<char>((value >> 24) & 0xff)
		};
		file.write(bytes, 4);
	};
	auto write16 = [&file](quint16 value) {
		char bytes[2] = {
			static_cast<char>(value & 0xff),
			static_cast<char>((value >> 8) & 0xff)
		};
		file.write(bytes, 2);
	};

	file.write("RIFF", 4);
	write32(36 + dataSize);
	file.write("WAVEfmt ", 8);
	write32(16);
	write16(1); // PCM
	write16(1); // mono
	write32(sampleRate);
	write32(sampleRate * 2);
	write16(2);
	write16(16);
	file.write("data", 4);
	write32(dataSize);
	for (int i = 0; i < frameCount; ++i)
	{
		write16(static_cast<quint16>(6000 * ((i / 20) % 2 ? 1 : -1)));
	}

	return file.error() == QFile::NoError;
}

} // namespace

class SfizzPlayerTest : public QObject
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

	//! Dragging an .sfz file relies on the plugin claiming the extension
	void pluginClaimsSfzExtension()
	{
		const auto infoAndKey = getPluginFactory()->pluginSupportingExtension("sfz");
		QVERIFY(!infoAndKey.isNull());
		QCOMPARE(infoAndKey.info.name(), QString("sfizzplayer"));
		QCOMPARE(infoAndKey.info.descriptor->type, Plugin::Type::Instrument);
	}

	//! MIDI input is latched for the audio thread instead of being dropped
	void handlesMidiPerformanceEvents()
	{
		InstrumentTrack track(Engine::getSong());
		Instrument* const sfizz = track.loadInstrument("sfizzplayer");
		QVERIFY(sfizz != nullptr);

		QVERIFY(sfizz->handleMidiEvent(
				MidiEvent(MidiControlChange, 0, 11, 42)));
		QVERIFY(sfizz->handleMidiEvent(
				MidiEvent(MidiPitchBend, 0, 9000, 0)));
		QVERIFY(sfizz->handleMidiEvent(
				MidiEvent(MidiChannelPressure, 0, 64, 0)));
		QVERIFY(sfizz->handleMidiEvent(
				MidiEvent(MidiProgramChange, 0, 3, 0)));
		QVERIFY(sfizz->handleMidiEvent(
				MidiEvent(MidiControlChange, 0,
						MidiControllerAllSoundOff, 0)));
		QVERIFY(sfizz->handleMidiEvent(
				MidiEvent(MidiControlChange, 0,
						MidiControllerAllNotesOff, 0)));

		// Notes stay with InstrumentTrack; unknown events are not consumed
		QVERIFY(!sfizz->handleMidiEvent(
				MidiEvent(MidiNoteOn, 0, 60, 100)));
		QVERIFY(!sfizz->handleMidiEvent(
				MidiEvent(MidiActiveSensing)));
	}

	//! Panel and MIDI CC state is saved with the project
	void savesControlState()
	{
		InstrumentTrack track(Engine::getSong());
		Instrument* const instrument = track.loadInstrument("sfizzplayer");
		QVERIFY(instrument != nullptr);

		QVERIFY(instrument->handleMidiEvent(
				MidiEvent(MidiControlChange, 0, 70, 99)));
		QVERIFY(instrument->handleMidiEvent(
				MidiEvent(MidiControlChange, 0, 11, 42)));

		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		track.saveTrackSpecificSettings(doc, trackElement, false);

		const QDomElement settings = trackElement
			.firstChildElement("instrument")
			.firstChildElement("sfizzplayer");
		QVERIFY(!settings.isNull());

		// every CC is an automatable model, stored as its own attribute
		QCOMPARE(settings.attribute("cc70").toInt(), 99);
		QCOMPARE(settings.attribute("cc11").toInt(), 42);
	}

	//! `key_label` names reach the piano views through the track's model
	void reportsKeyLabels()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString samplePath = dir.filePath("tone.wav");
		QVERIFY(writeTestSample(samplePath));

		const QString sfzPath = dir.filePath("kit.sfz");
		QVERIFY(writeTextFile(sfzPath,
				"<control>\n"
				"label_key36=Kick\n"
				"<master>\n"
				"sw_last=38\n"
				"sw_label=Snare\n"
				"<region> sample=tone.wav key=36\n"
				"<region> sample=tone.wav key=38\n"));

		InstrumentTrack track(Engine::getSong());

		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("sfz", sfzPath);
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		QTRY_COMPARE(track.pianoModel()->keyLabels().value(36), QString("Kick"));
		QTRY_COMPARE(track.pianoModel()->keyLabels().value(38), QString("Snare"));
	}

	//! The file's bend range is read so the track's wheel can be rescaled
	void readsBendRange()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString samplePath = dir.filePath("tone.wav");
		QVERIFY(writeTestSample(samplePath));

		// SFZ default is 200 cents in both directions
		const QString plainPath = dir.filePath("plain.sfz");
		QVERIFY(writeTextFile(plainPath,
				"<region> sample=tone.wav key=60\n"));
		const auto plain = SfzCcDefaults::readBendRange(plainPath);
		QCOMPARE(plain.upCents, 200);
		QCOMPARE(plain.downCents, 200);

		const QString bendyPath = dir.filePath("bendy.sfz");
		QVERIFY(writeTextFile(bendyPath,
				"<global>\n"
				"bend_up=1200\n"
				"bend_down=700\n"
				"<region> sample=tone.wav key=60\n"));
		const auto bendy = SfzCcDefaults::readBendRange(bendyPath);
		QCOMPARE(bendy.upCents, 1200);
		QCOMPARE(bendy.downCents, 700);

		// The instrument has to be bendable now, otherwise the track's pitch
		// knob and range spin box stay hidden
		InstrumentTrack track(Engine::getSong());
		Instrument* const sfizz = track.loadInstrument("sfizzplayer");
		QVERIFY(sfizz != nullptr);
		QVERIFY(sfizz->isBendable());
	}

	//! sfizz drops missing samples silently; the scanner reports them
	void reportsMissingSamples()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString samplePath = dir.filePath("tone.wav");
		QVERIFY(writeTestSample(samplePath));

		const QString sfzPath = dir.filePath("kit.sfz");
		QVERIFY(writeTextFile(sfzPath,
				"<control>\n"
				"default_path=Samples/\n"
				"<region> sample=tone.wav key=60\n"
				"<region> sample=gone.wav key=61\n"
				"<region> sample=*sine key=62\n"
				"<region> sample=/nonexistent/abs.wav key=63\n"));

		const auto scan = SfzCcDefaults::scanSamples(sfzPath);
		// the built in sample does not count, the other three references do
		QCOMPARE(scan.total, 3);
		QCOMPARE(scan.missing.size(), 3);
		QVERIFY(scan.missing.at(0).endsWith("Samples/tone.wav"));
		QVERIFY(scan.missing.at(1).endsWith("Samples/gone.wav"));
		// sfizz concatenates `default_path` even in front of absolute names
		QVERIFY(scan.missing.at(2).endsWith("Samples/nonexistent/abs.wav"));

		// Without a default path names resolve against the SFZ directory
		const QString plainPath = dir.filePath("plain.sfz");
		QVERIFY(writeTextFile(plainPath,
				"<region> sample=tone.wav key=60\n"
				"<region> sample=/nonexistent/abs2.wav key=61\n"));
		const auto plain = SfzCcDefaults::scanSamples(plainPath);
		QCOMPARE(plain.total, 2);
		QCOMPARE(plain.missing.size(), 1);
		QCOMPARE(plain.missing.at(0), QString("/nonexistent/abs2.wav"));
	}

	//! Keyswitches and the file default are read for the articulation menu
	void reportsKeyswitches()
	{
		QTemporaryDir dir;
		QVERIFY(writeTestSample(dir.filePath("tone.wav")));
		const QString path = dir.filePath("kit.sfz");
		QVERIFY(writeTextFile(path,
				"<global>\n"
				"sw_lokey=36\n"
				"sw_hikey=38\n"
				"sw_default=36\n"
				"sw_label=Twang\n"
				"<master>\n"
				"sw_last=37\n"
				"sw_label=Staccato\n"
				"<region> sample=tone.wav key=60\n"));

		const auto info = SfzCcDefaults::readInfo(path);
		QCOMPARE(info.defaultKeyswitch, 36);
		QCOMPARE(info.keyswitches.value(36), QString("Twang"));
		QCOMPARE(info.keyswitches.value(37), QString("Staccato"));
		QCOMPARE(info.keyswitches.value(38), QString("Twang"));
	}

	//! Every MIDI CC has a model, so the parameter knobs can be automated
	void exposesControlModels()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(writeTestSample(dir.filePath("tone.wav")));
		const QString sfzPath = dir.filePath("tone.sfz");
		QVERIFY(writeTextFile(sfzPath,
				"<control>\n"
				"set_cc27=31\n"
				"<region> sample=tone.wav key=60\n"));

		InstrumentTrack track(Engine::getSong());
		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("sfz", sfzPath);
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		Instrument* const sfizz = track.instrument();
		QVERIFY(sfizz != nullptr);
		auto* const model = sfizz->findChild<FloatModel*>("cc27");
		QVERIFY(model != nullptr);

		// the file's `set_cc` default reaches the model
		QTRY_COMPARE(qRound(model->value()), 31);

		// a MIDI CC change updates the model, which is what automation sees
		QVERIFY(sfizz->handleMidiEvent(
				MidiEvent(MidiControlChange, 0, 27, 99)));
		QCOMPARE(qRound(model->value()), 99);

		// and the value is stored with the project
		QDomElement saved = doc.createElement("track");
		track.saveTrackSpecificSettings(doc, saved, false);
		const QDomElement savedSettings = saved
			.firstChildElement("instrument")
			.firstChildElement("sfizzplayer");
		QCOMPARE(savedSettings.attribute("cc27"), QString("99"));
	}

	//! Song automation drives the CC models of the instrument
	void songAutomationDrivesControlModels()
	{
		Song* const song = Engine::getSong();
		AudioEngine* const audioEngine = Engine::audioEngine();
		QVERIFY(song != nullptr);
		QVERIFY(audioEngine != nullptr);

		// Drive the buffers by hand so the device thread does not race us
		AudioDevice* const device = audioEngine->audioDev();
		QVERIFY(device != nullptr);
		device->stopProcessing();

		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(writeTestSample(dir.filePath("tone.wav")));
		const QString sfzPath = dir.filePath("tone.sfz");
		QVERIFY(writeTextFile(sfzPath,
				"<control>\n"
				"set_cc7=0\n"
				"<region> sample=tone.wav key=60\n"));

		auto* track = dynamic_cast<InstrumentTrack*>(
				Track::create(Track::Type::Instrument, song));
		QVERIFY(track != nullptr);
		Instrument* const sfizz = track->loadInstrument("sfizzplayer");
		QVERIFY(sfizz != nullptr);
		sfizz->loadFile(sfzPath);

		auto* const model = sfizz->findChild<FloatModel*>("cc7");
		QVERIFY(model != nullptr);
		QCOMPARE(qRound(model->value()), 0);

		audioEngine->requestChangeInModel();
		{
			AutomationTrack automation(song);
			AutomationClip clip(&automation);
			clip.putValue(TimePos(0), 20.0f, false);
			clip.putValue(TimePos(4, 0), 100.0f, false);
			clip.movePosition(TimePos(0));
			clip.addObject(model);

			song->playSong();
			song->processNextBuffer();

			// The song wrote the first automation value into the model, which
			// the instrument queues for the engine
			QCOMPARE(qRound(model->value()), 20);
			QVERIFY(model->isAutomated());
		}
		song->stop();
		audioEngine->doneChangeInModel();

		// The automated value is the one saved with the project
		QDomDocument doc;
		QDomElement saved = doc.createElement("track");
		track->saveTrackSpecificSettings(doc, saved, false);
		const QDomElement savedSettings = saved
			.firstChildElement("instrument")
			.firstChildElement("sfizzplayer");
		QCOMPARE(savedSettings.attribute("cc7").toInt(), 20);

		device->startProcessing();
	}

	//! Automated CC models keep their id, so clips find them after loading
	void restoresAutomatedControlIds()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(writeTestSample(dir.filePath("tone.wav")));
		const QString sfzPath = dir.filePath("tone.sfz");
		QVERIFY(writeTextFile(sfzPath,
				"<region> sample=tone.wav key=60\n"));

		const auto id = ProjectJournal::idToSave(
				Engine::projectJournal()->generateId());

		InstrumentTrack track(Engine::getSong());
		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("sfz", sfzPath);
		// an automated model is an element with an id, not an attribute
		QDomElement cc = doc.createElement("cc7");
		cc.setAttribute("id", static_cast<int>(id));
		cc.setAttribute("value", 42);
		settings.appendChild(cc);
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		auto* const model = track.instrument()->findChild<FloatModel*>("cc7");
		QVERIFY(model != nullptr);
		QCOMPARE(qRound(model->value()), 42);
		QCOMPARE(static_cast<qint64>(model->id()), static_cast<qint64>(id));
	}

	//! A CC stored in the project wins over the file's default
	void keepsControlModelValues()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(writeTestSample(dir.filePath("tone.wav")));
		const QString sfzPath = dir.filePath("tone.sfz");
		QVERIFY(writeTextFile(sfzPath,
				"<control>\n"
				"set_cc27=31\n"
				"<region> sample=tone.wav key=60\n"));

		InstrumentTrack track(Engine::getSong());
		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("sfz", sfzPath);
		settings.setAttribute("cc27", 70);
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		auto* const model = track.instrument()->findChild<FloatModel*>("cc27");
		QVERIFY(model != nullptr);
		QCOMPARE(qRound(model->value()), 70);
		// the file default must not overwrite the project value after loading
		QTest::qWait(200);
		QCOMPARE(qRound(model->value()), 70);

		QDomElement saved = doc.createElement("track");
		track.saveTrackSpecificSettings(doc, saved, false);
		const QDomElement savedSettings = saved
			.firstChildElement("instrument")
			.firstChildElement("sfizzplayer");
		QCOMPARE(savedSettings.attribute("cc27"), QString("70"));
	}

	//! The selected articulation is stored with the project
	void keepsArticulation()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString sfzPath = dir.filePath("tone.sfz");
		QVERIFY(writeTextFile(sfzPath, "<region> sample=gone.wav key=60\n"));

		InstrumentTrack track(Engine::getSong());
		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("sfz", sfzPath);
		settings.setAttribute("keyswitch", 38);
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		QDomElement saved = doc.createElement("track");
		track.saveTrackSpecificSettings(doc, saved, false);
		const QDomElement savedSettings = saved
			.firstChildElement("instrument")
			.firstChildElement("sfizzplayer");
		QVERIFY(!savedSettings.isNull());
		QCOMPARE(savedSettings.attribute("keyswitch"), QString("38"));
	}

	//! Missing includes are reported, and still counted when readable
	void reportsMissingIncludes()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(writeTestSample(dir.filePath("tone.wav")));

		const QString topPath = dir.filePath("top.sfz");
		QVERIFY(writeTextFile(topPath,
				"<control>\n"
				"#include \"ok.sfz\"\n"
				"#include \"missing.sfz\"\n"
				"<region> sample=tone.wav key=60\n"));
		QVERIFY(writeTextFile(dir.filePath("ok.sfz"),
				"<region> sample=tone.wav key=61\n"));

		const auto info = SfzCcDefaults::readInfo(topPath, true);
		QCOMPARE(info.includeCount, 2);
		QCOMPARE(info.missingIncludes.size(), 1);
		QVERIFY(info.missingIncludes.at(0).endsWith("missing.sfz"));
		// the readable include contributes its region, the sample is shared
		QCOMPARE(info.samples.total, 1);
		QCOMPARE(info.samples.missing.size(), 0);
	}

	//! Samples which moved are found by name, preferring the closest tail
	void locatesMovedSamples()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(writeTestSample(dir.filePath("tone.wav")));

		QDir root(dir.filePath("library"));
		QVERIFY(root.mkpath("a"));
		QVERIFY(root.mkpath("deep/stems"));
		QVERIFY(QFile::copy(dir.filePath("tone.wav"),
				root.filePath("a/tone.wav")));
		QVERIFY(QFile::copy(dir.filePath("tone.wav"),
				root.filePath("deep/stems/tone.wav")));

		const auto index = SfzCcDefaults::indexSampleFiles(dir.filePath("library"));
		QVERIFY(index.contains("tone.wav"));

		const QString missing = dir.filePath("old/deep/stems/tone.wav");
		const QString gone = dir.filePath("old/deep/stems/gone.wav");
		const auto matches = SfzCcDefaults::locateSamples({missing, gone}, index);

		// the candidate sharing the longest tail wins
		QCOMPARE(matches.value(missing), root.filePath("deep/stems/tone.wav"));
		QVERIFY(!matches.contains(gone));
	}

	//! Loading a relocated library inlines includes and fixes sample paths
	void remapsSpacedSamplePaths()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath("spaces.sfz");
		QVERIFY(writeTextFile(path,
				"<region> sample=Old Library/kick 1.wav key=60\n"
				"<region> sample=\"Old Library/snare 2.wav\" key=61\n"));
		const QString kick = dir.filePath("Old Library/kick 1.wav");
		const QString snare = dir.filePath("Old Library/snare 2.wav");
		QCOMPARE(SfzCcDefaults::scanSamples(path).missing, (QStringList{kick, snare}));
		const QString a = dir.filePath("Program Files/kick 1.wav");
		const QString b = dir.filePath("Program Files/snare 2.wav");
		bool ok = false;
		const auto text = SfzCcDefaults::flattenForRemap(path, {}, {{kick, a}, {snare, b}}, &ok);
		QVERIFY(ok);
		QVERIFY(text.contains("sample=" + a + " key=60"));
		QVERIFY(text.contains("sample=" + b + " key=61"));
	}

	void flattensIncludesForRelocatedSamples()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(QDir(dir.path()).mkpath("sub"));
		QVERIFY(QDir(dir.path()).mkpath("found"));

		const QString topPath = dir.filePath("top.sfz");
		QVERIFY(writeTextFile(topPath,
				"<control>\n"
				"default_path=Samples/\n"
				"#include \"sub/inner.sfz\"\n"
				"<region> sample=a.wav key=60\n"));
		QVERIFY(writeTextFile(dir.filePath("sub/inner.sfz"),
				"<region> sample=b.wav key=61\n"));

		const QString foundA = dir.filePath("found/a.wav");
		const QString foundB = dir.filePath("found/b.wav");
		QHash<QString, QString> remap{
			{ dir.filePath("Samples/a.wav"), foundA },
			{ dir.filePath("Samples/b.wav"), foundB }
		};

		bool ok = false;
		const QString text = SfzCcDefaults::flattenForRemap(topPath, {}, remap, &ok);
		QVERIFY(ok);
		QVERIFY(text.contains("sample=" + foundA));
		QVERIFY(text.contains("sample=" + foundB));
		// the include is inlined and relative paths became absolute
		QVERIFY(!text.contains("#include"));
		QVERIFY(!text.contains("default_path"));

		// A broken include must make the caller fall back to a normal load
		QVERIFY(writeTextFile(dir.filePath("broken.sfz"),
				"#include \"does-not-exist.sfz\"\n"
				"<region> sample=a.wav key=60\n"));
		ok = true;
		QVERIFY(SfzCcDefaults::flattenForRemap(dir.filePath("broken.sfz"),
				{}, {}, &ok).isEmpty());
		QVERIFY(!ok);
	}

	//! The sample folder is stored with the project
	void keepsSampleFolder()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString sfzPath = dir.filePath("tone.sfz");
		QVERIFY(writeTextFile(sfzPath, "<region> sample=gone.wav key=60\n"));

		InstrumentTrack track(Engine::getSong());
		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("sfz", sfzPath);
		settings.setAttribute("samplesroot", dir.path());
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		QDomElement saved = doc.createElement("track");
		track.saveTrackSpecificSettings(doc, saved, false);
		const QDomElement savedSettings = saved
			.firstChildElement("instrument")
			.firstChildElement("sfizzplayer");
		QVERIFY(!savedSettings.isNull());
		QCOMPARE(PathUtil::toAbsolute(savedSettings.attribute("samplesroot")),
				dir.path());
	}

	//! Engine tuning round-trips through the project
	void keepsPerformanceSettings()
	{
		InstrumentTrack track(Engine::getSong());

		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("preloadkb", "128");
		settings.setAttribute("quality", "7");
		settings.setAttribute("oscquality", "4");
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		QDomDocument savedDoc;
		QDomElement savedTrack = savedDoc.createElement("track");
		track.saveTrackSpecificSettings(savedDoc, savedTrack, false);

		const QDomElement saved = savedTrack.firstChildElement("instrument")
			.firstChildElement("sfizzplayer");
		QCOMPARE(saved.attribute("preloadkb").toInt(), 128);
		QCOMPARE(saved.attribute("quality").toInt(), 7);
		QCOMPARE(saved.attribute("oscquality").toInt(), 4);
	}

	//! Loading a project must instantiate the plugin and apply its settings
	void loadsSettingsAndKeepsThemOnSave()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());

		const QString samplePath = dir.filePath("tone.wav");
		QVERIFY(writeTestSample(samplePath));

		const QString sfzPath = dir.filePath("test.sfz");
		QFile sfz(sfzPath);
		QVERIFY(sfz.open(QIODevice::WriteOnly | QIODevice::Text));
		sfz.write("<region>\nsample=tone.wav\nlokey=0\nhikey=127\n");
		sfz.close();

		InstrumentTrack track(Engine::getSong());

		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		trackElement.setAttribute("type", "instrument");

		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");

		QDomElement settings = doc.createElement("sfizzplayer");
		settings.setAttribute("sfz", sfzPath);
		settings.setAttribute("gain", "-6");
		settings.setAttribute("voices", "32");
		instrumentElement.appendChild(settings);

		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		Instrument* const instrument = track.instrument();
		QVERIFY(instrument != nullptr);
		QCOMPARE(instrument->nodeName(), QString("sfizzplayer"));
		QVERIFY(instrument->descriptor()->supportsFileType("sfz"));

		// The saved track has to round-trip the file and the two models
		QDomDocument savedDoc;
		QDomElement savedTrack = savedDoc.createElement("track");
		track.saveTrackSpecificSettings(savedDoc, savedTrack, false);

		const QDomElement savedInstrument = savedTrack.firstChildElement("instrument");
		QCOMPARE(savedInstrument.attribute("name"), QString("sfizzplayer"));

		const QDomElement savedSettings = savedInstrument.firstChildElement("sfizzplayer");
		QVERIFY(!savedSettings.isNull());
		QCOMPARE(savedSettings.attribute("sfz"), QFileInfo(sfzPath).absoluteFilePath());
		QCOMPARE(savedSettings.attribute("gain").toFloat(), -6.f);
		QCOMPARE(savedSettings.attribute("voices").toFloat(), 32.f);
	}

	//! The ARIA view positions its controls from `set_ccNN` defaults, which may
	//! be built from `#define` macros and `#include`d files.
	void readsControlDefaultsThroughDefineAndInclude()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(QDir(dir.path()).mkpath("sub"));

		QVERIFY(writeTextFile(dir.filePath("sub/extra.sfz"),
				"#define $DYN 21\nset_cc$DYN=0\n"));
		QVERIFY(writeTextFile(dir.filePath("main.sfz"),
				"// a comment with set_cc99=1\n"
				"#define $VOL 70\n"
				"#define $TUNE 20\n"
				"<control>\n"
				"label_cc$VOL=Vol\n"
				"set_cc$VOL=127\n"
				"set_cc$TUNE=63\n"
				"#include \"sub/extra.sfz\"\n"));

		const auto values = SfzCcDefaults::read(dir.filePath("main.sfz"));
		QCOMPARE(values.value(70, -1), 127);
		QCOMPARE(values.value(20, -1), 63);
		QCOMPARE(values.value(21, -1), 0);
		QCOMPARE(values.contains(99), false);
	}

	//! The view XML next to the SFZ file is picked up and parsed
	void findsAndParsesSforzandoView()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());

		QVERIFY(writeTextFile(dir.filePath("inst.sfz"),
				"<region> sample=tone.wav lokey=0 hikey=127\n"));

		QImage frames(30, 120, QImage::Format_ARGB32);
		frames.fill(Qt::transparent);
		QVERIFY(frames.save(dir.filePath("knob.png")));

		QVERIFY(writeTextFile(dir.filePath("inst.xml"),
				"<GUI w=\"200\" h=\"120\">\n"
				"  <StaticText x=\"10\" y=\"8\" w=\"180\" h=\"18\" text=\"Kick\" color_text=\"#FFFFFFFF\"/>\n"
				"  <Knob param=\"70\" x=\"20\" y=\"40\" image=\"knob.png\" frames=\"4\"/>\n"
				"  <OnOffButton param=\"71\" x=\"80\" y=\"40\" w=\"30\" h=\"30\" image=\"knob.png\"/>\n"
				"  <OptionMenu param=\"72\" x=\"120\" y=\"40\" w=\"60\" h=\"20\">\n"
				"    <OptionItem name=\"Soft\" value=\"0.2\"/>\n"
				"    <OptionItem name=\"Hard\" value=\"0.8\"/>\n"
				"  </OptionMenu>\n"
				"</GUI>\n"));

		const QString uiFile = SfzUi::findFor(dir.filePath("inst.sfz"));
		QCOMPARE(uiFile, dir.filePath("inst.xml"));

		SfzUi ui;
		QVERIFY(ui.load(uiFile));
		QCOMPARE(ui.size(), QSize(200, 120));
		QCOMPARE(ui.elements().size(), 4);

		QCOMPARE(ui.elements().at(1).type, SfzUi::Element::Type::Knob);
		QCOMPARE(ui.elements().at(1).param, 70);
		QCOMPARE(ui.elements().at(1).frames, 4);

		QCOMPARE(ui.elements().at(3).type, SfzUi::Element::Type::OptionMenu);
		QCOMPARE(ui.elements().at(3).options.size(), 2);
		QCOMPARE(ui.elements().at(3).options.at(1).second, 102);
	}

	//! Sforzando banks map programs to their view and SFZ file
	void findsViewThroughBankFile()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QDir root(dir.path());
		QVERIFY(root.mkpath("Programs"));
		QVERIFY(root.mkpath("GUI"));

		QVERIFY(writeTextFile(dir.filePath("Programs/kit.sfz"),
				"<region> sample=tone.wav\n"));
		QVERIFY(writeTextFile(dir.filePath("Programs/kitb.sfz"),
				"<region> sample=tone.wav\n"));
		QVERIFY(writeTextFile(dir.filePath("GUI/kit.xml"),
				"<GUI w=\"100\" h=\"80\"><StaticText text=\"x\"/></GUI>\n"));
		QVERIFY(writeTextFile(dir.filePath("kits.bank.xml"),
				"<AriaBank>\n"
				"  <AriaProgram name=\"Kit\" gui=\"GUI/kit.xml\">\n"
				"    <AriaElement path=\"Programs/kit.sfz\"/>\n"
				"  </AriaProgram>\n"
				"  <AriaProgram name=\"Kit B\" gui=\"GUI/kit.xml\">\n"
				"    <AriaElement path=\"Programs/kitb.sfz\"/>\n"
				"  </AriaProgram>\n"
				"</AriaBank>\n"));

		QCOMPARE(SfzUi::findFor(dir.filePath("Programs/kit.sfz")),
				dir.filePath("GUI/kit.xml"));

		// The bank programs are what a program selector offers
		const QVector<SfzUi::BankProgram> programs =
			SfzUi::bankPrograms(dir.filePath("Programs/kit.sfz"));
		QCOMPARE(programs.size(), 2);
		QCOMPARE(programs.at(0).name, QString("Kit"));
		QCOMPARE(programs.at(0).sfzFile, dir.filePath("Programs/kit.sfz"));
		QCOMPARE(programs.at(0).guiFile, dir.filePath("GUI/kit.xml"));
		QCOMPARE(programs.at(1).name, QString("Kit B"));
		QCOMPARE(programs.at(1).sfzFile, dir.filePath("Programs/kitb.sfz"));
	}

	//! Opt-in check against a real instrument, e.g.
	//! LMMS_SFZ_UI_SAMPLE=~/Documents/lmms/samples/sfz/SMDrums_Sforzando_1.2/SM_Drums_kit.sfz
	void parsesRealSforzandoInstrument()
	{
		const QString sfzFile = qEnvironmentVariable("LMMS_SFZ_UI_SAMPLE");
		if (sfzFile.isEmpty()) { QSKIP("LMMS_SFZ_UI_SAMPLE is not set"); }

		const QString uiFile = SfzUi::findFor(sfzFile);
		QVERIFY2(!uiFile.isEmpty(), qPrintable(QStringLiteral("no view for ") + sfzFile));

		SfzUi ui;
		QVERIFY(ui.load(uiFile, 1.0));
		QVERIFY(ui.isValid());
		QVERIFY(ui.size().width() > 200);
	}

	//! A missing file must not take the instrument down: the path is kept so
	//! that the user can relink it
	void missingFileIsKeptForRelinking()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());

		InstrumentTrack track(Engine::getSong());

		QDomDocument doc;
		QDomElement trackElement = doc.createElement("track");
		QDomElement instrumentElement = doc.createElement("instrument");
		instrumentElement.setAttribute("name", "sfizzplayer");
		QDomElement settings = doc.createElement("sfizzplayer");
		const QString missing = dir.filePath("does-not-exist.sfz");
		settings.setAttribute("sfz", missing);
		instrumentElement.appendChild(settings);
		trackElement.appendChild(instrumentElement);
		track.loadTrackSpecificSettings(trackElement);

		Instrument* const instrument = track.instrument();
		QVERIFY(instrument != nullptr);
		QCOMPARE(instrument->nodeName(), QString("sfizzplayer"));

		QDomDocument savedDoc;
		QDomElement savedTrack = savedDoc.createElement("track");
		track.saveTrackSpecificSettings(savedDoc, savedTrack, false);
		const QDomElement savedSettings =
			savedTrack.firstChildElement("instrument").firstChildElement("sfizzplayer");
		QCOMPARE(savedSettings.attribute("sfz"), QFileInfo(missing).absoluteFilePath());
	}
};

QTEST_MAIN(SfizzPlayerTest)
#include "SfizzPlayerTest.moc"
