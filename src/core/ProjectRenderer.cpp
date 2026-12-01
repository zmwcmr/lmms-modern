/*
 * ProjectRenderer.cpp - ProjectRenderer-class for easily rendering projects
 *
 * Copyright (c) 2009 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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


#include <algorithm>

#include <QFile>
#include <QThread>

#include "ProjectRenderer.h"
#include "Song.h"
#include "PerfLog.h"
#include "Mixer.h"
#include "InstrumentTrack.h"
#include "Instrument.h"

#include "AudioFileWave.h"
#include "AudioFileOgg.h"
#include "AudioFileMP3.h"
#include "AudioFileFlac.h"


namespace lmms
{

namespace
{

//! Some hosted plugins build their DSP engine on a worker thread after being
//! loaded and report silence until that engine exists. Offline exports run far
//! faster than real time, so a short song can finish rendering before the
//! worker is done. Only pay for the settle period when a hosted plugin is
//! actually part of the project.
bool isHostedPluginNode(const QString& name)
{
	return name == QStringLiteral("vst3instrument")
		|| name == QStringLiteral("vst3effect")
		|| name == QStringLiteral("vst2instrument")
		|| name == QStringLiteral("vestige")
		|| name == QStringLiteral("lv2instrument")
		|| name == QStringLiteral("lv2effect")
		|| name.startsWith(QStringLiteral("carla"));
}

bool hasHostedPlugin(Song* song)
{
	if (song == nullptr)
	{
		return false;
	}
	for (Track* track : song->tracks())
	{
		const auto* instrumentTrack = dynamic_cast<const InstrumentTrack*>(track);
		if (instrumentTrack != nullptr && instrumentTrack->instrument() != nullptr
			&& isHostedPluginNode(instrumentTrack->instrument()->nodeName()))
		{
			return true;
		}
	}
	return false;
}
} // namespace


const std::array<ProjectRenderer::FileEncodeDevice, 5> ProjectRenderer::fileEncodeDevices
{

	FileEncodeDevice{ ProjectRenderer::ExportFileFormat::Wave,
		QT_TR_NOOP("WAV (*.wav)"), ".wav", &AudioFileWave::getInst},
	FileEncodeDevice{ ProjectRenderer::ExportFileFormat::Flac,
		QT_TR_NOOP("FLAC (*.flac)"), ".flac", &AudioFileFlac::getInst},
	FileEncodeDevice{ ProjectRenderer::ExportFileFormat::Ogg,
		QT_TR_NOOP("OGG (*.ogg)"),
					".ogg",
#ifdef LMMS_HAVE_OGGVORBIS
					&AudioFileOgg::getInst
#else
					nullptr
#endif
									},
	FileEncodeDevice{ProjectRenderer::ExportFileFormat::MP3,
		QT_TR_NOOP("MP3 (*.mp3)"),
					".mp3",
#ifdef LMMS_HAVE_MP3LAME
					&AudioFileMP3::getInst
#else
					nullptr
#endif
									},
	// Insert your own file-encoder infos here.
	// Maybe one day the user can add own encoders inside the program.

	FileEncodeDevice{ ProjectRenderer::ExportFileFormat::Count, nullptr, nullptr, nullptr }

} ;

ProjectRenderer::ProjectRenderer(
	const OutputSettings& outputSettings, ExportFileFormat exportFileFormat, const QString& outputFilename)
	: QThread(Engine::audioEngine())
	, m_fileDev(nullptr)
	, m_progress(0)
	, m_abort(false)
{
	AudioFileDeviceInstantiaton audioEncoderFactory = fileEncodeDevices[static_cast<std::size_t>(exportFileFormat)].m_getDevInst;

	if (audioEncoderFactory)
	{
		bool successful = false;

		m_fileDev = audioEncoderFactory(
					outputFilename, outputSettings, DEFAULT_CHANNELS,
					Engine::audioEngine(), successful );
		if( !successful )
		{
			delete m_fileDev;
			m_fileDev = nullptr;
		}
	}
}




// Little help function for getting file format from a file extension
// (only for registered file-encoders).
ProjectRenderer::ExportFileFormat ProjectRenderer::getFileFormatFromExtension(
							const QString & _ext )
{
	int idx = 0;
	while( fileEncodeDevices[idx].m_fileFormat != ExportFileFormat::Count )
	{
		if( QString( fileEncodeDevices[idx].m_extension ) == _ext )
		{
			return( fileEncodeDevices[idx].m_fileFormat );
		}
		++idx;
	}

	return( ExportFileFormat::Wave ); // Default.
}




QString ProjectRenderer::getFileExtensionFromFormat(
		ExportFileFormat fmt )
{
	return fileEncodeDevices[static_cast<std::size_t>(fmt)].m_extension;
}




void ProjectRenderer::startProcessing()
{

	if( isReady() )
	{
		// Have to do audio engine stuff with GUI-thread affinity in order to
		// make slots connected to sampleRateChanged()-signals being called immediately.
		Engine::audioEngine()->setAudioDevice(m_fileDev, false);

		start(
#ifndef LMMS_BUILD_WIN32
			QThread::HighPriority
#endif
						);

	}
}


void ProjectRenderer::run()
{
	PerfLogTimer perfLog("Project Render");

	Engine::getSong()->startExport();

	m_progress = 0;

	// Start processing before the warm-up period so the file device is ready.
	Engine::audioEngine()->startProcessing();

	// Give hosted plugins a bounded wall-clock period to finish any
	// asynchronous engine construction before the first block is rendered.
	if (hasHostedPlugin(Engine::getSong()))
	{
		// Under heavy CPU load the worker can take noticeably longer than
		// 1 s, so leave a margin; the environment variable allows tuning.
		int warmupMs = 2000;
		if (qEnvironmentVariableIsSet("LMMS_EXPORT_WARMUP_MS"))
		{
			warmupMs = qEnvironmentVariableIntValue("LMMS_EXPORT_WARMUP_MS");
		}
		if (warmupMs > 0)
		{
			QThread::msleep(static_cast<unsigned long>(warmupMs));
		}
	}

	// The first period is a warm-up period: plugins initialize and may only
	// publish their latency after processing a block. Discard it, then trim
	// the reported total latency from the beginning of the actual song stream.
	Engine::audioEngine()->renderNextPeriod();
	f_cnt_t framesToSkip = Engine::mixer()->totalLatency();

	// Continually track and emit progress percentage to listeners.
	while (!Engine::getSong()->isExportDone() && !m_abort.load(std::memory_order_relaxed))
	{
		const auto buffer = Engine::audioEngine()->renderNextPeriod();
		if (framesToSkip >= static_cast<f_cnt_t>(buffer.size()))
		{
			framesToSkip -= buffer.size();
		}
		else
		{
			m_fileDev->writeBuffer(buffer.data() + framesToSkip,
				buffer.size() - framesToSkip);
			framesToSkip = 0;
		}

		const int nprog = Engine::getSong()->getExportProgress();
		const int oldProgress = m_progress.load(std::memory_order_relaxed);
		if (oldProgress != nprog)
		{
			m_progress.store(nprog, std::memory_order_relaxed);
			emit progressChanged( nprog );
		}
	}

	// Let reverb/delay tails ring out after the song end, like Ardour.
	if (!m_abort.load(std::memory_order_relaxed))
	{
		int tailSeconds = 10;
		if (qEnvironmentVariableIsSet("LMMS_EXPORT_TAIL_SECONDS"))
		{
			tailSeconds = qEnvironmentVariableIntValue("LMMS_EXPORT_TAIL_SECONDS");
		}
		f_cnt_t tailFrames = static_cast<f_cnt_t>(
			Engine::audioEngine()->outputSampleRate() * std::max(0, tailSeconds));
		int silentPeriods = 0;
		while (tailFrames > 0 && !m_abort.load(std::memory_order_relaxed))
		{
			const auto buffer = Engine::audioEngine()->renderNextPeriod();
			float peak = 0.0f;
			for (const auto& frame : buffer)
			{
				peak = std::max(peak, std::max(std::fabs(frame.left()),
					std::fabs(frame.right())));
			}
			m_fileDev->writeBuffer(buffer.data(), buffer.size());
			tailFrames -= static_cast<f_cnt_t>(buffer.size());
			silentPeriods = peak < 1.0e-5f ? silentPeriods + 1 : 0;
			if (silentPeriods >= 4) { break; }
		}
	}

	// Notify the audio engine of the end of processing.
	Engine::audioEngine()->stopProcessing();

	Engine::getSong()->stopExport();

	perfLog.end();

	// If the user aborted export-process, the file has to be deleted.
	const QString f = m_fileDev->outputFile();
	if( m_abort.load(std::memory_order_relaxed) )
	{
		QFile( f ).remove();
	}
}




void ProjectRenderer::abortProcessing()
{
	m_abort.store(true, std::memory_order_relaxed);
	wait();
}



void ProjectRenderer::updateConsoleProgress()
{
	constexpr int cols = 50;
	static int rot = 0;
	auto buf = std::array<char, 80>{};
	auto prog = std::array<char, cols + 1>{};
	const int progress = m_progress.load(std::memory_order_relaxed);

	for( int i = 0; i < cols; ++i )
	{
		prog[i] = ( i*100/cols <= progress ? '-' : ' ' );
	}
	prog[cols] = 0;

	const auto activity = "|/-\\";
	std::ranges::fill(buf, 0);
	std::snprintf(buf.data(), buf.size(), "\r|%s|    %3d%%   %c  ", prog.data(), progress,
							activity[rot] );
	rot = ( rot+1 ) % 4;

	fprintf( stderr, "%s", buf.data() );
	fflush( stderr );
}


} // namespace lmms
