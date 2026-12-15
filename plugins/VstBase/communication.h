/*
 * communication.h - header file defining stuff concerning communication between
 *                   LVSL-server and -client
 *
 * Copyright (c) 2005-2010 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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


#ifndef _COMMUNICATION_H
#define _COMMUNICATION_H

namespace lmms
{


struct VstParameterDumpItem
{
	int32_t index;
	std::string shortLabel;
	float value;
} ;



enum class VstHostLanguage
{
	English = 1,
	German,
	French,
	Italian,
	Spanish,
	Japanese,
	Korean
} ;



/*! Reply payload of IdLoadPresetFile / IdSavePresetFile.
 *
 *  The remote plugin used to acknowledge these requests without saying whether
 *  they worked, so a failed load was indistinguishable from a successful one.
 */
enum class VstPresetFileStatus
{
	Ok = 1,
	OpenFailed,
	InvalidFile,
	ForeignPlugin,
	ReadFailed,
	WriteFailed,
};



enum VstRemoteMessageIDs
{
	// vstPlugin -> remoteVstPlugin
	IdVstLoadPlugin = RemoteMessageIDs::IdUserBase,
	IdVstClosePlugin,
	IdVstSetTempo,
	IdVstSetLanguage,
	IdVstGetParameterCount,
	IdVstGetParameterDump,
	IdVstSetParameterDump,
	IdVstProgramNames,
	IdVstCurrentProgram,
	IdVstCurrentProgramName,
	IdVstSetProgram,
	IdVstRotateProgram,
	IdVstIdleUpdate,
	IdVstLoadAllParameterDisplays,
	IdVstLoadAllParameterLabels,
	IdVstLoadAllParameterNames,
	IdVstUpdateParameterDisplay,
	IdVstUpdateParameterLabel,

	// remoteVstPlugin -> vstPlugin
	IdVstFailedLoadingPlugin,
	IdVstPluginWindowID,
	IdVstPluginEditorGeometry,
	IdVstPluginName,
	IdVstPluginVersion,
	IdVstPluginVendorString,
	IdVstPluginProductString,
	IdVstPluginPresetsString,
	IdVstPluginUniqueID,
	IdVstSetParameter,
	IdVstParameterCount,
	IdVstParameterDump,
	IdVstIsSynth,
	IdVstMidiOut,
	IdVstLatency,
	IdVstParameterEvents,
	IdVstParameterAutomated,
	IdVstParameterGestureBegin,
	IdVstParameterGestureEnd,
	IdVstProgramChanged

} ;


} // namespace lmms

#endif
