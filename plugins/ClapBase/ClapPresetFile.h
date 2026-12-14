/*
 * ClapPresetFile.h - `.clapstate` preset files for CLAP hosts
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 */

#ifndef LMMS_CLAP_PRESET_FILE_H
#define LMMS_CLAP_PRESET_FILE_H

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include "PluginHost.h"

namespace lmms::clapPreset
{

//! Extension of CLAP preset files, without the leading dot.
inline QString suffix() { return QStringLiteral("clapstate"); }

namespace detail
{

inline QString text(const char* source)
{
	return QCoreApplication::translate("ClapPresetFile", source);
}

inline bool fail(QString* error, const QString& message)
{
	if (error != nullptr) { *error = message; }
	return false;
}

inline QByteArray magic()
{
	return QByteArrayLiteral("LMMS-CLAP-PRESET 1");
}

} // namespace detail

/*! Writes the plugin's state extension blob as a preset file.
 *
 *  The plugin class ID is stored next to the state so a preset cannot be
 *  applied to a different plugin by accident.
 */
inline bool save(PluginHost* host, const QString& classId,
	const QString& path, QString* error = nullptr)
{
	if (host == nullptr || !host->isLoaded())
	{
		return detail::fail(error, detail::text("No CLAP plugin is loaded."));
	}
	QString stateError;
	const auto state = host->saveState(&stateError);
	if (state.primary.isEmpty() && state.secondary.isEmpty())
	{
		return detail::fail(error, stateError.isEmpty()
			? detail::text("The plugin did not provide any state to save.")
			: stateError);
	}

	QFile file(path);
	if (!file.open(QFile::WriteOnly | QFile::Truncate))
	{
		return detail::fail(error, file.errorString());
	}
	QByteArray data = detail::magic();
	data += '\n';
	data += classId.toUtf8();
	data += '\n';
	data += state.primary.toBase64();
	data += '\n';
	data += state.secondary.toBase64();
	data += '\n';
	if (file.write(data) != data.size())
	{
		return detail::fail(error, file.errorString());
	}
	return true;
}

/*! Loads a preset written by save() and applies it to the plugin. */
inline bool load(PluginHost* host, const QString& classId,
	const QString& path, QString* error = nullptr)
{
	if (host == nullptr || !host->isLoaded())
	{
		return detail::fail(error, detail::text("No CLAP plugin is loaded."));
	}

	QFile file(path);
	if (!file.open(QFile::ReadOnly))
	{
		return detail::fail(error, file.errorString());
	}
	const auto lines = QString::fromUtf8(file.readAll())
		.split(QLatin1Char('\n'));
	const auto invalid = [error, &path] {
		return detail::fail(error,
			detail::text("\"%1\" is not a CLAP preset file.")
				.arg(QFileInfo(path).fileName()));
	};
	if (lines.size() < 2
		|| lines[0].trimmed().toUtf8() != detail::magic())
	{
		return invalid();
	}

	if (!classId.isEmpty()
		&& lines[1].trimmed().compare(classId, Qt::CaseInsensitive) != 0)
	{
		return detail::fail(error, detail::text("\"%1\" belongs to another plugin.")
			.arg(QFileInfo(path).fileName()));
	}

	PluginStateBlob state;
	if (lines.size() > 2)
	{
		state.primary = QByteArray::fromBase64(lines[2].trimmed().toLatin1());
	}
	if (lines.size() > 3)
	{
		state.secondary = QByteArray::fromBase64(lines[3].trimmed().toLatin1());
	}
	if (state.primary.isEmpty() && state.secondary.isEmpty())
	{
		return invalid();
	}

	QString stateError;
	if (!host->loadState(state, &stateError))
	{
		return detail::fail(error, stateError.isEmpty()
			? detail::text("The plugin rejected the preset.") : stateError);
	}
	return true;
}

} // namespace lmms::clapPreset

#endif // LMMS_CLAP_PRESET_FILE_H
