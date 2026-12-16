/*
 * ComboBox.cpp - implementation of LMMS combobox
 *
 * Copyright (c) 2006-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
 * Copyright (c) 2008-2009 Paul Giblock <pgib/at/users.sourceforge.net>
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


#include "ComboBox.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionFrame>
#include <QScreen>
#include <QVariant>

#include <algorithm>

#include "CaptionMenu.h"
#include "FontHelper.h"
#include "DeprecationHelper.h"

namespace lmms::gui
{
const int CB_ARROW_BTN_WIDTH = 18;


ComboBox::ComboBox( QWidget * _parent, const QString & _name ) :
	QWidget( _parent ),
	IntModelView( new ComboBoxModel( nullptr, QString(), true ), this ),
	m_menu( this ),
	m_pressed( false )
{
	if (!_name.isEmpty()) { setAccessibleName(_name); }
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	setAttribute(Qt::WA_Hover);
	m_menu.setObjectName(QStringLiteral("valueOptions"));
	resize(width(), sizeHint().height());

	connect( &m_menu, SIGNAL(triggered(QAction*)),
				this, SLOT(setItem(QAction*)));
	connect(&m_menu, &QMenu::aboutToHide, this, [this] {
		m_pressed = false;
		update();
	});

	setWindowTitle( _name );
	doConnections();
}

bool ComboBox::modernStyle() const
{
	return property("_lmms_comboModernStyle").toBool();
}

void ComboBox::setModernStyle(bool enabled)
{
	setProperty("_lmms_comboModernStyle", enabled);
	update();
}

bool ComboBox::event(QEvent* event)
{
	if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove
		|| event->type() == QEvent::HoverLeave || event->type() == QEvent::EnabledChange)
	{
		update();
	}
	return QWidget::event(event);
}




QSize ComboBox::sizeHint() const
{
	const QFontMetrics metrics(captionFont());
	const int height = qMax(DEFAULT_HEIGHT, metrics.height() + 6);
	// Only toolbars that opt in pay for content-based sizing. A dynamic
	// property is used instead of a data member so the widget layout does not
	// change for plugins built against this header.
	if (!property("_lmms_contentWidth").isValid())
	{
		return QSize(qMax(0, QWidget::sizeHint().width()), height);
	}

	const auto* comboModel = model();
	if (comboModel == nullptr || comboModel->size() == 0)
	{
		return QSize(CB_ARROW_BTN_WIDTH + 32, height);
	}

	int widestItem = 0;
	bool hasPixmap = false;
	for (int i = 0; i < comboModel->size(); ++i)
	{
		widestItem = std::max(widestItem,
			metrics.horizontalAdvance(comboModel->itemText(i)));
		hasPixmap = hasPixmap || comboModel->itemPixmap(i) != nullptr;
	}

	// 5 px left margin, 4 px right margin, and the arrow button.
	int width = widestItem + CB_ARROW_BTN_WIDTH + 9;
	if (hasPixmap)
	{
		// Pixmaps are scaled to 16 px height when painted.
		width += 16 + 3;
	}
	const auto fieldIcon = property("_lmms_fieldIcon").value<QPixmap>();
	if (!fieldIcon.isNull())
	{
		width += embed::logicalSize(fieldIcon).width() + 4;
	}
	return QSize(width, height);
}

QFont ComboBox::captionFont() const
{
	return adjustedToPixelSize(font(), DEFAULT_FONT_SIZE);
}

void ComboBox::setMinimumContentWidth(int width)
{
	setProperty("_lmms_contentWidth", width);
	setMinimumWidth(std::max(width, sizeHint().width()));
	// Keep toolbars from squeezing the combo below its content width; they
	// will move it into their overflow menu instead.
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void ComboBox::changeEvent(QEvent* event)
{
	QWidget::changeEvent(event);
	if (event->type() != QEvent::FontChange) { return; }
	if (const auto width = property("_lmms_contentWidth"); width.isValid())
	{
		setMinimumWidth(qMax(width.toInt(), sizeHint().width()));
	}
	updateGeometry();
	update();
}



void ComboBox::setFieldIcon(const QPixmap& icon)
{
	setProperty("_lmms_fieldIcon", icon);
	updateGeometry();
	update();
}


void ComboBox::selectNext()
{
	model()->setValue(model()->value() + 1);
}




void ComboBox::selectPrevious()
{
	model()->setValue(model()->value() - 1);
}



void ComboBox::contextMenuEvent( QContextMenuEvent * event )
{
	if( model() == nullptr || event->x() <= width() - CB_ARROW_BTN_WIDTH )
	{
		QWidget::contextMenuEvent( event );
		return;
	}

	CaptionMenu contextMenu( model()->displayName() );
	addDefaultActions( &contextMenu );
	contextMenu.exec( QCursor::pos() );
}




void ComboBox::mousePressEvent( QMouseEvent* event )
{
	if( model() == nullptr )
	{
		return;
	}

	const auto pos = position(event);

	if( event->button() == Qt::LeftButton && ! ( event->modifiers() & Qt::ControlModifier ) )
	{
		if (property("_lmms_fieldIcon").isValid() || pos.x() > width() - CB_ARROW_BTN_WIDTH)
		{
			m_pressed = true;
			update();
		}
		else if( event->button() == Qt::LeftButton )
		{
			selectNext();
			update();
		}
	}
	else if( event->button() == Qt::RightButton )
	{
		selectPrevious();
		update();
	}
	else
	{
		IntModelView::mousePressEvent( event );
	}
}

void ComboBox::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() != Qt::LeftButton || !m_pressed || m_menu.isVisible())
	{
		QWidget::mouseReleaseEvent(event);
		return;
	}
	if (!QRectF(rect()).contains(position(event)) || !model() || !model()->size())
	{
		m_pressed = false;
		update();
		return;
	}
	m_menu.clear();
	const bool modern = modernStyle();
	m_menu.setMinimumWidth(modern ? width() : 0);
	for (int index = 0; index < model()->size(); ++index)
	{
		const auto* pixmap = model()->itemPixmap(index);
		auto* action = m_menu.addAction(pixmap ? pixmap->pixmap() : QPixmap(), model()->itemText(index));
		action->setData(index);
		if (modern)
		{
			action->setCheckable(true);
			action->setChecked(index == model()->value());
		}
	}
	const auto below = mapToGlobal(QPoint(0, height()));
	const auto menuSize = m_menu.sizeHint();
	if (modern)
	{
		const auto available = screen()->availableGeometry();
		const auto above = mapToGlobal(QPoint(0, -menuSize.height()));
		m_menu.popup(below.y() + menuSize.height() > available.bottom() + 1 && above.y() >= available.top()
			? above : below);
	}
	else
	{
		m_menu.popup(screen()->geometry().contains(QRect(below, menuSize))
			? below : mapToGlobal(QPoint(width(), 0)));
	}
	event->accept();
}



void ComboBox::paintEvent( QPaintEvent * _pe )
{
	QPainter p( this );
	const bool modern = modernStyle();

	if (modern)
	{
		const QRectF plate = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
		QPainterPath shape;
		shape.addRoundedRect(plate, 6, 6);
		p.setRenderHint(QPainter::Antialiasing);
		p.fillPath(shape, isEnabled() ? palette().color(QPalette::Button) : QColor("#252b2f"));
		p.save();
		p.setClipPath(shape);
		const auto cursor = mapFromGlobal(QCursor::pos());
		const bool arrowSide = m_pressed || property("_lmms_fieldIcon").isValid()
			|| cursor.x() >= width() - CB_ARROW_BTN_WIDTH;
		if (isEnabled() && (underMouse() || m_pressed))
		{
			const QRect area = property("_lmms_fieldIcon").isValid() ? rect()
				: arrowSide ? QRect(width() - CB_ARROW_BTN_WIDTH, 0, CB_ARROW_BTN_WIDTH, height())
				: QRect(0, 0, width() - CB_ARROW_BTN_WIDTH, height());
			p.fillRect(area, m_pressed ? QColor(0, 0, 0, 36) : QColor(255, 255, 255, 38));
		}
		p.restore();
		const auto border = qApp->property("_lmms_popupBorderColor").value<QColor>();
		p.setPen(QPen(isEnabled() ? (border.isValid() ? border : QColor("#394147")) : QColor("#1b2023"), 1));
		p.drawPath(shape);
		p.setRenderHint(QPainter::Antialiasing, false);
	}
	else
	{
		const auto backgroundHeight = embed::logicalSize(m_background).height();
		if (backgroundHeight > 0 && height() > 4)
		{
			QBrush background(m_background);
			background.setTransform(QTransform::fromScale(1, qreal(height() - 4) / backgroundHeight));
			p.setBrushOrigin(2, 2);
			p.fillRect(2, 2, width() - 4, height() - 4, background);
			p.setBrushOrigin(0, 0);
		}

		QColor shadow = palette().shadow().color();
		QColor highlight = palette().highlight().color();

		shadow.setAlpha( 124 );
		highlight.setAlpha( 124 );

		// button-separator
		p.setPen( shadow );
		p.drawLine( width() - CB_ARROW_BTN_WIDTH - 1, 1, width() - CB_ARROW_BTN_WIDTH - 1, height() - 3 );

		p.setPen( highlight );
		p.drawLine( width() - CB_ARROW_BTN_WIDTH, 1, width() - CB_ARROW_BTN_WIDTH, height() - 3 );

		// Border
		QStyleOptionFrame opt;
		opt.initFrom( this );
		opt.state = QStyle::StateFlag::State_None;

		style()->drawPrimitive( QStyle::PE_Frame, &opt, &p, this );
	}

	const auto fieldIcon = property("_lmms_fieldIcon");
	if (modern || fieldIcon.isValid())
	{
		const int x = width() - CB_ARROW_BTN_WIDTH / 2;
		const int y = height() / 2;
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(QPen(isEnabled() ? textColor() : QColor("#7b858c"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		const QPoint chevron[] = {{x - 3, y - 2}, {x, y + 1}, {x + 3, y - 2}};
		p.drawPolyline(chevron, 3);
		p.setRenderHint(QPainter::Antialiasing, false);
	}
	else
	{
		const auto& arrow = m_pressed ? m_arrowSelected : m_arrow;
		p.drawPixmap(width() - CB_ARROW_BTN_WIDTH + 3, (height() - embed::logicalSize(arrow).height()) / 2, arrow);
	}

	if( model() && model()->size() > 0 )
	{
		auto textFont = captionFont();
		while (textFont.pixelSize() > 1 && QFontMetrics(textFont).height() > height() - 4)
		{
			textFont.setPixelSize(textFont.pixelSize() - 1);
		}
		p.setFont(textFont);
		p.setClipRect(QRect(4, 2, width() - CB_ARROW_BTN_WIDTH - 8, height() - 4));
		// Render the item icon at the height of the control instead of the old
		// hard 16 px cap: the note glyphs were illegible at that size.
		const auto* pixmapLoader = model()->currentData();
		const int iconHeight = qBound(icon::Small, height() - 6, icon::Medium);
		QPixmap pm = pixmapLoader ? pixmapLoader->pixmap(iconHeight, iconHeight) : QPixmap();
		int tx = 5;
		const auto prefix = fieldIcon.value<QPixmap>();
		if (!prefix.isNull())
		{
			const auto size = embed::logicalSize(prefix);
			p.drawPixmap(tx, (height() - size.height()) / 2, prefix);
			tx += size.width() + 4;
		}
		if( !pm.isNull() )
		{
			const auto size = embed::logicalSize(pm);
			p.drawPixmap(tx, (height() - size.height()) / 2, pm);
			tx += size.width() + 3;
		}
		const auto metrics = p.fontMetrics();
		const auto caption = metrics.elidedText(model()->currentText(), Qt::ElideRight,
			qMax(0, width() - CB_ARROW_BTN_WIDTH - tx - 5));
		const int baseline = (height() - metrics.height()) / 2 + metrics.ascent();
		if (!modern)
		{
			p.setPen(textShadowColor());
			p.drawText(tx + 1, baseline + 1, caption);
		}
		p.setPen(modern && !isEnabled() ? QColor("#7b858c") : textColor());
		p.drawText(tx, baseline, caption);
	}
}




QColor ComboBox::textColor() const
{
	const auto color = property("_lmms_comboTextColor").value<QColor>();
	return color.isValid() ? color : QColor(224, 224, 224);
}

void ComboBox::setTextColor(const QColor& color)
{
	setProperty("_lmms_comboTextColor", color);
	update();
}

QColor ComboBox::textShadowColor() const
{
	const auto color = property("_lmms_comboTextShadowColor").value<QColor>();
	return color.isValid() ? color : QColor(64, 64, 64);
}

void ComboBox::setTextShadowColor(const QColor& color)
{
	setProperty("_lmms_comboTextShadowColor", color);
	update();
}

void ComboBox::wheelEvent( QWheelEvent* event )
{
	if( model() )
	{
		event->accept();
		if (event->angleDelta().y() == 0) { return; }
		const int direction = (event->angleDelta().y() < 0 ? 1 : -1) * (event->inverted() ? -1 : 1);
		model()->setValue(model()->value() + direction);
		update();
		event->accept();
	}
}




void ComboBox::setItem( QAction* item )
{
	if( model() )
	{
		model()->setValue(item->data().toInt());
	}
}


} // namespace lmms::gui


