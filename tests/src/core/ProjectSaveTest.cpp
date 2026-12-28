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

#include "AudioEngine.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "InstrumentTrack.h"
#include "MidiClip.h"
#include "Note.h"
#include "Song.h"

using namespace lmms;

class ProjectSaveTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		QVERIFY(m_workspace.isValid());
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
	QTemporaryDir m_workspace;
};

QTEST_GUILESS_MAIN(ProjectSaveTest)
#include "ProjectSaveTest.moc"
