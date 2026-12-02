/*
 * MeterDialog.cpp - dialog for entering meter settings
 *
 * Copyright (c) 2008-2009 Tobias Doerffel <tobydox/at/users.sourceforge.net>
 * Copyright (c) 2006-2008 Danny McRae <khjklujn/at/yahoo.com>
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
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <algorithm>
#include <QVBoxLayout>

#include "MeterDialog.h"

#include "FontHelper.h"
#include "MeterModel.h"
#include "LcdSpinBox.h"

namespace lmms::gui
{

namespace
{

//! The time signature separator: a slash as tall as the LCD cells, so "4/4"
//! reads as one display instead of a text glyph floating between two LCDs.
class MeterSeparator : public QWidget
{
public:
	explicit MeterSeparator(QWidget* parent) : QWidget(parent)
	{
		// Fixed width, but never taller than the row: the LCDs define the row
		// height and a taller separator would push the caption down again.
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
		setFixedWidth(std::max(8, scaledFontSize(8)));
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);
		const qreal penWidth = std::max(1.6, height() / 9.0);
		painter.setPen(QPen(palette().color(QPalette::WindowText), penWidth,
			Qt::SolidLine, Qt::RoundCap));
		// Lean like a slash: bottom-left to top-right.
		const qreal inset = penWidth;
		painter.drawLine(QPointF(inset, height() - inset), QPointF(width() - inset, inset));
	}
};

} // namespace


MeterDialog::MeterDialog( QWidget * _parent, bool _simple ) :
	QWidget( _parent ),
	ModelView( nullptr, this )
{
	m_numerator = new LcdSpinBox(2, this, tr("Meter numerator"));
	m_denominator = new LcdSpinBox(2, this, tr("Meter denominator"));
	m_numerator->setToolTip(tr("Meter numerator"));
	m_denominator->setToolTip(tr("Meter denominator"));

	if (_simple)
	{
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
		auto layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(0);
		setToolTip(tr("Time signature"));

		auto digits = new QHBoxLayout;
		digits->setSpacing(2);
		digits->addStretch();
		digits->addWidget(m_numerator);

		// The separator must not be taller than the LCDs, otherwise the whole
		// widget grows and the toolbar, which centres its items, pushes the
		// caption below the labels of the neighbouring LCDs.
		m_separator = new MeterSeparator(this);
		digits->addWidget(m_separator);

		digits->addWidget(m_denominator);
		digits->addStretch();
		layout->addLayout(digits);

		m_caption = tr("TIME SIG");
		updateCaptionLayout();
		return;
	}

	auto vlayout = new QVBoxLayout(this);
	vlayout->setSpacing( 0 );
	vlayout->setContentsMargins(0, 0, 0, 0);

	auto num = new QWidget(this);
	auto num_layout = new QHBoxLayout(num);
	num_layout->setSpacing( 0 );
	num_layout->setContentsMargins(0, 0, 0, 0);


	num_layout->addWidget( m_numerator );

	num_layout->addSpacing( 5 );
	num_layout->addWidget(new QLabel(tr("Meter numerator"), num));
	num_layout->addStretch();

	auto den = new QWidget(this);
	auto den_layout = new QHBoxLayout(den);
	den_layout->setSpacing( 0 );
	den_layout->setContentsMargins(0, 0, 0, 0);

	den_layout->addWidget( m_denominator );
	den_layout->addSpacing( 5 );
	den_layout->addWidget(new QLabel(tr("Meter denominator"), den));
	den_layout->addStretch();


	vlayout->addSpacing( 3 );
	vlayout->addWidget( num );
	vlayout->addSpacing( 2 );
	vlayout->addWidget( den );
	vlayout->addStretch();
}







void MeterDialog::updateCaptionLayout()
{
	const auto captionSize = m_numerator->labelSize(m_caption);
	// An explicit minimum overrides the layout's minimum in a constrained
	// toolbar, so reserve enough room for both LCDs and the separator too.
	setMinimumWidth(std::max(captionSize.width(), layout()->minimumSize().width()));
	layout()->setContentsMargins(0, 0, 0, captionSize.height());
	update();
}

void MeterDialog::changeEvent(QEvent* event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange && !m_caption.isEmpty())
	{
		updateCaptionLayout();
	}
}

void MeterDialog::paintEvent(QPaintEvent* event)
{
	QWidget::paintEvent(event);
	if (!m_caption.isEmpty())
	{
		QPainter painter(this);
		m_numerator->drawLabel(painter, rect(), m_caption);
	}
}

void MeterDialog::modelChanged()
{
	auto mm = castModel<MeterModel>();
	m_numerator->setModel( &mm->numeratorModel() );
	m_denominator->setModel( &mm->denominatorModel() );
}


} // namespace lmms::gui
