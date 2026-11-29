/*
 * Sfizz.cpp - SFZ instrument player powered by the embedded sfizz engine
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

#include "Sfizz.h"

#include <algorithm>

#include <QDir>
#include <QDomElement>
#include <QFileInfo>
#include <QMetaObject>
#include <QString>

#include <sfizz.h>

#include "AudioEngine.h"
#include "Engine.h"
#include "InstrumentPlayHandle.h"
#include "InstrumentTrack.h"
#include "LmmsCommonMacros.h"
#include "NotePlayHandle.h"
#include "Song.h"

#include "SfizzView.h"
#include "SfzUi.h"
#include "embed.h"
#include "plugin_export.h"

namespace lmms
{

extern "C"
{

Plugin::Descriptor PLUGIN_EXPORT sfizzplayer_plugin_descriptor =
{
	LMMS_STRINGIFY( PLUGIN_NAME ),
	"SFZ Player",
	QT_TRANSLATE_NOOP( "PluginBrowser",
				"SFZ instrument player powered by sfizz" ),
	"LMMS contributors",
	0x0100,
	Plugin::Type::Instrument,
	new PluginPixmapLoader( "logo" ),
	"sfz",
	nullptr,
} ;

}


namespace
{

//! Largest block size sfizz can be configured with (see sfizz Config.h)
constexpr int MaxSfizzBlockSize = 8192;

} // namespace


SfizzInstrument::SfizzInstrument( InstrumentTrack * _instrument_track ) :
	Instrument( _instrument_track, &sfizzplayer_plugin_descriptor, nullptr,
				Flag::IsSingleStreamed | Flag::IsNotBendable ),
	m_synth( sfizz_create_synth() ),
	m_synthBlockSize( 0 ),
	m_status(),
	m_statusError( false ),
	m_gainModel( 0.f, -24.f, 12.f, 0.1f, this, tr( "Gain" ) ),
	m_voicesModel( 64.f, 1.f, 256.f, 1.f, this, tr( "Voices" ) ),
	m_defaultVolumeDb( 0.f ),
	m_appliedGainDb( 0.f ),
	m_sustainPedal( false ),
	m_engineParametersDirty( false )
{
	m_status = tr( "No SFZ file loaded" );

	for( auto & value : m_controlValues )
	{
		value.store( 0, std::memory_order_relaxed );
	}
	m_controlDirty[0].store( 0, std::memory_order_relaxed );
	m_controlDirty[1].store( 0, std::memory_order_relaxed );

	// Allocate the render buffers up front so that the audio thread does not
	// have to allocate when the first block arrives.
	ensureBuffers( Engine::audioEngine()->framesPerPeriod() );
	applySampleRateAndBlockSize();

	{
		QMutexLocker lock( &m_synthMutex );

		// sfizz_set_volume() takes dB and its own default is well below 0 dB, so
		// the knob is an offset on top of that instead of an absolute value.
		m_defaultVolumeDb = sfizz_get_volume( m_synth );
		m_appliedGainDb = m_gainModel.value();
		sfizz_set_volume( m_synth, m_defaultVolumeDb + m_appliedGainDb );
		sfizz_set_num_voices( m_synth, static_cast<int>( m_voicesModel.value() ) );
	}

	connect( &m_voicesModel, SIGNAL( dataChanged() ),
				this, SLOT( updateVoices() ) );
	connect( Engine::audioEngine(), SIGNAL( sampleRateChanged() ),
				this, SLOT( syncEngineParameters() ) );

	auto * iph = new InstrumentPlayHandle( this, _instrument_track );
	Engine::audioEngine()->addPlayHandle( iph );
}




SfizzInstrument::~SfizzInstrument()
{
	Engine::audioEngine()->removePlayHandlesOfTypes( instrumentTrack(),
				PlayHandle::Type::NotePlayHandle
				| PlayHandle::Type::InstrumentPlayHandle );

	QMutexLocker lock( &m_synthMutex );
	sfizz_free( m_synth );
	m_synth = nullptr;
}




void SfizzInstrument::ensureBuffers( f_cnt_t frames )
{
	if( m_left.size() >= frames )
	{
		return;
	}

	// Round up so that growing the period size does not reallocate every time
	const auto size = static_cast<std::size_t>(
			std::max<f_cnt_t>( frames, static_cast<f_cnt_t>( 1024 ) ) );
	m_left.resize( size );
	m_right.resize( size );
}




void SfizzInstrument::applySampleRateAndBlockSize()
{
	const auto sampleRate = static_cast<float>(
			Engine::audioEngine()->outputSampleRate() );
	const auto blockSize = static_cast<int>(
			Engine::audioEngine()->framesPerPeriod() );

	QMutexLocker lock( &m_synthMutex );

	sfizz_set_sample_rate( m_synth, sampleRate );

	if( blockSize > 0 && blockSize <= MaxSfizzBlockSize
			&& blockSize != m_synthBlockSize )
	{
		sfizz_set_samples_per_block( m_synth, blockSize );
		m_synthBlockSize = blockSize;
	}
}




void SfizzInstrument::syncEngineParameters()
{
	applySampleRateAndBlockSize();
	m_engineParametersDirty.store( false );
}




void SfizzInstrument::updateVoices()
{
	QMutexLocker lock( &m_synthMutex );
	sfizz_set_num_voices( m_synth, static_cast<int>( m_voicesModel.value() ) );
}




void SfizzInstrument::loadFile( const QString & _file )
{
	if( _file.isEmpty() )
	{
		return;
	}

	const QFileInfo info( _file );
	bool loaded = false;
	int regions = 0;

	{
		QMutexLocker lock( &m_synthMutex );

		const QByteArray path = QDir::toNativeSeparators(
				info.absoluteFilePath() ).toUtf8();

		// Sforzando banks may supply $variables to their SFZ files. sfizz has no
		// API for that, so the definitions are prepended to the file text and
		// the result is loaded from a string.
		const QHash<QString, QString> defines = SfzUi::bankDefines(
				info.absoluteFilePath() );
		QFile sfzFile( info.absoluteFilePath() );
		if( defines.isEmpty()
				|| !sfzFile.open( QIODevice::ReadOnly | QIODevice::Text ) )
		{
			loaded = sfizz_load_file( m_synth, path.constData() );
		}
		else
		{
			QString preamble;
			for( auto it = defines.constBegin(); it != defines.constEnd(); ++it )
			{
				preamble += QStringLiteral( "#define %1 %2\n" )
					.arg( it.key(), it.value() );
			}

			const QByteArray text = ( preamble
					+ QString::fromUtf8( sfzFile.readAll() ) ).toUtf8();
			loaded = sfizz_load_string( m_synth, path.constData(), text.constData() );
		}

		if( loaded )
		{
			regions = sfizz_get_num_regions( m_synth );

			// `label_ccNN` entries of the SFZ become the tooltips of the panel
			m_ccLabels.clear();
			const unsigned int labelCount = sfizz_get_num_cc_labels( m_synth );
			for( unsigned int index = 0; index < labelCount; ++index )
			{
				const int cc = sfizz_get_cc_label_number( m_synth,
						static_cast<int>( index ) );
				const char * text = sfizz_get_cc_label_text( m_synth,
						static_cast<int>( index ) );
				if( cc >= 0 && cc < 128 && text != nullptr )
				{
					m_ccLabels.insert( cc, QString::fromUtf8( text ) );
				}
			}
		}
		else
		{
			m_ccLabels.clear();
		}
	}

	m_sfzFile = info.absoluteFilePath();
	m_statusError = !loaded || regions == 0;
	if( m_statusError )
	{
		m_status = loaded
			? tr( "\"%1\" has no playable regions" ).arg( info.fileName() )
			: tr( "Could not load \"%1\"" ).arg( info.fileName() );
	}
	else
	{
		m_status = tr( "Loaded \"%1\" (%2 regions)" )
						.arg( info.fileName() )
						.arg( regions );
	}

	if( !Engine::getSong()->isLoadingProject() )
	{
		Engine::getSong()->setModified();
	}

	emit sfzFileChanged();
	emit statusChanged();
}




void SfizzInstrument::saveSettings( QDomDocument & _doc, QDomElement & _this )
{
	if( !m_sfzFile.isEmpty() )
	{
		_this.setAttribute( "sfz", m_sfzFile );
	}
	m_gainModel.saveSettings( _doc, _this, "gain" );
	m_voicesModel.saveSettings( _doc, _this, "voices" );
}




void SfizzInstrument::loadSettings( const QDomElement & _this )
{
	m_gainModel.loadSettings( _this, "gain" );
	m_voicesModel.loadSettings( _this, "voices" );

	const QString file = _this.attribute( "sfz" );
	if( file.isEmpty() )
	{
		m_status = tr( "No SFZ file loaded" );
		m_statusError = false;
		emit statusChanged();
		return;
	}

	loadFile( file );
}




QString SfizzInstrument::nodeName() const
{
	return sfizzplayer_plugin_descriptor.name;
}




void SfizzInstrument::playNote( NotePlayHandle * _n, SampleFrame* )
{
	if( _n->isMasterNote() )
	{
		return;
	}

	const int masterPitch = instrumentTrack()->useMasterPitchModel()->value()
		? Engine::getSong()->masterPitch()
		: 0;
	const int midiNote = _n->midiKey()
		- instrumentTrack()->baseNoteModel()->value()
		+ DefaultBaseKey
		+ masterPitch;

	if( midiNote < 0 || midiNote >= 128 )
	{
		return;
	}

	auto * data = static_cast<NoteData *>( _n->m_pluginData );
	if( data == nullptr )
	{
		data = new NoteData;
		data->midiNote = midiNote;
		data->noteOffSent = false;
		_n->m_pluginData = data;

		const int velocity = std::clamp(
				_n->midiVelocity( instrumentTrack()->midiPort()->baseVelocity() ),
				0, 127 );
		const auto delay = static_cast<int>( _n->noteOffset() );

		QMutexLocker lock( &m_synthMutex );
		sfizz_send_note_on( m_synth, delay, data->midiNote, velocity );
	}
	else if( _n->isReleased() && !data->noteOffSent
			&& !instrumentTrack()->isSustainPedalPressed() )
	{
		data->noteOffSent = true;
		const auto delay = static_cast<int>( _n->framesBeforeRelease() );

		QMutexLocker lock( &m_synthMutex );
		sfizz_send_note_off( m_synth, delay, data->midiNote, 0 );
	}
}




void SfizzInstrument::deleteNotePluginData( NotePlayHandle * _n )
{
	auto * data = static_cast<NoteData *>( _n->m_pluginData );
	if( data == nullptr )
	{
		return;
	}

	if( !data->noteOffSent && !instrumentTrack()->isSustainPedalPressed() )
	{
		data->noteOffSent = true;
		QMutexLocker lock( &m_synthMutex );
		sfizz_send_note_off( m_synth, 0, data->midiNote, 0 );
	}

	delete data;
	_n->m_pluginData = nullptr;
}




void SfizzInstrument::setControlValue( int cc, int value )
{
	if( cc < 0 || cc > 127 )
	{
		return;
	}

	m_controlValues[cc].store( std::clamp( value, 0, 127 ),
			std::memory_order_relaxed );
	m_controlDirty[cc / 64].fetch_or( quint64( 1 ) << ( cc % 64 ),
			std::memory_order_release );
}




void SfizzInstrument::applyPendingControls()
{
	for( int half = 0; half < 2; ++half )
	{
		const quint64 dirty = m_controlDirty[half].exchange( 0,
				std::memory_order_acq_rel );
		if( dirty == 0 )
		{
			continue;
		}

		for( int bit = 0; bit < 64; ++bit )
		{
			if( ( dirty & ( quint64( 1 ) << bit ) ) == 0 )
			{
				continue;
			}

			const int cc = half * 64 + bit;
			sfizz_send_cc( m_synth, 0, cc,
					m_controlValues[cc].load( std::memory_order_relaxed ) );
		}
	}
}




void SfizzInstrument::play( SampleFrame * _working_buffer )
{
	const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
	if( frames == 0 )
	{
		return;
	}

	ensureBuffers( frames );

	const float gainDb = m_gainModel.value();
	const bool sustain = instrumentTrack()->isSustainPedalPressed();

	{
		QMutexLocker lock( &m_synthMutex );

		if( m_synthBlockSize != static_cast<int>( frames )
				&& !m_engineParametersDirty.exchange( true ) )
		{
			// Changing the block size is a control-thread operation, so defer it
			QMetaObject::invokeMethod( this, "syncEngineParameters",
							Qt::QueuedConnection );
		}

		if( m_appliedGainDb != gainDb )
		{
			m_appliedGainDb = gainDb;
			sfizz_set_volume( m_synth, m_defaultVolumeDb + gainDb );
		}

		if( m_sustainPedal != sustain )
		{
			m_sustainPedal = sustain;
			sfizz_send_cc( m_synth, 0, 64, sustain ? 127 : 0 );
		}

		applyPendingControls();

		// Never render more frames than sfizz has been told about
		const int chunk = m_synthBlockSize > 0 ? m_synthBlockSize : 512;
		f_cnt_t rendered = 0;
		while( rendered < frames )
		{
			const int current = static_cast<int>( std::min<f_cnt_t>(
						frames - rendered, chunk ) );
			float * channels[2] = {
				m_left.data() + rendered,
				m_right.data() + rendered
			};
			sfizz_render_block( m_synth, channels, 2, current );
			rendered += current;
		}
	}

	for( f_cnt_t frame = 0; frame < frames; ++frame )
	{
		_working_buffer[frame][0] = m_left[frame];
		_working_buffer[frame][1] = m_right[frame];
	}
}




gui::PluginView * SfizzInstrument::instantiateView( QWidget * _parent )
{
	return new gui::SfizzView( this, _parent );
}




extern "C"
{

// necessary for getting instance out of shared lib
PLUGIN_EXPORT Plugin * lmms_plugin_main( Model * _parent, void * )
{
	return new SfizzInstrument( static_cast<InstrumentTrack *>( _parent ) );
}

}

} // namespace lmms
