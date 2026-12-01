/*
 * AccessibleNameSync.h - derive an accessible name from a widget's tooltip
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

#ifndef LMMS_GUI_ACCESSIBLE_NAME_SYNC_H
#define LMMS_GUI_ACCESSIBLE_NAME_SYNC_H

#include <QEvent>
#include <QObject>
#include <QWidget>

namespace lmms::gui
{

//! Gives widgets that only have a tooltip an accessible name as well, so screen
//! readers can announce every control. Installed on the application object.
class AccessibleNameSync : public QObject
{
public:
	explicit AccessibleNameSync(QObject* parent = nullptr) : QObject(parent) {}

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		// Tooltips are set in many places, sometimes before this filter exists,
		// so also catch the widget when it is first shown or polished.
		const auto type = event->type();
		if (type == QEvent::ToolTipChange || type == QEvent::Show
			|| type == QEvent::Polish || type == QEvent::PolishRequest)
		{
			if (auto* widget = qobject_cast<QWidget*>(watched))
			{
				if (widget->accessibleName().isEmpty() && !widget->toolTip().isEmpty())
				{
					widget->setAccessibleName(widget->toolTip());
				}
			}
		}
		return QObject::eventFilter(watched, event);
	}
};

} // namespace lmms::gui

#endif // LMMS_GUI_ACCESSIBLE_NAME_SYNC_H
