/*
 * Vst3PresetTest.cpp - tests for the .vstpreset container reader/writer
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
#include <QFile>
#include <QTemporaryDir>

#include "Vst3Preset.h"

using namespace lmms;

namespace
{

QByteArray readFile(const QString& path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) { return {}; }
	return file.readAll();
}

bool writeFile(const QString& path, const QByteArray& content)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly)) { return false; }
	return file.write(content) == content.size();
}

} // namespace

class Vst3PresetTest : public QObject
{
	Q_OBJECT

private slots:
	//! Component and controller state survive a write and read
	void roundTripsState()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath("preset.vstpreset");

		Vst3PresetData preset;
		preset.classId = QStringLiteral("112233445566778899aabbccddee0001");
		preset.componentState = QByteArray("component\0state", 13);
		preset.controllerState = QByteArray("controller-state");

		QString error;
		QVERIFY2(writeVst3Preset(path, preset, &error), qPrintable(error));

		Vst3PresetData read;
		QVERIFY2(readVst3Preset(path, read, &error), qPrintable(error));
		QCOMPARE(read.classId, preset.classId);
		QCOMPARE(read.componentState, preset.componentState);
		QCOMPARE(read.controllerState, preset.controllerState);
	}

	//! The file follows the documented layout other hosts expect
	void writesTheDocumentedLayout()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath("preset.vstpreset");

		Vst3PresetData preset;
		preset.classId = QStringLiteral("112233445566778899aabbccddee0002");
		preset.componentState = QByteArray("abc");
		preset.controllerState = QByteArray("de");
		QVERIFY(writeVst3Preset(path, preset));

		const QByteArray bytes = readFile(path);
		QVERIFY(bytes.size() > 16);
		QCOMPARE(bytes.left(4), QByteArray("VST3"));

		QDataStream in(bytes);
		in.setByteOrder(QDataStream::LittleEndian);
		quint32 headerId = 0;
		quint32 version = 0;
		qint64 listOffset = 0;
		in >> headerId >> version;
		QCOMPARE(headerId, quint32(0x33545356));
		QCOMPARE(version, quint32(1));
		in.skipRawData(32); // class id
		in >> listOffset;
		QVERIFY(listOffset > 0 && listOffset < bytes.size());
		QCOMPARE(bytes.mid(int(listOffset), 4), QByteArray("List"));
	}

	//! A preset without controller state is still valid
	void roundTripsWithoutControllerState()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString path = dir.filePath("preset.vstpreset");

		Vst3PresetData preset;
		preset.classId = QStringLiteral("112233445566778899aabbccddee0003");
		preset.componentState = QByteArray("only-component");
		QVERIFY(writeVst3Preset(path, preset));

		Vst3PresetData read;
		QVERIFY(readVst3Preset(path, read));
		QCOMPARE(read.componentState, preset.componentState);
		QVERIFY(read.controllerState.isEmpty());
	}

	//! Files which are not presets, or are truncated, must be refused
	void refusesBrokenFiles()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());

		const QString textPath = dir.filePath("not-a-preset");
		QVERIFY(writeFile(textPath, "this is not a VST3 preset"));
		Vst3PresetData read;
		QString error;
		QVERIFY(!readVst3Preset(textPath, read, &error));
		QVERIFY(!error.isEmpty());

		const QString headerOnly = dir.filePath("header-only.vstpreset");
		QByteArray header("VST3", 4);
		QDataStream out(&header, QIODevice::WriteOnly | QIODevice::Append);
		out.setByteOrder(QDataStream::LittleEndian);
		out << quint32(1) << QByteArray(32, '\0') << qint64(0);
		QVERIFY(writeFile(headerOnly, header));
		QVERIFY(!readVst3Preset(headerOnly, read, &error));

		QVERIFY(!readVst3Preset(dir.filePath("missing.vstpreset"), read, &error));
	}
};

QTEST_GUILESS_MAIN(Vst3PresetTest)

#include "Vst3PresetTest.moc"
