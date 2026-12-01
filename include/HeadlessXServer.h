/*
 * HeadlessXServer.h - private Xvfb for headless VST2 renders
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

#ifndef LMMS_HEADLESS_X_SERVER_H
#define LMMS_HEADLESS_X_SERVER_H

#include <QString>

#include "lmms_export.h"

namespace lmms
{

/*! Owns a private Xvfb for command-line renders that contain VST2 plugins.
 *
 *  VST2 plugins built with JUCE call XOpenDisplay() while opening, so they
 *  fail to load without any X server even when no editor is shown. Desktop
 *  sessions already have X11/XWayland; this only starts a server for headless
 *  renders that need one. Set LMMS_HEADLESS_XVFB=0 to disable, or LMMS_XVFB to
 *  point at a specific Xvfb executable.
 */
class LMMS_EXPORT HeadlessXServer
{
public:
	HeadlessXServer();
	~HeadlessXServer();

	HeadlessXServer(const HeadlessXServer&) = delete;
	HeadlessXServer& operator=(const HeadlessXServer&) = delete;

	//! True when the project mentions a VST2 plugin element.
	static bool projectNeedsX11(const QString& projectFile);

	/*! Make sure an X display is available for the project.
	 *  Returns false with a user-facing message when the project needs X11 but
	 *  neither DISPLAY nor a usable Xvfb is available. */
	bool ensureForProject(const QString& projectFile, QString* error = nullptr);

	bool isRunning() const;

private:
	class Private;
	Private* d;
};

} // namespace lmms

#endif // LMMS_HEADLESS_X_SERVER_H
