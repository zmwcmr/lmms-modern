/*
 * SfzUiView.h - widget for ARIA/Sforzando instrument views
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

#ifndef LMMS_SFZ_UI_VIEW_H
#define LMMS_SFZ_UI_VIEW_H

#include <QHash>
#include <QWidget>

class QPainter;

#include "SfzUi.h"

namespace lmms::gui
{

/**
 * Draws a SfzUi and turns its controls into MIDI CC changes.
 *
 * The controls are bound to CC numbers which the SFZ reacts to through the
 * `*_oncc` opcodes, so everything the panel does is emit ccChanged().
 */
class SfzUiView : public QWidget
{
	Q_OBJECT
public:
	SfzUiView( const lmms::SfzUi & ui, const QHash<int, int> & initialValues,
			const QHash<int, QString> & ccLabels, QWidget * parent = nullptr );

	//! Shows a message on top of the view (missing file, load error, ...)
	void setOverlay( const QString & text, bool error = false );

	const lmms::SfzUi & ui() const { return m_ui; }

	int valueFor( int cc ) const { return m_values.value( cc, 0 ); }
	//! Moves a control, e.g. when the matching model changes
	void setValue( int cc, int value );

signals:
	void ccChanged( int cc, int value );

protected:
	void paintEvent( QPaintEvent * event ) override;
	void mousePressEvent( QMouseEvent * event ) override;
	void mouseMoveEvent( QMouseEvent * event ) override;
	void mouseReleaseEvent( QMouseEvent * event ) override;
	void wheelEvent( QWheelEvent * event ) override;
	bool event( QEvent * event ) override;

private:
	const lmms::SfzUi::Element * elementAt( const QPoint & pos ) const;
	int frameIndex( const lmms::SfzUi::Element & element ) const;
	void drawKnob( QPainter & painter, const lmms::SfzUi::Element & element );
	void drawSlider( QPainter & painter, const lmms::SfzUi::Element & element );
	void drawOptionMenu( QPainter & painter, const lmms::SfzUi::Element & element );
	void updateToolTip();

	lmms::SfzUi m_ui;
	QHash<int, int> m_values;
	QHash<int, QString> m_labels;

	QPoint m_pressPos;
	int m_dragParam = -1;
	int m_dragStartValue = 0;
	bool m_dragVertical = true;

	QString m_overlay;
	bool m_overlayError = false;
};

} // namespace lmms::gui

#endif // LMMS_SFZ_UI_VIEW_H
