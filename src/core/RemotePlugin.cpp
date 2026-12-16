/*
 * RemotePlugin.cpp - base class providing RPC like mechanisms
 *
 * Copyright (c) 2008-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#include "RemotePlugin.h"

#include <mutex>

//#define DEBUG_REMOTE_PLUGIN
#ifdef DEBUG_REMOTE_PLUGIN
#include <QDebug>
#endif

#ifdef LMMS_BUILD_WIN32
#include <windows.h>
#endif

#include "AudioEngine.h"
#include "Engine.h"
#include "MidiEvent.h"
#include "Song.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDebug>
#include <QDir>
#include <QThread>
#include <QUuid>

#ifndef SYNC_WITH_SHM_FIFO
#include <sys/socket.h>
#include <sys/un.h>
#endif

#ifdef LMMS_BUILD_WIN32

namespace {

[[maybe_unused]] HANDLE getRemotePluginJob()
{
	static const auto job = []
	{
		const auto job = CreateJobObject(nullptr, nullptr);

		auto limitInfo = JOBOBJECT_EXTENDED_LIMIT_INFORMATION{};
		limitInfo.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limitInfo, sizeof(limitInfo));

		return job;
	}();

	return job;
}

} // namespace

#endif // LMMS_BUILD_WIN32

namespace lmms
{

RemotePlugin::RemotePlugin() :
	QObject(),
#ifdef SYNC_WITH_SHM_FIFO
	RemotePluginBase( new shmFifo(), new shmFifo() ),
#else
	RemotePluginBase(),
#endif
	m_failed( true ),
	m_supervisor(PluginProcessSupervisor::Mode::WatcherThread),
	m_splitChannels( false ),
	m_audioBufferSize( 0 ),
	m_inputCount( DEFAULT_CHANNELS ),
	m_outputCount( DEFAULT_CHANNELS )
{
#ifndef SYNC_WITH_SHM_FIFO
	struct sockaddr_un sa;
	sa.sun_family = AF_LOCAL;

	m_socketFile = QDir::tempPath() + QDir::separator() +
						QUuid::createUuid().toString();
	auto path = m_socketFile.toUtf8();
	size_t length = path.length();
	if ( length >= sizeof sa.sun_path )
	{
		length = sizeof sa.sun_path - 1;
		qWarning( "Socket path too long." );
	}
	memcpy(sa.sun_path, path.constData(), length );
	sa.sun_path[length] = '\0';

	m_server = socket( PF_LOCAL, SOCK_STREAM, 0 );
	if ( m_server == -1 )
	{
		qWarning( "Unable to start the server." );
	}
	remove(path.constData());
	int ret = bind( m_server, (struct sockaddr *) &sa, sizeof sa );
	if ( ret == -1 || listen( m_server, 1 ) == -1 )
	{
		qWarning( "Unable to start the server." );
	}
#endif

	connect( m_supervisor.process(), SIGNAL(finished(int,QProcess::ExitStatus)),
		this, SLOT(processFinished(int,QProcess::ExitStatus)),
		Qt::DirectConnection );
	connect( m_supervisor.process(), SIGNAL(errorOccurred(QProcess::ProcessError)),
			 this, SLOT(processErrored(QProcess::ProcessError)),
		Qt::DirectConnection );
	// The old ProcessWatcher invalidated the transport after draining pending
	// messages; keep that behavior on the watcher thread.
	connect( &m_supervisor, &PluginProcessSupervisor::crashed, this,
		[this] { invalidate(); }, Qt::DirectConnection );
	m_supervisor.setPendingMessagesCallback([this] {
		return messagesLeft();
	});
}




void RemotePlugin::stopHost()
{
	// The child may need to be terminated on intentional shutdown. Do not
	// report that termination as a crash or call into a partially destroyed owner.
	disconnect(m_supervisor.process(), nullptr, this, nullptr);
	if( m_failed == false && isRunning() )
	{
		m_supervisor.stop( [this] {
			// A closed or full child socket must not block shutdown or raise SIGPIPE.
			std::unique_lock lock(m_commMutex, std::try_to_lock);
			if (lock) { trySendMessage(IdQuit); }
		} );
	}
	else
	{
		m_supervisor.stop();
	}
}


RemotePlugin::~RemotePlugin()
{
	stopHost();

#ifndef SYNC_WITH_SHM_FIFO
	if ( close( m_server ) == -1)
	{
		qWarning( "Error freeing resources." );
	}
	remove( m_socketFile.toUtf8().constData() );
#endif
}




bool RemotePlugin::init(const QString &pluginExecutable,
							bool waitForInitDoneMsg , QStringList extraArgs)
{
	lock();
	m_processPending = false;
	m_processDone = false;
	m_pendingFrames = 0;
	if( m_failed )
	{
#ifdef SYNC_WITH_SHM_FIFO
		reset( new shmFifo(), new shmFifo() );
#endif
		m_failed = false;
	}
	QString exec = QFileInfo(QDir("plugins:"), pluginExecutable).absoluteFilePath();

	// We may have received a directory via a environment variable
	if (const char* env_path = std::getenv("LMMS_PLUGIN_DIR"))
			exec = QFileInfo(QDir(env_path), pluginExecutable).absoluteFilePath();

#ifdef LMMS_BUILD_APPLE
	// search current directory first
	QString curDir = QCoreApplication::applicationDirPath() + "/" + pluginExecutable;
	if( QFile( curDir ).exists() )
	{
		exec = curDir;
	}
#endif
#ifdef LMMS_BUILD_WIN32
	if( ! exec.endsWith( ".exe", Qt::CaseInsensitive ) )
	{
		exec += ".exe";
	}
#endif

	if( ! QFile( exec ).exists() )
	{
		qWarning( "Remote plugin '%s' not found",
						exec.toUtf8().constData() );
		m_failed = true;
		invalidate();
		unlock();
		return failed();
	}

	QStringList args;
#ifdef SYNC_WITH_SHM_FIFO
	// swap in and out for bidirectional communication
	args << QString::fromStdString(out()->shmKey());
	args << QString::fromStdString(in()->shmKey());
#else
	args << m_socketFile;
#endif
	args << extraArgs;
#ifndef DEBUG_REMOTE_PLUGIN
	m_supervisor.process()->setProcessChannelMode( QProcess::ForwardedChannels );
	m_supervisor.process()->setWorkingDirectory(
		QCoreApplication::applicationDirPath() );
	// the supervisor starts the process on the watcher thread to work
	// around QTBUG-8819
	m_supervisor.start( exec, args );
	m_hostExecutable = exec;
#else
	qDebug() << exec << args;
	m_hostExecutable = exec;
#endif

#ifndef SYNC_WITH_SHM_FIFO
	struct pollfd pollin;
	pollin.fd = m_server;
	pollin.events = POLLIN;

	switch ( poll( &pollin, 1, 30000 ) )
	{
		case -1:
			qWarning( "Unexpected poll error." );
			break;

		case 0:
			qWarning( "Remote plugin did not connect." );
			break;

		default:
			m_socket = accept( m_server, nullptr, nullptr );
			if ( m_socket == -1 )
			{
				qWarning( "Unexpected socket error." );
			}
	}
#endif

	sendMessage(message(IdSyncKey).addString(Engine::getSong()->syncKey()));
	resizeSharedProcessingMemory();

	if( waitForInitDoneMsg )
	{
		waitForInitDone();
	}
	m_hostPid = m_supervisor.processId();
	unlock();

	return failed();
}




bool RemotePlugin::process( const SampleFrame* _in_buf, SampleFrame* _out_buf )
{
	const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();

	const auto zeroOutput = [&] {
		if( _out_buf != nullptr )
		{
			zeroSampleFrames( _out_buf, frames );
		}
	};

	const auto* song = Engine::getSong();
	const bool offline = song != nullptr && song->isExporting();
	std::unique_lock transportLock(m_commMutex, std::defer_lock);
	if (offline) { transportLock.lock(); }
	else if (!transportLock.try_lock())
	{
		zeroOutput();
		return false;
	}

	if( m_failed )
	{
		m_processPending = false;
		zeroOutput();
		return false;
	}

	if (!m_audioBuffer)
	{
		// m_audioBuffer being zero means we didn't initialize everything so
		// far so process one message each time (and hope we get
		// information like SHM-key etc.) until we process messages
		// in a later stage of this procedure
		if( m_audioBufferSize == 0 )
		{
			fetchAndProcessAllMessages();
		}
		zeroOutput();
		return false;
	}

	bool hadResult = false;
	if( m_processPending )
	{
		if (!collectProcessingResult(offline))
		{
			zeroOutput();
			return false;
		}

		zeroOutput();
		const f_cnt_t copyFrames = std::min(frames, m_pendingFrames);
		const ch_cnt_t outputs = std::min<ch_cnt_t>(m_outputCount,
			DEFAULT_CHANNELS);
		if( _out_buf != nullptr && outputs > 0 )
		{
			if( m_splitChannels )
			{
				for( ch_cnt_t ch = 0; ch < outputs; ++ch )
				{
					for( f_cnt_t frame = 0; frame < copyFrames; ++frame )
					{
						_out_buf[frame][ch] = m_audioBuffer[
							( m_inputCount + ch ) * m_pendingFrames + frame];
					}
				}
			}
			else if( outputs == DEFAULT_CHANNELS )
			{
				const float* source = m_audioBuffer.get()
					+ m_inputCount * m_pendingFrames;
				copyToSampleFrames( _out_buf, source, copyFrames );
			}
			else
			{
				const auto* source = reinterpret_cast<const SampleFrame*>(
					m_audioBuffer.get() + m_inputCount * m_pendingFrames);
				for( ch_cnt_t ch = 0; ch < outputs; ++ch )
				{
					for( f_cnt_t frame = 0; frame < copyFrames; ++frame )
					{
						_out_buf[frame][ch] = source[frame][ch];
					}
				}
			}
		}
		m_processPending = false;
		hadResult = true;
	}
	else
	{
		zeroOutput();
	}

	// Prepare the next block only after the previous output was copied.
	memset( m_audioBuffer.get(), 0, m_audioBufferSize );

	ch_cnt_t inputs = std::min<ch_cnt_t>(m_inputCount, DEFAULT_CHANNELS);
	if( _in_buf != nullptr && inputs > 0 )
	{
		if( m_splitChannels )
		{
			for( ch_cnt_t ch = 0; ch < inputs; ++ch )
			{
				for( f_cnt_t frame = 0; frame < frames; ++frame )
				{
					m_audioBuffer[ch * frames + frame] =
							_in_buf[frame][ch];
				}
			}
		}
		else if( inputs == DEFAULT_CHANNELS )
		{
			auto target = m_audioBuffer.get();
			copyFromSampleFrames(target, _in_buf, frames);
		}
		else
		{
			auto o = (SampleFrame*)m_audioBuffer.get();
			for( ch_cnt_t ch = 0; ch < inputs; ++ch )
			{
				for( f_cnt_t frame = 0; frame < frames; ++frame )
				{
					o[frame][ch] = _in_buf[frame][ch];
				}
			}
		}
	}

	submitProcessingBlock(frames, offline);

	return hadResult;
}




bool RemotePlugin::processChannels( const SampleFrame* _in_buf,
	float* const* _out_channels, int _out_channel_count, f_cnt_t frames )
{
	const auto silenceOutputs = [&] {
		if (_out_channels == nullptr) { return; }
		for( int ch = 0; ch < _out_channel_count; ++ch )
		{
			if( _out_channels[ch] != nullptr )
			{
				std::fill_n( _out_channels[ch], frames, 0.0f );
			}
		}
	};

	const auto* song = Engine::getSong();
	const bool offline = song != nullptr && song->isExporting();
	std::unique_lock transportLock(m_commMutex, std::defer_lock);
	if (offline) { transportLock.lock(); }
	else if (!transportLock.try_lock())
	{
		silenceOutputs();
		return false;
	}

	if( m_failed )
	{
		m_processPending = false;
		silenceOutputs();
		return false;
	}

	if (!m_audioBuffer)
	{
		if( m_audioBufferSize == 0 )
		{
			fetchAndProcessAllMessages();
		}
		silenceOutputs();
		return false;
	}

	if( _out_channels == nullptr || _out_channel_count <= 0 )
	{
		silenceOutputs();
		return false;
	}

	// In live playback, consume the previous result only if it is ready.
	// The result is one block late, matching the host-side latency reported by
	// Vst2PluginHost; the audio graph keeps running while the child is busy.
	bool hadResult = false;
	if( m_processPending )
	{
		if (!collectProcessingResult(offline))
		{
			silenceOutputs();
			return false;
		}

		silenceOutputs();
		const int outputs = std::min<int>(m_outputCount, _out_channel_count);
		for( int ch = 0; ch < outputs; ++ch )
		{
			if( _out_channels[ch] == nullptr )
			{
				continue;
			}
			const float* source = m_audioBuffer.get()
				+ ( m_inputCount + ch ) * m_pendingFrames;
			std::copy_n( source, std::min(frames, m_pendingFrames),
				_out_channels[ch] );
		}
		m_processPending = false;
		hadResult = true;
	}

	if( m_outputCount <= 0 )
	{
		silenceOutputs();
		return hadResult;
	}

	// Prepare the next block. The child is not running yet, so the buffer can
	// be overwritten after the previous output has been copied above.
	memset( m_audioBuffer.get(), 0, m_audioBufferSize );

	ch_cnt_t inputs = std::min<ch_cnt_t>(m_inputCount, DEFAULT_CHANNELS);
	if( _in_buf != nullptr && inputs > 0 )
	{
		for( ch_cnt_t ch = 0; ch < inputs; ++ch )
		{
			for( f_cnt_t frame = 0; frame < frames; ++frame )
			{
				m_audioBuffer[ch * frames + frame] =
					_in_buf[frame][ch];
			}
		}
	}

	submitProcessingBlock(frames, offline);

	return hadResult;
}




bool RemotePlugin::collectProcessingResult(bool offline)
{
	QDeadlineTimer deadline;
	if (offline) { deadline.setRemainingTime(5000); }
	while (!m_failed && !isInvalid())
	{
		while (!m_processDone && !m_failed && messagesLeft())
		{
			if (fetchAndProcessNextMessage().id == IdUndefined) { break; }
		}
		if (m_processDone && !m_failed)
		{
			m_processDone = false;
			return true;
		}
		if (!offline) { return false; }
		if (deadline.hasExpired())
		{
			qWarning("Timed out waiting for the remote plugin to process audio");
			m_failed = true;
			m_processPending = false;
			invalidate();
			return false;
		}
		QThread::usleep(100);
	}
	return false;
}




void RemotePlugin::submitProcessingBlock(f_cnt_t frames, bool offline)
{
	const auto* song = Engine::getSong();
	message request(IdStartProcessing);
	request.addInt(song != nullptr ? song->vstPlaybackJumpGeneration() : 0);
	QDeadlineTimer deadline;
	if (offline) { deadline.setRemainingTime(5000); }
	while (!m_failed && !isInvalid())
	{
		if (sendPendingControls() && trySendMessage(request))
		{
			m_pendingFrames = frames;
			m_processPending = true;
			return;
		}
		if (!offline) { return; }
		if (deadline.hasExpired())
		{
			qWarning("Timed out submitting audio to the remote plugin");
			m_failed = true;
			invalidate();
			return;
		}
		QThread::usleep(100);
	}
}




void RemotePlugin::processMidiEvent( const MidiEvent & _e,
							const f_cnt_t _offset )
{
	if (_e.type() == MidiSysEx)
	{
		// Encoding a system exclusive message through the fixed-size event
		// fields would truncate it, so it gets its own binary safe message.
		message m( IdMidiSysEx );
		m.addString( std::string( _e.sysExData(), _e.sysExDataLen() ) );
		m.addInt( _offset );
		trySendMessage( m );
		return;
	}

	message m( IdMidiEvent );
	m.addInt( _e.type() );
	m.addInt( _e.channel() );
	m.addInt( _e.param( 0 ) );
	m.addInt( _e.param( 1 ) );
	m.addInt( _offset );
	trySendMessage( m );
}

void RemotePlugin::showUI()
{
	lock();
	sendMessage( IdShowUI );
	unlock();
}

void RemotePlugin::hideUI()
{
	lock();
	sendMessage( IdHideUI );
	unlock();
}




void RemotePlugin::resizeSharedProcessingMemory()
{
	const size_t s = (m_inputCount + m_outputCount) * Engine::audioEngine()->framesPerPeriod();
	try
	{
		m_audioBuffer.create(s);
	}
	catch (const std::runtime_error& error)
	{
		qCritical() << "Failed to allocate shared audio buffer:" << error.what();
		m_audioBuffer.detach();
		return;
	}
	m_audioBufferSize = s * sizeof(float);
	sendMessage(message(IdChangeSharedMemoryKey).addString(m_audioBuffer.key()));
}




void RemotePlugin::processFinished( int exitCode,
					QProcess::ExitStatus exitStatus )
{
	if ( exitStatus == QProcess::CrashExit )
	{
		qCritical() << "Remote plugin crashed";
		m_crashed.store(true, std::memory_order_relaxed);
		m_exitCode.store(exitCode, std::memory_order_relaxed);
	}
	else if ( exitCode )
	{
		qCritical() << "Remote plugin exit code: " << exitCode;
		m_crashed.store(true, std::memory_order_relaxed);
		m_exitCode.store(exitCode, std::memory_order_relaxed);
	}
	if (m_crashed.load(std::memory_order_relaxed))
	{
		emit crashed(m_exitCode.load(std::memory_order_relaxed));
	}
#ifndef SYNC_WITH_SHM_FIFO
	invalidate();
#endif
	m_failed = true;
	m_processPending = false;
}

void RemotePlugin::processErrored( QProcess::ProcessError err )
{
	qCritical() << "Process error: " << err;
	m_crashed.store(true, std::memory_order_relaxed);
	m_failed = true;
	m_processPending = false;
	emit crashed(0);
}




bool RemotePlugin::processMessage( const message & _m )
{
	lock();
	message reply_message( _m.id );
	bool reply = false;
	switch( _m.id )
	{
		case IdUndefined:
			unlock();
			return false;

		case IdInitDone:
			reply = true;
			break;

		case IdSampleRateInformation:
			reply = true;
			reply_message.addInt( Engine::audioEngine()->outputSampleRate() );
			break;

		case IdBufferSizeInformation:
			reply = true;
			reply_message.addInt( Engine::audioEngine()->framesPerPeriod() );
			break;

		case IdChangeInputCount:
			m_inputCount = _m.getInt( 0 );
			resizeSharedProcessingMemory();
			break;

		case IdChangeOutputCount:
			m_outputCount = _m.getInt( 0 );
			resizeSharedProcessingMemory();
			break;

		case IdChangeInputOutputCount:
			m_inputCount = _m.getInt( 0 );
			m_outputCount = _m.getInt( 1 );
			resizeSharedProcessingMemory();
			break;

		case IdDebugMessage:
			fprintf( stderr, "RemotePlugin::DebugMessage: %s",
						_m.getString( 0 ).c_str() );
			break;

		case IdProcessingDone:
			m_processDone = m_processPending;
			break;

		case IdQuit:
		default:
			break;
	}
	if( reply )
	{
		sendMessage( reply_message );
	}
	unlock();

	return true;
}


} // namespace lmms
