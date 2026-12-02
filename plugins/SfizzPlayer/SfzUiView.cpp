/*
 * SfzUiView.cpp - widget for ARIA/Sforzando instrument views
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

#include "SfzUiView.h"

#include <QDesktopServices>
#include <QHelpEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace lmms::gui
{

namespace
{

constexpr int MidiMax = 127;

QFont scaledFont( const QFont & base, const QString & fontSpec )
{
	QFont font = base;
	const qreal factor = fontSpec.compare( QStringLiteral( "Small" ), Qt::CaseInsensitive ) == 0
		? 0.85
		: fontSpec.compare( QStringLiteral( "Big" ), Qt::CaseInsensitive ) == 0
			? 1.35
			: 1.0;
	if( factor != 1.0 )
	{
		if( font.pixelSize() > 0 )
		{
			font.setPixelSize( qMax( 1, qRound( font.pixelSize() * factor ) ) );
		}
		else if( font.pointSizeF() > 0 )
		{
			font.setPointSizeF( font.pointSizeF() * factor );
		}
	}
	return font;
}

} // namespace


SfzUiView::SfzUiView( const lmms::SfzUi & ui, const QHash<int, int> & initialValues,
		const QHash<int, QString> & ccLabels, QWidget * parent ) :
	QWidget( parent ),
	m_ui( ui ),
	m_values( initialValues ),
	m_labels( ccLabels )
{
	setObjectName( QStringLiteral( "sfizzUiView" ) );
	setFixedSize( m_ui.size() );
	setFocusPolicy( Qt::StrongFocus );
}




void SfzUiView::setOverlay( const QString & text, bool error )
{
	m_overlay = text;
	m_overlayError = error;
	update();
}




const lmms::SfzUi::Element * SfzUiView::elementAt( const QPoint & pos ) const
{
	const auto & elements = m_ui.elements();
	for( auto it = elements.crbegin(); it != elements.crend(); ++it )
	{
		if( it->type == SfzUi::Element::Type::Text
				|| it->type == SfzUi::Element::Type::Image )
		{
			continue;
		}
		if( it->rect.contains( pos ) ) { return &( *it ); }
	}
	return nullptr;
}




void SfzUiView::setValue( int cc, int value )
{
	if( cc < 0 || cc > MidiMax ) { return; }

	value = std::clamp( value, 0, MidiMax );
	if( m_values.value( cc, 0 ) == value ) { return; }

	m_values.insert( cc, value );
	update();
	emit ccChanged( cc, value );
}




int SfzUiView::frameIndex( const lmms::SfzUi::Element & element ) const
{
	const int frames = qMax( 1, element.frames );
	if( frames == 1 ) { return 0; }

	const int value = std::clamp( m_values.value( element.param, 0 ), 0, MidiMax );
	return static_cast<int>( std::lround( value / qreal( MidiMax ) * ( frames - 1 ) ) );
}




void SfzUiView::paintEvent( QPaintEvent * )
{
	QPainter painter( this );
	painter.setRenderHint( QPainter::SmoothPixmapTransform );

	// Never leave the panel black when a library has no (or a broken)
	// background image
	painter.fillRect( rect(), palette().color( QPalette::Window ) );

	for( const auto & element : m_ui.elements() )
	{
		switch( element.type )
		{
		case SfzUi::Element::Type::Image:
			painter.drawPixmap( element.rect, element.pixmap );
			break;

		case SfzUi::Element::Type::Text:
		{
			painter.setFont( scaledFont( font(), element.fontSpec ) );
			painter.setPen( element.textColor );
			const int flags = Qt::AlignVCenter
				| ( element.alignment.compare( QStringLiteral( "left" ),
							Qt::CaseInsensitive ) == 0
					? Qt::AlignLeft
					: element.alignment.compare( QStringLiteral( "right" ),
							Qt::CaseInsensitive ) == 0
						? Qt::AlignRight
						: Qt::AlignHCenter );
			painter.drawText( element.rect, flags,
					painter.fontMetrics().elidedText( element.text,
							Qt::ElideRight, element.rect.width() ) );
			break;
		}

		case SfzUi::Element::Type::Knob:
			drawKnob( painter, element );
			break;

		case SfzUi::Element::Type::Slider:
			drawSlider( painter, element );
			break;

		case SfzUi::Element::Type::OnOffButton:
		{
			const int frames = qMax( 1, element.frames );
			const int index = frames > 1
				? ( m_values.value( element.param, 0 ) >= 64 ? frames - 1 : 0 )
				: 0;
			const int frameHeight = element.pixmap.height() / frames;
			painter.drawPixmap( element.rect, element.pixmap,
					QRect( 0, index * frameHeight,
						element.pixmap.width(), frameHeight ) );
			break;
		}

		case SfzUi::Element::Type::OptionMenu:
			drawOptionMenu( painter, element );
			break;

		case SfzUi::Element::Type::CommandButton:
			if( !element.pixmap.isNull() )
			{
				painter.drawPixmap( element.rect, element.pixmap );
			}
			break;
		}
	}

	if( !m_overlay.isEmpty() )
	{
		painter.fillRect( rect(), QColor( 0, 0, 0, 180 ) );
		painter.setFont( scaledFont( font(), QStringLiteral( "Big" ) ) );
		painter.setPen( m_overlayError ? QColor( 235, 110, 110 ) : QColor( 225, 230, 236 ) );
		// The ARIA panel is often wider than the instrument window, which
		// clips it; keep the message at the top left so it stays visible.
		const int wrapWidth = qMin( width() - 24, 360 );
		painter.drawText( QRect( 12, 12, wrapWidth, height() - 24 ),
				Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_overlay );
	}
}




void SfzUiView::drawKnob( QPainter & painter, const lmms::SfzUi::Element & element )
{
	if( element.pixmap.isNull() ) { return; }

	const int frames = qMax( 1, element.frames );
	const int frameHeight = element.pixmap.height() / frames;
	const int index = frameIndex( element );

	painter.drawPixmap( element.rect, element.pixmap,
			QRect( 0, index * frameHeight, element.pixmap.width(), frameHeight ) );
}




void SfzUiView::drawSlider( QPainter & painter, const lmms::SfzUi::Element & element )
{
	const int value = std::clamp( m_values.value( element.param, 0 ), 0, MidiMax );

	if( !element.background.isNull() )
	{
		painter.drawPixmap( element.rect, element.background );
	}

	if( element.pixmap.isNull() ) { return; }

	const qreal dpr = element.pixmap.devicePixelRatio();
	const QSize handleSize( qRound( element.pixmap.width() / dpr ),
			qRound( element.pixmap.height() / dpr ) );
	const qreal ratio = value / qreal( MidiMax );

	QRect handle;
	if( element.vertical )
	{
		const int travel = qMax( 0, element.rect.height() - handleSize.height() );
		handle = QRect( element.rect.x() + ( element.rect.width() - handleSize.width() ) / 2,
				element.rect.y() + qRound( ( 1.0 - ratio ) * travel ),
				handleSize.width(), handleSize.height() );
	}
	else
	{
		const int travel = qMax( 0, element.rect.width() - handleSize.width() );
		handle = QRect( element.rect.x() + qRound( ratio * travel ),
				element.rect.y() + ( element.rect.height() - handleSize.height() ) / 2,
				handleSize.width(), handleSize.height() );
	}

	painter.drawPixmap( handle, element.pixmap );
}




void SfzUiView::drawOptionMenu( QPainter & painter, const lmms::SfzUi::Element & element )
{
	const int value = std::clamp( m_values.value( element.param, 0 ), 0, MidiMax );

	// Pick the option the current CC value is closest to
	QString current = element.options.first().first;
	int bestDistance = MidiMax + 1;
	for( const auto & option : element.options )
	{
		const int distance = qAbs( option.second - value );
		if( distance < bestDistance )
		{
			bestDistance = distance;
			current = option.first;
		}
	}

	painter.fillRect( element.rect, QColor( 0, 0, 0, 90 ) );
	painter.setPen( QColor( 255, 255, 255, 60 ) );
	painter.drawRect( element.rect.adjusted( 0, 0, -1, -1 ) );

	painter.setFont( scaledFont( font(), element.fontSpec ) );
	painter.setPen( element.textColor );
	painter.drawText( element.rect.adjusted( 4, 0, -4, 0 ),
			Qt::AlignCenter, painter.fontMetrics().elidedText(
					current, Qt::ElideRight, element.rect.width() - 8 ) );
}




void SfzUiView::mousePressEvent( QMouseEvent * event )
{
	if( event->button() != Qt::LeftButton ) { return; }

	const lmms::SfzUi::Element * element = elementAt( event->pos() );
	if( element == nullptr ) { return; }

	switch( element->type )
	{
	case SfzUi::Element::Type::Knob:
		m_dragParam = element->param;
		m_dragStartValue = std::clamp( m_values.value( element->param, 0 ), 0, MidiMax );
		m_dragVertical = element->vertical;
		m_pressPos = event->pos();
		setCursor( m_dragVertical ? Qt::SizeVerCursor : Qt::SizeHorCursor );
		break;

	case SfzUi::Element::Type::Slider:
	{
		const int travel = element->vertical
			? qMax( 1, element->rect.height() )
			: qMax( 1, element->rect.width() );
		const int position = element->vertical
			? event->pos().y() - element->rect.y()
			: event->pos().x() - element->rect.x();
		const qreal ratio = element->vertical
			? 1.0 - position / qreal( travel )
			: position / qreal( travel );
		setValue( element->param,
				qBound( 0, qRound( ratio * MidiMax ), MidiMax ) );

		m_dragParam = element->param;
		m_dragStartValue = std::clamp( m_values.value( element->param, 0 ), 0, MidiMax );
		m_dragVertical = element->vertical;
		m_pressPos = event->pos();
		break;
	}

	case SfzUi::Element::Type::OnOffButton:
		setValue( element->param,
				m_values.value( element->param, 0 ) >= 64 ? 0 : MidiMax );
		break;

	case SfzUi::Element::Type::OptionMenu:
	{
		QMenu menu( this );
		for( int i = 0; i < element->options.size(); ++i )
		{
			QAction * action = menu.addAction( element->options.at( i ).first );
			connect( action, &QAction::triggered, this,
					[this, cc = element->param, value = element->options.at( i ).second] {
						setValue( cc, value );
					} );
		}
		menu.exec( event->globalPos() );
		break;
	}

	case SfzUi::Element::Type::CommandButton:
		if( element->command.compare( QStringLiteral( "launch_url" ),
					Qt::CaseInsensitive ) == 0
				&& !element->data0.isEmpty() )
		{
			QDesktopServices::openUrl( QUrl( element->data0 ) );
		}
		break;

	default:
		break;
	}
}




void SfzUiView::mouseMoveEvent( QMouseEvent * event )
{
	if( m_dragParam < 0 )
	{
		const lmms::SfzUi::Element * element = elementAt( event->pos() );
		setCursor( element == nullptr ? Qt::ArrowCursor : Qt::PointingHandCursor );
		return;
	}

	const int delta = m_dragVertical
		? m_pressPos.y() - event->pos().y()
		: event->pos().x() - m_pressPos.x();

	// A full sweep of ~150 px covers the whole CC range
	setValue( m_dragParam, qBound( 0, m_dragStartValue
				+ static_cast<int>( std::lround( delta * MidiMax / 150.0 ) ), MidiMax ) );
}




void SfzUiView::mouseReleaseEvent( QMouseEvent * )
{
	m_dragParam = -1;
	setCursor( Qt::ArrowCursor );
}




void SfzUiView::wheelEvent( QWheelEvent * event )
{
	// QWheelEvent::pos() is gone in Qt 6; position() exists since 5.14.
	const lmms::SfzUi::Element * element = elementAt( event->position().toPoint() );
	if( element == nullptr || element->param < 0 )
	{
		event->ignore();
		return;
	}

	const int steps = event->angleDelta().y() / 120;
	if( steps == 0 ) { return; }

	setValue( element->param,
			m_values.value( element->param, 0 ) + steps );
	event->accept();
}




void SfzUiView::updateToolTip()
{
	const QPoint pos = mapFromGlobal( QCursor::pos() );
	const lmms::SfzUi::Element * element = elementAt( pos );
	if( element == nullptr || element->param < 0 )
	{
		QToolTip::hideText();
		return;
	}

	const QString label = m_labels.value( element->param,
			tr( "CC %1" ).arg( element->param ) );
	const int value = m_values.value( element->param, 0 );

	if( element->type == SfzUi::Element::Type::OptionMenu )
	{
		QString current;
		int bestDistance = MidiMax + 1;
		for( const auto & option : element->options )
		{
			const int distance = qAbs( option.second - value );
			if( distance < bestDistance )
			{
				bestDistance = distance;
				current = option.first;
			}
		}
		QToolTip::showText( QCursor::pos(), label + QStringLiteral( ": " ) + current, this );
		return;
	}

	QToolTip::showText( QCursor::pos(),
			QStringLiteral( "%1: %2" ).arg( label ).arg( value ), this );
}




bool SfzUiView::event( QEvent * event )
{
	if( event->type() == QEvent::ToolTip )
	{
		// The element under the cursor decides whether a tip is shown
		if( auto * helpEvent = dynamic_cast<QHelpEvent *>( event ) )
		{
			const lmms::SfzUi::Element * element = elementAt( helpEvent->pos() );
			if( element == nullptr || element->param < 0 )
			{
				QToolTip::hideText();
			}
			else
			{
				updateToolTip();
				return true;
			}
		}
		return true;
	}

	return QWidget::event( event );
}

} // namespace lmms::gui
