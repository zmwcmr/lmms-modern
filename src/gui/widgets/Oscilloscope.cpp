/*
 * Oscilloscope.cpp
 *
 * Copyright (c) 2005-2009 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>

#include "Oscilloscope.h"
#include "ControlHover.h"
#include "GuiApplication.h"
#include "FontHelper.h"
#include "MainWindow.h"
#include "AudioEngine.h"
#include "Engine.h"
#include "Song.h"
#include "embed.h"

namespace lmms::gui
{

namespace
{

constexpr int hintHorizontalPadding = 6;
constexpr int hintVerticalPadding = 5;

} // namespace


Oscilloscope::Oscilloscope( QWidget * _p ) :
	QWidget( _p ),
	m_background( embed::getIconPixmap( "output_graph" ) ),
	m_points( new QPointF[Engine::audioEngine()->framesPerPeriod()] ),
	m_active( false ),
	m_leftChannelColor(71, 253, 133),
	m_rightChannelColor(71, 253, 133),
	m_otherChannelsColor(71, 253, 133),
	m_clippingColor(255, 64, 64)
{
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	setCursor(Qt::PointingHandCursor);
	setActive( ConfigManager::inst()->value( "ui", "displaywaveform", "1").toInt() );

	const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
	m_buffer = new SampleFrame[frames];

	zeroSampleFrames(m_buffer, frames);


	setToolTip(tr("Oscilloscope"));
}




Oscilloscope::~Oscilloscope()
{
	delete[] m_buffer;
	delete[] m_points;
}




void Oscilloscope::updateAudioBuffer(const SampleFrame* buffer)
{
	if( !Engine::getSong()->isExporting() )
	{
		const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
		memcpy(m_buffer, buffer, sizeof(SampleFrame) * frames);
	}
}




void Oscilloscope::setActive( bool _active )
{
	m_active = _active;
	if( m_active )
	{
		connect( getGUI()->mainWindow(),
					SIGNAL(periodicUpdate()),
					this, SLOT(update()));
		connect( Engine::audioEngine(),
			SIGNAL(nextAudioBuffer(const lmms::SampleFrame*)),
			this, SLOT(updateAudioBuffer(const lmms::SampleFrame*)));
	}
	else
	{
		disconnect( getGUI()->mainWindow(),
					SIGNAL(periodicUpdate()),
					this, SLOT(update()));
		disconnect( Engine::audioEngine(),
			SIGNAL(nextAudioBuffer(const lmms::SampleFrame*)),
			this, SLOT(updateAudioBuffer(const lmms::SampleFrame*)));
		// we have to update (remove last waves),
		// because timer doesn't do that anymore
		update();
	}
}


QColor const & Oscilloscope::leftChannelColor() const
{
	return m_leftChannelColor;
}

void Oscilloscope::setLeftChannelColor(QColor const & leftChannelColor)
{
	m_leftChannelColor = leftChannelColor;
}

QColor const & Oscilloscope::rightChannelColor() const
{
	return m_rightChannelColor;
}

void Oscilloscope::setRightChannelColor(QColor const & rightChannelColor)
{
	m_rightChannelColor = rightChannelColor;
}

QColor const & Oscilloscope::otherChannelsColor() const
{
	return m_otherChannelsColor;
}

void Oscilloscope::setOtherChannelsColor(QColor const & otherChannelsColor)
{
	m_otherChannelsColor = otherChannelsColor;
}

QColor const & Oscilloscope::clippingColor() const
{
	return m_clippingColor;
}

void Oscilloscope::setClippingColor(QColor const & clippingColor)
{
	m_clippingColor = clippingColor;
}


QSize Oscilloscope::sizeHint() const
{
	const QFontMetrics metrics(auxiliaryFont(font()));
	return {qMax(embed::logicalSize(m_background).width(),
				metrics.horizontalAdvance(tr("Click to enable")) + 2 * hintHorizontalPadding),
			qMax(30, metrics.height() + 2 * hintVerticalPadding)};
}

void Oscilloscope::changeEvent(QEvent* event)
{
	QWidget::changeEvent(event);
	if (event->type() == QEvent::FontChange || event->type() == QEvent::LanguageChange)
	{
		updateGeometry();
		update();
	}
}

bool Oscilloscope::event(QEvent* event)
{
	if (event->type() == QEvent::Enter || event->type() == QEvent::Leave)
	{
		m_hovered = event->type() == QEvent::Enter;
		update();
	}
	return QWidget::event(event);
}

void Oscilloscope::paintEvent( QPaintEvent * )
{
	QPainter p( this );

	p.drawPixmap(rect(), m_background);

	if( m_active && !Engine::getSong()->isExporting() )
	{
		AudioEngine const * audioEngine = Engine::audioEngine();

		float masterOutput = audioEngine->masterGain();

		const f_cnt_t frames = audioEngine->framesPerPeriod();
		const SampleFrame peakValues = getAbsPeakValues(m_buffer, frames);

		auto const leftChannelClips = clips(peakValues.left() * masterOutput);
		auto const rightChannelClips = clips(peakValues.right() * masterOutput);
		const bool hasSignal = peakValues.left() > 0.0f || peakValues.right() > 0.0f;

		p.setRenderHint( QPainter::Antialiasing );

		// now draw all that stuff
		int w = width() - 4;
		const qreal xd = static_cast<qreal>(w) / frames;
		const qreal half_h = -(height() - 6) / 3.0 * static_cast<qreal>(masterOutput) - 1;
		int x_base = 2;
		const qreal y_base = height() / 2 - 0.5;

		qreal const width = 0.7;
		const auto drawChannel = [&](ch_cnt_t ch, const QColor& color)
		{
			for (auto frame = std::size_t{0}; frame < frames; ++frame)
			{
				sample_t const clippedSample = AudioEngine::clip(m_buffer[frame][ch]);
				m_points[frame] = QPointF(
					x_base + static_cast<qreal>(frame) * xd,
					y_base + ( static_cast<qreal>(clippedSample) * half_h ) );
			}
			if (m_neonGlow && isEnabled())
			{
				auto glow = color;
				glow.setAlphaF(color.alphaF() * 0.16);
				p.setPen(QPen(glow, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
				p.drawPolyline(m_points, frames);
			}
			p.setPen(QPen(color, width));
			p.drawPolyline( m_points, frames );
		};

		for (ch_cnt_t ch = 2; ch < DEFAULT_CHANNELS; ++ch)
		{
			drawChannel(ch, otherChannelsColor());
		}
		// At rest the two traces coincide. Drawing only the left trace also avoids a blue halo.
		if (hasSignal && !rightChannelClips)
		{
			drawChannel(1, rightChannelColor());
		}
		drawChannel(0, leftChannelClips ? clippingColor() : leftChannelColor());
		if (rightChannelClips)
		{
			drawChannel(1, clippingColor());
		}
	}
	else
	{
		p.setPen(m_hintTextColor);
		p.setFont(auxiliaryFont(font()));
		const auto hintRect = rect().adjusted(hintHorizontalPadding, hintVerticalPadding,
			-hintHorizontalPadding, -hintVerticalPadding);
		p.drawText(hintRect, Qt::AlignLeft | Qt::AlignBottom | Qt::TextSingleLine, tr("Click to enable"));
	}

	if (m_hovered && isEnabled())
	{
		drawControlHover(p, rect(), 5);
	}
}




void Oscilloscope::mousePressEvent( QMouseEvent * _me )
{
	if( _me->button() == Qt::LeftButton )
	{
		setActive( !m_active );
	}
}

bool Oscilloscope::clips(float level) const
{
	return level > 1.0f;
}


} // namespace lmms::gui
