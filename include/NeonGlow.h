/*
 * NeonGlow.h - soft light around UI graphics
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

#ifndef LMMS_GUI_NEON_GLOW_H
#define LMMS_GUI_NEON_GLOW_H

#include <QColor>
#include <QImage>
#include <QPixmap>

namespace lmms::gui::neon
{

inline constexpr int CompactRadius = 3;
inline constexpr int ToolbarRadius = 4;
inline constexpr int AttackMs = 140;
inline constexpr int FadeMs = 500;
inline constexpr qreal FadeHoldFraction = 0.08;

// The core is an alpha mask with enough surrounding space for the light.
QImage halo(const QImage& core, int radius, const QColor& color, qreal strength);
void tint(QImage& image, const QColor& color, qreal level);
// Adds light to the enabled row of a green LCD sprite, one cell at a time.
void addLcdGlow(QImage& image, int columns);

// Adds a halo and faint plate reflection around an icon at its original size.
// @p level tints the glyph; @p glowLevel separates the halo from the tint so a
// "quiet" lit state can stay readable without the light. A negative glowLevel
// means "same as level".
QPixmap buttonIcon(const QPixmap& source, int radius, const QColor& color, qreal level,
	qreal glowLevel = -1.0);

} // namespace lmms::gui::neon

#endif // LMMS_GUI_NEON_GLOW_H
