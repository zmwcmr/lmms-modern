/*
 * Lv2HostClient.cpp - client side of the LV2 host child process
 *
 * Copyright (c) 2026 LMMS contributors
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

#include "Lv2HostClient.h"

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QUuid>

#include "PluginHostPolicy.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <exception>
#include <mutex>

#ifndef SYNC_WITH_SHM_FIFO
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace lmms
{

namespace
{

/*! Serializes message transactions on a RemotePluginBase.
 *
 * The client is driven from the audio thread (processBlock) and the GUI
 * thread (control changes, UI, state save/restore, polling). Every
 * transaction is a send followed by a matching reply on a single
 * transport, so overlapping transactions would consume each other's
 * replies and drop audio blocks.
 */
class CommGuard
{
public:
	explicit CommGuard(QRecursiveMutex& mutex) : m_mutex(mutex)
	{
		m_mutex.lock();
	}
	~CommGuard()
	{
		m_mutex.unlock();
	}
	CommGuard(const CommGuard&) = delete;
	CommGuard& operator=(const CommGuard&) = delete;

private:
	QRecursiveMutex& m_mutex;
};

} // namespace

Lv2HostClient::Lv2HostClient(QObject* parent) :
	QObject(parent),
#ifdef SYNC_WITH_SHM_FIFO
	RemotePluginBase(new shmFifo(), new shmFifo()),
#else
	RemotePluginBase(),
#endif
	m_supervisor(PluginProcessSupervisor::Mode::Direct, this)
{
	connect(&m_supervisor, &PluginProcessSupervisor::crashed,
		this, [this] {
			m_lastExitCode = m_supervisor.exitCode();
			m_lastExitStatus = static_cast<int>(m_supervisor.exitStatus());
			m_lastExitByCrash =
				m_supervisor.exitStatus() == QProcess::CrashExit;
			if (!m_stopping)
			{
				m_crashed = true;
				markFailed(tr("The LV2 host process died"));
			}
		}, Qt::DirectConnection);

	// Writing to a child that has just died must not raise SIGPIPE and take
	// the host down with it.
#ifndef LMMS_BUILD_WIN32
	static const bool sigpipeIgnored = []
	{
		std::signal(SIGPIPE, SIG_IGN);
		return true;
	}();
	Q_UNUSED(sigpipeIgnored)
#endif
}




Lv2HostClient::~Lv2HostClient()
{
	stop();
}




bool Lv2HostClient::start(const QString& hostExecutable, const QString& pluginUri,
	sample_rate_t sampleRate, f_cnt_t framesPerBlock, int timeoutMs, int bufferedBlocks)
{
	const CommGuard commGuard(m_commMutex);
	stop();
	m_phase.store(PluginCrashPhase::Loading, std::memory_order_relaxed);
	m_error.clear();
	m_failed = true;
	m_crashed = false;
	m_lastExitCode = 0;
	m_lastExitStatus = 0;
	m_lastExitByCrash = false;
	m_hostPid = 0;
	m_hostExecutable.clear();
	m_ports.clear();
	m_pendingMidi.clear();
	m_midiOutput.clear();
	m_pendingTransport = {};
	m_transportDirty = false;
	m_controlSnapshot.clear();
	m_lastStateResult = -1;
	m_latency = 0;
	m_uiOpen = false;

	if (sampleRate == 0 || framesPerBlock == 0 || timeoutMs <= 0)
	{
		markFailed(tr("Invalid sample rate, block size or timeout for the LV2 host"));
		return false;
	}

#ifdef SYNC_WITH_SHM_FIFO
	// stop() invalidated the previous transport, so start from fresh FIFOs.
	reset(new shmFifo(), new shmFifo());
#else
	// The socket transport keeps its invalid flag, clear it for the new child.
	clearInvalid();
#endif

	QString exec = hostExecutable;
	if (exec.isEmpty())
	{
		exec = PluginHostPolicy::findHostExecutable(
			PluginHostPolicy::hostExecutableName(PluginFormat::Lv2),
			"LMMS_LV2_HOST");
		if (exec.isEmpty())
		{
			markFailed(tr("LV2 host 'lmms-lv2-host' was not found"));
			return false;
		}
	}
	QString resolved = exec;
	if (!QFileInfo(exec).isAbsolute() || !QFileInfo::exists(exec))
	{
		resolved = QFileInfo(QDir(QStringLiteral("plugins:")), exec).absoluteFilePath();
	}
	if (const char* env = std::getenv("LMMS_PLUGIN_DIR");
		env != nullptr && *env != '\0' && !QFileInfo(exec).isAbsolute())
	{
		resolved = QFileInfo(QDir(QString::fromLocal8Bit(env)), exec).absoluteFilePath();
	}
#ifdef LMMS_BUILD_WIN32
	if (!resolved.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
	{
		resolved += QStringLiteral(".exe");
	}
#endif
	if (!QFileInfo::exists(resolved))
	{
		markFailed(tr("LV2 host '%1' was not found").arg(resolved));
		return false;
	}

	m_sampleRate = sampleRate;
	m_framesPerBlock = framesPerBlock;
	m_bufferedBlocks = std::clamp(bufferedBlocks, 1, lv2host::AudioSegment::maxSlots - 1);
	m_slotCount = m_bufferedBlocks == 1 ? 1 : m_bufferedBlocks + 1;

	try
	{
		m_audio.create(lv2host::AudioSegment::floatCount(
			static_cast<std::size_t>(framesPerBlock)) * m_slotCount);
	}
	catch (const std::exception& error)
	{
		markFailed(tr("Could not allocate the LV2 audio segment: %1")
			.arg(QString::fromLocal8Bit(error.what())));
		return false;
	}

	QStringList args;
#ifdef SYNC_WITH_SHM_FIFO
	args = QStringList{
		QString::fromStdString(out()->shmKey()),
		QString::fromStdString(in()->shmKey()),
		pluginUri,
	};
#else
	m_socketFile = QDir::tempPath() + QDir::separator()
		+ QStringLiteral("lmms-lv2-host-")
		+ QUuid::createUuid().toString(QUuid::WithoutBraces);

	struct sockaddr_un address = {};
	address.sun_family = AF_LOCAL;
	const QByteArray path = QFile::encodeName(m_socketFile);
	if (static_cast<std::size_t>(path.size()) >= sizeof(address.sun_path))
	{
		markFailed(tr("Socket path for the LV2 host is too long"));
		return false;
	}
	std::memcpy(address.sun_path, path.constData(),
		static_cast<std::size_t>(path.size()) + 1);

	m_serverSocket = ::socket(PF_LOCAL, SOCK_STREAM, 0);
	if (m_serverSocket == -1)
	{
		markFailed(tr("Could not create the LV2 host socket"));
		return false;
	}
	::unlink(address.sun_path);
	if (::bind(m_serverSocket, reinterpret_cast<struct sockaddr*>(&address),
			sizeof(address)) == -1
		|| ::listen(m_serverSocket, 1) == -1)
	{
		markFailed(tr("Could not listen on the LV2 host socket"));
		return false;
	}
	args = QStringList{ m_socketFile, pluginUri };
#endif

	if (!m_supervisor.start(resolved, args, timeoutMs))
	{
		markFailed(tr("Could not start the LV2 host '%1'").arg(resolved));
		stop();
		return false;
	}
	m_hostExecutable = resolved;
	m_hostPid = m_supervisor.processId();

#ifndef SYNC_WITH_SHM_FIFO
	struct pollfd pollin = { m_serverSocket, POLLIN, 0 };
	switch (::poll(&pollin, 1, timeoutMs))
	{
		case -1:
			markFailed(tr("Unexpected error while waiting for the LV2 host"));
			stop();
			return false;
		case 0:
			markFailed(tr("The LV2 host did not connect"));
			stop();
			return false;
		default:
			m_socket = ::accept(m_serverSocket, nullptr, nullptr);
			if (m_socket == -1)
			{
				markFailed(tr("Could not accept the LV2 host connection"));
				stop();
				return false;
			}
	}
#endif

	sendMessage(message(IdBufferSizeInformation).addInt(static_cast<int>(framesPerBlock)));
	sendMessage(message(IdSampleRateInformation).addInt(static_cast<int>(sampleRate)));
	sendMessage(message(IdChangeSharedMemoryKey).addString(m_audio.key()).addInt(m_slotCount));

	if (!waitForReply(lv2host::IdReady, timeoutMs))
	{
		if (m_error.isEmpty())
		{
			markFailed(tr("The LV2 host did not become ready"));
		}
		stop();
		return false;
	}

	resetAudioSlots();
	// Match the old five second reply timeout before declaring the host dead.
	m_maxMissedBlocks = std::max(1, static_cast<int>(
		5.0 * sampleRate / static_cast<double>(std::max<f_cnt_t>(1, framesPerBlock))));

	m_failed = false;
	m_phase.store(PluginCrashPhase::Idle, std::memory_order_relaxed);
	return true;
}




void Lv2HostClient::stop()
{
	const CommGuard commGuard(m_commMutex);
	m_stopping = true;

	m_supervisor.stop([this] { sendMessage(message(IdQuit)); });

#ifndef SYNC_WITH_SHM_FIFO
	if (m_socket != -1)
	{
		::close(m_socket);
		m_socket = -1;
	}
	if (m_serverSocket != -1)
	{
		::close(m_serverSocket);
		m_serverSocket = -1;
	}
	if (!m_socketFile.isEmpty())
	{
		::unlink(QFile::encodeName(m_socketFile).constData());
		m_socketFile.clear();
	}
#endif

	m_stopping = false;
	m_failed = true;
	m_uiOpen = false;
	resetAudioSlots();
	clearAudioSegment();
}




bool Lv2HostClient::isRunning() const
{
	return !m_failed && m_supervisor.isRunning();
}




bool Lv2HostClient::processBlock(const float* const* in, float* const* out, f_cnt_t frames,
	ProcessingMode mode)
{
	m_phase.store(PluginCrashPhase::Processing, std::memory_order_relaxed);
	using namespace std::chrono;
	const auto period = m_nextPeriod.fetch_add(1, std::memory_order_relaxed);
	std::unique_lock<QRecursiveMutex> commLock(m_commMutex, std::try_to_lock);
	m_midiOutput.clear();
	if (!commLock.owns_lock() || m_failed || m_stopping || !m_audio
		|| frames == 0 || frames != m_framesPerBlock)
	{
		silenceOutput(out, frames);
		return false;
	}

	drainMessages();
	const bool singleSlot = m_slotCount == 1;
	const auto delay = static_cast<uint64_t>(m_bufferedBlocks);
	const auto outputPeriod = period >= delay ? period - delay : 0;
	const auto outputIndex = singleSlot ? 0 : static_cast<int>(outputPeriod % m_slotCount);
	auto& outputSlot = m_audioSlots[outputIndex];
	const bool outputDue = singleSlot || (period >= delay && outputSlot.period == outputPeriod);
	if (outputDue && outputSlot.state == SlotState::Pending && mode == ProcessingMode::Offline
		&& !waitForBlocks(seconds{5}, outputIndex))
	{
		if (!m_failed) { markFailed(tr("The LV2 host stopped responding")); }
	}

	if (m_failed || (hasPendingBlocks() && ++m_missedBlocks > m_maxMissedBlocks))
	{
		if (!m_failed) { markFailed(tr("The LV2 host stopped responding")); }
		silenceOutput(out, frames);
		return false;
	}

	const bool hadResult = outputDue && outputSlot.state == SlotState::Ready;
	const auto channelSamples = static_cast<std::size_t>(frames);
	const std::size_t planeBytes = channelSamples * sizeof(float);
	if (hadResult)
	{
		const float* output = m_audio.get()
			+ lv2host::AudioSegment::slotOffset(channelSamples, outputIndex)
			+ lv2host::AudioSegment::outputOffset(channelSamples);
		for (int ch = 0; ch < lv2host::AudioSegment::channels; ++ch)
		{
			if (out != nullptr && out[ch] != nullptr)
			{
				std::memcpy(out[ch], output + ch * channelSamples, planeBytes);
			}
		}
		m_midiOutput.swap(outputSlot.midiOutput);
		outputSlot.state = SlotState::Free;
	}
	else
	{
		silenceOutput(out, frames);
	}

	const auto inputIndex = static_cast<int>(period % m_slotCount);
	auto& inputSlot = m_audioSlots[inputIndex];
	// The child still owns this slot. Once it replies, the slot can be
	// reused, but its late output is never played in a later period.
	if (inputSlot.state == SlotState::Pending)
	{
		return hadResult;
	}

	float* input = m_audio.get() + lv2host::AudioSegment::slotOffset(channelSamples, inputIndex);
	for (int ch = 0; ch < lv2host::AudioSegment::channels; ++ch)
	{
		if (in != nullptr && in[ch] != nullptr)
		{
			std::memcpy(input + ch * channelSamples, in[ch], planeBytes);
		}
		else
		{
			std::memset(input + ch * channelSamples, 0, planeBytes);
		}
	}

	if (!m_pendingMidi.empty())
	{
		if (!trySendMessage(message(lv2host::IdMidiEvents)
			.addString(lv2host::encodeMidiEvents(m_pendingMidi))))
		{
			return hadResult;
		}
		m_pendingMidi.clear();
	}

	if (m_transportDirty)
	{
		if (!trySendMessage(message(lv2host::IdTransport)
			.addString(lv2host::encodeTransport(m_pendingTransport))))
		{
			return hadResult;
		}
		m_transportDirty = false;
	}

	if (trySendMessage(message(IdStartProcessing).addInt(inputIndex)))
	{
		inputSlot.period = period;
		inputSlot.state = SlotState::Pending;
	}
	return hadResult;
}




bool Lv2HostClient::blockPending() const
{
	const CommGuard commGuard(m_commMutex);
	return hasPendingBlocks();
}




bool Lv2HostClient::hasPendingBlocks(int slot) const
{
	if (slot >= 0) { return m_audioSlots[slot].state == SlotState::Pending; }
	return std::any_of(m_audioSlots.begin(), m_audioSlots.begin() + m_slotCount, [](const AudioSlot& block) {
		return block.state == SlotState::Pending;
	});
}




void Lv2HostClient::resetAudioSlots()
{
	for (auto& slot : m_audioSlots)
	{
		slot.state = SlotState::Free;
		slot.midiOutput.clear();
	}
	m_nextPeriod.store(0, std::memory_order_relaxed);
	m_missedBlocks = 0;
	m_pendingMidiOutput.clear();
}




bool Lv2HostClient::waitForIdle(int timeoutMs)
{
	const CommGuard commGuard(m_commMutex);
	if (!waitForBlocks(std::chrono::milliseconds{timeoutMs})) { return false; }
	resetAudioSlots();
	return true;
}




bool Lv2HostClient::waitForBlocks(std::chrono::microseconds budget, int slot)
{
	using namespace std::chrono;
	const auto deadline = steady_clock::now() + budget;

	while (hasPendingBlocks(slot))
	{
		if (m_failed || isInvalid()) { return false; }
		drainMessages();
		if (m_failed || isInvalid()) { return false; }
		if (!hasPendingBlocks(slot)) { return true; }
		const auto remaining = duration_cast<microseconds>(deadline - steady_clock::now());
		if (remaining <= microseconds::zero()) { return false; }

#if defined(LMMS_BUILD_LINUX) && !defined(SYNC_WITH_SHM_FIFO)
		const auto wholeSeconds = duration_cast<seconds>(remaining);
		const auto remainder = duration_cast<nanoseconds>(remaining - wholeSeconds);
		const timespec timeout{static_cast<time_t>(wholeSeconds.count()),
			static_cast<long>(remainder.count())};
		pollfd socket{m_socket, POLLIN, 0};
		if (::ppoll(&socket, 1, &timeout, nullptr) > 0 && !(socket.revents & POLLIN)) { return false; }
#else
		QThread::usleep(static_cast<unsigned long>(std::min(remaining, microseconds{100}).count()));
#endif
	}
	return true;
}




void Lv2HostClient::drainMessages()
{
	while (!isInvalid() && messagesLeft())
	{
		const auto m = fetchAndProcessNextMessage();
		if (m.id == IdUndefined)
		{
			break;
		}
		if (m.id == lv2host::IdFailed)
		{
			markFailed(m.getQString(0));
			break;
		}
	}
}



bool Lv2HostClient::processMessage(const message& m)
{
	switch (m.id)
	{
		case IdDebugMessage:
			qWarning() << "LV2 host:" << m.getQString(0);
			break;

		case lv2host::IdPortInfo:
		{
			Lv2HostPort port;
			port.index = m.getInt(0);
			port.symbol = m.getQString(1);
			port.name = m.getQString(2);
			port.kind = m.getQString(3);
			port.isInput = m.getInt(4) != 0;
			port.defaultValue = m.getFloat(5);
			port.minValue = m.getFloat(6);
			port.maxValue = m.getFloat(7);
			m_ports.push_back(port);
			break;
		}

		case lv2host::IdLatency:
			m_latency = m.getInt(0);
			break;

		case lv2host::IdMidiOut:
		{
			auto events = lv2host::decodeMidiEvents(m.getString(0));
			m_pendingMidiOutput.insert(m_pendingMidiOutput.end(),
				std::make_move_iterator(events.begin()),
				std::make_move_iterator(events.end()));
			break;
		}

		case lv2host::IdReady:
			if (m.getInt(0) != m_slotCount)
			{
				// Older helpers omit the slot count and use the first slot only.
				m_slotCount = 1;
				m_bufferedBlocks = 1;
			}
			break;

		case IdProcessingDone:
		{
			const int index = m.getInt(0);
			if (index >= 0 && index < m_slotCount && m_audioSlots[index].state == SlotState::Pending)
			{
				auto& slot = m_audioSlots[index];
				slot.midiOutput.swap(m_pendingMidiOutput);
				slot.state = SlotState::Ready;
				m_missedBlocks = 0;
			}
			m_pendingMidiOutput.clear();
			break;
		}

		case lv2host::IdUiClosed:
			m_uiOpen = false;
			qWarning() << "LV2 UI closed:" << m.getQString(0);
			emit uiClosed();
			break;

		case lv2host::IdStateSaved:
		case lv2host::IdStateRestored:
		case lv2host::IdPresetLoaded:
			m_lastStateResult = m.getInt(0);
			break;

		case lv2host::IdControlValues:
			m_controlSnapshot = lv2host::decodeControlValues(m.getString(0));
			break;

		default:
			break;
	}
	return false;
}




bool Lv2HostClient::setControlValue(int portIndex, float value)
{
	const CommGuard commGuard(m_commMutex);
	if (m_failed || portIndex < 0)
	{
		return false;
	}
	sendMessage(message(lv2host::IdControlValue)
		.addInt(portIndex)
		.addFloat(value));
	return true;
}




bool Lv2HostClient::trySetControlValue(int portIndex, float value)
{
	std::unique_lock<QRecursiveMutex> lock(m_commMutex, std::try_to_lock);
	if (!lock.owns_lock() || m_failed || portIndex < 0)
	{
		return false;
	}
	return trySendMessage(message(lv2host::IdControlValue)
		.addInt(portIndex)
		.addFloat(value));
}




void Lv2HostClient::setMidiEvents(std::vector<lv2host::MidiEventData> events)
{
	const CommGuard commGuard(m_commMutex);
	// If the previous period could not be submitted, deliver its events at
	// the start of the next one. Replacing the queue would lose note-offs.
	for (auto& event : m_pendingMidi) { event.frame = 0; }
	m_pendingMidi.insert(m_pendingMidi.end(), std::make_move_iterator(events.begin()),
		std::make_move_iterator(events.end()));
}




void Lv2HostClient::setTransport(const PluginTransportInfo& info)
{
	const CommGuard commGuard(m_commMutex);
	if (m_failed)
	{
		return;
	}
	m_pendingTransport = transportData(info);
	m_transportDirty = true;
}




bool Lv2HostClient::trySetTransport(const PluginTransportInfo& info)
{
	std::unique_lock<QRecursiveMutex> lock(m_commMutex, std::try_to_lock);
	if (!lock.owns_lock() || m_failed)
	{
		return false;
	}
	m_pendingTransport = transportData(info);
	m_transportDirty = true;
	return true;
}




bool Lv2HostClient::trySetMidiEvents(std::vector<lv2host::MidiEventData>&& events)
{
	std::unique_lock<QRecursiveMutex> lock(m_commMutex, std::try_to_lock);
	if (!lock.owns_lock() || m_failed)
	{
		return false;
	}
	for (auto& event : m_pendingMidi) { event.frame = 0; }
	m_pendingMidi.insert(m_pendingMidi.end(),
		std::make_move_iterator(events.begin()),
		std::make_move_iterator(events.end()));
	return true;
}




bool Lv2HostClient::showUi(float scale)
{
	m_phase.store(PluginCrashPhase::Editor, std::memory_order_relaxed);
	const CommGuard commGuard(m_commMutex);
	if (m_failed)
	{
		qWarning() << "Lv2HostClient::showUi ignored, host failed:" << m_error;
		return false;
	}
	sendMessage(message(lv2host::IdShowUI).addFloat(scale));
	m_uiOpen = true;
	return true;
}




void Lv2HostClient::hideUi()
{
	const CommGuard commGuard(m_commMutex);
	if (!m_failed)
	{
		sendMessage(message(lv2host::IdHideUI));
	}
	m_uiOpen = false;
}




void Lv2HostClient::destroyUi()
{
	const CommGuard commGuard(m_commMutex);
	if (!m_failed)
	{
		sendMessage(message(lv2host::IdDestroyUI));
	}
	m_uiOpen = false;
}




bool Lv2HostClient::saveState(const QString& directory, int timeoutMs)
{
	m_phase.store(PluginCrashPhase::SavingState, std::memory_order_relaxed);
	const CommGuard commGuard(m_commMutex);
	if (m_failed)
	{
		return false;
	}
	m_lastStateResult = -1;
	sendMessage(message(lv2host::IdSaveState).addString(directory.toStdString()));
	if (!waitForReply(lv2host::IdStateSaved, timeoutMs, directory))
	{
		return false;
	}
	return m_lastStateResult == 1;
}




bool Lv2HostClient::restoreState(const QString& directory, int timeoutMs)
{
	m_phase.store(PluginCrashPhase::LoadingState, std::memory_order_relaxed);
	const CommGuard commGuard(m_commMutex);
	if (m_failed)
	{
		return false;
	}
	if (!waitForIdle(timeoutMs)) { return false; }
	m_lastStateResult = -1;
	sendMessage(message(lv2host::IdRestoreState).addString(directory.toStdString()));
	if (!waitForReply(lv2host::IdStateRestored, timeoutMs))
	{
		return false;
	}
	return m_lastStateResult == 1;
}




bool Lv2HostClient::loadPreset(const QString& presetUri, int timeoutMs)
{
	const CommGuard commGuard(m_commMutex);
	if (m_failed)
	{
		return false;
	}
	if (!waitForIdle(timeoutMs)) { return false; }
	m_lastStateResult = -1;
	sendMessage(message(lv2host::IdLoadPreset).addString(presetUri.toStdString()));
	if (!waitForReply(lv2host::IdPresetLoaded, timeoutMs))
	{
		return false;
	}
	return m_lastStateResult == 1;
}




void Lv2HostClient::poll()
{
	const CommGuard commGuard(m_commMutex);
	if (m_failed)
	{
		return;
	}
	while (!isInvalid() && messagesLeft())
	{
		const auto m = fetchAndProcessNextMessage();
		if (m.id == IdUndefined)
		{
			break;
		}
	}
}




bool Lv2HostClient::waitForReply(int messageId, int timeoutMs, const QString& saveDirectory)
{
	QElapsedTimer timer;
	timer.start();

	while (timer.elapsed() < timeoutMs)
	{
		if (isInvalid())
		{
			// Do not touch QProcess here: waitForReply() runs on the audio
			// thread, and QProcess toggles its socket notifiers from these
			// calls. Doing that off the owner thread corrupts the GUI
			// dispatcher and crashed in QSocketNotifier::type() when the
			// host died with its UI open. Exit state is recorded by the
			// crashed() handler instead.
			qWarning() << "LV2 host transport invalidated; the host process died";
			if (m_error.isEmpty())
			{
				markFailed(tr("The LV2 host process died"));
			}
			return false;
		}

		while (messagesLeft() && !isInvalid())
		{
			const auto m = fetchAndProcessNextMessage();
			if (m.id == IdUndefined)
			{
				break;
			}
			// A late save acknowledgement must not complete a later save.
			if (m.id == messageId && (saveDirectory.isEmpty() || m.getQString(1) == saveDirectory))
			{
				return true;
			}
			if (m.id == lv2host::IdFailed)
			{
				const QString reason = m.getQString(0);
				markFailed(reason.isEmpty()
					? tr("The LV2 host reported a failure") : reason);
				return false;
			}
		}

		if (isInvalid())
		{
			// Do not touch QProcess here: waitForReply() runs on the audio
			// thread, and QProcess toggles its socket notifiers from these
			// calls. Doing that off the owner thread corrupts the GUI
			// dispatcher and crashed in QSocketNotifier::type() when the
			// host died with its UI open. Exit state is recorded by the
			// crashed() handler instead.
			qWarning() << "LV2 host transport invalidated; the host process died";
			if (m_error.isEmpty())
			{
				markFailed(tr("The LV2 host process died"));
			}
			return false;
		}

		if (!m_supervisor.isRunning())
		{
			if (!m_stopping)
			{
				qWarning() << "LV2 host exited with code" << m_lastExitCode
					<< "status" << m_lastExitStatus;
				emit crashed();
			}
			if (m_error.isEmpty())
			{
				markFailed(tr("The LV2 host process is not running"));
			}
			return false;
		}

		QThread::msleep(1);
	}

	return false;
}




void Lv2HostClient::markFailed(const QString& reason)
{
	m_failed = true;
	if (m_error.isEmpty())
	{
		m_error = reason;
	}
	qWarning() << "Lv2HostClient:" << reason;
	invalidate();
}




void Lv2HostClient::clearAudioSegment()
{
	m_audio.detach();
	m_framesPerBlock = 0;
	m_sampleRate = 0;
}




void Lv2HostClient::silenceOutput(float* const* out, f_cnt_t frames) const
{
	if (out == nullptr || frames == 0)
	{
		return;
	}
	for (int ch = 0; ch < lv2host::AudioSegment::channels; ++ch)
	{
		if (out[ch] != nullptr)
		{
			std::memset(out[ch], 0, static_cast<std::size_t>(frames) * sizeof(float));
		}
	}
}

} // namespace lmms
