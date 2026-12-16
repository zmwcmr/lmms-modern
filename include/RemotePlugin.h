/*
 * RemotePlugin.h - base class providing RPC like mechanisms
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

#ifndef LMMS_REMOTE_PLUGIN_H
#define LMMS_REMOTE_PLUGIN_H

#include <QThread>
#include <QProcess>
#include <QRecursiveMutex>

#include "PluginProcessSupervisor.h"
#include "RemotePluginBase.h"
#include "SharedMemory.h"
#include "LmmsTypes.h"

namespace lmms
{

class MidiEvent;
class SampleFrame;

class LMMS_EXPORT RemotePlugin : public QObject, public RemotePluginBase
{
	Q_OBJECT
public:
	RemotePlugin();
	~RemotePlugin() override;

	//! Join the watcher while the owner's crash callbacks are still valid.
	void stopHost();

	inline bool isRunning()
	{
#ifdef DEBUG_REMOTE_PLUGIN
		return true;
#else
		return m_supervisor.isRunning();
#endif // DEBUG_REMOTE_PLUGIN
	}

	bool init( const QString &pluginExecutable, bool waitForInitDoneMsg, QStringList extraArgs = {} );

	inline void waitForHostInfoGotten()
	{
		m_failed = waitForMessage( IdHostInfoGotten, false, 15000 ).id
							!= IdHostInfoGotten;
	}

	inline void waitForInitDone( bool _busyWaiting = true )
	{
		m_failed = waitForMessage( IdInitDone, _busyWaiting, 15000 ).id
							!= IdInitDone;
	}

	bool processMessage( const message & _m ) override;

	bool process( const SampleFrame* _in_buf, SampleFrame* _out_buf );
	//! Process with an arbitrary number of planar output channels.
	bool processChannels( const SampleFrame* _in_buf,
		float* const* _out_channels, int _out_channel_count,
		f_cnt_t frames );

	void processMidiEvent( const MidiEvent&, const f_cnt_t _offset );

	void updateSampleRate( sample_rate_t _sr )
	{
		lock();
		sendMessage( message( IdSampleRateInformation ).addInt( _sr ) );
		waitForMessage( IdInformationUpdated, true );
		unlock();
	}


	virtual void toggleUI()
	{
		lock();
		sendMessage( IdToggleUI );
		unlock();
	}

	int inputCount() const { return m_inputCount; }
	int outputCount() const { return m_outputCount; }

	int isUIVisible()
	{
		lock();
		sendMessage( IdIsUIVisible );
		unlock();
		message m = waitForMessage( IdIsUIVisible );
		return m.id != IdIsUIVisible ? -1 : m.getInt() ? 1 : 0;
	}

	inline bool failed() const
	{
		return m_failed;
	}

	//! True when the child process died abnormally (crash or forced kill).
	bool crashed() const
	{
		return m_crashed.load(std::memory_order_relaxed);
	}
	//! Exit code reported by the child, or 0 when it did not exit normally.
	int crashExitCode() const
	{
		return m_exitCode.load(std::memory_order_relaxed);
	}
	//! Reset the crash marker, for example after recreating the child.
	void clearCrashed()
	{
		m_crashed.store(false, std::memory_order_relaxed);
		m_exitCode.store(0, std::memory_order_relaxed);
	}
	//! PID of the child host captured while it was starting.
	qint64 hostProcessId() const { return m_hostPid; }
	//! Executable used for the child host.
	const QString& hostExecutable() const { return m_hostExecutable; }
	//! Exit status of the child process, valid after it finished.
	QProcess::ExitStatus exitStatus() const { return m_supervisor.exitStatus(); }

	inline void lock()
	{
		m_commMutex.lock();
	}

	//! Non-blocking variant for the audio thread.
	inline bool tryLock()
	{
		return m_commMutex.tryLock();
	}

	inline void unlock()
	{
		m_commMutex.unlock();
	}

public slots:
	virtual void showUI();
	virtual void hideUI();

signals:
	//! Emitted from the child-process watcher path when it dies abnormally.
	//! @param exitCode child exit code, 0 when it was killed by a signal
	void crashed(int exitCode);

protected:
	//! Called with the communication lock held, before submitting a block.
	virtual bool sendPendingControls() { return true; }

	inline void setSplittedChannels( bool _on )
	{
		m_splitChannels = _on;
	}


	std::atomic<bool> m_failed;
private:
	void resizeSharedProcessingMemory();
	bool collectProcessingResult(bool offline);
	void submitProcessingBlock(f_cnt_t frames, bool offline);

	//! Set by the child-process handlers; read by the GUI through crashed().
	std::atomic<bool> m_crashed{false};
	std::atomic<int> m_exitCode{0};


	PluginProcessSupervisor m_supervisor;
	qint64 m_hostPid = 0;
	QString m_hostExecutable;

	QRecursiveMutex m_commMutex;
	bool m_splitChannels;

	SharedMemory<float[]> m_audioBuffer;
	std::size_t m_audioBufferSize;
	//! A block has been submitted and its result may still be in flight.
	std::atomic<bool> m_processPending{false};
	//! Set by the common message dispatcher, including during GUI requests.
	bool m_processDone = false;
	//! Frames of the in-flight block; output layout uses this stride.
	f_cnt_t m_pendingFrames = 0;

	int m_inputCount;
	int m_outputCount;

#ifndef SYNC_WITH_SHM_FIFO
	int m_server;
	QString m_socketFile;
#endif // not SYNC_WITH_SHM_FIFO



private slots:
	void processFinished( int exitCode, QProcess::ExitStatus exitStatus );
	void processErrored(QProcess::ProcessError err );
} ;

inline std::string QSTR_TO_STDSTR(QString const& qstr)
{
	return qstr.toStdString();
}

} // namespace lmms

#endif // LMMS_REMOTE_PLUGIN_H
