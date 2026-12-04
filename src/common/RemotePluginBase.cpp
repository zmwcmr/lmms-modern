/*
 * RemotePluginBase.cpp - base class providing RPC like mechanisms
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

#include "RemotePluginBase.h"

#include <chrono>

#ifndef BUILD_REMOTE_PLUGIN_CLIENT
#include <QCoreApplication>
#include <QDebug>
#include <QThread>
#endif

#if !defined(SYNC_WITH_SHM_FIFO) && !defined(_WIN32)
#include <cerrno>
#include <sys/socket.h>
#include <poll.h>
#endif


namespace lmms
{


#ifdef SYNC_WITH_SHM_FIFO
RemotePluginBase::RemotePluginBase(shmFifo * _in, shmFifo * _out) :
	m_in(_in),
	m_out(_out)
#else
RemotePluginBase::RemotePluginBase() :
	m_socket(-1),
	m_invalid(false)
#endif
{
	// make sure, we're using common ways to print/scan
	// floats to/from strings (',' vs. '.' for decimal point etc.)
	setlocale(LC_NUMERIC, "C");
#ifndef SYNC_WITH_SHM_FIFO
	pthread_mutex_init(&m_receiveMutex, nullptr);
	pthread_mutex_init(&m_sendMutex, nullptr);
#endif
}




RemotePluginBase::~RemotePluginBase()
{
#ifdef SYNC_WITH_SHM_FIFO
	delete m_in;
	delete m_out;
#else
	pthread_mutex_destroy(&m_receiveMutex);
	pthread_mutex_destroy(&m_sendMutex);
#endif
}




int RemotePluginBase::sendMessage(const message & _m)
{
#ifdef SYNC_WITH_SHM_FIFO
	m_out->lock();
	m_out->writeInt(_m.id);
	m_out->writeInt(_m.data.size());
	int j = 8;
	for (unsigned int i = 0; i < _m.data.size(); ++i)
	{
		m_out->writeString(_m.data[i]);
		j += 4 + _m.data[i].size();
	}
	m_out->unlock();
	m_out->messageSent();
#else
	pthread_mutex_lock(&m_sendMutex);
	writeInt(_m.id);
	writeInt(_m.data.size());
	int j = 8;
	for (const auto& str : _m.data)
	{
		writeString(str);
		j += 4 + str.size();
	}
	pthread_mutex_unlock(&m_sendMutex);
#endif

	return j;
}




bool RemotePluginBase::trySendMessage(const message & _m)
{
#ifdef SYNC_WITH_SHM_FIFO
	if (isInvalid())
	{
		return false;
	}
	std::size_t total = 2 * sizeof(int32_t);
	for (const auto& part : _m.data)
	{
		total += sizeof(int32_t) + part.size();
		if (total > SHM_FIFO_SIZE)
		{
			return false;
		}
	}
	if (!m_out->tryReserve(static_cast<int>(total)))
	{
		return false;
	}
	m_out->writeInt(_m.id);
	m_out->writeInt(static_cast<int>(_m.data.size()));
	for (const auto& part : _m.data)
	{
		m_out->writeString(part);
	}
	m_out->unlock();
	m_out->messageSent();
	return true;
#else
#ifdef _WIN32
	// No portable non-blocking socket write here; keep the old behavior.
	sendMessage(_m);
	return true;
#else
	if (isInvalid() || m_socket < 0)
	{
		return false;
	}
	// Never wait for the GUI thread's in-flight write. If it owns the lock,
	// this block is skipped and the caller retries on the next period.
	if (pthread_mutex_trylock(&m_sendMutex) != 0)
	{
		return false;
	}
	struct SendGuard
	{
		pthread_mutex_t* mutex;
		~SendGuard() { pthread_mutex_unlock(mutex); }
	} guard{&m_sendMutex};

	constexpr std::size_t maxMessageBytes = 64u * 1024u * 1024u;
	std::string payload;
	payload.reserve(16);
	const auto appendInt = [&payload](int32_t value) {
		payload.append(reinterpret_cast<const char*>(&value), sizeof(value));
	};
	appendInt(_m.id);
	if (_m.data.size() > 0x7fffffffu)
	{
		return false;
	}
	appendInt(static_cast<int32_t>(_m.data.size()));
	for (const auto& part : _m.data)
	{
		if (part.size() > maxMessageBytes)
		{
			return false;
		}
		appendInt(static_cast<int32_t>(part.size()));
		payload.append(part);
		if (payload.size() > maxMessageBytes)
		{
			return false;
		}
	}

	std::size_t sent = 0;
	int sendFlags = MSG_DONTWAIT;
#ifdef MSG_NOSIGNAL
	sendFlags |= MSG_NOSIGNAL;
#endif
	while (sent < payload.size())
	{
		const ssize_t written = ::send(m_socket, payload.data() + sent,
			payload.size() - sent, sendFlags);
		if (written > 0)
		{
			sent += static_cast<std::size_t>(written);
			continue;
		}
		if (written < 0 && errno == EINTR)
		{
			continue;
		}
		if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
		{
			// Nothing was written: the complete message can be retried.
			// A partial frame would desynchronise the stream, so drop the
			// transport rather than writing the rest later.
			if (sent == 0) { return false; }
			invalidate();
			return false;
		}
		invalidate();
		return false;
	}
	return true;
#endif
#endif
}




RemotePluginBase::message RemotePluginBase::receiveMessage()
{
	constexpr int maxMessageParts = 1024 * 1024;
	constexpr std::size_t maxMessageBytes = 64u * 1024u * 1024u;
#ifdef SYNC_WITH_SHM_FIFO
	m_in->waitForMessage();
	m_in->lock();
	message m;
	m.id = m_in->readInt();
	const int s = m_in->readInt();
	if (s < 0 || s > maxMessageParts)
	{
		m_in->unlock();
		invalidate();
		return message();
	}
	std::size_t totalBytes = 0;
	for (int i = 0; i < s; ++i)
	{
		auto part = m_in->readString();
		totalBytes += part.size();
		if (totalBytes > maxMessageBytes)
		{
			m_in->unlock();
			invalidate();
			return message();
		}
		m.data.push_back(std::move(part));
	}
	m_in->unlock();
#else
	pthread_mutex_lock(&m_receiveMutex);
	message m;
	m.id = readInt();
	const int s = readInt();
	if (s < 0 || s > maxMessageParts)
	{
		pthread_mutex_unlock(&m_receiveMutex);
		invalidate();
		return message();
	}
	std::size_t totalBytes = 0;
	for (int i = 0; i < s; ++i)
	{
		auto part = readString();
		totalBytes += part.size();
		if (totalBytes > maxMessageBytes)
		{
			pthread_mutex_unlock(&m_receiveMutex);
			invalidate();
			return message();
		}
		m.data.push_back(std::move(part));
	}
	pthread_mutex_unlock(&m_receiveMutex);
#endif
	return m;
}




RemotePluginBase::message RemotePluginBase::waitForMessage(
							const message & _wm,
							bool _busy_waiting,
							int timeoutMs)
{
#ifndef BUILD_REMOTE_PLUGIN_CLIENT
	const auto deadline = timeoutMs > 0
		? std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs)
		: std::chrono::steady_clock::time_point::max();
	if (_busy_waiting)
	{
		// No point processing events outside of the main thread
		_busy_waiting = QThread::currentThread() ==
					QCoreApplication::instance()->thread();
	}

	struct WaitDepthCounter
	{
		WaitDepthCounter(int & depth, bool busy) :
			m_depth(depth),
			m_busy(busy)
		{
			if (m_busy) { ++m_depth; }
		}

		~WaitDepthCounter()
		{
			if (m_busy) { --m_depth; }
		}

		int & m_depth;
		bool m_busy;
	};

	WaitDepthCounter wdc(waitDepthCounter(), _busy_waiting);
#endif
	while (!isInvalid())
	{
#ifndef BUILD_REMOTE_PLUGIN_CLIENT
		if (timeoutMs > 0 && std::chrono::steady_clock::now() >= deadline)
		{
			qWarning() << "Timed out waiting for remote plugin message"
				<< _wm.id;
			invalidate();
			return message();
		}
		if (_busy_waiting && !messagesLeft())
		{
			// FIXME: Can hang sometimes (due to too many messages?)
			QCoreApplication::processEvents(
				QEventLoop::ExcludeUserInputEvents, 50);
			continue;
		}
#endif
#ifndef BUILD_REMOTE_PLUGIN_CLIENT
#	if !defined(SYNC_WITH_SHM_FIFO) && !defined(_WIN32)
		if (timeoutMs > 0 && !messagesLeft())
		{
			const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
				deadline - std::chrono::steady_clock::now()).count();
			if (remaining <= 0)
			{
				qWarning() << "Timed out waiting for remote plugin message"
					<< _wm.id;
				invalidate();
				return message();
			}
			struct pollfd pollin;
			pollin.fd = m_socket;
			pollin.events = POLLIN;
			pollin.revents = 0;
			const int pollResult = ::poll(&pollin, 1, static_cast<int>(remaining));
			if (pollResult == 0)
			{
				qWarning() << "Timed out waiting for remote plugin message"
					<< _wm.id;
				invalidate();
				return message();
			}
			if (pollResult < 0)
			{
				// Interrupted by a signal; retry within the deadline.
				continue;
			}
		}
#	endif
#endif // BUILD_REMOTE_PLUGIN_CLIENT
		message m = receiveMessage();
		processMessage(m);
		if (m.id == _wm.id)
		{
			return m;
		}
		else if (m.id == IdUndefined)
		{
			return m;
		}
	}

	return message();
}

} // namespace lmms
