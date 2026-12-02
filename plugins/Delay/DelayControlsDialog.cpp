/*
 * delaycontrolsdialog.cpp - definition of DelayControlsDialog class.
 *
 * Copyright (c) 2014 David French <dave/dot/french3/at/googlemail/dot/com>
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

#include "AutomatableModel.h"
#include "DelayControlsDialog.h"
#include "DelayControls.h"
#include "DeprecationHelper.h"
#include "FontHelper.h"
#include "TempoSyncKnob.h"
#include "../Eq/EqFader.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

namespace lmms::gui
{


DelayControlsDialog::DelayControlsDialog( DelayControls *controls ) :
	EffectControlDialog( controls )
{
	setAutoFillBackground( true );

	auto sampleDelayKnob = new TempoSyncKnob(KnobType::Bright26, tr("DELAY"), SMALL_FONT_SIZE, this);
	sampleDelayKnob->setModel( &controls->m_delayTimeModel );
	sampleDelayKnob->setHintText(tr("Delay time:"), " s");

	auto feedbackKnob = new VolumeKnob(KnobType::Bright26, tr("FDBK"), SMALL_FONT_SIZE, this);
	feedbackKnob->setZeroDbfsPoint(1.f);
	feedbackKnob->setModel( &controls->m_feedbackModel);
	feedbackKnob->setHintText(tr("Feedback amount:"), "");

	auto lfoFreqKnob = new TempoSyncKnob(KnobType::Bright26, tr("RATE"), SMALL_FONT_SIZE, this);
	lfoFreqKnob->setModel( &controls->m_lfoTimeModel );
	lfoFreqKnob->setHintText(tr("LFO frequency:"), " s");

	auto lfoAmtKnob = new TempoSyncKnob(KnobType::Bright26, tr("AMNT"), SMALL_FONT_SIZE, this);
	lfoAmtKnob->setModel( &controls->m_lfoAmountModel );
	lfoAmtKnob->setHintText(tr("LFO amount:"), " s");

	auto outFader
		= new EqFader(&controls->m_outGainModel, tr("Out gain"), this, &controls->m_outPeakL, &controls->m_outPeakR);
	outFader->setMaximumHeight( 196 );
	outFader->setDisplayConversion( false );
	outFader->setHintText(tr("Gain:"), " dBFS");

	auto pad = new XyPad(this, &controls->m_feedbackModel, &controls->m_delayTimeModel);
	pad->setMinimumSize(100, 100);
	pad->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	auto* leftLayout = new QVBoxLayout;
	leftLayout->setSpacing(2);
	leftLayout->addWidget(sampleDelayKnob, 0, Qt::AlignHCenter);
	leftLayout->addWidget(feedbackKnob, 0, Qt::AlignHCenter);
	auto* lfoLabel = new QLabel(tr("LFO"), this);
	lfoLabel->setFont(auxiliaryFont(lfoLabel->font()));
	leftLayout->addWidget(lfoLabel, 0, Qt::AlignHCenter);
	leftLayout->addWidget(lfoFreqKnob, 0, Qt::AlignHCenter);
	leftLayout->addWidget(lfoAmtKnob, 0, Qt::AlignHCenter);
	leftLayout->addStretch();

	auto* rightLayout = new QVBoxLayout;
	rightLayout->addWidget(outFader, 1, Qt::AlignHCenter);

	auto* mainLayout = new QHBoxLayout(this);
	mainLayout->setContentsMargins(8, 6, 8, 6);
	mainLayout->setSpacing(6);
	mainLayout->addLayout(leftLayout);
	mainLayout->addWidget(pad, 1);
	mainLayout->addLayout(rightLayout);

	setMinimumSize(300, 208);
	adjustSize();
}




XyPad::XyPad(QWidget *parent, FloatModel *xModel, FloatModel *yModel) :
	QWidget( parent ),
	m_xModel( xModel ),
	m_yModel( yModel ),
	m_acceptInput( false )
{
	connect( m_xModel, SIGNAL( dataChanged() ) , this, SLOT( update() ) );
	connect( m_yModel, SIGNAL( dataChanged() ) , this, SLOT( update() ) );
}




void XyPad::paintEvent(QPaintEvent *event)
{
	QPainter painter( this );
		// Draw the grid in the pad itself so it follows its actual geometry.
		painter.fillRect(rect(), QColor(13, 16, 19));
		for (int i = 0; i <= 10; ++i)
		{
			painter.setPen(i == 5 ? QColor(39, 100, 70) : QColor(48, 54, 60));
			const int x = i * (width() - 1) / 10;
			const int y = i * (height() - 1) / 10;
			painter.drawLine(x, 0, x, height() - 1);
			painter.drawLine(0, y, width() - 1, y);
		}
		//Draw Frequecy maker lines
		painter.setPen( QPen( QColor( 200, 200, 200, 200 ), 8, Qt::SolidLine, Qt::RoundCap, Qt::BevelJoin ) );
		painter.setRenderHint( QPainter::Antialiasing, true );

		float xRange = m_xModel->maxValue() - m_xModel->minValue();
		float xInc = xRange / width();
		int xPos = ( m_xModel->value() - m_xModel->minValue() ) / xInc;

		float yRange = m_yModel->maxValue() - m_yModel->minValue();
		float yInc = yRange / height();
		int yPos = ( m_yModel->value() - m_yModel->minValue() ) / yInc;

		painter.drawPoint( xPos, yPos );
}




void XyPad::mousePressEvent(QMouseEvent *event)
{
	m_acceptInput = true;
}




void XyPad::mouseReleaseEvent(QMouseEvent *event)
{
	m_acceptInput = false;
}




void XyPad::mouseMoveEvent(QMouseEvent *event)
{
	const auto pos = position(event);

	if (m_acceptInput && (pos.x() >= 0) && (pos.x() < width())
		&& (pos.y() >= 0) && (pos.y() < height()))
	{
		//set xmodel
		float xRange = m_xModel->maxValue() - m_xModel->minValue();
		float xInc = xRange / width();
		m_xModel->setValue(m_xModel->minValue() + (pos.x() * xInc));

		//set ymodel
		float yRange = m_yModel->maxValue() - m_yModel->minValue();
		float yInc = yRange / height();
		m_yModel->setValue(m_yModel->minValue() + (pos.y() * yInc));
	}
}


} // namespace lmms::gui
