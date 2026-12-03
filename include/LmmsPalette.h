/*
 * LmmsPalette.h - dummy class for fetching palette qproperties from CSS
 *                
 *
 * Copyright (c) 2007-2014 Vesa Kivimäki <contact/dot/diizy/at/nbl/dot/fi>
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

#ifndef LMMS_GUI_LMMS_PALETTE_H
#define LMMS_GUI_LMMS_PALETTE_H

#include <QWidget>
#include "lmms_export.h"

namespace lmms::gui
{


class LMMS_EXPORT LmmsPalette : public QWidget
{
	Q_OBJECT
	Q_PROPERTY( QColor background READ background WRITE setBackground )
	Q_PROPERTY( QColor windowText READ windowText WRITE setWindowText )
	Q_PROPERTY( QColor base READ base WRITE setBase )
	Q_PROPERTY( QColor text READ text WRITE setText )
	Q_PROPERTY( QColor button READ button WRITE setButton )
	Q_PROPERTY( QColor shadow READ shadow WRITE setShadow )
	Q_PROPERTY( QColor buttonText READ buttonText WRITE setButtonText )
	Q_PROPERTY( QColor brightText READ brightText WRITE setBrightText )
	Q_PROPERTY( QColor highlight READ highlight WRITE setHighlight )
	Q_PROPERTY( QColor highlightedText READ highlightedText WRITE setHighlightedText )
	Q_PROPERTY(QColor linkColor READ linkColor WRITE setLinkColor)
	Q_PROPERTY(QColor activeTitleText READ activeTitleText WRITE setActiveTitleText)
	Q_PROPERTY(QColor inactiveTitleText READ inactiveTitleText WRITE setInactiveTitleText)
	Q_PROPERTY(QColor titleText READ titleText WRITE setTitleText)
	Q_PROPERTY(QColor mdiButton READ mdiButton WRITE setMdiButton)
	Q_PROPERTY(QColor frameInner READ frameInner WRITE setFrameInner)
	Q_PROPERTY(QColor activeTitleMarkerColor READ activeTitleMarkerColor WRITE setActiveTitleMarkerColor)
	Q_PROPERTY(QColor groupBoxHeaderColor READ groupBoxHeaderColor WRITE setGroupBoxHeaderColor)
	Q_PROPERTY(QColor popupBorderColor READ popupBorderColor WRITE setPopupBorderColor)
	Q_PROPERTY(QColor placeholderText READ placeholderText WRITE setPlaceholderText)
	Q_PROPERTY(QColor iconColor READ iconColor WRITE setIconColor)
	Q_PROPERTY(QColor iconDisabledColor READ iconDisabledColor WRITE setIconDisabledColor)
	Q_PROPERTY(QColor iconAccentColor READ iconAccentColor WRITE setIconAccentColor)
	Q_PROPERTY(QColor iconRecordColor READ iconRecordColor WRITE setIconRecordColor)
	Q_PROPERTY(QColor iconWarningColor READ iconWarningColor WRITE setIconWarningColor)
	Q_PROPERTY(QColor iconErrorColor READ iconErrorColor WRITE setIconErrorColor)
	Q_PROPERTY(QColor iconInfoColor READ iconInfoColor WRITE setIconInfoColor)
	Q_PROPERTY(QColor scrollHandle READ scrollHandle WRITE setScrollHandle)
	Q_PROPERTY(QColor scrollHandleHover READ scrollHandleHover WRITE setScrollHandleHover)
	Q_PROPERTY(QColor scrollHandlePressed READ scrollHandlePressed WRITE setScrollHandlePressed)

public:
	LmmsPalette( QWidget * parent, QStyle * stylearg  ); 
	~LmmsPalette() override = default;

#define ACCESSMET( read, write ) \
	QColor read () const; \
	void write ( const QColor & c ); \


	ACCESSMET( background, setBackground )
	ACCESSMET( windowText, setWindowText )
	ACCESSMET( base, setBase )
	ACCESSMET( text, setText )
	ACCESSMET( button, setButton )
	ACCESSMET( shadow, setShadow )
	ACCESSMET( buttonText, setButtonText )
	ACCESSMET( brightText, setBrightText )
	ACCESSMET( highlight, setHighlight )
	ACCESSMET( highlightedText, setHighlightedText )
	ACCESSMET( linkColor, setLinkColor )
	ACCESSMET( activeTitleText, setActiveTitleText )
	ACCESSMET( inactiveTitleText, setInactiveTitleText )
	ACCESSMET( titleText, setTitleText )
	ACCESSMET( mdiButton, setMdiButton )
	ACCESSMET( frameInner, setFrameInner )
	ACCESSMET( activeTitleMarkerColor, setActiveTitleMarkerColor )
	ACCESSMET( groupBoxHeaderColor, setGroupBoxHeaderColor )
	ACCESSMET( popupBorderColor, setPopupBorderColor )
	ACCESSMET( placeholderText, setPlaceholderText )

	QColor iconColor() const;
	void setIconColor(const QColor& color);
	QColor iconDisabledColor() const;
	void setIconDisabledColor(const QColor& color);
	QColor iconAccentColor() const;
	void setIconAccentColor(const QColor& color);
	QColor iconRecordColor() const;
	void setIconRecordColor(const QColor& color);
	QColor iconWarningColor() const;
	void setIconWarningColor(const QColor& color);
	QColor iconErrorColor() const;
	void setIconErrorColor(const QColor& color);
	QColor iconInfoColor() const;
	void setIconInfoColor(const QColor& color);
	QColor scrollHandle() const;
	void setScrollHandle(const QColor& color);
	QColor scrollHandleHover() const;
	void setScrollHandleHover(const QColor& color);
	QColor scrollHandlePressed() const;
	void setScrollHandlePressed(const QColor& color);

#undef ACCESSMET

	QPalette palette() const;

private:
	QColor m_background;
	QColor m_windowText;
	QColor m_base;
	QColor m_text;
	QColor m_button;
	QColor m_shadow;
	QColor m_buttonText;
	QColor m_brightText;
	QColor m_highlight;
	QColor m_highlightedText;
};


} // namespace lmms::gui

#endif // LMMS_GUI_LMMS_PALETTE_H
