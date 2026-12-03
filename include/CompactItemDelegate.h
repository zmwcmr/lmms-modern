/*
 * CompactItemDelegate.h - item delegate with a content-sized selection pill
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

#ifndef LMMS_GUI_COMPACT_ITEM_DELEGATE_H
#define LMMS_GUI_COMPACT_ITEM_DELEGATE_H

#include <QAbstractItemView>
#include <QColor>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTextDocument>
#include <QToolTip>

#include "KeyboardFocusTracker.h"

namespace lmms::gui
{

//! Draws the tree item content with a compact selection/hover pill instead of
//! filling the whole stretched column. Colours match the tree item rules in
//! data/themes/*/style.css.
class CompactItemDelegate : public QStyledItemDelegate
{
public:
	explicit CompactItemDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

	static void paintBranch(QPainter& painter, const QRect& rect, int indent, qreal angle,
		const QWidget& view, const QPoint& mousePos)
	{
		const bool rtl = view.isRightToLeft();
		const QPointF center(rtl ? rect.left() + indent / 2.0 : rect.right() + 1 - indent / 2.0,
			rect.y() + rect.height() / 2.0);
		const QRectF hoverRect(center.x() - 8, center.y() - 8, 16, 16);
		const bool hovered = view.isEnabled() && hoverRect.contains(mousePos);
		auto ink = view.palette().color(view.isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		if (hovered)
		{
			painter.setBrush(QColor(255, 255, 255, 38));
			painter.drawRoundedRect(hoverRect, 4, 4);
		}
		if (!hovered) { ink.setAlphaF(ink.alphaF() * 0.7); }
		painter.setBrush(ink);
		painter.translate(center);
		painter.rotate(rtl ? 180.0 - angle : angle);
		QPainterPath arrow;
		arrow.moveTo(-2, -3.5);
		arrow.lineTo(2.5, 0);
		arrow.lineTo(-2, 3.5);
		arrow.closeSubpath();
		painter.drawPath(arrow);
		painter.restore();
	}

	QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
	{
		const auto base = QStyledItemDelegate::sizeHint(option, index);
		return QSize(base.width(), qMax(20, QFontMetrics(option.font).height() + 4));
	}

	struct Layout
	{
		QRect pillRect;
		QRect iconRect;
		QRect textRect;
		QString text;
	};

	//! Computes the pill, icon and text rectangles. Exposed so the layout
	//! regression tests can verify that the last glyph still fits.
	Layout layoutFor(const QStyleOptionViewItem& option, const QModelIndex& index) const
	{
		QStyleOptionViewItem opt = option;
		initStyleOption(&opt, index);

		const auto metrics = QFontMetrics(opt.font);
		const int iconSize = opt.decorationSize.isValid() ? opt.decorationSize.width() : 16;
		const int margin = 4;
		const int gap = 6;

		const int iconWidth = opt.icon.isNull() ? 0 : iconSize + gap;
		const int maxPillWidth = opt.rect.width() - 4;
		const int maxTextWidth = qMax(0, maxPillWidth - 2 * margin - iconWidth - 2);

		QString text = opt.text;
		if (metrics.horizontalAdvance(text) > maxTextWidth)
		{
			text = metrics.elidedText(text, opt.textElideMode, maxTextWidth);
		}

		const int textWidth = metrics.horizontalAdvance(text);
		const int pillWidth = qMin(maxPillWidth, iconWidth + textWidth + 2 * margin + 2);
		const QRect pillRect(opt.rect.left() + 2, opt.rect.top() + 1, pillWidth, opt.rect.height() - 2);

		QRect iconRect;
		int textLeft = pillRect.left() + margin;
		if (!opt.icon.isNull())
		{
			iconRect = QRect(textLeft, opt.rect.center().y() - iconSize / 2, iconSize, iconSize);
			textLeft = iconRect.right() + gap;
		}

		const QRect textRect(textLeft, opt.rect.top(),
			qMax(0, pillWidth - 2 * margin - iconWidth), opt.rect.height());
		return {pillRect, iconRect, textRect, text};
	}

	bool helpEvent(QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option,
		const QModelIndex& index) override
	{
		if (!event || !view || !index.isValid()) { return false; }
		if (event->type() != QEvent::ToolTip)
		{
			return QStyledItemDelegate::helpEvent(event, view, option, index);
		}
		const auto layout = layoutFor(option, index);
		const auto name = index.data(Qt::DisplayRole).toString();
		auto tip = index.data(Qt::ToolTipRole).toString().trimmed();
		if (layout.text != name && tip != name)
		{
			tip = tip.isEmpty() ? name : name + QStringLiteral("\n\n") + tip;
		}
		if (!layout.pillRect.contains(event->pos()) || tip.isEmpty() || (tip == name && layout.text == name))
		{
			return false;
		}

		auto* viewport = view->viewport();
		QToolTip::showText(viewport->mapToGlobal(layout.pillRect.bottomLeft()),
			Qt::convertFromPlainText(tip, Qt::WhiteSpaceNormal), viewport, layout.pillRect);
		return true;
	}

	void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
	{
		QStyleOptionViewItem opt = option;
		initStyleOption(&opt, index);
		const auto layout = layoutFor(option, index);

		const bool selected = opt.state & QStyle::State_Selected;
		const bool hovered = opt.state & QStyle::State_MouseOver;

		painter->save();
		painter->setRenderHint(QPainter::Antialiasing);
		if (selected)
		{
			painter->setPen(Qt::NoPen);
			painter->setBrush(QColor(15, 92, 44));
			painter->drawRoundedRect(layout.pillRect, 4, 4);
		}
		if (hovered && (opt.state & QStyle::State_Enabled))
		{
			painter->setPen(Qt::NoPen);
			painter->setBrush(QColor(255, 255, 255, 38));
			painter->drawRoundedRect(layout.pillRect, 4, 4);
		}
		if (selected && opt.widget && opt.widget->hasFocus()
			&& opt.widget->property(KeyboardFocusTracker::propertyName).toBool())
		{
			painter->setBrush(Qt::NoBrush);
			painter->setPen(QPen(QColor(11, 213, 86), 1));
			painter->drawRoundedRect(layout.pillRect.adjusted(0, 0, -1, -1), 4, 4);
		}

		if (!opt.icon.isNull())
		{
			opt.icon.paint(painter, layout.iconRect, Qt::AlignCenter,
				selected ? QIcon::Selected : QIcon::Normal);
		}

		painter->setFont(opt.font);
		painter->setPen(opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
		painter->drawText(layout.textRect, Qt::AlignVCenter | Qt::AlignLeft, layout.text);
		painter->restore();
	}
};

} // namespace lmms::gui

#endif // LMMS_GUI_COMPACT_ITEM_DELEGATE_H
