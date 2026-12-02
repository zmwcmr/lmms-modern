/*
 * WaveShaperControlDialog.cpp - control dialog for WaveShaper effect
 *
 * Copyright (c) 2014 Vesa Kivimäki <contact/dot/diizy/at/nbl/dot/fi>
 * Copyright (c) 2006-2008 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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



#include "WaveShaperControlDialog.h"
#include "WaveShaperControls.h"
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include "embed.h"
#include "FontHelper.h"
#include "Graph.h"
#include "Knob.h"
#include "PixmapButton.h"
#include "LedCheckBox.h"

namespace lmms::gui
{


WaveShaperControlDialog::WaveShaperControlDialog(
					WaveShaperControls * _controls ) :
	EffectControlDialog( _controls )
{
	setAutoFillBackground(true);

	auto waveGraph = new Graph(this, Graph::Style::LinearNonCyclic, 204, 205);
	waveGraph -> setModel( &_controls -> m_wavegraphModel );
	waveGraph -> setAutoFillBackground( true );
	QPalette pal;
	pal.setBrush( backgroundRole(),
			PLUGIN_NAME::getIconPixmap("wavegraph") );
	waveGraph->setPalette( pal );
	waveGraph->setGraphColor( QColor( 85, 204, 145 ) );
	waveGraph->setFixedSize(204, 205);

	auto inputKnob = new VolumeKnob(KnobType::Bright26, tr("INPUT"), SMALL_FONT_SIZE, this);
	inputKnob->setZeroDbfsPoint(1.f);
	inputKnob->setModel( &_controls->m_inputModel );
	inputKnob->setHintText( tr( "Input gain:" ) , "" );

	auto outputKnob = new VolumeKnob(KnobType::Bright26, tr("OUTPUT"), SMALL_FONT_SIZE, this);
	outputKnob->setZeroDbfsPoint(1.f);
	outputKnob->setModel( &_controls->m_outputModel );
	outputKnob->setHintText( tr( "Output gain:" ), "" );

	auto resetButton = new PixmapButton(this, tr("Reset wavegraph"));
	resetButton -> setActiveGraphic( PLUGIN_NAME::getIconPixmap( "reset_active" ) );
	resetButton -> setInactiveGraphic( PLUGIN_NAME::getIconPixmap( "reset_inactive" ) );
	resetButton->setToolTip(tr("Reset wavegraph"));

	auto smoothButton = new PixmapButton(this, tr("Smooth wavegraph"));
	smoothButton -> setActiveGraphic( PLUGIN_NAME::getIconPixmap( "smooth_active" ) );
	smoothButton -> setInactiveGraphic( PLUGIN_NAME::getIconPixmap( "smooth_inactive" ) );
	smoothButton->setToolTip(tr("Smooth wavegraph"));

	auto addOneButton = new PixmapButton(this, tr("Increase wavegraph amplitude by 1 dB"));
	addOneButton -> setActiveGraphic( PLUGIN_NAME::getIconPixmap( "add1_active" ) );
	addOneButton -> setInactiveGraphic( PLUGIN_NAME::getIconPixmap( "add1_inactive" ) );
	addOneButton->setToolTip(tr("Increase wavegraph amplitude by 1 dB"));

	auto subOneButton = new PixmapButton(this, tr("Decrease wavegraph amplitude by 1 dB"));
	subOneButton -> setActiveGraphic( PLUGIN_NAME::getIconPixmap( "sub1_active" ) );
	subOneButton -> setInactiveGraphic( PLUGIN_NAME::getIconPixmap( "sub1_inactive" ) );
	subOneButton->setToolTip(tr("Decrease wavegraph amplitude by 1 dB"));

	auto clipInputToggle = new LedCheckBox("Clip input", this, tr("Clip input"), LedCheckBox::LedColor::Green);
	clipInputToggle -> setModel( &_controls -> m_clipModel );
	clipInputToggle->setToolTip(tr("Clip input signal to 0 dB"));

	// The graph has a fixed design size, but the controls must have enough
	// room for larger system fonts and translated captions.
	auto* buttons = new QGridLayout;
	buttons->setSpacing(2);
	buttons->addWidget(addOneButton, 0, 0);
	buttons->addWidget(resetButton, 0, 1);
	buttons->addWidget(subOneButton, 1, 0);
	buttons->addWidget(smoothButton, 1, 1);
	buttons->addWidget(clipInputToggle, 2, 0, 1, 2);

	auto* controls = new QHBoxLayout;
	controls->setSpacing(8);
	controls->addWidget(inputKnob, 0, Qt::AlignTop);
	controls->addWidget(outputKnob, 0, Qt::AlignTop);
	controls->addLayout(buttons);
	controls->addStretch();

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(10, 6, 10, 6);
	layout->setSpacing(8);
	layout->addWidget(waveGraph, 0, Qt::AlignHCenter);
	layout->addLayout(controls);
	layout->setSizeConstraint(QLayout::SetFixedSize);

	connect( resetButton, SIGNAL (clicked () ),
			_controls, SLOT ( resetClicked() ) );
	connect( smoothButton, SIGNAL (clicked () ),
			_controls, SLOT ( smoothClicked() ) );
	connect( addOneButton, SIGNAL( clicked() ),
			_controls, SLOT( addOneClicked() ) );
	connect( subOneButton, SIGNAL( clicked() ),
			_controls, SLOT( subOneClicked() ) );
}


} // namespace lmms::gui
