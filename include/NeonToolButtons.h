/*
 * NeonToolButtons.h - neon icon light for toolbars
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

#ifndef LMMS_GUI_NEON_TOOL_BUTTONS_H
#define LMMS_GUI_NEON_TOOL_BUTTONS_H

class QToolBar;
class QToolButton;

namespace lmms::gui
{

//! Give every tool button of \p bar the neon icon light: the icon (not the
//! button) lights up while the button is engaged and fades out afterwards.
//! Buttons added to the toolbar later are picked up automatically.
void installNeonToolButtons(QToolBar* bar);

//! Give the single tool button \p button the same light. Used for buttons that
//! do not live in a QToolBar, such as the main window's project toolbar.
void installNeonToolButton(QToolButton* button);

} // namespace lmms::gui

#endif // LMMS_GUI_NEON_TOOL_BUTTONS_H
