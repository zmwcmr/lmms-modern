/*
 * AudioEngineWorkerThread.cpp - implementation of AudioEngineWorkerThread
 *
 * Copyright (c) 2009-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#include "AudioEngineWorkerThread.h"

#include <QDebug>
#include <QMutex>
#include <QWaitCondition>

#include <thread>

#include "AudioEngine.h"
#include "Hardware.h"
#include "LmmsCommonMacros.h"
#include "ThreadableJob.h"

namespace lmms
{

AudioEngineWorkerThread::JobQueue AudioEngineWorkerThread::globalJobQueue;
QWaitCondition * AudioEngineWorkerThread::queueReadyWaitCond = nullptr;
QList<AudioEngineWorkerThread *> AudioEngineWorkerThread::workerThreads;

// implementation of internal JobQueue
void AudioEngineWorkerThread::JobQueue::reset( OperationMode _opMode )
{
	m_writeIndex = 0;
	m_itemsDone = 0;
	m_opMode.store( _opMode, std::memory_order_relaxed );
}




void AudioEngineWorkerThread::JobQueue::addJob( ThreadableJob * _job )
{
	if( _job->requiresProcessing() )
	{
		// update job state
		_job->queue();
		// actually queue the job via atomic operations
		auto index = m_writeIndex++;
		if (index < JOB_QUEUE_SIZE) {
			m_items[index] = _job;
		} else {
			qWarning() << "Job queue is full!";
			++m_itemsDone;
		}
	}
}



void AudioEngineWorkerThread::JobQueue::run()
{
	bool processedJob = true;
	while (processedJob && m_itemsDone < m_writeIndex)
	{
		processedJob = false;
		for (auto i = std::size_t{0}; i < m_writeIndex && i < JOB_QUEUE_SIZE; ++i)
		{
			ThreadableJob * job = m_items[i].exchange(nullptr);
			if( job )
			{
				if( !job->process() )
				{
					// A duplicate queue entry was already being processed by
					// another worker. Do not count it as done before that
					// processing finishes, or wait() returns while a job is
					// still touching objects the renderer may delete.
					while( job->state() ==
						ThreadableJob::ProcessingState::InProgress )
					{
						std::this_thread::yield();
					}
				}
				processedJob = true;
				++m_itemsDone;
			}
		}
		// always exit loop if we're not in dynamic mode
		processedJob = processedJob && ( m_opMode.load(
			std::memory_order_relaxed ) == OperationMode::Dynamic );
	}
}




void AudioEngineWorkerThread::JobQueue::wait()
{
	while (m_itemsDone < m_writeIndex) { busyWaitHint(); }
}





// implementation of worker threads

AudioEngineWorkerThread::AudioEngineWorkerThread( AudioEngine* audioEngine ) :
	QThread( audioEngine ),
	m_quit( false )
{
	// initialize global static data
	if( queueReadyWaitCond == nullptr )
	{
		queueReadyWaitCond = new QWaitCondition;
	}

	// keep track of all instantiated worker threads - this is used for
	// processing the last worker thread "inline", see comments in
	// AudioEngineWorkerThread::startAndWaitForJobs() for details
	workerThreads << this;

	resetJobQueue();
}




AudioEngineWorkerThread::~AudioEngineWorkerThread()
{
	workerThreads.removeAll( this );
}




void AudioEngineWorkerThread::quit()
{
	{
		QMutexLocker locker(&m_waitMutex);
		m_quit.store(true, std::memory_order_relaxed);
	}
	// Wake the idle worker immediately, and only after m_quit is visible.
	// Waiting for the next startAndWaitForJobs() call is too late during
	// engine teardown and leaves the QThread (and its internal wait
	// condition) to be destroyed while the thread is still alive.
	if (queueReadyWaitCond != nullptr)
	{
		queueReadyWaitCond->wakeAll();
	}
	resetJobQueue();
}




void AudioEngineWorkerThread::startAndWaitForJobs()
{
	queueReadyWaitCond->wakeAll();
	// The last worker-thread is never started. Instead it's processed "inline"
	// i.e. within the global AudioEngine thread. This way we can reduce latencies
	// that otherwise would be caused by synchronizing with another thread.
	globalJobQueue.run();
	globalJobQueue.wait();
}




void AudioEngineWorkerThread::run() noexcept LMMS_NONBLOCKING
{
	disableDenormals();

	for (;;)
	{
		QMutexLocker locker(&m_waitMutex);
		if (m_quit.load(std::memory_order_relaxed))
		{
			break;
		}
		// Bounded wait: if a wakeup from startAndWaitForJobs() lands between
		// the m_quit check and parking, don't sleep through the whole batch;
		// the renderer would spin in JobQueue::wait() until we look again.
		queueReadyWaitCond->wait(&m_waitMutex, 20);
		if (m_quit.load(std::memory_order_relaxed))
		{
			break;
		}
		locker.unlock();
		globalJobQueue.run();
	}
}

} // namespace lmms
