/*
 * KeyboardFocusTracker.h - tell styles whether focus came from the keyboard
 *
 * Copyright (c) 2026 LMMS Developers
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

#ifndef LMMS_GUI_KEYBOARD_FOCUS_TRACKER_H
#define LMMS_GUI_KEYBOARD_FOCUS_TRACKER_H

#include <QEvent>
#include <QFocusEvent>
#include <QObject>
#include <QStyle>
#include <QWidget>

namespace lmms::gui
{

//! Marks widgets whose focus came from the keyboard with a dynamic property, so
//! the style can draw the focus ring for keyboard users only. A mouse click
//! focuses a button without painting the ring, which keeps the custom-painted
//! buttons and the dialog buttons consistent.
//!
//! The property is `lmmsKeyboardFocus` (bool).
class KeyboardFocusTracker : public QObject
{
public:
	explicit KeyboardFocusTracker(QObject* parent = nullptr) : QObject(parent) {}

	static constexpr auto propertyName = "lmmsKeyboardFocus";

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		auto* widget = qobject_cast<QWidget*>(watched);
		if (!widget) { return QObject::eventFilter(watched, event); }

		if (event->type() == QEvent::FocusIn)
		{
			const auto reason = static_cast<QFocusEvent*>(event)->reason();
			const bool keyboard = reason == Qt::TabFocusReason
				|| reason == Qt::BacktabFocusReason
				|| reason == Qt::ShortcutFocusReason;
			if (widget->property(propertyName).toBool() != keyboard)
			{
				widget->setProperty(propertyName, keyboard);
				// Qt caches stylesheet property selectors; repainting alone does
				// not update the border when the focus reason changes.
				widget->style()->unpolish(widget);
				widget->style()->polish(widget);
				widget->update();
			}
		}
		else if (event->type() == QEvent::FocusOut)
		{
			if (widget->property(propertyName).toBool())
			{
				widget->setProperty(propertyName, false);
				widget->style()->unpolish(widget);
				widget->style()->polish(widget);
				widget->update();
			}
		}
		return QObject::eventFilter(watched, event);
	}
};

} // namespace lmms::gui

#endif // LMMS_GUI_KEYBOARD_FOCUS_TRACKER_H
