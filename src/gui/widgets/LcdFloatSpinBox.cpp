/*
 * LcdFloatSpinBox.cpp - class LcdFloatSpinBox (LcdSpinBox for floats)
 *
 * Copyright (c) 2005-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
 * Copyright (c) 2008 Paul Giblock <pgllama/at/gmail.com>
 * Copyright (c) 2020 Martin Pavelek <he29.HS/at/gmail.com>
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

#include "LcdFloatSpinBox.h"

#include <cmath>

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QStyleOptionFrame>
#include <QVariant>
#include <QVBoxLayout>

#include "CaptionMenu.h"
#include "DeprecationHelper.h"
#include "embed.h"
#include "GuiApplication.h"
#include "InlineValueEditor.h"
#include "KeyboardShortcuts.h"
#include "MainWindow.h"
#include "lmms_math.h"

namespace lmms::gui
{


LcdFloatSpinBox::LcdFloatSpinBox(int numWhole, int numFrac, const QString& name, QWidget* parent) :
	QWidget(parent),
	FloatModelView(new FloatModel(0, 0, 0, 0, nullptr, name, true), this),
	m_wholeDisplay(numWhole, parent, name, false),
	m_fractionDisplay(numFrac, parent, name, true),
	m_mouseMoving(false),
	m_intStep(false),
	m_origMousePos(),
	m_displayOffset(0)
{
	layoutSetup();
}


LcdFloatSpinBox::LcdFloatSpinBox(int numWhole, int numFrac, const QString& style, const QString& name, QWidget* parent) :
	QWidget(parent),
	FloatModelView(new FloatModel(0, 0, 0, 0, nullptr, name, true), this),
	m_wholeDisplay(numWhole, style, parent, name, false),
	m_fractionDisplay(numFrac, style, parent, name, true),
	m_mouseMoving(false),
	m_intStep(false),
	m_origMousePos(),
	m_displayOffset(0)
{
	layoutSetup(style);
}


void LcdFloatSpinBox::layoutSetup(const QString &style)
{
	setAttribute(Qt::WA_Hover);
	setCursor(Qt::ArrowCursor);
	// The two displays form one input; let the parent receive hover and mouse
	// events even when the pointer is over a digit or the decimal separator.
	m_wholeDisplay.setAttribute(Qt::WA_TransparentForMouseEvents);
	m_fractionDisplay.setAttribute(Qt::WA_TransparentForMouseEvents);
	// Assemble the LCD parts
	auto lcdLayout = new QHBoxLayout();

	m_wholeDisplay.setSeamless(false, true);
	m_fractionDisplay.setSeamless(true, false);

	lcdLayout->addWidget(&m_wholeDisplay);

	auto dotLabel = new QLabel("", this);
	dotLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
	QPixmap dotPixmap(embed::getIconPixmap(QString("lcd_" + style + "_dot").toUtf8().constData()));
	dotLabel->setPixmap(dotPixmap.copy(0, 0, dotPixmap.size().width(), dotPixmap.size().height() / 2));
	lcdLayout->addWidget(dotLabel);

	lcdLayout->addWidget(&m_fractionDisplay);

	lcdLayout->setContentsMargins(0, 0, 0, 0);
	lcdLayout->setSpacing(0);

	auto outerLayout = new QVBoxLayout(this);
	outerLayout->addLayout(lcdLayout);
	outerLayout->setAlignment(lcdLayout, Qt::AlignHCenter);
	m_labelSpace = new QSpacerItem(0, 0, QSizePolicy::Fixed, QSizePolicy::Fixed);
	outerLayout->addSpacerItem(m_labelSpace);
	outerLayout->setContentsMargins(0, 0, 0, 0);
	outerLayout->setSpacing(0);
	outerLayout->setSizeConstraint(QLayout::SetFixedSize);
}

bool LcdFloatSpinBox::event(QEvent* event)
{
	if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove
		|| event->type() == QEvent::HoverLeave || event->type() == QEvent::EnabledChange)
	{
		const bool overValue = isEnabled() && (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove)
			&& m_wholeDisplay.geometry().united(m_fractionDisplay.geometry()).contains(
				position(static_cast<QHoverEvent*>(event)));
		setCursor(overValue ? Qt::SizeVerCursor : Qt::ArrowCursor);
		m_wholeDisplay.setInteractionHighlight(overValue);
		m_fractionDisplay.setInteractionHighlight(overValue);
		if (property("_lmms_lcdHovered").toBool() != overValue)
		{
			setProperty("_lmms_lcdHovered", overValue);
			QWidget::update();
		}
	}
	return QWidget::event(event);
}


void LcdFloatSpinBox::setLabel(const QString& label)
{
	m_label = label;
	updateLabelLayout();
}

void LcdFloatSpinBox::changeEvent(QEvent* event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange && m_labelSpace && !m_label.isEmpty())
	{
		updateLabelLayout();
	}
}

void LcdFloatSpinBox::updateLabelLayout()
{
	const auto size = m_wholeDisplay.labelSize(m_label);
	m_labelSpace->changeSize(size.width(), size.height(), QSizePolicy::Fixed, QSizePolicy::Fixed);
	layout()->invalidate();
	QWidget::update();
}

void LcdFloatSpinBox::update()
{
	const int digitValue = fastPow10f(m_fractionDisplay.numDigits());
	float value = model()->value();
	int fraction = std::abs(std::round((value - static_cast<int>(value)) * digitValue));
	if (fraction == digitValue)
	{
		value += std::copysign(1, value);
		fraction = 0;
	}
	m_wholeDisplay.setValue(value);
	m_fractionDisplay.setValue(fraction);

	QWidget::update();
}


void LcdFloatSpinBox::contextMenuEvent(QContextMenuEvent* event)
{
	CaptionMenu contextMenu(model()->displayName());
	addDefaultActions(&contextMenu);
	contextMenu.exec(QCursor::pos());
}


void LcdFloatSpinBox::mousePressEvent(QMouseEvent* event)
{
	const auto pos = position(event);

	// switch between integer and fractional step based on cursor position
	m_intStep = pos.x() <= m_wholeDisplay.geometry().right();

	if (event->button() == Qt::LeftButton &&
		!(event->modifiers() & KBD_COPY_MODIFIER) &&
		pos.y() < m_wholeDisplay.cellHeight() + 2)
	{
		m_mouseMoving = true;
		m_origMousePos = globalPosition(event);

		AutomatableModel *thisModel = model();
		if (thisModel)
		{
			thisModel->addJournalCheckPoint();
			thisModel->saveJournallingState(false);
		}
	}
	else
	{
		FloatModelView::mousePressEvent(event);
	}
}


void LcdFloatSpinBox::mouseMoveEvent(QMouseEvent* event)
{
	if (m_mouseMoving)
	{
		const auto globalPos = globalPosition(event);
		int dy = globalPos.y() - m_origMousePos.y();
		if (getGUI()->mainWindow()->isShiftPressed()) { dy = qBound(-4, dy/4, 4); }
		if (dy > 1 || dy < -1)
		{
			model()->setValue(model()->value() - dy / 2 * getStep());
			emit manualChange();
			m_origMousePos = globalPos;
		}
	}
}


void LcdFloatSpinBox::mouseReleaseEvent(QMouseEvent*)
{
	if (m_mouseMoving)
	{
		model()->restoreJournallingState();
		m_mouseMoving = false;
	}
}


void LcdFloatSpinBox::wheelEvent(QWheelEvent *event)
{
	// switch between integer and fractional step based on cursor position
	if (event->position().toPoint().x() <= m_wholeDisplay.geometry().right()) { m_intStep = true; }
	else { m_intStep = false; }

	event->accept();
	if (event->angleDelta().y() == 0) { return; }
	model()->setValue(model()->value() + ((event->angleDelta().y() > 0) ? 1 : -1) * getStep());
	emit manualChange();
}


void LcdFloatSpinBox::mouseDoubleClickEvent(QMouseEvent *)
{
	mouseReleaseEvent(nullptr);
	InlineValueEditor::showEditorWithHint(this, model(),
		InlineValueEditor::rangeHint(model()->minValue(), model()->maxValue()),
		{}, {}, m_fractionDisplay.numDigits(), m_wholeDisplay.geometry().bottom() + 1);
}


float LcdFloatSpinBox::getStep() const
{
	if (m_intStep) { return 1; }
	else { return model()->step<float>(); }
}


void LcdFloatSpinBox::paintEvent(QPaintEvent*)
{
	QPainter p(this);

	// Border
	QStyleOptionFrame opt;
	opt.initFrom(this);
	opt.state |= QStyle::State_Sunken;
	opt.state.setFlag(QStyle::State_MouseOver, isEnabled() && property("_lmms_lcdHovered").toBool());
	opt.rect = m_wholeDisplay.geometry().united(m_fractionDisplay.geometry());
	style()->drawPrimitive(QStyle::PE_Frame, &opt, &p, this);

	// Label
	if (!m_label.isEmpty())
	{
		m_wholeDisplay.drawLabel(p, rect(), m_label);
	}
}


} // namespace lmms::gui
