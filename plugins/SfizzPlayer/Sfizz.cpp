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
#include <cmath>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include <QDir>
#include <QDomElement>
#include <QFileInfo>
#include <QMetaObject>
#include <QRegularExpression>
#include <QString>

#include <sfizz.h>

#include "AudioEngine.h"
#include "Engine.h"
#include "InstrumentPlayHandle.h"
#include "InstrumentTrack.h"
#include "MidiEvent.h"
#include "LmmsCommonMacros.h"
#include "NotePlayHandle.h"
#include "Piano.h"
#include "PathUtil.h"
#include "Song.h"

#include "SfizzView.h"
#include "SfzCcDefaults.h"
#include "SfzUi.h"
#include "embed.h"
#include "plugin_export.h"

namespace lmms
{

namespace
{
//! Frees a synth even when a superseded background parse drops it
struct SfizzSynthDeleter
{
	void operator()( sfizz_synth_t * synth ) const
	{
		if( synth != nullptr )
		{
			sfizz_free( synth );
		}
	}
};
}

//! State shared with a background parse so it can stop poking a dead object
struct SfizzInstrument::LoadGuard
{
	std::mutex mutex;
	bool alive = true;
	//! Newest requested load; older parses bail out before doing any work
	std::atomic<quint64> generation { 0 };
};

//! Everything a background parse produces; applied under the GUI thread
struct SfizzInstrument::LoadResult
{
	std::unique_ptr<sfizz_synth_t, SfizzSynthDeleter> synth;
	QString file;
	quint64 generation = 0;
	int blockSize = 0;
	float gainDb = 0.0f;
	int regions = 0;
	bool loaded = false;
	bool markModified = false;
	QString unknownOpcodes;
	QHash<int, QString> ccLabels;
	QHash<int, QString> keyLabels;
	//! Pitch bend range of the file, in cents
	int bendUpCents = 200;
	int bendDownCents = 200;
	//! `sample=` references found, and the files which do not exist
	int sampleCount = 0;
	QStringList missingSamples;
	//! Missing samples which were found in the sample folder instead
	int locatedSamples = 0;
	//! `#include` statements of the file and the ones which do not exist
	int includeCount = 0;
	QStringList missingIncludes;
	//! Keyswitches of the file and its `sw_default`
	QHash<int, QString> keyswitchLabels;
	int defaultKeyswitch = -1;
	//! `set_cc` defaults of the file
	QHash<int, int> ccDefaults;
};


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

//! Raw MIDI pitch bend value which leaves the pitch unchanged
constexpr int PitchBendCenter = ( MidiMaxPitchBend + 1 ) / 2;

//! Serializes background parses across instruments
std::mutex & parseMutex()
{
	static std::mutex mutex;
	return mutex;
}

//! Tracks detached parse threads so the process waits for them before Qt's
//! globals are destroyed. Without this, quitting (or a short render) while a
//! bank is still being parsed crashes inside QRegularExpression / QFile.
struct ParseRegistry
{
	std::mutex mutex;
	std::condition_variable cv;
	int active = 0;

	~ParseRegistry()
	{
		std::unique_lock<std::mutex> lock( mutex );
		cv.wait( lock, [this] { return active == 0; } );
	}
};

ParseRegistry & parseRegistry()
{
	static ParseRegistry registry;
	return registry;
}

void parseRegistryBegin()
{
	auto & registry = parseRegistry();
	std::lock_guard<std::mutex> lock( registry.mutex );
	++registry.active;
}

void parseRegistryEnd()
{
	auto & registry = parseRegistry();
	{
		std::lock_guard<std::mutex> lock( registry.mutex );
		--registry.active;
		registry.cv.notify_all();
	}
}

//! Shortest path the project can store for an SFZ file. Only the bases that
//! make sense for sample libraries are tried; anything else stays absolute.
QString storeSfzPath( const QString & path )
{
	QString best = PathUtil::relativeOrAbsolute( path,
			PathUtil::Base::ProjectDir );
	if( !QFileInfo( best ).isAbsolute() )
	{
		// Bare relative paths are resolved as user samples on load, so the
		// project base has to be spelled out.
		return PathUtil::basePrefix( PathUtil::Base::ProjectDir ) + best;
	}

	for( auto base : { PathUtil::Base::UserSample,
			PathUtil::Base::FactorySample } )
	{
		const QString relative = PathUtil::relativeOrAbsolute( path, base );
		if( QFileInfo( relative ).isAbsolute() )
		{
			continue;
		}
		const QString candidate = PathUtil::basePrefix( base ) + relative;
		if( candidate.length() < best.length() )
		{
			best = candidate;
		}
	}
	return best;
}

} // namespace


SfizzInstrument::SfizzInstrument( InstrumentTrack * _instrument_track ) :
	Instrument( _instrument_track, &sfizzplayer_plugin_descriptor, nullptr,
				Flag::IsSingleStreamed ),
	m_synth( sfizz_create_synth() ),
	m_synthBlockSize( 0 ),
	m_status(),
	m_statusError( false ),
	m_gainModel( 0.f, -24.f, 12.f, 0.1f, this, tr( "Gain" ) ),
	m_voicesModel( 64.f, 1.f, 256.f, 1.f, this, tr( "Voices" ) ),
	m_defaultVolumeDb( 0.f ),
	m_appliedGainDb( 0.f ),
	m_sustainPedal( false ),
	m_engineParametersDirty( false ),
	m_loadGuard( std::make_shared<LoadGuard>() ),
	m_preloadKb( 0 ),
	m_sampleQuality( 0 ),
	m_oscQuality( 0 ),
	m_qualityDirty( false ),
	m_channelPressure( 0 ),
	m_program( 0 ),
	m_channelPressureDirty( false ),
	m_programDirty( false ),
	m_allSoundOff( false ),
	m_bendUpCents( 200 ),
	m_bendDownCents( 200 ),
	m_pitchBendDirty( false ),
	m_lastMidiPitch( -1 ),
	m_lastPitchRange( -1 ),
	m_lastBpm( -1.0f ),
	m_lastBeatsPerBar( -1 ),
	m_lastBeatUnit( -1 ),
	m_lastPlaybackState( -1 )
{
	m_status = tr( "No SFZ file loaded" );

	// Every CC gets a model so the panel knobs can be automated, recorded and
	// restored with the project like any other instrument parameter.
	for( int cc = 0; cc < 128; ++cc )
	{
		auto model = std::make_unique<FloatModel>( 0.f, 0.f, 127.f, 1.f, this,
				tr( "CC %1" ).arg( cc ) );
		model->setObjectName( QStringLiteral( "cc%1" ).arg( cc ) );
		connect( model.get(), &AutomatableModel::dataChanged, this,
				[this, cc] { pushControlModel( cc ); } );
		m_ccModels[cc] = std::move( model );
	}

	// Adopt the engine defaults; the performance dialog can change them
	if( m_synth != nullptr )
	{
		m_preloadKb = static_cast<int>(
				sfizz_get_preload_size( m_synth ) * sizeof( float ) / 1024 );
		m_sampleQuality.store(
				sfizz_get_sample_quality( m_synth, SFIZZ_PROCESS_LIVE ),
				std::memory_order_relaxed );
		m_oscQuality.store(
				sfizz_get_oscillator_quality( m_synth, SFIZZ_PROCESS_LIVE ),
				std::memory_order_relaxed );
	}

	for( auto & value : m_controlValues )
	{
		value.store( 0, std::memory_order_relaxed );
	}
	m_controlDirty[0].store( 0, std::memory_order_relaxed );
	m_controlDirty[1].store( 0, std::memory_order_relaxed );
	m_controlTouched[0].store( 0, std::memory_order_relaxed );
	m_controlTouched[1].store( 0, std::memory_order_relaxed );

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

	// A background parse may still be running. Stop it from posting a result
	// to this object; the result's shared_ptr frees its private synth when it
	// is dropped.
	if( m_loadGuard != nullptr )
	{
		std::lock_guard<std::mutex> guardLock( m_loadGuard->mutex );
		m_loadGuard->alive = false;
	}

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
	const QString path = info.absoluteFilePath();

	// Snapshot the engine settings here: the worker thread must not read the
	// models or the audio engine.
	const float sampleRate = static_cast<float>(
			Engine::audioEngine()->outputSampleRate() );
	const int blockSize = static_cast<int>(
			Engine::audioEngine()->framesPerPeriod() );
	const int voices = static_cast<int>( m_voicesModel.value() );
	const int preloadKb = m_preloadKb;
	const float defaultVolumeDb = m_defaultVolumeDb;
	const float gainDb = m_gainModel.value();
	const bool markModified = !Engine::getSong()->isLoadingProject();
	const quint64 generation = m_loadGuard->generation.fetch_add(
			1, std::memory_order_relaxed ) + 1;

	m_sfzFile = path;
	m_loading.store( true, std::memory_order_release );
	m_status = tr( "Loading \"%1\"..." ).arg( info.fileName() );
	m_statusError = false;
	emit sfzFileChanged();
	emit statusChanged();

	// Parsing a bank can take seconds (a full kit expands to thousands of
	// regions), so it happens on a private synth which is swapped in when it
	// is ready. The lambda only uses its captured values, never `this`.
	const QString sampleRoot = m_sampleRoot;

	auto parse = [path, sampleRoot, sampleRate, blockSize, voices, preloadKb,
			defaultVolumeDb, gainDb, markModified, generation]()
			-> std::shared_ptr<LoadResult>
	{
		auto result = std::make_shared<LoadResult>();
		result->file = path;
		result->generation = generation;
		result->blockSize = blockSize;
		result->gainDb = gainDb;
		result->markModified = markModified;
		result->synth.reset( sfizz_create_synth() );

		sfizz_synth_t * synth = result->synth.get();
		if( synth != nullptr )
		{
			sfizz_set_sample_rate( synth, sampleRate );
			if( blockSize > 0 && blockSize <= MaxSfizzBlockSize )
			{
				sfizz_set_samples_per_block( synth, blockSize );
			}
			sfizz_set_num_voices( synth, voices );
			sfizz_set_volume( synth, defaultVolumeDb + gainDb );
			sfizz_set_preload_size( synth, static_cast<unsigned int>(
					std::max( 0, preloadKb ) ) * 1024u / sizeof( float ) );

			const QByteArray nativePath =
					QDir::toNativeSeparators( path ).toUtf8();

			// `label_key` opcodes and keyswitch labels name the keys, the
			// file's bend range limits the wheel, and its `sample=` files may
			// be missing (sfizz drops them silently). One pass over the file
			// collects all of it before the engine sees the audio.
			const auto fileInfo = SfzCcDefaults::readInfo( path, true );
			result->keyLabels = fileInfo.keyLabels;
			result->bendUpCents = fileInfo.bendRange.upCents;
			result->bendDownCents = fileInfo.bendRange.downCents;
			result->sampleCount = fileInfo.samples.total;
			result->includeCount = fileInfo.includeCount;
			result->missingIncludes = fileInfo.missingIncludes;
			result->keyswitchLabels = fileInfo.keyswitches;
			result->defaultKeyswitch = fileInfo.defaultKeyswitch;
			result->ccDefaults = fileInfo.ccValues;

			// Samples which moved are looked up in the sample folder; the file
			// is then loaded from text with absolute paths so that sfizz finds
			// them (its C API has no search path).
			QHash<QString, QString> remap;
			if( !fileInfo.samples.missing.isEmpty() && !sampleRoot.isEmpty() )
			{
				const auto index = SfzCcDefaults::indexSampleFiles( sampleRoot );
				remap = SfzCcDefaults::locateSamples(
						fileInfo.samples.missing, index );
			}
			result->locatedSamples = remap.size();
			result->missingSamples = fileInfo.samples.missing;
			for( auto it = remap.constBegin(); it != remap.constEnd(); ++it )
			{
				result->missingSamples.removeAll( it.key() );
			}

			// Sforzando banks may supply $variables to their SFZ files. sfizz
			// has no API for that, so the definitions are prepended to the
			// file text and the result is loaded from a string.
			const QHash<QString, QString> defines = SfzUi::bankDefines( path );
			QFile sfzFile( path );
			const bool readable = sfzFile.open(
					QIODevice::ReadOnly | QIODevice::Text );

			if( !remap.isEmpty() )
			{
				bool flattened = false;
				const QString text = SfzCcDefaults::flattenForRemap( path,
						defines, remap, &flattened );
				if( flattened )
				{
					result->loaded = sfizz_load_string( synth,
							nativePath.constData(), text.toUtf8().constData() );
				}
				else
				{
					// Loading the original file kept all samples as they are
					result->loaded = sfizz_load_file( synth,
							nativePath.constData() );
					result->locatedSamples = 0;
					result->missingSamples = fileInfo.samples.missing;
				}
			}
			else if( defines.isEmpty() || !readable )
			{
				result->loaded = sfizz_load_file( synth,
						nativePath.constData() );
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
				result->loaded = sfizz_load_string( synth,
						nativePath.constData(), text.constData() );
			}

			if( result->loaded )
			{
				if( char * unknown = sfizz_get_unknown_opcodes( synth ) )
				{
					result->unknownOpcodes = QString::fromUtf8( unknown ).trimmed();
					sfizz_free_memory( unknown );
				}
				result->regions = sfizz_get_num_regions( synth );

				// `label_ccNN` entries of the SFZ become the panel tooltips
				const unsigned int labelCount =
						sfizz_get_num_cc_labels( synth );
				for( unsigned int index = 0; index < labelCount; ++index )
				{
					const int cc = sfizz_get_cc_label_number( synth,
							static_cast<int>( index ) );
					const char * text = sfizz_get_cc_label_text( synth,
							static_cast<int>( index ) );
					if( cc >= 0 && cc < 128 && text != nullptr )
					{
						result->ccLabels.insert( cc,
								QString::fromUtf8( text ) );
					}
				}
			}
		}
		return result;
	};

	// Offline renders and the unit-test engine need the samples before the
	// first block reaches the audio thread. Parsing in the background would
	// make the rendered audio depend on parse timing.
	if( Engine::audioEngine()->renderOnly() )
	{
		applyLoadResult( parse() );
		return;
	}

	// The track can be painted immediately; the audio thread keeps rendering
	// the previous synth until the swap. The process waits for running parses
	// before Qt's globals are destroyed (see ParseRegistry).
	const std::shared_ptr<LoadGuard> guard = m_loadGuard;
	parseRegistryBegin();
	try
	{
		std::thread( [this, guard, parse, generation] {
			struct ParseDone
			{
				~ParseDone() { parseRegistryEnd(); }
			} parseDone;
			(void) parseDone;

			// Parsing is CPU bound: let one instrument parse at a time so a
			// second drag waits instead of competing for the cores.
			std::unique_lock<std::mutex> parseLock( parseMutex() );
			{
				std::lock_guard<std::mutex> guardLock( guard->mutex );
				if( !guard->alive
						|| guard->generation.load( std::memory_order_relaxed )
							!= generation )
				{
					return;
				}
			}

			const std::shared_ptr<LoadResult> result = parse();

			{
				std::lock_guard<std::mutex> guardLock( guard->mutex );
				if( !guard->alive )
				{
					return;
				}
				QMetaObject::invokeMethod( this,
						[this, result] { applyLoadResult( result ); },
						Qt::QueuedConnection );
			}
		} ).detach();
	}
	catch( ... )
	{
		parseRegistryEnd();
		throw;
	}
}




void SfizzInstrument::applyLoadResult(
		const std::shared_ptr<LoadResult>& result )
{
	if( result == nullptr || m_loadGuard == nullptr
			|| result->generation != m_loadGuard->generation.load(
					std::memory_order_relaxed ) )
	{
		return;
	}

	const QFileInfo info( result->file );
	m_sfzFile = result->file;

	if( result->synth == nullptr )
	{
		m_loading.store( false, std::memory_order_release );
		m_statusError = true;
		m_status = tr( "Could not load \"%1\"" ).arg( info.fileName() );
		if( result->markModified && Engine::getSong() != nullptr )
		{
			Engine::getSong()->setModified();
		}
		emit sfzFileChanged();
		emit statusChanged();
		return;
	}

	// The switch state has to be in place before the first note reaches the
	// new synth, so it is set here rather than from the audio thread.
	m_keyswitchLabels = result->keyswitchLabels;
	m_defaultKeyswitch = result->defaultKeyswitch;

	sfizz_synth_t * previous = nullptr;
	{
		QMutexLocker lock( &m_synthMutex );
		previous = m_synth;
		m_synth = result->synth.release();
		// The audio thread reads both values under the same mutex.
		m_synthBlockSize = result->blockSize > 0
				&& result->blockSize <= MaxSfizzBlockSize
				? result->blockSize : 0;
		m_appliedGainDb = result->gainDb;
		// A fresh synth has no switch state; apply the selected articulation
		m_articulationDirty.store( true, std::memory_order_release );
		applyArticulation();
	}
	// Free the superseded synth outside the audio mutex. The old object is
	// no longer referenced after the swap, so the audio thread does not need
	// to wait for a potentially slow sample-cache teardown.
	if( previous != nullptr )
	{
		sfizz_free( previous );
	}

	m_unknownOpcodes = result->unknownOpcodes;
	m_keyLabels = result->keyLabels;
	// The new synth starts at the file's bend range; the audio thread has to
	// re-send the wheel so the current pitch applies to it.
	m_bendUpCents.store( result->bendUpCents, std::memory_order_relaxed );
	m_bendDownCents.store( result->bendDownCents, std::memory_order_relaxed );
	m_pitchBendDirty.store( true, std::memory_order_release );
	if( auto * track = instrumentTrack() )
	{
		// The piano roll and the instrument keyboard read the track's model
		track->pianoModel()->setKeyLabels( m_keyLabels );
	}
	// A fresh synth is not in freewheeling mode and has default quality;
	// let play() re-apply both.
	m_freewheeling = false;
	m_qualityDirty.store( true, std::memory_order_release );

	// The engine applies the file's `set_cc` defaults, so the models start
	// there as well unless the project already set them.
	for( auto it = result->ccDefaults.constBegin();
			it != result->ccDefaults.constEnd(); ++it )
	{
		FloatModel * model = m_ccModels[it.key()].get();
		if( model == nullptr ) { continue; }

		if( !m_controlFromProject[it.key()] && !model->isAutomated() )
		{
			model->setInitValue( it.value() );
		}
	}

	// The new synth only knows the file's `set_cc` defaults, so replay the
	// values the user or a controller changed since the last load.
	for( int half = 0; half < 2; ++half )
	{
		m_controlDirty[half].fetch_or(
				m_controlTouched[half].load( std::memory_order_relaxed ),
				std::memory_order_release );
	}

	m_loading.store( false, std::memory_order_release );
	m_ccLabels = result->ccLabels;
	m_sampleCount = result->sampleCount;
	m_missingSamples = result->missingSamples;
	m_locatedSamples = result->locatedSamples;
	m_includeCount = result->includeCount;
	m_missingIncludes = result->missingIncludes;
	m_statusError = !result->loaded || result->regions == 0;
	if( m_statusError )
	{
		m_status = result->loaded
			? tr( "\"%1\" has no playable regions" ).arg( info.fileName() )
			: tr( "Could not load \"%1\"" ).arg( info.fileName() );
	}
	else if( !m_missingSamples.isEmpty() && !m_missingIncludes.isEmpty() )
	{
		m_status = tr( "Loaded \"%1\", %2 samples and %3 includes missing" )
						.arg( info.fileName() )
						.arg( m_missingSamples.size() )
						.arg( m_missingIncludes.size() );
	}
	else if( !m_missingSamples.isEmpty() )
	{
		m_status = tr( "Loaded \"%1\", %2 samples missing" )
						.arg( info.fileName() )
						.arg( m_missingSamples.size() );
	}
	else if( !m_missingIncludes.isEmpty() )
	{
		m_status = tr( "Loaded \"%1\", %2 includes missing" )
						.arg( info.fileName() )
						.arg( m_missingIncludes.size() );
	}
	else
	{
		m_status = tr( "Loaded \"%1\" (%2 regions)" )
						.arg( info.fileName() )
						.arg( result->regions );
	}

	// Dropping an SFZ onto the song editor creates an unnamed track; the file
	// name is a much better label than the plugin name
	if( result->markModified )
	{
		if( auto * track = instrumentTrack(); track != nullptr
				&& track->name().isEmpty() )
		{
			track->setName( info.completeBaseName() );
		}
	}

	if( result->markModified && Engine::getSong() != nullptr )
	{
		Engine::getSong()->setModified();
	}

	emit sfzFileChanged();
	emit statusChanged();
}




void SfizzInstrument::reloadFile()
{
	if( !m_sfzFile.isEmpty() )
	{
		loadFile( m_sfzFile );
	}
}




bool SfizzInstrument::needsReload() const
{
	if( m_sfzFile.isEmpty() || m_loading.load( std::memory_order_acquire ) )
	{
		return false;
	}

	// sfizz remembers the modification time of the file and its includes
	QMutexLocker lock( &m_synthMutex );
	return m_synth != nullptr && sfizz_should_reload_file( m_synth );
}




void SfizzInstrument::setSampleRoot( const QString & dir )
{
	if( m_sampleRoot == dir )
	{
		return;
	}

	m_sampleRoot = dir;
	if( Engine::getSong() != nullptr )
	{
		Engine::getSong()->setModified();
	}

	// The samples are only looked up while loading, so re-read the file
	reloadFile();
}




void SfizzInstrument::saveSettings( QDomDocument & _doc, QDomElement & _this )
{
	if( !m_sfzFile.isEmpty() )
	{
		// Keep projects movable: store the path relative to the project or to
		// the sample directories when possible, else absolute.
		_this.setAttribute( "sfz", storeSfzPath( m_sfzFile ) );
	}

	if( !m_sampleRoot.isEmpty() )
	{
		_this.setAttribute( "samplesroot", storeSfzPath( m_sampleRoot ) );
	}
	if( m_articulation >= 0 )
	{
		_this.setAttribute( "keyswitch", m_articulation );
	}

	// Only CCs which differ from the file's defaults (or are automated) need
	// to be stored; the model writes its id as well when it is automated.
	for( int cc = 0; cc < 128; ++cc )
	{
		FloatModel * model = m_ccModels[cc].get();
		if( model != nullptr && ( model->isAutomated()
				|| m_controlFromProject[cc] || qRound( model->value() ) != 0 ) )
		{
			model->saveSettings( _doc, _this, QString( "cc%1" ).arg( cc ) );
		}
	}

	m_gainModel.saveSettings( _doc, _this, "gain" );
	m_voicesModel.saveSettings( _doc, _this, "voices" );

	_this.setAttribute( "preloadkb", m_preloadKb );
	_this.setAttribute( "quality",
			m_sampleQuality.load( std::memory_order_relaxed ) );
	_this.setAttribute( "oscquality",
			m_oscQuality.load( std::memory_order_relaxed ) );
}




void SfizzInstrument::loadSettings( const QDomElement & _this )
{
	m_gainModel.loadSettings( _this, "gain" );
	m_voicesModel.loadSettings( _this, "voices" );

	m_preloadKb = _this.attribute( "preloadkb",
			QString::number( m_preloadKb ) ).toInt();
	m_sampleQuality.store( _this.attribute( "quality",
			QString::number( m_sampleQuality.load( std::memory_order_relaxed ) ) )
			.toInt(), std::memory_order_relaxed );
	m_oscQuality.store( _this.attribute( "oscquality",
			QString::number( m_oscQuality.load( std::memory_order_relaxed ) ) )
			.toInt(), std::memory_order_relaxed );
	m_qualityDirty.store( true, std::memory_order_release );

	// `ccNN` carries the automation-capable value of each CC. It is read
	// before the legacy list so that the newer value wins.
	{
		static const QRegularExpression ccName( QStringLiteral( "^cc(\\d+)$" ) );
		auto restore = [this, &_this]( const QString & name )
		{
			const auto match = ccName.match( name );
			if( !match.hasMatch() ) { return; }
			const int cc = match.captured( 1 ).toInt();
			if( cc < 0 || cc > 127 ) { return; }
			controlModel( cc )->loadSettings( _this, name );
			m_controlFromProject[cc] = true;
		};

		const QDomNamedNodeMap attributes = _this.attributes();
		for( int i = 0; i < attributes.size(); ++i )
		{
			restore( attributes.item( i ).nodeName() );
		}
		for( QDomElement entry = _this.firstChildElement(); !entry.isNull();
				entry = entry.nextSiblingElement() )
		{
			restore( entry.nodeName() );
		}
	}

	// Restore the CC state first: the values are latched for the engine and
	// the panel reads them when it is built for the loaded file.
	for( QDomElement entry = _this.firstChildElement( "ccValues" )
			.firstChildElement( "cc" );
			!entry.isNull(); entry = entry.nextSiblingElement( "cc" ) )
	{
		const int cc = entry.attribute( "number" ).toInt();
		const int value = entry.attribute( "value" ).toInt();
		if( cc >= 0 && cc < 128 )
		{
			m_controlFromProject[cc] = true;
			setControlValue( cc, value );
		}
	}

	const QString sampleRoot = _this.attribute( "samplesroot" );
	m_sampleRoot = sampleRoot.isEmpty()
			? QString() : PathUtil::toAbsolute( sampleRoot );

	const QString keyswitch = _this.attribute( "keyswitch" );
	m_articulation = keyswitch.isEmpty() ? -1 : keyswitch.toInt();

	const QString file = _this.attribute( "sfz" );
	if( !file.isEmpty() )
	{
		loadFile( PathUtil::toAbsolute( file ) );
	}
	else
	{
		m_status = tr( "No SFZ file loaded" );
		m_statusError = false;
		emit statusChanged();
	}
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




bool SfizzInstrument::handleMidiEvent( const MidiEvent & event,
		const TimePos & _time, f_cnt_t _offset )
{
	Q_UNUSED( _time )
	Q_UNUSED( _offset )

	// sfizz may only be called from the audio thread, so performance events
	// are latched here and applied at the start of the next render block.
	switch( event.type() )
	{
		case MidiControlChange:
			if( event.controllerNumber() == MidiControllerAllSoundOff
					|| event.controllerNumber() == MidiControllerAllNotesOff )
			{
				m_allSoundOff.store( true, std::memory_order_release );
				return true;
			}
			setControlValue( event.controllerNumber(),
					event.controllerValue() );
			return true;

		case MidiPitchBend:
			// The wheel is read from the track's models in applyPitchBend(),
			// which also notices pitch range changes and engine reloads.
			return true;

		case MidiChannelPressure:
			m_channelPressure.store( event.channelPressure(),
					std::memory_order_relaxed );
			m_channelPressureDirty.store( true, std::memory_order_release );
			return true;

		case MidiProgramChange:
			m_program.store( event.program(), std::memory_order_relaxed );
			m_programDirty.store( true, std::memory_order_release );
			return true;

		default:
			return false;
	}
}




void SfizzInstrument::setPerformanceSettings( int preloadKb, int sampleQuality,
		int oscQuality )
{
	preloadKb = std::clamp( preloadKb, 0, 4096 );
	sampleQuality = std::clamp( sampleQuality, 0, 10 );
	oscQuality = std::clamp( oscQuality, 0, 10 );

	const bool reload = preloadKb != m_preloadKb;
	m_preloadKb = preloadKb;
	m_sampleQuality.store( sampleQuality, std::memory_order_relaxed );
	m_oscQuality.store( oscQuality, std::memory_order_relaxed );
	m_qualityDirty.store( true, std::memory_order_release );

	// The preload buffer can only be changed by rebuilding the synth
	if( reload && !m_sfzFile.isEmpty() )
	{
		loadFile( m_sfzFile );
	}

	if( Engine::getSong() != nullptr )
	{
		Engine::getSong()->setModified();
	}
}




QString SfizzInstrument::engineInfo() const
{
	QStringList lines;
	lines << tr( "File: %1" ).arg(
			m_sfzFile.isEmpty() ? tr( "(none)" ) : m_sfzFile );

	{
		QMutexLocker lock( &m_synthMutex );
		if( m_synth != nullptr )
		{
			lines << tr( "Regions: %1" )
					.arg( sfizz_get_num_regions( m_synth ) );
			lines << tr( "Preloaded samples: %1" ).arg(
					static_cast<qulonglong>(
						sfizz_get_num_preloaded_samples( m_synth ) ) );
			const double mib =
					sfizz_get_num_bytes( m_synth ) / ( 1024.0 * 1024.0 );
			lines << tr( "Memory: %1 MiB" ).arg( mib, 0, 'f', 1 );
			lines << tr( "Masters: %1, groups: %2, curves: %3" )
					.arg( sfizz_get_num_masters( m_synth ) )
					.arg( sfizz_get_num_groups( m_synth ) )
					.arg( sfizz_get_num_curves( m_synth ) );
			lines << tr( "Voices: %1 active of %2" )
					.arg( sfizz_get_num_active_voices( m_synth ) )
					.arg( sfizz_get_num_voices( m_synth ) );
		}
	}

	if( !m_unknownOpcodes.isEmpty() )
	{
		lines << tr( "Unknown opcodes: %1" ).arg( m_unknownOpcodes );
	}

	if( !m_sfzFile.isEmpty() )
	{
		lines << tr( "Pitch bend range: -%1 / +%2 cents" )
				.arg( m_bendDownCents.load( std::memory_order_relaxed ) )
				.arg( m_bendUpCents.load( std::memory_order_relaxed ) );
	}

	if( !m_sampleRoot.isEmpty() )
	{
		lines << tr( "Sample folder: %1" ).arg( m_sampleRoot );
	}
	if( m_locatedSamples > 0 )
	{
		lines << tr( "Samples found in that folder: %1" )
				.arg( m_locatedSamples );
	}

	if( !m_keyswitchLabels.isEmpty() )
	{
		const int selected = m_articulation >= 0
				? m_articulation : m_defaultKeyswitch;
		const QString name = m_keyswitchLabels.value( selected );
		lines << tr( "Articulations: %1%2" )
				.arg( m_keyswitchLabels.size() )
				.arg( name.isEmpty()
						? QString()
						: tr( " (selected: %1)" ).arg( name ) );
	}

	if( m_includeCount > 0 )
	{
		lines << tr( "Includes: %1 (%2 missing)" )
				.arg( m_includeCount )
				.arg( m_missingIncludes.size() );
		for( int i = 0; i < qMin( 4, m_missingIncludes.size() ); ++i )
		{
			lines << QStringLiteral( "  " ) + m_missingIncludes.at( i );
		}
		if( m_missingIncludes.size() > 4 )
		{
			lines << tr( "  ... %1 more" )
					.arg( m_missingIncludes.size() - 4 );
		}
	}

	if( m_sampleCount > 0 )
	{
		lines << tr( "Samples: %1 (%2 missing)" )
				.arg( m_sampleCount )
				.arg( m_missingSamples.size() );
		// sfizz drops missing samples silently, so list the first few here
		const int shown = qMin( 8, m_missingSamples.size() );
		for( int i = 0; i < shown; ++i )
		{
			lines << QStringLiteral( "  " ) + m_missingSamples.at( i );
		}
		if( m_missingSamples.size() > shown )
		{
			lines << tr( "  ... %1 more" )
					.arg( m_missingSamples.size() - shown );
		}
	}

	return lines.join( QLatin1Char( '\n' ) );
}




QHash<int, int> SfizzInstrument::controlValues() const
{
	QHash<int, int> values;
	for( int half = 0; half < 2; ++half )
	{
		const quint64 touched = m_controlTouched[half].load(
				std::memory_order_relaxed );
		for( int bit = 0; bit < 64; ++bit )
		{
			if( ( touched & ( quint64( 1 ) << bit ) ) == 0 )
			{
				continue;
			}
			const int cc = half * 64 + bit;
			values.insert( cc,
					m_controlValues[cc].load( std::memory_order_relaxed ) );
		}
	}
	return values;
}




void SfizzInstrument::setControlValue( int cc, int value )
{
	if( cc < 0 || cc > 127 )
	{
		return;
	}

	const int clamped = std::clamp( value, 0, 127 );
	m_controlValues[cc].store( clamped, std::memory_order_relaxed );

	if( FloatModel * model = m_ccModels[cc].get();
			model != nullptr && qRound( model->value() ) != clamped )
	{
		// Automation and controllers run on the audio thread; setting the
		// model here is what makes the knobs follow them.
		model->setValue( clamped );
	}
	const quint64 mask = quint64( 1 ) << ( cc % 64 );
	m_controlTouched[cc / 64].fetch_or( mask, std::memory_order_relaxed );
	m_controlDirty[cc / 64].fetch_or( mask, std::memory_order_release );
}




FloatModel * SfizzInstrument::controlModel( int cc )
{
	if( cc < 0 || cc > 127 )
	{
		return nullptr;
	}
	return m_ccModels[cc].get();
}




void SfizzInstrument::pushControlModel( int cc )
{
	const FloatModel * model = m_ccModels[cc].get();
	if( model != nullptr )
	{
		setControlValue( cc, qRound( model->value() ) );
	}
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

	// Performance events arriving from MIDI input or a MIDI file
	if( m_channelPressureDirty.exchange( false, std::memory_order_acq_rel ) )
	{
		sfizz_send_channel_aftertouch( m_synth, 0,
				m_channelPressure.load( std::memory_order_relaxed ) );
	}
	if( m_programDirty.exchange( false, std::memory_order_acq_rel ) )
	{
		sfizz_send_program_change( m_synth, 0,
				m_program.load( std::memory_order_relaxed ) );
	}
	if( m_allSoundOff.exchange( false, std::memory_order_acq_rel ) )
	{
		sfizz_all_sound_off( m_synth );
	}
}




void SfizzInstrument::applyPitchBend()
{
	const int midiPitch = instrumentTrack()->midiPitch();
	const int rangeSemitones = instrumentTrack()->midiPitchRange();
	const bool resend = m_pitchBendDirty.exchange( false,
			std::memory_order_acq_rel );

	if( !resend && midiPitch == m_lastMidiPitch
			&& rangeSemitones == m_lastPitchRange )
	{
		return;
	}
	m_lastMidiPitch = midiPitch;
	m_lastPitchRange = rangeSemitones;

	// `midiPitch()` is the LMMS wheel position (0..16383, center 8192) spanned
	// by the track's pitch range, while an SFZ file declares its own range with
	// `bend_up`/`bend_down`. Rescaling the wheel makes the track's pitch knob
	// and range spin box mean the same as for the other instruments.
	const int offset = midiPitch - PitchBendCenter;
	const int maxOffset = MidiMaxPitchBend - PitchBendCenter;
	const int fileCents = offset > 0
			? m_bendUpCents.load( std::memory_order_relaxed )
			: m_bendDownCents.load( std::memory_order_relaxed );

	int wheel = 0;
	if( offset != 0 && fileCents > 0 && maxOffset > 0 )
	{
		const double targetCents = static_cast<double>( offset )
				* ( rangeSemitones * 100 ) / maxOffset;
		wheel = static_cast<int>( std::lround(
				targetCents * maxOffset / fileCents ) );
		wheel = std::clamp( wheel, -maxOffset, maxOffset );
	}
	sfizz_send_pitch_wheel( m_synth, 0, wheel );
}




void SfizzInstrument::applyArticulation()
{
	if( !m_articulationDirty.exchange( false, std::memory_order_acq_rel ) )
	{
		return;
	}

	// A keyswitch is an ordinary note: selecting it switches the regions that
	// are listening to that key. -1 means "whatever the file prefers".
	const int key = m_articulation >= 0 ? m_articulation : m_defaultKeyswitch;
	if( key < 0 || key > 127 || m_synth == nullptr )
	{
		return;
	}

	sfizz_send_note_on( m_synth, 0, key, 127 );
	sfizz_send_note_off( m_synth, 0, key, 0 );
}




void SfizzInstrument::setArticulation( int key )
{
	if( m_articulation == key )
	{
		return;
	}

	m_articulation = key;
	m_articulationDirty.store( true, std::memory_order_release );

	// Apply at once so it also works while playback is stopped
	{
		QMutexLocker lock( &m_synthMutex );
		applyArticulation();
	}

	if( Engine::getSong() != nullptr )
	{
		Engine::getSong()->setModified();
	}
}




void SfizzInstrument::syncTransport()
{
	Song * song = Engine::getSong();
	if( song == nullptr )
	{
		return;
	}

	const float bpm = song->getTempo();
	if( bpm != m_lastBpm )
	{
		m_lastBpm = bpm;
		sfizz_send_bpm_tempo( m_synth, 0, bpm );
	}

	MeterModel & sig = song->getTimeSigModel();
	const int beatsPerBar = sig.getNumerator();
	const int beatUnit = sig.getDenominator();
	if( beatsPerBar != m_lastBeatsPerBar || beatUnit != m_lastBeatUnit )
	{
		m_lastBeatsPerBar = beatsPerBar;
		m_lastBeatUnit = beatUnit;
		sfizz_send_time_signature( m_synth, 0, beatsPerBar, beatUnit );
	}

	const int playbackState = song->isPlaying() ? 1 : 0;
	if( playbackState != m_lastPlaybackState )
	{
		m_lastPlaybackState = playbackState;
		sfizz_send_playback_state( m_synth, 0, playbackState );
	}

	// Offline rendering can run ahead of real time
	const bool freewheeling = song->isExporting();
	if( freewheeling != m_freewheeling )
	{
		m_freewheeling = freewheeling;
		if( freewheeling )
		{
			// An export is not time critical, so render with the best
			// resampling quality the engine has
			sfizz_set_sample_quality( m_synth, SFIZZ_PROCESS_FREEWHEELING, 10 );
			sfizz_set_oscillator_quality( m_synth, SFIZZ_PROCESS_FREEWHEELING, 3 );
			sfizz_enable_freewheeling( m_synth );
		}
		else { sfizz_disable_freewheeling( m_synth ); }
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
		if( !m_synthMutex.tryLock() )
		{
			for( f_cnt_t frame = 0; frame < frames; ++frame )
			{
				_working_buffer[frame][0] = 0.0f;
				_working_buffer[frame][1] = 0.0f;
			}
			return;
		}
		if( m_synth == nullptr )
		{
			m_synthMutex.unlock();
			for( f_cnt_t frame = 0; frame < frames; ++frame )
			{
				_working_buffer[frame][0] = 0.0f;
				_working_buffer[frame][1] = 0.0f;
			}
			return;
		}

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

		if( m_qualityDirty.exchange( false, std::memory_order_acq_rel ) )
		{
			sfizz_set_sample_quality( m_synth, SFIZZ_PROCESS_LIVE,
					m_sampleQuality.load( std::memory_order_relaxed ) );
			sfizz_set_oscillator_quality( m_synth, SFIZZ_PROCESS_LIVE,
					m_oscQuality.load( std::memory_order_relaxed ) );
		}

		applyPendingControls();
		applyPitchBend();
		applyArticulation();
		syncTransport();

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
		m_synthMutex.unlock();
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
