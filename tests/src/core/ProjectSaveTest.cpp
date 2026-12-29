/*
 * ProjectSaveTest.cpp - project save and recovery tests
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

#include <QtTest>

#include <cstring>
#include <utility>

#include <QDataStream>
#include <QDir>
#include <QDomDocument>
#include <QDomElement>
#include <QFile>

#include "AudioEngine.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "Instrument.h"
#include "InstrumentTrack.h"
#include "MidiClip.h"
#include "Note.h"
#include "PathUtil.h"
#include "SampleClip.h"
#include "SampleTrack.h"
#include "Song.h"

using namespace lmms;

namespace
{
void writeTestWav(const QString& path)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QByteArray out;
	QDataStream stream(&out, QIODevice::WriteOnly);
	stream.setByteOrder(QDataStream::LittleEndian);
	constexpr quint32 dataSize = 8;
	stream.writeRawData("RIFF", 4);
	stream << quint32(36 + dataSize);
	stream.writeRawData("WAVE", 4);
	stream.writeRawData("fmt ", 4);
	stream << quint32(16) << quint16(1) << quint16(1) << quint32(44100)
		<< quint32(44100 * 2) << quint16(2) << quint16(16);
	stream.writeRawData("data", 4);
	stream << dataSize;
	for (const qint16 sample : {qint16(0), qint16(16384), qint16(-16384), qint16(0)})
	{
		stream << sample;
	}
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	QCOMPARE(file.write(out), qint64(out.size()));
}
} // namespace

class ProjectSaveTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		QVERIFY(m_workspace.isValid());
#ifdef LMMS_TEST_AUDIOFILEPROCESSOR_PLUGIN
		QVERIFY(m_pluginDir.isValid());
		const QFileInfo pluginFile(QStringLiteral(LMMS_TEST_AUDIOFILEPROCESSOR_PLUGIN));
		QVERIFY(pluginFile.exists());
		QVERIFY(QFile::link(pluginFile.absoluteFilePath(),
			m_pluginDir.filePath(pluginFile.fileName())));
		qputenv("LMMS_PLUGIN_DIR", m_pluginDir.path().toLocal8Bit());
#endif
		qputenv("LV2_PATH", m_workspace.path().toLocal8Bit());
		ConfigManager::inst()->setWorkingDir(m_workspace.path());
		Engine::init(true);
		Engine::audioEngine()->audioDev()->stopProcessing();
	}

	void cleanupTestCase()
	{
		Engine::destroy();
	}

	void init()
	{
		Engine::getSong()->clearProject();
		ConfigManager::inst()->setValue("app", "disablebackup", "0");
	}

	void disabledBackupLeavesPreviousBackupUntouched()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto path = dir.filePath("song.mmp");
		auto* song = Engine::getSong();
		for (int tempo : {105, 110, 115})
		{
			song->setTempo(tempo);
			QVERIFY(song->saveProjectFile(path));
		}
		ConfigManager::inst()->setValue("app", "disablebackup", "1");
		song->setTempo(120);
		QVERIFY(song->saveProjectFile(path));
		song->loadProject(path + ".bak");
		QCOMPARE(song->getTempo(), 110);
		song->loadProject(path);
		QCOMPARE(song->getTempo(), 120);
	}

	void failedSaveAsKeepsEditsAndOriginal()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto original = dir.filePath("original.mmp");
		const auto target = dir.filePath("target.mmp");
		auto* song = Engine::getSong();
		song->setTempo(140);
		QVERIFY(song->guiSaveProjectAs(original));
		QVERIFY(!song->isModified());
		QVERIFY(QFile::copy(original, target));
		// A directory blocks backup rotation even when running as root.
		QVERIFY(QDir().mkdir(target + ".bak"));
		song->setTempo(117);
		song->setModified();
		QVERIFY(!song->guiSaveProjectAs(target));
		QVERIFY(song->isModified());
		QCOMPARE(song->projectFileName(), original);
		QCOMPARE(song->getTempo(), 117);
		QVERIFY(QFileInfo(target + ".bak").isDir());
		QVERIFY(!QFileInfo::exists(target + ".new"));
		QVERIFY(QDir().rmdir(target + ".bak"));
		QVERIFY(song->guiSaveProjectAs(target));
		QVERIFY(!song->isModified());
		QCOMPARE(song->projectFileName(), target);
		song->loadProject(target + ".bak");
		QCOMPARE(song->getTempo(), 140);
		song->loadProject(target);
		QCOMPARE(song->getTempo(), 117);
	}

	void missingSampleClipSourceSurvivesSave()
	{
		auto* song = Engine::getSong();
		song->clearErrors();
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString missing = dir.filePath(QStringLiteral("gone-clip.wav"));
		auto* track = new SampleTrack(song);
		auto* clip = new SampleClip(track);
		QDomDocument doc;
		QDomElement element = doc.createElement(QStringLiteral("sampleclip"));
		element.setAttribute(QStringLiteral("src"), missing);
		element.setAttribute(QStringLiteral("pos"), QStringLiteral("0"));
		element.setAttribute(QStringLiteral("len"), QStringLiteral("96"));
		element.setAttribute(QStringLiteral("sample_rate"), QStringLiteral("48000"));
		element.setAttribute(QStringLiteral("off"), QStringLiteral("0"));
		element.setAttribute(QStringLiteral("autoresize"), QStringLiteral("0"));
		clip->loadSettings(element);
		QVERIFY(song->hasErrors());
		QVERIFY(song->errorSummary().contains(QStringLiteral("gone-clip.wav")));

		QDomDocument savedDoc;
		QDomElement saved = savedDoc.createElement(QStringLiteral("sampleclip"));
		savedDoc.appendChild(saved);
		clip->saveSettings(savedDoc, saved);
		QCOMPARE(saved.attribute(QStringLiteral("src")), missing);
		QVERIFY(!saved.hasAttribute(QStringLiteral("data")));
	}

	void missingAudioFileProcessorSourceSurvivesSave()
	{
#ifndef LMMS_TEST_AUDIOFILEPROCESSOR_PLUGIN
		QSKIP("AudioFileProcessor plugin path is not configured");
#else
		auto* song = Engine::getSong();
		song->clearErrors();
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString missing = dir.filePath(QStringLiteral("gone-afp.wav"));
		auto* track = new InstrumentTrack(song);
		QDomDocument doc;
		QDomElement trackElement = doc.createElement(QStringLiteral("track"));
		QDomElement instrument = doc.createElement(QStringLiteral("instrument"));
		instrument.setAttribute(QStringLiteral("name"),
			QStringLiteral("audiofileprocessor"));
		QDomElement plugin = doc.createElement(QStringLiteral("audiofileprocessor"));
		plugin.setAttribute(QStringLiteral("src"), missing);
		instrument.appendChild(plugin);
		trackElement.appendChild(instrument);
		track->loadTrackSpecificSettings(trackElement);
		QCOMPARE(track->instrument()->nodeName(),
			QStringLiteral("audiofileprocessor"));
		QVERIFY(song->hasErrors());
		QVERIFY(song->errorSummary().contains(QStringLiteral("gone-afp.wav")));

		QDomDocument savedDoc;
		QDomElement savedTrack = savedDoc.createElement(QStringLiteral("track"));
		savedDoc.appendChild(savedTrack);
		track->saveTrackSpecificSettings(savedDoc, savedTrack, false);
		const QDomElement savedPlugin = savedTrack
			.firstChildElement(QStringLiteral("instrument"))
			.firstChildElement(QStringLiteral("audiofileprocessor"));
		QVERIFY(!savedPlugin.isNull());
		QCOMPARE(savedPlugin.attribute(QStringLiteral("src")), missing);
		QVERIFY(!savedPlugin.hasAttribute(QStringLiteral("sampledata")));
#endif
	}

	void relocateMissingSampleKeepsClipSettings()
	{
		auto* song = Engine::getSong();
		song->clearErrors();
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString missing = dir.filePath(QStringLiteral("old/missing.wav"));
		const QString found = dir.filePath(QStringLiteral("relocated/missing.wav"));
		writeTestWav(found);

		auto* track = new SampleTrack(song);
		auto* clip = new SampleClip(track);
		QDomDocument doc;
		QDomElement element = doc.createElement(QStringLiteral("sampleclip"));
		element.setAttribute(QStringLiteral("src"), missing);
		element.setAttribute(QStringLiteral("pos"), QStringLiteral("192"));
		element.setAttribute(QStringLiteral("len"), QStringLiteral("384"));
		element.setAttribute(QStringLiteral("muted"), QStringLiteral("1"));
		element.setAttribute(QStringLiteral("off"), QStringLiteral("12"));
		element.setAttribute(QStringLiteral("autoresize"), QStringLiteral("0"));
		element.setAttribute(QStringLiteral("sample_rate"), QStringLiteral("44100"));
		clip->loadSettings(element);
		QCOMPARE(song->missingMediaFiles(), QStringList{missing});

		QVERIFY(song->relocateMediaFile(missing, found));
		QVERIFY(song->missingMediaFiles().isEmpty());
		QVERIFY(clip->sample().sampleSize() > 0);
		QVERIFY(clip->hasSampleFileLoaded(found));
		QCOMPARE(clip->startPosition(), TimePos(192));
		QCOMPARE(clip->length(), TimePos(384));
		QCOMPARE(clip->isMuted(), true);
		QCOMPARE(clip->startTimeOffset(), TimePos(12));
		QCOMPARE(clip->getAutoResize(), false);

		QDomDocument savedDoc;
		QDomElement saved = savedDoc.createElement(QStringLiteral("sampleclip"));
		savedDoc.appendChild(saved);
		clip->saveSettings(savedDoc, saved);
		QVERIFY(PathUtil::pathsEqual(saved.attribute(QStringLiteral("src")), found));
		QCOMPARE(saved.attribute(QStringLiteral("pos")), QStringLiteral("192"));
		QCOMPARE(saved.attribute(QStringLiteral("len")), QStringLiteral("384"));
		QCOMPARE(saved.attribute(QStringLiteral("muted")), QStringLiteral("1"));
		QCOMPARE(saved.attribute(QStringLiteral("off")), QStringLiteral("12"));
	}

	void batchSearchRelocatesMissingMediaAndKeepsInstrumentSettings()
	{
#ifndef LMMS_TEST_AUDIOFILEPROCESSOR_PLUGIN
		QSKIP("AudioFileProcessor plugin path is not configured");
#else
		auto* song = Engine::getSong();
		song->clearErrors();
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString missingInstrument =
			dir.filePath(QStringLiteral("old-afp.wav"));
		const QString foundInstrument =
			dir.filePath(QStringLiteral("search/deep/old-afp.wav"));
		writeTestWav(foundInstrument);

		auto* track = new InstrumentTrack(song);
		QDomDocument doc;
		QDomElement trackElement = doc.createElement(QStringLiteral("track"));
		QDomElement instrument = doc.createElement(QStringLiteral("instrument"));
		instrument.setAttribute(QStringLiteral("name"),
			QStringLiteral("audiofileprocessor"));
		QDomElement plugin = doc.createElement(QStringLiteral("audiofileprocessor"));
		plugin.setAttribute(QStringLiteral("src"), missingInstrument);
		plugin.setAttribute(QStringLiteral("amp"), QStringLiteral("42"));
		plugin.setAttribute(QStringLiteral("looped"), QStringLiteral("2"));
		plugin.setAttribute(QStringLiteral("reversed"), QStringLiteral("1"));
		instrument.appendChild(plugin);
		trackElement.appendChild(instrument);
		track->loadTrackSpecificSettings(trackElement);
		QCOMPARE(song->missingMediaFiles(), QStringList{missingInstrument});

		QCOMPARE(song->relocateMissingMediaFromDirectory(
			dir.filePath(QStringLiteral("search"))), 1);
		QVERIFY(song->missingMediaFiles().isEmpty());
		QVERIFY(track->instrument()->missingMediaFiles().isEmpty());

		QDomDocument savedDoc;
		QDomElement savedTrack = savedDoc.createElement(QStringLiteral("track"));
		savedDoc.appendChild(savedTrack);
		track->saveTrackSpecificSettings(savedDoc, savedTrack, false);
		const QDomElement savedPlugin = savedTrack
			.firstChildElement(QStringLiteral("instrument"))
			.firstChildElement(QStringLiteral("audiofileprocessor"));
		QVERIFY(!savedPlugin.isNull());
		QVERIFY(PathUtil::pathsEqual(
			savedPlugin.attribute(QStringLiteral("src")), foundInstrument));
		QCOMPARE(savedPlugin.attribute(QStringLiteral("amp")), QStringLiteral("42"));
		QCOMPARE(savedPlugin.attribute(QStringLiteral("looped")), QStringLiteral("2"));
		QCOMPARE(savedPlugin.attribute(QStringLiteral("reversed")), QStringLiteral("1"));
#endif
	}

	void batchSearchSkipsAmbiguousNames()
	{
		auto* song = Engine::getSong();
		song->clearErrors();
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString first = dir.filePath(QStringLiteral("one/same.wav"));
		const QString second = dir.filePath(QStringLiteral("two/same.wav"));
		const QString candidate = dir.filePath(QStringLiteral("search/same.wav"));
		writeTestWav(candidate);

		auto* track = new SampleTrack(song);
		auto* clip1 = new SampleClip(track);
		auto* clip2 = new SampleClip(track);
		QDomDocument doc;
		const std::pair<SampleClip*, QString> cases[] = {
			{clip1, first}, {clip2, second}};
		for (const auto& [clip, path] : cases)
		{
			QDomElement element = doc.createElement(QStringLiteral("sampleclip"));
			element.setAttribute(QStringLiteral("src"), path);
			element.setAttribute(QStringLiteral("pos"), QStringLiteral("0"));
			element.setAttribute(QStringLiteral("len"), QStringLiteral("96"));
			element.setAttribute(QStringLiteral("sample_rate"), QStringLiteral("48000"));
			clip->loadSettings(element);
		}
		const QStringList missing = song->missingMediaFiles();
		QCOMPARE(missing.size(), 2);
		QCOMPARE(song->relocateMissingMediaFromDirectory(
			dir.filePath(QStringLiteral("search"))), 0);
		QCOMPARE(song->missingMediaFiles(), missing);
		QCOMPARE(clip1->missingSourceFile(), first);
		QCOMPARE(clip2->missingSourceFile(), second);

		// The same filename is also ambiguous inside a search folder.
		QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("search/other"))));
		writeTestWav(dir.filePath(QStringLiteral("search/other/same.wav")));
		const QString unique = dir.filePath(QStringLiteral("unique.wav"));
		const QString uniqueFound = dir.filePath(QStringLiteral("search/other/unique.wav"));
		writeTestWav(uniqueFound);
		auto* clip3 = new SampleClip(track);
		QDomElement element = doc.createElement(QStringLiteral("sampleclip"));
		element.setAttribute(QStringLiteral("src"), unique);
		element.setAttribute(QStringLiteral("len"), QStringLiteral("96"));
		clip3->loadSettings(element);
		QCOMPARE(song->relocateMissingMediaFromDirectory(
			dir.filePath(QStringLiteral("search"))), 1);
		QVERIFY(clip3->hasSampleFileLoaded(uniqueFound));
		QVERIFY(!clip1->hasSampleFileLoaded(candidate));
		QVERIFY(!clip2->hasSampleFileLoaded(candidate));
	}

	void editAfterReload_data()
	{
		QTest::addColumn<QString>("extension");
		QTest::newRow("plain") << QStringLiteral(".mmp");
		QTest::newRow("compressed") << QStringLiteral(".mmpz");
	}

	void editAfterReload()
	{
		QFETCH(QString, extension);
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto path = dir.filePath("melody" + extension);
		auto* song = Engine::getSong();
		song->setTempo(123);
		auto* track = new InstrumentTrack(song);
		track->setName("Lead");
		auto* clip = dynamic_cast<MidiClip*>(track->createClip(TimePos(192)));
		QVERIFY(clip);
		clip->addNote(Note(TimePos(35), TimePos(7), 62, 81), false);
		QVERIFY(song->guiSaveProjectAs(path));

		for (int key : {62, 67})
		{
			song->clearProject();
			song->loadProject(path);
			QCOMPARE(song->getTempo(), 123);
			QCOMPARE(song->tracks().size(), 1u);
			auto* loaded = song->tracks().front();
			QCOMPARE(loaded->name(), QStringLiteral("Lead"));
			QCOMPARE(loaded->numOfClips(), 1);
			auto* melody = dynamic_cast<MidiClip*>(loaded->getClip(0));
			QVERIFY(melody);
			QCOMPARE(melody->startPosition(), TimePos(192));
			QCOMPARE(melody->notes().size(), 1u);
			auto* note = melody->notes().front();
			QCOMPARE(note->key(), key);
			QCOMPARE(note->length(), TimePos(35));
			QCOMPARE(note->pos(), TimePos(7));
			QCOMPARE(note->getVolume(), 81);
			if (key == 62)
			{
				note->setKey(67);
				QVERIFY(song->guiSaveProject());
			}
		}
	}

private:
	QTemporaryDir m_pluginDir;
	QTemporaryDir m_workspace;
};

QTEST_GUILESS_MAIN(ProjectSaveTest)
#include "ProjectSaveTest.moc"
