/*
 * FontHelper.h - Header function to help with fonts
 *
 * Copyright (c) 2005-2008 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#ifndef LMMS_GUI_FONT_HELPER_H
#define LMMS_GUI_FONT_HELPER_H

#include <QApplication>
#include <QFont>
#include <QFontInfo>
#include <QFontMetrics>
#include <QScreen>
#include <QtGlobal>

constexpr int BODY_FONT_SIZE = 12;
constexpr int AUXILIARY_FONT_SIZE = 10;
constexpr int TITLE_FONT_SIZE = 12;

// Legacy names kept for call sites and out-of-tree plugins.
constexpr int DEFAULT_FONT_SIZE = BODY_FONT_SIZE;
constexpr int SMALL_FONT_SIZE = AUXILIARY_FONT_SIZE;
constexpr int LARGE_FONT_SIZE = TITLE_FONT_SIZE;

namespace lmms::gui
{

//! Semantic text roles. Keep the hierarchy small: title, body, auxiliary.
enum class TextRole
{
	Title,
	Body,
	Auxiliary
};

namespace detail
{

//! The scale factor of \p font against the 9 pt design baseline. The factor
//! is capped so that system fonts up to 200% keep a sane layout.
inline qreal scaleFactorFor(const QFont& font)
{
	// Cover 200% system fonts. Fixed-size widgets still need their own
	// elastic-layout work beyond this point.
	constexpr qreal maxScaleFactor = 2.0;

	const qreal pointSize = font.pointSizeF();
	if (pointSize > 0.0)
	{
		return qBound<qreal>(1.0, pointSize / 9.0, maxScaleFactor);
	}

	// Some platform themes specify the font in pixels, which has no point
	// size. Fall back to the effective pixel size.
	const int pixelSize = QFontInfo(font).pixelSize();
	if (pixelSize > 0)
	{
		return qBound<qreal>(1.0, static_cast<qreal>(pixelSize) / 12.0, maxScaleFactor);
	}
	return 1.0;
}

inline qreal& fontScaleStorage()
{
	static qreal scale = -1.0;
	return scale;
}

} // namespace detail

//! Locks the text scale to the desktop font, unless Qt already incorporates
//! that preference into the UI scale. Call before replacing the application
//! font with the body font, so fallback scaling uses the original desktop font.
inline void setBaseFont(const QFont& font, bool fontScaleHandledByUi = false)
{
	detail::fontScaleStorage() = fontScaleHandledByUi ? 1.0 : detail::scaleFactorFor(font);
}

//! Text-only fallback multiplier. Unified UI scaling keeps this at 1, because
//! Qt already applies the desktop font preference to all logical pixels.
inline qreal fontScaleFactor()
{
	auto& scale = detail::fontScaleStorage();
	if (scale < 0.0) { scale = detail::scaleFactorFor(QApplication::font()); }
	return scale;
}

//! Scale factor for editor windows rendered by a plugin instead of by LMMS.
//! Qt scales its own widgets, but a plugin paints into its own window and only
//! grows when the host hands the factor over through the plugin protocol
//! (LV2 ui:scaleFactor, VST3 IPlugViewContentScaleSupport). Use the ratio
//! between logical and physical pixels: on a 1x screen with the desktop font
//! doubled it is 2, and on a HiDPI screen it is the screen factor as well.
inline qreal pluginUiScale()
{
	if (const QByteArray override = qgetenv("LMMS_PLUGIN_UI_SCALE");
		!override.isEmpty())
	{
		bool ok = false;
		const qreal value = override.toDouble(&ok);
		if (ok && value > 0.0) { return value; }
	}
	if (const auto* screen = QGuiApplication::primaryScreen())
	{
		return qMax<qreal>(1.0, screen->devicePixelRatio());
	}
	return 1.0;
}

//! Like pluginUiScale(), plus a format-specific environment override.
inline qreal pluginUiScale(const char* formatOverride)
{
	if (formatOverride != nullptr && *formatOverride != '\0')
	{
		const QByteArray override = qgetenv(formatOverride);
		if (!override.isEmpty())
		{
			bool ok = false;
			const qreal value = override.toDouble(&ok);
			if (ok && value > 0.0) { return value; }
		}
	}
	return pluginUiScale();
}

//! Returns \a basePixelSize scaled to the current application font.
inline int scaledFontSize(int basePixelSize)
{
	return qRound(basePixelSize * fontScaleFactor());
}

inline int designFontSize(TextRole role)
{
	switch (role)
	{
	case TextRole::Title: return TITLE_FONT_SIZE;
	case TextRole::Auxiliary: return AUXILIARY_FONT_SIZE;
	case TextRole::Body:
	default: return BODY_FONT_SIZE;
	}
}

//! Returns \a font at the scaled pixel size for \a role. Titles are demibold;
//! body and auxiliary text keep the caller's weight.
inline QFont fontForRole(QFont font, TextRole role)
{
	font.setPixelSize(scaledFontSize(designFontSize(role)));
	if (role == TextRole::Title)
	{
		font.setWeight(QFont::DemiBold);
	}
	return font;
}

inline QFont titleFont(QFont font) { return fontForRole(font, TextRole::Title); }
inline QFont bodyFont(QFont font) { return fontForRole(font, TextRole::Body); }
inline QFont auxiliaryFont(QFont font) { return fontForRole(font, TextRole::Auxiliary); }

//! Group box titles use the body size at the title weight, so tabs and section
//! headers differ from body text by weight rather than by an extra font size.
inline QFont groupTitleFont(QFont font)
{
	auto result = fontForRole(font, TextRole::Body);
	result.setWeight(QFont::DemiBold);
	return result;
}

// Convenience method to set the font size in scaled pixels. Sizes that are
// derived from widget geometry rather than from the constants above should be
// set with QFont::setPixelSize() directly, because the geometry already
// scales with the layout.
inline QFont adjustedToPixelSize(QFont font, int size)
{
	font.setPixelSize(scaledFontSize(size));
	return font;
}

//! Shrinks \a font until its line height fits \a maxHeight. Fixed-artwork
//! panels (Sf2Player, GigPlayer, ...) have text rows that cannot grow with the
//! desktop font; their labels are capped instead of being clipped.
inline QFont fitFontToHeight(QFont font, int maxHeight)
{
	int pixelSize = font.pixelSize() > 0 ? font.pixelSize() : QFontInfo(font).pixelSize();
	while (pixelSize > 6)
	{
		QFont candidate = font;
		candidate.setPixelSize(pixelSize);
		if (QFontMetrics(candidate).height() <= maxHeight) { return candidate; }
		--pixelSize;
	}
	font.setPixelSize(pixelSize);
	return font;
}

//! Shrinks \a font until \a text fits \a maxWidth. Used by hand-painted grids
//! whose label columns cannot grow with the desktop font.
inline QFont fitFontToWidth(QFont font, const QString& text, int maxWidth)
{
	int pixelSize = font.pixelSize() > 0 ? font.pixelSize() : QFontInfo(font).pixelSize();
	while (pixelSize > 6)
	{
		QFont candidate = font;
		candidate.setPixelSize(pixelSize);
		if (QFontMetrics(candidate).horizontalAdvance(text) <= maxWidth) { return candidate; }
		--pixelSize;
	}
	font.setPixelSize(pixelSize);
	return font;
}

} // namespace lmms::gui

#endif // LMMS_GUI_FONT_HELPER_H
