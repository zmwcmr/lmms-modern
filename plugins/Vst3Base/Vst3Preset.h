/*
 * Vst3Preset.h - reader and writer for Steinberg .vstpreset files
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

#ifndef LMMS_VST3_PRESET_H
#define LMMS_VST3_PRESET_H

#include <QByteArray>
#include <QString>

#include "vst3base_export.h"

namespace lmms
{

/**
 * Content of a Steinberg `.vstpreset` file.
 *
 * The container is the same for every plugin: a header with the class id of
 * the plugin, the component and controller state chunks, and a chunk list at
 * the end of the file. It does not need the VST3 SDK, only the class id which
 * the host already knows.
 */
struct VST3BASE_EXPORT Vst3PresetData
{
	//! TUID of the plugin the state belongs to (32 hex characters)
	QString classId;
	//! `IComponent::getState()`
	QByteArray componentState;
	//! `IEditController::getState()`, may be empty
	QByteArray controllerState;
};

//! Reads a `.vstpreset` file; `error` receives a translated message on failure
VST3BASE_EXPORT bool readVst3Preset(const QString& path,
		Vst3PresetData& preset, QString* error = nullptr);

//! Writes a `.vstpreset` file
VST3BASE_EXPORT bool writeVst3Preset(const QString& path,
		const Vst3PresetData& preset, QString* error = nullptr);

} // namespace lmms

#endif // LMMS_VST3_PRESET_H
