/*
 * NeonIconLight.h - animated neon light for a button icon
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

#ifndef LMMS_GUI_NEON_ICON_LIGHT_H
#define LMMS_GUI_NEON_ICON_LIGHT_H

#include <QColor>
#include <QIcon>
#include <QObject>
#include <QVariantAnimation>

#include <string_view>

class QAbstractButton;

namespace lmms::gui
{

//! Animates the icon of a plain button (QPushButton/AutomatableButton) so it
//! lights up like the toolbar icons: a short attack to full brightness and a
//! longer fade. Works for checkable buttons with two glyphs and for buttons
//! whose light is driven manually, such as a menu button while its menu is open.
class NeonIconLight : public QObject
{
public:
	NeonIconLight(QAbstractButton* button, int iconSize, const QColor& litColor);

	//! Checkable buttons: use \p offGlyph while unchecked and \p onGlyph while
	//! checked; the light follows the checked state.
	void setGlyphs(std::string_view offGlyph, std::string_view onGlyph);

	//! Non-checkable buttons: keep \p glyph and drive the light with setLit().
	void setGlyph(std::string_view glyph);

	//! Checkable buttons whose artwork is not a theme glyph (the sidebar pages
	//! pass their own pixmap): keep \p icon and light it while checked.
	void setIcon(const QIcon& icon);

	//! Drive the light manually (menu open/close, model changes).
	void setLit(bool lit);

	//! Apply the larger paint bounds without changing the button's size hint.
	void applyTo(QIcon& icon, QSize& iconSize) const;

protected:
	bool eventFilter(QObject* object, QEvent* event) override;

private:
	bool isNeonTheme() const;
	bool animationsEnabled() const;
	void updateFromState();
	void animateTo(bool lit);
	void fadeOut();
	bool isAttacking() const;
	void rebuild();

	QAbstractButton* const m_button;
	const int m_iconSize;
	const QColor m_litColor;
	QString m_offGlyph;
	QString m_onGlyph;
	QIcon m_baseIcon;
	QIcon m_paintedIcon;
	QSize m_paintedSize;
	qint64 m_sourceKey = 0;
	qreal m_level = 0.0;
	bool m_pendingFade = false;
	QVariantAnimation m_animation;
};

} // namespace lmms::gui

#endif // LMMS_GUI_NEON_ICON_LIGHT_H
