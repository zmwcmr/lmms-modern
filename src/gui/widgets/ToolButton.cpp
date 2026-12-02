/*
 * ToolButton.cpp - implementation of LMMS-tool-button for common (cool) look
 *
 * Copyright (c) 2005-2006 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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
 

#include <QEvent>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QToolBar>

#include "LmmsStyle.h"
#include "ToolButton.h"

namespace lmms::gui
{


ToolButton::ToolButton( const QPixmap & _pixmap, const QString & _tooltip,
			QObject * _receiver, const char * _slot,
			QWidget * _parent ) :
	QToolButton( _parent )
{
	setAutoFillBackground( false );

	if( _receiver != nullptr && _slot != nullptr )
	{
		connect( this, SIGNAL(clicked()), _receiver, _slot );
	}
	setToolTip(_tooltip);
	setIcon( _pixmap );
}

QStyleOptionToolButton ToolButton::styleOption() const
{
	QStyleOptionToolButton option;
	initStyleOption(&option);
	return option;
}

void ToolButton::setHoverTransitionEnabled(bool enabled)
{
	if (enabled == bool(m_hoverAnimation)) { return; }
	if (enabled)
	{
		m_hoverAnimation = std::make_unique<QVariantAnimation>(this);
		const qreal progress = isEnabled() && m_hovered ? 1.0 : 0.0;
		m_hoverAnimation->setStartValue(progress);
		m_hoverAnimation->setEndValue(progress);
		m_hoverAnimation->setEasingCurve(QEasingCurve::OutCubic);
		connect(m_hoverAnimation.get(), &QVariantAnimation::valueChanged, this, [this] { update(); });
		connect(m_hoverAnimation.get(), &QVariantAnimation::finished, this, qOverload<>(&ToolButton::update));
	}
	else
	{
		m_hoverAnimation.reset();
		update();
	}
}

bool ToolButton::event(QEvent* event)
{
	if (m_hoverAnimation)
	{
		switch (event->type())
		{
		case QEvent::Enter:
			m_hovered = true;
			animateHover(1.0);
			break;
		case QEvent::Leave:
			m_hovered = false;
			animateHover(0.0);
			break;
		case QEvent::Hide:
		case QEvent::EnabledChange:
			m_hoverAnimation->stop();
			m_hoverAnimation->setStartValue(0.0);
			m_hoverAnimation->setEndValue(0.0);
			break;
		default: break;
		}
	}
	return QToolButton::event(event);
}

void ToolButton::animateHover(qreal target)
{
	if (!isEnabled() || menu()) { return; }
	const auto current = m_hoverAnimation->currentValue().toReal();
	m_hoverAnimation->stop();
	const int duration = LmmsStyle::uiAnimationDuration(this, 100);
	const int remaining = qRound(duration * qAbs(target - current));
	m_hoverAnimation->setStartValue(remaining > 0 ? current : target);
	m_hoverAnimation->setEndValue(target);
	if (remaining > 0)
	{
		m_hoverAnimation->setDuration(remaining);
		m_hoverAnimation->start();
	}
}

void ToolButton::paintEvent(QPaintEvent* event)
{
	// Keep compositing for as long as the hover layer is visible, not only
	// while the animation runs. Falling back to QToolButton::paintEvent at the
	// end of the fade would draw the translucent hover plate only once, a
	// different brightness than the cross-faded result, and the button would
	// flicker.
	const qreal progress = m_hoverAnimation ? m_hoverAnimation->currentValue().toReal() : 0.0;
	if (!m_hoverAnimation || progress <= 0.0 || isDown() || !isEnabled()
		|| menu() || arrowType() != Qt::NoArrow)
	{
		QToolButton::paintEvent(event);
		return;
	}

	QStylePainter painter(this);
	QStyleOptionToolButton label;
	initStyleOption(&label);
	auto background = label;
	background.icon = QIcon{};
	background.text.clear();
	background.state &= ~QStyle::State_MouseOver;

	// Cross-fade the two faces instead of stacking the hover face on top of the
	// normal one: the plates are translucent, so stacking would end brighter
	// than the settled hover style and the button would flicker when the fade
	// finished.
	painter.save();
	painter.setOpacity(1.0 - progress);
	painter.drawComplexControl(QStyle::CC_ToolButton, background);
	painter.setOpacity(progress);
	background.state |= QStyle::State_MouseOver;
	painter.drawComplexControl(QStyle::CC_ToolButton, background);
	painter.restore();

	label.rect = style()->subControlRect(QStyle::CC_ToolButton, &label, QStyle::SC_ToolButton, this);
	painter.drawControl(QStyle::CE_ToolButtonLabel, label);
}


ToolButtonAction::ToolButtonAction(const QIcon& icon, const QString& text, QObject* parent) :
	QWidgetAction(parent)
{
	setIcon(icon);
	setText(text);
}

QWidget* ToolButtonAction::createWidget(QWidget* parent)
{
	auto* toolbar = qobject_cast<QToolBar*>(parent);
	// Overflow menus display the same action as an ordinary menu item.
	if (!toolbar) { return nullptr; }

	auto* button = new ToolButton(toolbar);
	button->setAutoRaise(true);
	// Reachable with Tab for keyboard users, but not focused by a click, so the
	// focus ring stays a keyboard affordance.
	button->setFocusPolicy(Qt::TabFocus);
	button->setIconSize(toolbar->iconSize());
	button->setToolButtonStyle(toolbar->toolButtonStyle());
	button->setDefaultAction(this);
	button->setHoverTransitionEnabled(true);
	connect(toolbar, &QToolBar::iconSizeChanged, button, &ToolButton::setIconSize);
	connect(toolbar, &QToolBar::toolButtonStyleChanged, button, &ToolButton::setToolButtonStyle);
	connect(button, &ToolButton::triggered, toolbar, &QToolBar::actionTriggered);
	return button;
}

} // namespace lmms::gui
