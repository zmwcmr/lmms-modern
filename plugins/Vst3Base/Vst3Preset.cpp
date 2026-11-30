/*
 * Vst3Preset.cpp - reader and writer for Steinberg .vstpreset files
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

#include "Vst3Preset.h"

#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QObject>

namespace lmms
{

namespace
{

//! 'VST3' as a little endian 32 bit value
constexpr quint32 HeaderId = 0x33545356;
//! 'List'
constexpr quint32 ListId = 0x7473694C;
//! 'Comp'
constexpr quint32 ComponentId = 0x706D6F43;
//! 'Cont'
constexpr quint32 ControllerId = 0x746E6F43;
//! Number of characters in an ASCII class id
constexpr int ClassIdSize = 32;
//! Format version written by the VST3 SDK
constexpr quint32 FormatVersion = 1;
//! Chunk lists are tiny; anything larger is a broken file
constexpr int MaxChunks = 32;

void setError(QString* error, const QString& text)
{
	if (error != nullptr) { *error = text; }
}

//! Writes `count` bytes of the class id, zero padded
QByteArray classIdBytes(const QString& classId)
{
	QByteArray bytes = classId.toLatin1();
	if (bytes.size() > ClassIdSize) { bytes.truncate(ClassIdSize); }
	bytes.append(QByteArray(ClassIdSize - bytes.size(), '\0'));
	return bytes;
}

} // namespace


bool readVst3Preset(const QString& path, Vst3PresetData& preset,
		QString* error)
{
	preset = Vst3PresetData();

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		setError(error, QObject::tr("Cannot open \"%1\" for reading")
				.arg(QFileInfo(path).fileName()));
		return false;
	}
	const qint64 fileSize = file.size();

	QDataStream in(&file);
	in.setByteOrder(QDataStream::LittleEndian);

	quint32 headerId = 0;
	quint32 version = 0;
	in >> headerId >> version;
	if (in.status() != QDataStream::Ok || headerId != HeaderId)
	{
		setError(error, QObject::tr("\"%1\" is not a VST3 preset")
				.arg(QFileInfo(path).fileName()));
		return false;
	}

	const QByteArray classId = in.device()->read(ClassIdSize);
	if (classId.size() != ClassIdSize)
	{
		setError(error, QObject::tr("The VST3 preset is truncated"));
		return false;
	}
	const int nul = classId.indexOf('\0');
	preset.classId = QString::fromLatin1(nul < 0 ? classId : classId.left(nul));

	qint64 listOffset = 0;
	in >> listOffset;
	if (in.status() != QDataStream::Ok || listOffset <= 0
			|| listOffset >= fileSize || !file.seek(listOffset))
	{
		setError(error, QObject::tr("The VST3 preset has a broken chunk list"));
		return false;
	}

	quint32 listId = 0;
	qint32 count = 0;
	in >> listId >> count;
	if (listId != ListId || count <= 0 || count > MaxChunks)
	{
		setError(error, QObject::tr("The VST3 preset has a broken chunk list"));
		return false;
	}

	bool haveComponent = false;
	for (int i = 0; i < count; ++i)
	{
		quint32 chunkId = 0;
		qint64 offset = 0;
		qint64 size = 0;
		in >> chunkId >> offset >> size;
		if (in.status() != QDataStream::Ok) { break; }

		if (chunkId != ComponentId && chunkId != ControllerId) { continue; }
		if (offset < 0 || size < 0 || offset + size > fileSize) { continue; }

		const qint64 position = file.pos();
		if (!file.seek(offset)) { continue; }
		const QByteArray data = file.read(size);
		file.seek(position);
		if (data.size() != size) { continue; }

		if (chunkId == ComponentId) { preset.componentState = data; }
		else { preset.controllerState = data; }
		haveComponent = haveComponent || chunkId == ComponentId;
	}

	if (!haveComponent)
	{
		setError(error, QObject::tr("The VST3 preset has no component state"));
		return false;
	}
	return true;
}




bool writeVst3Preset(const QString& path, const Vst3PresetData& preset,
		QString* error)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		setError(error, QObject::tr("Cannot write \"%1\"")
				.arg(QFileInfo(path).fileName()));
		return false;
	}

	QDataStream out(&file);
	out.setByteOrder(QDataStream::LittleEndian);

	out << HeaderId << FormatVersion;
	const QByteArray classId = classIdBytes(preset.classId);
	if (classId.size() != ClassIdSize || out.writeRawData(classId,
				ClassIdSize) != ClassIdSize)
	{
		setError(error, QObject::tr("Cannot write \"%1\"")
				.arg(QFileInfo(path).fileName()));
		return false;
	}

	// List offset is only known after the chunks have been written
	const qint64 listOffsetPosition = file.pos();
	out << qint64(0);

	const qint64 componentOffset = file.pos();
	out.writeRawData(preset.componentState.constData(),
			preset.componentState.size());
	const qint64 controllerOffset = file.pos();
	if (!preset.controllerState.isEmpty())
	{
		out.writeRawData(preset.controllerState.constData(),
				preset.controllerState.size());
	}

	const qint64 listOffset = file.pos();
	out << ListId;
	out << qint32(preset.controllerState.isEmpty() ? 1 : 2);
	out << ComponentId << componentOffset << qint64(preset.componentState.size());
	if (!preset.controllerState.isEmpty())
	{
		out << ControllerId << controllerOffset
			<< qint64(preset.controllerState.size());
	}

	if (out.status() != QDataStream::Ok
			|| !file.seek(listOffsetPosition))
	{
		setError(error, QObject::tr("Cannot write \"%1\"")
				.arg(QFileInfo(path).fileName()));
		return false;
	}
	out << listOffset;
	file.flush();
	file.close();

	if (out.status() != QDataStream::Ok)
	{
		setError(error, QObject::tr("Cannot write \"%1\"")
				.arg(QFileInfo(path).fileName()));
		return false;
	}
	return true;
}

} // namespace lmms
