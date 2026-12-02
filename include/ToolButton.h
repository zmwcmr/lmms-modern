/*
 * ToolButton.h - declaration of class toolButton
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

#ifndef LMMS_GUI_TOOL_BUTTON_H
#define LMMS_GUI_TOOL_BUTTON_H

#include <memory>

#include <QStyleOption>
#include <QToolButton>
#include <QVariantAnimation>
#include <QWidgetAction>

namespace lmms::gui
{

class ToolButton : public QToolButton
{
	Q_OBJECT
public:
	ToolButton(const QPixmap & _pixmap, const QString & _tooltip,
			QObject * _receiver=nullptr, const char * _slot=nullptr,
			QWidget * _parent=nullptr);

	inline ToolButton(QWidget * _parent) :
		QToolButton(_parent)
	{ }

	~ToolButton() override = default;

	void setHoverTransitionEnabled(bool enabled);

	//! @brief Return the style option this button would use to paint itself.
	//! Painters that composite the icon must reuse it so geometry and icon
	//! size stay identical to the button's own painting.
	QStyleOptionToolButton styleOption() const;

protected:
	bool event(QEvent* event) override;
	void paintEvent(QPaintEvent* event) override;

private:
	void animateHover(qreal target);

	std::unique_ptr<QVariantAnimation> m_hoverAnimation;
	//! Tracks Enter/Leave ourselves: QWidget::underMouse() reports a freshly
	//! shown widget under the cursor on Qt 6, which would start the fade at 1.
	bool m_hovered = false;

} ;

class ToolButtonAction : public QWidgetAction
{
public:
	ToolButtonAction(const QIcon& icon, const QString& text, QObject* parent);

protected:
	QWidget* createWidget(QWidget* parent) override;
};

} // namespace lmms::gui

#endif // LMMS_GUI_TOOL_BUTTON_H
