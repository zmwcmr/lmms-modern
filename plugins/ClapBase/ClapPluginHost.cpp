/*
 * ClapPluginHost.cpp - minimal CLAP PluginHost adapter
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

#include "ClapPluginHost.h"

#ifdef LMMS_HAVE_CLAP

#include <dlfcn.h>
#include <poll.h>

#include <clap/clap.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <QByteArray>

namespace
{

struct InputEvent
{
	const clap_event_header* header;
	std::size_t order;
};

// Reused across process() calls on the audio thread. The vectors keep their
// capacity, so a steady stream of parameter/MIDI events does not allocate.
struct ClapProcessScratch
{
	std::vector<clap_audio_buffer> inputs;
	std::vector<clap_audio_buffer> outputs;
	std::vector<float*> inputPointers;
	std::vector<float*> outputPointers;
	std::vector<float> silence;
	std::vector<float> discardedOutputs;
	std::vector<InputEvent> headers;
	std::vector<clap_event_param_value> paramEvents;
	std::vector<clap_event_note> noteEvents;
	std::vector<clap_event_midi> midiEvents;
	std::vector<clap_event_midi_sysex> sysexEvents;
	std::vector<QByteArray> sysexDumps;
};

ClapProcessScratch& processScratch()
{
	thread_local ClapProcessScratch scratch;
	return scratch;
}

} // namespace

namespace lmms
{

namespace
{

struct MemoryOStream
{
	clap_ostream stream = {};
	QByteArray data;
};

int64_t CLAP_ABI memoryWrite(const clap_ostream* stream, const void* buffer,
	uint64_t size)
{
	auto* out = reinterpret_cast<MemoryOStream*>(
		const_cast<clap_ostream*>(stream));
	out->data.append(static_cast<const char*>(buffer),
		static_cast<int>(size));
	return static_cast<int64_t>(size);
}

struct MemoryIStream
{
	clap_istream stream = {};
	QByteArray data;
	qint64 position = 0;
};

int64_t CLAP_ABI memoryRead(const clap_istream* stream, void* buffer,
	uint64_t size)
{
	auto* in = reinterpret_cast<MemoryIStream*>(
		const_cast<clap_istream*>(stream));
	const qint64 available = in->data.size() - in->position;
	const qint64 count = std::min<qint64>(available,
		static_cast<qint64>(size));
	if (count <= 0) { return 0; }
	std::memcpy(buffer, in->data.constData() + in->position,
		static_cast<size_t>(count));
	in->position += count;
	return count;
}

void CLAP_ABI hostParamsRescan(const clap_host* host,
	clap_param_rescan_flags)
{
	if (host == nullptr) { return; }
	if (auto* self = static_cast<ClapPluginHost*>(host->host_data))
	{
		self->markParamsRescan();
	}
}
void CLAP_ABI hostParamsClear(const clap_host*, clap_id, clap_param_clear_flags) {}
void CLAP_ABI hostParamsRequestFlush(const clap_host*) {}

struct OutputEventList
{
	struct alignas(double) Event { uint8_t bytes[64]; };
	std::array<Event, 256> events;
	std::size_t count = 0;
};

bool CLAP_ABI outputEventsPush(const clap_output_events* list,
	const clap_event_header* event)
{
	if (!event || event->size < sizeof(*event) || event->size > 64) { return false; }
	auto* out = static_cast<OutputEventList*>(list->ctx);
	if (out->count == out->events.size()) { return false; }
	std::memcpy(out->events[out->count++].bytes, event, event->size);
	return true;
}

const clap_host_params g_hostParams = {
	hostParamsRescan,
	hostParamsClear,
	hostParamsRequestFlush,
};

bool CLAP_ABI hostTimerRegister(const clap_host* host, uint32_t periodMs,
	clap_id* timerId);
bool CLAP_ABI hostTimerUnregister(const clap_host* host, clap_id timerId);

const clap_host_timer_support g_hostTimerSupport = {
	hostTimerRegister,
	hostTimerUnregister,
};

bool CLAP_ABI hostPosixRegister(const clap_host* host, int fd,
	clap_posix_fd_flags_t flags);
bool CLAP_ABI hostPosixModify(const clap_host* host, int fd,
	clap_posix_fd_flags_t flags);
bool CLAP_ABI hostPosixUnregister(const clap_host* host, int fd);

const clap_host_posix_fd_support g_hostPosixFd = {
	hostPosixRegister,
	hostPosixModify,
	hostPosixUnregister,
};
void CLAP_ABI hostLatencyChanged(const clap_host* host);
void CLAP_ABI hostStateMarkDirty(const clap_host* host);
void CLAP_ABI hostLog(const clap_host* host, clap_log_severity severity,
	const char* message);
bool CLAP_ABI hostIsMainThread(const clap_host* host);
bool CLAP_ABI hostIsAudioThread(const clap_host* host);
void CLAP_ABI hostGuiResizeHintsChanged(const clap_host* host);
bool CLAP_ABI hostGuiRequestResize(const clap_host* host, uint32_t width,
	uint32_t height);
bool CLAP_ABI hostGuiRequestShow(const clap_host* host);
bool CLAP_ABI hostGuiRequestHide(const clap_host* host);
void CLAP_ABI hostGuiClosed(const clap_host* host, bool wasDestroyed);

const clap_host_latency g_hostLatency = {
	hostLatencyChanged,
};

const clap_host_state g_hostState = {
	hostStateMarkDirty,
};

const clap_host_log g_hostLog = {
	hostLog,
};

const clap_host_thread_check g_hostThreadCheck = {
	hostIsMainThread,
	hostIsAudioThread,
};

const clap_host_gui g_hostGui = {
	hostGuiResizeHintsChanged,
	hostGuiRequestResize,
	hostGuiRequestShow,
	hostGuiRequestHide,
	hostGuiClosed,
};

uint32_t CLAP_ABI inputEventsSize(const clap_input_events* list)
{
	return static_cast<uint32_t>(
		reinterpret_cast<const std::vector<InputEvent>*>(
			list->ctx)->size());
}

const clap_event_header* CLAP_ABI inputEventsGet(
	const clap_input_events* list, uint32_t index)
{
	const auto* events =
		reinterpret_cast<const std::vector<InputEvent>*>(
			list->ctx);
	return index < events->size() ? (*events)[index].header : nullptr;
}

const void* CLAP_ABI hostGetExtension(const clap_host*, const char* id)
{
	if (id != nullptr && std::strcmp(id, CLAP_EXT_PARAMS) == 0)
	{
		return &g_hostParams;
	}
	if (id != nullptr && std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) == 0)
	{
		return &g_hostTimerSupport;
	}
	if (id != nullptr && std::strcmp(id, CLAP_EXT_POSIX_FD_SUPPORT) == 0)
	{
		return &g_hostPosixFd;
	}
	if (id != nullptr && std::strcmp(id, CLAP_EXT_LATENCY) == 0)
	{
		return &g_hostLatency;
	}
	if (id != nullptr && std::strcmp(id, CLAP_EXT_STATE) == 0)
	{
		return &g_hostState;
	}
	if (id != nullptr && std::strcmp(id, CLAP_EXT_LOG) == 0)
	{
		return &g_hostLog;
	}
	if (id != nullptr && std::strcmp(id, CLAP_EXT_THREAD_CHECK) == 0)
	{
		return &g_hostThreadCheck;
	}
	if (id != nullptr && std::strcmp(id, CLAP_EXT_GUI) == 0)
	{
		return &g_hostGui;
	}
	return nullptr;
}

void CLAP_ABI hostRequestRestart(const clap_host* host)
{
	if (host && host->host_data) { static_cast<ClapPluginHost*>(host->host_data)->requestRestart(); }
}
void CLAP_ABI hostRequestProcess(const clap_host*) {}
void CLAP_ABI hostRequestCallback(const clap_host*) {}

bool CLAP_ABI hostTimerRegister(const clap_host* host, uint32_t periodMs,
	clap_id* timerId)
{
	if (host == nullptr || timerId == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->registerTimer(periodMs, timerId);
}

bool CLAP_ABI hostTimerUnregister(const clap_host* host, clap_id timerId)
{
	if (host == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->unregisterTimer(timerId);
}

bool CLAP_ABI hostPosixRegister(const clap_host* host, int fd,
	clap_posix_fd_flags_t flags)
{
	if (host == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->registerPosixFd(fd, flags);
}

bool CLAP_ABI hostPosixModify(const clap_host* host, int fd,
	clap_posix_fd_flags_t flags)
{
	if (host == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->modifyPosixFd(fd, flags);
}

bool CLAP_ABI hostPosixUnregister(const clap_host* host, int fd)
{
	if (host == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->unregisterPosixFd(fd);
}
void CLAP_ABI hostLatencyChanged(const clap_host* host)
{
	if (host == nullptr) { return; }
	if (auto* self = static_cast<ClapPluginHost*>(host->host_data))
	{
		self->refreshLatency();
	}
}

void CLAP_ABI hostStateMarkDirty(const clap_host* host)
{
	if (host == nullptr) { return; }
	if (auto* self = static_cast<ClapPluginHost*>(host->host_data))
	{
		self->markDirty();
	}
}

void CLAP_ABI hostLog(const clap_host*, clap_log_severity severity,
	const char* message)
{
	if (message != nullptr)
	{
		std::fprintf(stderr, "CLAP[%d] %s\n", static_cast<int>(severity),
			message);
	}
}

bool CLAP_ABI hostIsMainThread(const clap_host* host)
{
	if (host == nullptr) { return false; }
	const auto* self = static_cast<const ClapPluginHost*>(host->host_data);
	return self != nullptr && self->isMainThread();
}

bool CLAP_ABI hostIsAudioThread(const clap_host* host)
{
	if (host == nullptr) { return false; }
	const auto* self = static_cast<const ClapPluginHost*>(host->host_data);
	return self != nullptr && self->isAudioThread();
}

void CLAP_ABI hostGuiResizeHintsChanged(const clap_host*) {}

bool CLAP_ABI hostGuiRequestResize(const clap_host* host, uint32_t width,
	uint32_t height)
{
	if (host == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->requestEditorResize(
		static_cast<int>(width), static_cast<int>(height));
}

bool CLAP_ABI hostGuiRequestShow(const clap_host* host)
{
	if (host == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->requestEditorShow();
}

bool CLAP_ABI hostGuiRequestHide(const clap_host* host)
{
	if (host == nullptr) { return false; }
	auto* self = static_cast<ClapPluginHost*>(host->host_data);
	return self != nullptr && self->requestEditorHide();
}

void CLAP_ABI hostGuiClosed(const clap_host* host, bool wasDestroyed)
{
	if (host == nullptr) { return; }
	if (auto* self = static_cast<ClapPluginHost*>(host->host_data))
	{
		self->notifyEditorClosed(wasDestroyed);
	}
}

} // namespace




ClapPluginHost::ClapPluginHost()
{
	m_pendingFeedback.reserve(512);
	m_pendingParams.reserve(256);
	m_pendingMidi.reserve(256);
}

ClapPluginHost::~ClapPluginHost()
{
	unload();
}




clap_host* ClapPluginHost::ensureHost()
{
	if (m_host != nullptr) { return m_host.get(); }
	m_mainThreadId = std::this_thread::get_id();
	m_host = std::make_unique<clap_host>();
	std::memset(m_host.get(), 0, sizeof(clap_host));
	m_host->clap_version = CLAP_VERSION_INIT;
	m_host->host_data = this;
	m_host->name = "LMMS";
	m_host->vendor = "LMMS";
	m_host->url = "https://lmms.io";
	m_host->version = "1.0";
	m_host->get_extension = hostGetExtension;
	m_host->request_restart = hostRequestRestart;
	m_host->request_process = hostRequestProcess;
	m_host->request_callback = hostRequestCallback;
	return m_host.get();
}




PluginFormat ClapPluginHost::format() const
{
	return PluginFormat::Clap;
}

PluginHostCapabilities ClapPluginHost::capabilities() const
{
	PluginHostCapabilities capabilities;
	capabilities.hasEditor = false;
	capabilities.supportsPrograms = false;
	capabilities.supportsUnits = false;
	capabilities.sampleAccurateParameters = true;
	capabilities.supportsMidiOut = false;
	capabilities.multipleBuses = false;
	capabilities.parameterKind = PluginParameterKind::FlatIndex;
	capabilities.stateKind = PluginStateKind::Chunk;
	return capabilities;
}




bool ClapPluginHost::load(const PluginLoadRequest& request,
	QString* error)
{
	unload();
	if (request.path.isEmpty() || request.classId.isEmpty())
	{
		if (error) { *error = QStringLiteral("No CLAP bundle or class ID."); }
		return false;
	}
	m_library = dlopen(request.path.toUtf8().constData(),
		RTLD_NOW | RTLD_LOCAL);
	if (m_library == nullptr)
	{
		if (error) { *error = QString::fromLocal8Bit(dlerror()); }
		return false;
	}
	m_entry = static_cast<const clap_plugin_entry*>(
		dlsym(m_library, "clap_entry"));
	if (m_entry == nullptr || m_entry->init == nullptr
		|| m_entry->get_factory == nullptr)
	{
		if (error) { *error = QStringLiteral("Bundle has no clap_entry."); }
		unload();
		return false;
	}
	if (!m_entry->init(request.path.toUtf8().constData()))
	{
		if (error) { *error = QStringLiteral("clap_entry.init() failed."); }
		unload();
		return false;
	}
	const auto* factory = static_cast<const clap_plugin_factory*>(
		m_entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
	if (factory == nullptr || factory->create_plugin == nullptr)
	{
		if (error) { *error = QStringLiteral("No CLAP plugin factory."); }
		unload();
		return false;
	}
	m_sampleRate = request.sampleRate > 0.0 ? request.sampleRate : 44100.0;
	m_maxBlockSize = std::max(1, request.maxBlockSize);
	m_plugin = factory->create_plugin(factory, ensureHost(),
		request.classId.toUtf8().constData());
	if (m_plugin == nullptr)
	{
		if (error) { *error = QStringLiteral("CLAP create_plugin() failed."); }
		unload();
		return false;
	}
	if (m_plugin->init != nullptr && !m_plugin->init(m_plugin))
	{
		if (error) { *error = QStringLiteral("CLAP plugin init() failed."); }
		unload();
		return false;
	}
	// Port discovery is a main-thread operation while the plugin is deactivated.
	scanNoteInputs();
	m_audioInputs = inputBuses();
	m_audioOutputs = outputBuses();
	if (m_plugin->activate == nullptr || !m_plugin->activate(m_plugin, m_sampleRate, 1,
			static_cast<uint32_t>(m_maxBlockSize)))
	{
		if (error) { *error = QStringLiteral("CLAP plugin activation failed."); }
		unload();
		return false;
	}
	m_active = true;
	if (m_plugin->get_extension != nullptr)
	{
		m_paramsExtension =
			m_plugin->get_extension(m_plugin, CLAP_EXT_PARAMS);
		m_stateExtension = m_plugin->get_extension(m_plugin, CLAP_EXT_STATE);
		m_guiExtension = m_plugin->get_extension(m_plugin, CLAP_EXT_GUI);
		m_renderExtension = m_plugin->get_extension(m_plugin, CLAP_EXT_RENDER);
		m_latencyExtension = m_plugin->get_extension(m_plugin, CLAP_EXT_LATENCY);
		const auto* latency =
			static_cast<const clap_plugin_latency*>(m_latencyExtension);
		if (latency != nullptr && latency->get != nullptr)
		{
			m_latency = static_cast<int>(latency->get(m_plugin));
		}
		const auto* tail = static_cast<const clap_plugin_tail*>(
			m_plugin->get_extension(m_plugin, CLAP_EXT_TAIL));
		if (tail != nullptr && tail->get != nullptr)
		{
			m_tail = static_cast<int>(tail->get(m_plugin));
		}
	}
	refreshParameters();
	return true;
}




void ClapPluginHost::unload()
{
	std::lock_guard lock(m_mutex);
	if (m_plugin != nullptr)
	{
		// The editor owns plugin-side GUI resources; destroy it while the
		// plugin is still alive. Reloading a plugin with its editor open
		// otherwise tears the plugin down under the GUI.
		closeEditor();
		if (m_processingStarted && m_plugin->stop_processing != nullptr)
		{
			m_plugin->stop_processing(m_plugin);
		}
		m_processingStarted = false;
		if (m_active && m_plugin->deactivate != nullptr)
		{
			m_plugin->deactivate(m_plugin);
		}
		if (m_plugin->destroy != nullptr) { m_plugin->destroy(m_plugin); }
		m_plugin = nullptr;
	}
	if (m_entry != nullptr && m_entry->deinit != nullptr)
	{
		m_entry->deinit();
	}
	if (m_library != nullptr)
	{
		dlclose(m_library);
		m_library = nullptr;
	}
	m_entry = nullptr;
	m_guiExtension = nullptr;
	m_editorCreated = false;
	m_editorOpen = false;
	m_active = false;
	m_parameters.clear();
	m_pendingParams.clear();
	m_pendingMidi.clear();
	m_audioInputs.clear();
	m_audioOutputs.clear();
	m_noteInput = m_midiInput = -1;
	m_notesUseMidi = false;
	m_timers.clear();
	m_posixFds.clear();
	m_transportValid = false;
	m_restartRequested = false;
	m_pendingDirty = false;
	m_pendingParamsRescan = false;
	m_pendingFeedback.clear();
	m_latencyExtension = nullptr;
	m_latency = 0;
	m_offline = false;
	m_hasPendingRenderMode = false;
}




void ClapPluginHost::onMainThread()
{
	if (m_plugin == nullptr) { return; }
	if (m_plugin->on_main_thread != nullptr)
	{
		m_plugin->on_main_thread(m_plugin);
	}

	runPosixFds();

	std::vector<ParameterFeedback> feedback;
	{
		std::lock_guard lock(m_mutex);
		if (m_restartRequested.load(std::memory_order_acquire))
		{
			QString error;
			if (!reconfigure(m_sampleRate, m_maxBlockSize, &error)) { qWarning("%s", qPrintable(error)); }
		}
		feedback.assign(m_pendingFeedback.begin(), m_pendingFeedback.end());
		m_pendingFeedback.clear();
	}
	for (const auto& entry : feedback)
	{
		if (entry.isGesture)
		{
			if (m_gestureCallback)
			{
				m_gestureCallback(entry.id, entry.gestureBegin);
			}
		}
		else if (m_parameterChangeCallback)
		{
			m_parameterChangeCallback(entry.id, entry.value);
		}
	}

	const bool dirty = m_pendingDirty.exchange(false);
	const bool rescanParameters = m_pendingParamsRescan.exchange(false);
	if (dirty && m_dirtyCallback) { m_dirtyCallback(); }
	if (rescanParameters)
	{
		refreshParameters();
		if (m_paramsRescanCallback) { m_paramsRescanCallback(); }
	}

	if (m_hasPendingRenderMode.exchange(false))
	{
		std::lock_guard lock(m_mutex);
		applyRenderMode(m_offline.load());
	}

	if (m_timers.empty()) { return; }
	const auto now = std::chrono::steady_clock::now();
	std::vector<uint32_t> due;
	due.reserve(m_timers.size());
	for (auto& timer : m_timers)
	{
		if (now >= timer.due)
		{
			timer.due = now + std::chrono::milliseconds(timer.periodMs);
			due.push_back(timer.id);
		}
	}
	if (due.empty()) { return; }

	const auto* support = static_cast<const clap_plugin_timer_support*>(
		m_plugin->get_extension != nullptr
			? m_plugin->get_extension(m_plugin, CLAP_EXT_TIMER_SUPPORT)
			: nullptr);
	if (support == nullptr || support->on_timer == nullptr) { return; }
	for (const uint32_t id : due)
	{
		// The callback may unregister its own timer.
		const bool alive = std::any_of(m_timers.begin(), m_timers.end(),
			[id](const HostTimer& timer) { return timer.id == id; });
		if (alive) { support->on_timer(m_plugin, id); }
	}
}




int ClapPluginHost::nextTimerDelayMs() const
{
	if (m_timers.empty()) { return -1; }
	auto next = m_timers.front().due;
	for (const auto& timer : m_timers)
	{
		next = std::min(next, timer.due);
	}
	const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
		next - std::chrono::steady_clock::now()).count();
	return static_cast<int>(std::clamp<long long>(remaining, 0, 50));
}




bool ClapPluginHost::registerTimer(uint32_t periodMs, uint32_t* timerId)
{
	if (timerId == nullptr) { return false; }
	const uint32_t id = m_nextTimerId++;
	m_timers.push_back({id, std::max<uint32_t>(periodMs, 1),
		std::chrono::steady_clock::now()
			+ std::chrono::milliseconds(std::max<uint32_t>(periodMs, 1))});
	*timerId = id;
	return true;
}




bool ClapPluginHost::unregisterTimer(uint32_t timerId)
{
	const auto it = std::find_if(m_timers.begin(), m_timers.end(),
		[timerId](const HostTimer& timer) { return timer.id == timerId; });
	if (it == m_timers.end()) { return false; }
	m_timers.erase(it);
	return true;
}




void ClapPluginHost::runPosixFds()
{
	if (m_plugin == nullptr || m_posixFds.empty()) { return; }
	const auto* support = static_cast<const clap_plugin_posix_fd_support*>(
		m_plugin->get_extension != nullptr
			? m_plugin->get_extension(m_plugin, CLAP_EXT_POSIX_FD_SUPPORT)
			: nullptr);
	if (support == nullptr || support->on_fd == nullptr) { return; }

	std::vector<pollfd> fds;
	fds.reserve(m_posixFds.size());
	for (const auto& entry : m_posixFds)
	{
		short events = 0;
		if ((entry.second & CLAP_POSIX_FD_READ) != 0) { events |= POLLIN; }
		if ((entry.second & CLAP_POSIX_FD_WRITE) != 0) { events |= POLLOUT; }
		fds.push_back({entry.first, events, 0});
	}
	if (::poll(fds.data(), static_cast<nfds_t>(fds.size()), 0) <= 0)
	{
		return;
	}

	std::vector<std::pair<int, int32_t>> ready;
	ready.reserve(fds.size());
	for (const auto& entry : fds)
	{
		int32_t flags = 0;
		if ((entry.revents & POLLIN) != 0) { flags |= CLAP_POSIX_FD_READ; }
		if ((entry.revents & POLLOUT) != 0) { flags |= CLAP_POSIX_FD_WRITE; }
		if ((entry.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
		{
			flags |= CLAP_POSIX_FD_ERROR;
		}
		if (flags != 0) { ready.push_back({entry.fd, flags}); }
	}
	for (const auto& entry : ready)
	{
		// An earlier callback may have unregistered this descriptor.
		if (m_posixFds.find(entry.first) == m_posixFds.end()) { continue; }
		support->on_fd(m_plugin, entry.first, entry.second);
	}
}




bool ClapPluginHost::registerPosixFd(int fd, int32_t flags)
{
	if (fd < 0) { return false; }
	m_posixFds[fd] = flags;
	return true;
}




bool ClapPluginHost::modifyPosixFd(int fd, int32_t flags)
{
	const auto it = m_posixFds.find(fd);
	if (it == m_posixFds.end()) { return false; }
	it->second = flags;
	return true;
}




bool ClapPluginHost::unregisterPosixFd(int fd)
{
	return m_posixFds.erase(fd) > 0;
}




bool ClapPluginHost::hasEditor() const
{
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	if (gui == nullptr || gui->is_api_supported == nullptr) { return false; }
	return gui->is_api_supported(m_plugin, CLAP_WINDOW_API_X11, true)
		|| gui->is_api_supported(m_plugin, CLAP_WINDOW_API_X11, false);
}




bool ClapPluginHost::supportsEmbeddedEditor() const
{
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	return m_plugin != nullptr && gui != nullptr
		&& gui->is_api_supported != nullptr
		&& gui->is_api_supported(m_plugin, CLAP_WINDOW_API_X11, false);
}




bool ClapPluginHost::supportsFloatingEditor() const
{
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	return m_plugin != nullptr && gui != nullptr
		&& gui->is_api_supported != nullptr
		&& gui->is_api_supported(m_plugin, CLAP_WINDOW_API_X11, true);
}

bool ClapPluginHost::openEditor(quintptr parentWindow, QString* error)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	if (gui == nullptr || gui->create == nullptr || gui->show == nullptr)
	{
		if (error) { *error = QStringLiteral("The CLAP plugin has no GUI."); }
		return false;
	}
	if (m_editorCreated) { return true; }

	const bool floating = gui->is_api_supported(m_plugin,
		CLAP_WINDOW_API_X11, true);
	const bool embedded = parentWindow != 0
		&& gui->is_api_supported(m_plugin, CLAP_WINDOW_API_X11, false);
	if (!floating && !embedded)
	{
		if (error) { *error = QStringLiteral("The CLAP GUI does not support "
			"an available X11 mode."); }
		return false;
	}
	const bool useFloating = !embedded;
	if (!gui->create(m_plugin, CLAP_WINDOW_API_X11, useFloating))
	{
		if (error) { *error = QStringLiteral("CLAP GUI create failed."); }
		return false;
	}
	m_editorCreated = true;
	if (!useFloating)
	{
		// clap.gui sequence: set_scale, get_size, set_parent, show. The host
		// window is sized before the plugin is shown, so the first frame does
		// not use the placeholder size.
		if (gui->set_scale != nullptr && m_editorScale > 0.0)
		{
			gui->set_scale(m_plugin, m_editorScale);
		}
		uint32_t width = 0;
		uint32_t height = 0;
		if (gui->get_size != nullptr
			&& gui->get_size(m_plugin, &width, &height)
			&& width > 0 && height > 0 && m_editorPrepareCallback)
		{
			m_editorPrepareCallback(static_cast<int>(width),
				static_cast<int>(height));
		}
		if (gui->set_parent == nullptr)
		{
			gui->destroy(m_plugin);
			m_editorCreated = false;
			if (error) { *error = QStringLiteral("CLAP GUI cannot embed."); }
			return false;
		}
		clap_window window = {};
		window.api = CLAP_WINDOW_API_X11;
		window.x11 = static_cast<clap_xwnd>(parentWindow);
		if (!gui->set_parent(m_plugin, &window))
		{
			gui->destroy(m_plugin);
			m_editorCreated = false;
			if (error) { *error = QStringLiteral("CLAP GUI set_parent failed."); }
			return false;
		}
	}
	gui->show(m_plugin);
	m_editorOpen = true;
	return true;
}

bool ClapPluginHost::editorSize(int& width, int& height) const
{
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	if (gui == nullptr || gui->get_size == nullptr || !m_editorCreated)
	{
		return false;
	}
	uint32_t w = 0;
	uint32_t h = 0;
	if (!gui->get_size(m_plugin, &w, &h)) { return false; }
	width = static_cast<int>(w);
	height = static_cast<int>(h);
	return true;
}

bool ClapPluginHost::canResizeEditor() const
{
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	return gui != nullptr && gui->can_resize != nullptr
		&& m_editorCreated && gui->can_resize(m_plugin);
}

void ClapPluginHost::resizeEditor(int width, int height)
{
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	if (gui != nullptr && gui->set_size != nullptr && m_editorCreated)
	{
		gui->set_size(m_plugin, static_cast<uint32_t>(std::max(1, width)),
			static_cast<uint32_t>(std::max(1, height)));
	}
}



void ClapPluginHost::closeEditor()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	const auto* gui = static_cast<const clap_plugin_gui*>(m_guiExtension);
	if (gui == nullptr || (!m_editorCreated && !m_editorOpen)) { return; }
	if (m_editorOpen && gui->hide != nullptr) { gui->hide(m_plugin); }
	if (gui->destroy != nullptr) { gui->destroy(m_plugin); }
	m_editorCreated = false;
	m_editorOpen = false;
}

bool ClapPluginHost::isLoaded() const
{
	return m_plugin != nullptr;
}




bool ClapPluginHost::reconfigure(double sampleRate, int maxBlockSize,
	QString* error)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	if (m_plugin == nullptr || !m_active)
	{
		if (error != nullptr)
		{
			*error = QStringLiteral("No CLAP plugin is loaded.");
		}
		return false;
	}
	const double nextSampleRate =
		sampleRate > 0.0 ? sampleRate : 44100.0;
	const int nextMaxBlockSize = std::max(1, maxBlockSize);
	const bool restart = m_restartRequested.exchange(false);
	if (!restart && nextSampleRate == m_sampleRate
		&& nextMaxBlockSize == m_maxBlockSize)
	{
		return true;
	}
	if (m_processingStarted && m_plugin->stop_processing != nullptr)
	{
		m_plugin->stop_processing(m_plugin);
	}
	m_processingStarted = false;
	if (m_plugin->deactivate != nullptr)
	{
		m_plugin->deactivate(m_plugin);
	}
	m_active = false;
	if (m_plugin->activate == nullptr
		|| !m_plugin->activate(m_plugin, nextSampleRate, 1,
			static_cast<uint32_t>(nextMaxBlockSize)))
	{
		if (m_plugin->activate != nullptr
			&& m_plugin->activate(m_plugin, m_sampleRate, 1,
				static_cast<uint32_t>(m_maxBlockSize)))
		{
			m_active = true;
		}
		if (error != nullptr)
		{
			*error = QStringLiteral("CLAP plugin activation failed.");
		}
		return false;
	}
	m_sampleRate = nextSampleRate;
	m_maxBlockSize = nextMaxBlockSize;
	m_active = true;
	m_processingStarted = false;
	refreshLatency();
	return true;
}




std::vector<PluginBusInfo> ClapPluginHost::inputBuses() const
{
	std::vector<PluginBusInfo> buses;
	const auto* ports = static_cast<const clap_plugin_audio_ports*>(
		m_plugin != nullptr && m_plugin->get_extension != nullptr
			? m_plugin->get_extension(m_plugin, CLAP_EXT_AUDIO_PORTS) : nullptr);
	if (ports == nullptr || ports->count == nullptr || ports->get == nullptr)
	{
		return buses;
	}
	for (uint32_t index = 0; index < ports->count(m_plugin, true); ++index)
	{
		clap_audio_port_info info = {};
		if (!ports->get(m_plugin, index, true, &info)) { continue; }
		PluginBusInfo bus;
		bus.name = QString::fromUtf8(info.name);
		bus.channels = static_cast<int>(info.channel_count);
		bus.isInput = true;
		bus.role = index == 0 ? PluginBusRole::Main
			: (bus.name.contains(QStringLiteral("side"), Qt::CaseInsensitive)
				? PluginBusRole::Sidechain : PluginBusRole::Auxiliary);
		bus.optional = index != 0;
		buses.push_back(bus);
	}
	return buses;
}




std::vector<PluginBusInfo> ClapPluginHost::outputBuses() const
{
	std::vector<PluginBusInfo> buses;
	const auto* ports = static_cast<const clap_plugin_audio_ports*>(
		m_plugin != nullptr && m_plugin->get_extension != nullptr
			? m_plugin->get_extension(m_plugin, CLAP_EXT_AUDIO_PORTS) : nullptr);
	if (ports == nullptr || ports->count == nullptr || ports->get == nullptr)
	{
		return buses;
	}
	for (uint32_t index = 0; index < ports->count(m_plugin, false); ++index)
	{
		clap_audio_port_info info = {};
		if (!ports->get(m_plugin, index, false, &info)) { continue; }
		PluginBusInfo bus;
		bus.name = QString::fromUtf8(info.name);
		bus.channels = static_cast<int>(info.channel_count);
		bus.isInput = false;
		bus.role = index == 0 ? PluginBusRole::Main
			: PluginBusRole::Auxiliary;
		buses.push_back(bus);
	}
	return buses;
}




void ClapPluginHost::scanNoteInputs()
{
	constexpr uint32_t midiDialects = CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE;
	const auto* ports = static_cast<const clap_plugin_note_ports*>(
		m_plugin->get_extension != nullptr ? m_plugin->get_extension(m_plugin, CLAP_EXT_NOTE_PORTS) : nullptr);
	if (ports == nullptr || ports->count == nullptr || ports->get == nullptr) { return; }

	const auto count = ports->count(m_plugin, true);
	for (uint32_t index = 0; index < count; ++index)
	{
		clap_note_port_info info{};
		if (!ports->get(m_plugin, index, true, &info)) { continue; }
		const bool native = info.supported_dialects & CLAP_NOTE_DIALECT_CLAP;
		const bool midi = info.supported_dialects & midiDialects;
		if (m_noteInput < 0 && (native || midi))
		{
			m_noteInput = static_cast<int>(index);
			m_notesUseMidi = midi && (!native || (info.preferred_dialect & midiDialects));
		}
		if (midi && m_midiInput < 0) { m_midiInput = static_cast<int>(index); }
	}
}




void ClapPluginHost::refreshParameters()
{
	std::lock_guard lock(m_mutex);
	m_parameters.clear();
	m_values.clear();
	const auto* params = static_cast<const clap_plugin_params*>(
		m_paramsExtension);
	if (params == nullptr || params->count == nullptr
		|| params->get_info == nullptr)
	{
		return;
	}
	const uint32_t count = params->count(m_plugin);
	for (uint32_t index = 0; index < count; ++index)
	{
		clap_param_info info = {};
		if (!params->get_info(m_plugin, index, &info)) { continue; }
		PluginParameterInfo parameter;
		parameter.id = info.id;
		parameter.name = QString::fromUtf8(info.name);
		parameter.min = info.min_value;
		parameter.max = info.max_value;
		parameter.defaultValue = info.default_value;
		parameter.automatable = (info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0;
		parameter.readOnly = (info.flags & CLAP_PARAM_IS_READONLY) != 0;
		parameter.hidden = (info.flags & CLAP_PARAM_IS_HIDDEN) != 0;
		if ((info.flags & CLAP_PARAM_IS_STEPPED) != 0)
		{
			parameter.stepCount = static_cast<int>(info.max_value)
				- static_cast<int>(info.min_value);
		}
		m_parameters.push_back(parameter);
		double value = parameter.defaultValue;
		if (params->get_value != nullptr
			&& params->get_value(m_plugin, info.id, &value))
		{
			m_values[info.id] = value;
		}
	}
}




bool ClapPluginHost::setParameter(uint32_t id, double value, int sampleOffset)
{
	auto lock = processingLock();
	if (!lock || m_values.find(id) == m_values.end()) { return false; }
	m_values[id] = value;
	m_pendingParams.push_back({id, value, sampleOffset});
	return true;
}

double ClapPluginHost::parameterValue(uint32_t id) const
{
	std::lock_guard lock(m_mutex);
	const auto it = m_values.find(id);
	return it != m_values.end() ? it->second : 0.0;
}




QString ClapPluginHost::parameterDisplayValue(uint32_t id, double value)
{
	const auto* params = static_cast<const clap_plugin_params*>(
		m_paramsExtension);
	if (m_plugin == nullptr || params == nullptr
		|| params->value_to_text == nullptr)
	{
		return {};
	}
	char buffer[256] = {};
	if (!params->value_to_text(m_plugin, id, value, buffer,
			static_cast<uint32_t>(sizeof(buffer))))
	{
		return {};
	}
	return QString::fromUtf8(buffer);
}

void ClapPluginHost::sendMidi(const PluginMidiEvent& event)
{
	auto lock = processingLock();
	if (lock) { m_pendingMidi.push_back(event); }
}




void ClapPluginHost::setTransport(const PluginTransportInfo& info)
{
	if (m_offline.exchange(info.offline) != info.offline) { m_hasPendingRenderMode = true; }
	auto lock = processingLock();
	if (!lock) { return; }
	m_transport = info;
	m_transportValid = true;
}




bool ClapPluginHost::isMainThread() const
{
	return std::this_thread::get_id() == m_mainThreadId;
}




bool ClapPluginHost::isAudioThread() const
{
	return std::this_thread::get_id() == m_audioThreadId.load();
}




void ClapPluginHost::refreshLatency()
{
	if (m_plugin == nullptr || m_latencyExtension == nullptr) { return; }
	const auto* latency =
		static_cast<const clap_plugin_latency*>(m_latencyExtension);
	if (latency != nullptr && latency->get != nullptr)
	{
		m_latency = static_cast<int>(latency->get(m_plugin));
	}
}




void ClapPluginHost::markDirty()
{
	m_pendingDirty = true;
}




void ClapPluginHost::markParamsRescan()
{
	m_pendingParamsRescan = true;
}




void ClapPluginHost::applyRenderMode(bool offline)
{
	if (m_plugin == nullptr || m_renderExtension == nullptr) { return; }
	const auto* render =
		static_cast<const clap_plugin_render*>(m_renderExtension);
	if (render != nullptr && render->set != nullptr)
	{
		render->set(m_plugin, offline
			? CLAP_RENDER_OFFLINE : CLAP_RENDER_REALTIME);
	}
}




bool ClapPluginHost::process(const PluginProcessBlock& block)
{
	auto lock = processingLock();
	if (!lock || !m_active) { return false; }
	m_audioThreadId = std::this_thread::get_id();
	if (m_plugin == nullptr || m_plugin->process == nullptr
		|| block.frames <= 0 || block.outputs == nullptr
		|| block.outputChannels <= 0)
	{
		return false;
	}
	// start_processing() is an audio-thread call. Defer it to the first
	// process() so plugins that validate the calling thread (Surge XT)
	// do not see the load-time main thread.
	if (!m_processingStarted)
	{
		if (m_plugin->start_processing != nullptr
			&& !m_plugin->start_processing(m_plugin))
		{
			return false;
		}
		m_processingStarted = true;
	}
	auto& scratch = processScratch();
	const int frames = block.frames;
	scratch.silence.assign(frames, 0.0f);

	// CLAP plugins see every declared channel, even when LMMS only routes
	// the main stereo bus. Provide silence for missing inputs and private
	// storage for disconnected outputs.
	const auto prepareBuses = [&](bool isInput, const std::vector<PluginBusInfo>& layout,
		std::vector<float*>& pointers, std::vector<clap_audio_buffer>& buses) {
		std::size_t totalChannels = 0;
		for (const auto& bus : layout) { totalChannels += bus.channels; }
		pointers.resize(totalChannels);
		buses.assign(layout.size(), clap_audio_buffer{});
		if (!isInput) { scratch.discardedOutputs.resize(totalChannels * frames); }
		const auto* routed = isInput ? block.inputBuses : block.outputBuses;
		const auto routedCount = isInput ? block.inputBusCount : block.outputBusCount;
		std::size_t offset = 0;
		for (std::size_t index = 0; index < layout.size(); ++index)
		{
			PluginBusBlock route;
			if (routed != nullptr && index < static_cast<std::size_t>(routedCount)) { route = routed[index]; }
			else if (index == 0)
			{
				route = isInput ? PluginBusBlock{block.inputs, block.inputChannels}
					: PluginBusBlock{block.outputs, block.outputChannels};
			}
			const int channels = layout[index].channels;
			buses[index].data32 = channels > 0 ? pointers.data() + offset : nullptr;
			buses[index].channel_count = static_cast<uint32_t>(channels);
			for (int channel = 0; channel < channels; ++channel)
			{
				auto* samples = route.channels != nullptr && channel < route.channelCount
					? route.channels[channel] : nullptr;
				if (samples == nullptr)
				{
					samples = isInput ? scratch.silence.data() : scratch.discardedOutputs.data() + offset * frames;
				}
				pointers[offset++] = samples;
			}
		}
	};
	prepareBuses(true, m_audioInputs, scratch.inputPointers, scratch.inputs);
	prepareBuses(false, m_audioOutputs, scratch.outputPointers, scratch.outputs);

	auto& paramEvents = scratch.paramEvents;
	paramEvents.clear();
	paramEvents.reserve(m_pendingParams.size());
	for (const auto& pending : m_pendingParams)
	{
		clap_event_param_value event = {};
		event.header.size = sizeof(event);
		event.header.type = CLAP_EVENT_PARAM_VALUE;
		event.header.time = std::clamp(pending.sampleOffset, 0, frames - 1);
		event.param_id = pending.id;
		event.note_id = -1;
		event.port_index = -1;
		event.channel = -1;
		event.key = -1;
		event.value = pending.value;
		paramEvents.push_back(event);
	}
	auto& noteEvents = scratch.noteEvents;
	auto& midiEvents = scratch.midiEvents;
	auto& sysexEvents = scratch.sysexEvents;
	auto& sysexDumps = scratch.sysexDumps;
	noteEvents.clear();
	midiEvents.clear();
	sysexEvents.clear();
	sysexDumps.clear();
	noteEvents.reserve(m_pendingMidi.size());
	midiEvents.reserve(m_pendingMidi.size());
	sysexDumps.reserve(m_pendingMidi.size());
	for (const auto& event : m_pendingMidi)
	{
		const bool isNote = event.type == PluginMidiEvent::Type::NoteOn || event.type == PluginMidiEvent::Type::NoteOff;
		const int notePort = isNote ? m_noteInput : m_midiInput;
		if (notePort < 0) { continue; }
		const auto time = static_cast<uint32_t>(std::clamp(event.sampleOffset, 0, frames - 1));
		if (isNote && !m_notesUseMidi)
		{
			clap_event_note note = {};
			note.header.size = sizeof(note);
			note.header.type = event.type == PluginMidiEvent::Type::NoteOn
				? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
			note.header.time = time;
			note.note_id = -1;
			note.port_index = static_cast<int16_t>(notePort);
			note.channel = std::clamp(event.channel, 0, 15);
			note.key = std::clamp(event.data1, 0, 127);
			note.velocity = std::clamp(event.value, 0.0f, 1.0f);
			noteEvents.push_back(note);
		}
		else if (event.type == PluginMidiEvent::Type::SysEx)
		{
			sysexDumps.push_back(event.sysex);
			clap_event_midi_sysex sysex = {};
			sysex.header.size = sizeof(sysex);
			sysex.header.type = CLAP_EVENT_MIDI_SYSEX;
			sysex.header.time = time;
			sysex.port_index = static_cast<uint16_t>(notePort);
			sysex.buffer = reinterpret_cast<const uint8_t*>(
				sysexDumps.back().constData());
			sysex.size = static_cast<uint32_t>(sysexDumps.back().size());
			sysexEvents.push_back(sysex);
		}
		else
		{
			clap_event_midi midi = {};
			midi.header.size = sizeof(midi);
			midi.header.type = CLAP_EVENT_MIDI;
			midi.header.time = time;
			midi.port_index = static_cast<uint16_t>(notePort);
			switch (event.type)
			{
			case PluginMidiEvent::Type::NoteOn:
			case PluginMidiEvent::Type::NoteOff:
				midi.data[0] = (event.type == PluginMidiEvent::Type::NoteOn ? 0x90 : 0x80) | (event.channel & 0x0F);
				midi.data[1] = std::clamp(event.data1, 0, 127);
				midi.data[2] = static_cast<uint8_t>(std::lround(std::clamp(event.value, 0.0f, 1.0f) * 127.0f));
				break;
			case PluginMidiEvent::Type::ControlChange:
				midi.data[0] = static_cast<uint8_t>(0xB0 | (event.channel & 0x0F));
				midi.data[1] = static_cast<uint8_t>(event.data1);
				midi.data[2] = static_cast<uint8_t>(event.data2);
				break;
			case PluginMidiEvent::Type::PitchBend:
				midi.data[0] = static_cast<uint8_t>(0xE0 | (event.channel & 0x0F));
				midi.data[1] = static_cast<uint8_t>(event.data1);
				midi.data[2] = static_cast<uint8_t>(event.data2);
				break;
			case PluginMidiEvent::Type::ChannelPressure:
				midi.data[0] = static_cast<uint8_t>(0xD0 | (event.channel & 0x0F));
				midi.data[1] = static_cast<uint8_t>(event.data1);
				break;
			case PluginMidiEvent::Type::ProgramChange:
				midi.data[0] = static_cast<uint8_t>(0xC0 | (event.channel & 0x0F));
				midi.data[1] = static_cast<uint8_t>(event.data1);
				break;
			case PluginMidiEvent::Type::PolyPressure:
				midi.data[0] = static_cast<uint8_t>(0xA0 | (event.channel & 0x0F));
				midi.data[1] = static_cast<uint8_t>(event.data1);
				midi.data[2] = static_cast<uint8_t>(event.value * 127.0f);
				break;
			default:
				continue;
			}
			midiEvents.push_back(midi);
		}
	}
	clap_event_transport transportEvent = {};
	const bool hasTransport = m_transportValid;
	if (hasTransport)
	{
		const auto& transport = m_transport;
		transportEvent.header.size = sizeof(transportEvent);
		transportEvent.header.type = CLAP_EVENT_TRANSPORT;
		transportEvent.header.time = static_cast<uint32_t>(
			std::max(0, transport.sampleOffset));
		transportEvent.flags = CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
		if (transport.tempo > 0.0)
		{
			transportEvent.flags |= CLAP_TRANSPORT_HAS_TEMPO
				| CLAP_TRANSPORT_HAS_SECONDS_TIMELINE;
		}
		if (transport.timeSigNumerator > 0 && transport.timeSigDenominator > 0)
		{
			transportEvent.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
		}
		if (transport.playing)
		{
			transportEvent.flags |= CLAP_TRANSPORT_IS_PLAYING;
		}
		if (transport.cycleActive)
		{
			transportEvent.flags |= CLAP_TRANSPORT_IS_LOOP_ACTIVE;
		}
		transportEvent.song_pos_beats = static_cast<clap_beattime>(std::llround(
			transport.projectTimeQuarters * CLAP_BEATTIME_FACTOR));
		transportEvent.bar_start = static_cast<clap_beattime>(std::llround(
			transport.barPositionQuarters * CLAP_BEATTIME_FACTOR));
		transportEvent.tempo = transport.tempo;
		transportEvent.tempo_inc = 0.0;
		transportEvent.tsig_num = static_cast<uint16_t>(
			std::max(transport.timeSigNumerator, 0));
		transportEvent.tsig_denom = static_cast<uint16_t>(
			std::max(transport.timeSigDenominator, 0));
		if (transport.tempo > 0.0)
		{
			const double secondsPerQuarter = 60.0 / transport.tempo;
			transportEvent.song_pos_seconds = static_cast<clap_sectime>(
				std::llround(transport.projectTimeQuarters * secondsPerQuarter
					* CLAP_SECTIME_FACTOR));
		}
		if (transport.cycleActive)
		{
			transportEvent.loop_start_beats = static_cast<clap_beattime>(
				std::llround(transport.cycleStartQuarters * CLAP_BEATTIME_FACTOR));
			transportEvent.loop_end_beats = static_cast<clap_beattime>(
				std::llround(transport.cycleEndQuarters * CLAP_BEATTIME_FACTOR));
			if (transport.tempo > 0.0)
			{
				const double secondsPerQuarter = 60.0 / transport.tempo;
				transportEvent.loop_start_seconds = static_cast<clap_sectime>(
					std::llround(transport.cycleStartQuarters * secondsPerQuarter
						* CLAP_SECTIME_FACTOR));
				transportEvent.loop_end_seconds = static_cast<clap_sectime>(
					std::llround(transport.cycleEndQuarters * secondsPerQuarter
						* CLAP_SECTIME_FACTOR));
			}
		}
		const double beatsPerBar = transport.timeSigDenominator > 0
			? transport.timeSigNumerator * 4.0 / transport.timeSigDenominator
			: 4.0;
		if (beatsPerBar > 0.0)
		{
			transportEvent.bar_number = static_cast<int32_t>(std::floor(
				transport.projectTimeQuarters / beatsPerBar));
		}
	}

	auto& headers = scratch.headers;
	headers.clear();
	headers.reserve(paramEvents.size() + noteEvents.size()
		+ midiEvents.size() + sysexEvents.size() + (hasTransport ? 1 : 0));
	if (hasTransport)
	{
		headers.push_back({&transportEvent.header, headers.size()});
	}
	for (const auto& event : paramEvents)
	{
		headers.push_back({&event.header, headers.size()});
	}
	for (const auto& event : noteEvents)
	{
		headers.push_back({&event.header, headers.size()});
	}
	for (const auto& event : midiEvents)
	{
		headers.push_back({&event.header, headers.size()});
	}
	for (const auto& event : sysexEvents)
	{
		headers.push_back({&event.header, headers.size()});
	}
	// Preserve same-frame event order without stable_sort's temporary allocation.
	std::sort(headers.begin(), headers.end(), [](const InputEvent& left, const InputEvent& right) {
		if (left.header->time == right.header->time) { return left.order < right.order; }
		return left.header->time < right.header->time;
	});
	static thread_local OutputEventList outputEventList;
	outputEventList.count = 0;
	clap_output_events outEvents = {};
	outEvents.ctx = &outputEventList;
	outEvents.try_push = outputEventsPush;
	clap_input_events inEvents = {};
	inEvents.ctx = &headers;
	inEvents.size = inputEventsSize;
	inEvents.get = inputEventsGet;

	clap_process process = {};
	process.frames_count = static_cast<uint32_t>(block.frames);
	process.transport = hasTransport ? &transportEvent : nullptr;
	process.in_events = &inEvents;
	process.out_events = &outEvents;
	process.steady_time = -1;
	process.audio_inputs = scratch.inputs.data();
	process.audio_inputs_count = static_cast<uint32_t>(scratch.inputs.size());
	process.audio_outputs = scratch.outputs.data();
	process.audio_outputs_count = static_cast<uint32_t>(scratch.outputs.size());
	const auto status = m_plugin->process(m_plugin, &process);
	const bool ok = status >= CLAP_PROCESS_CONTINUE && status <= CLAP_PROCESS_SLEEP;
	if (ok && !m_audioOutputs.empty() && m_audioOutputs.front().channels == 1)
	{
		const auto main = block.outputBuses != nullptr && block.outputBusCount > 0
			? block.outputBuses[0] : PluginBusBlock{block.outputs, block.outputChannels};
		if (main.channels != nullptr && main.channelCount >= 2 && main.channels[1] != nullptr)
		{
			std::copy_n(scratch.outputs.front().data32[0], frames, main.channels[1]);
		}
	}
	for (std::size_t i = 0; i < outputEventList.count; ++i)
	{
		const auto* header = reinterpret_cast<const clap_event_header*>(outputEventList.events[i].bytes);
		if (header->space_id != CLAP_CORE_EVENT_SPACE_ID) { continue; }
		if (header->type == CLAP_EVENT_PARAM_VALUE && header->size >= sizeof(clap_event_param_value))
		{
			const auto* value = reinterpret_cast<const clap_event_param_value*>(header);
			const auto it = m_values.find(value->param_id);
			if (it == m_values.end()) { continue; }
			it->second = value->value;
			if (m_pendingFeedback.size() < m_pendingFeedback.capacity())
			{
				m_pendingFeedback.push_back({value->param_id, value->value, false, false});
			}
		}
		else if ((header->type == CLAP_EVENT_PARAM_GESTURE_BEGIN || header->type == CLAP_EVENT_PARAM_GESTURE_END)
			&& header->size >= sizeof(clap_event_param_gesture) && m_pendingFeedback.size() < m_pendingFeedback.capacity())
		{
			const auto* gesture = reinterpret_cast<const clap_event_param_gesture*>(header);
			m_pendingFeedback.push_back({gesture->param_id, 0.0, true, header->type == CLAP_EVENT_PARAM_GESTURE_BEGIN});
		}
	}
	m_pendingParams.clear();
	m_pendingMidi.clear();
	return ok;
}




PluginStateBlob ClapPluginHost::saveState(QString* error)
{
	std::lock_guard lock(m_mutex);
	PluginStateBlob blob;
	const auto* state = static_cast<const clap_plugin_state*>(
		m_stateExtension);
	if (state == nullptr || state->save == nullptr)
	{
		return blob;
	}
	MemoryOStream stream;
	stream.stream.ctx = &stream;
	stream.stream.write = memoryWrite;
	if (!state->save(m_plugin, &stream.stream))
	{
		if (error) { *error = QStringLiteral("CLAP state save failed."); }
		return {};
	}
	blob.primary = stream.data;
	return blob;
}

bool ClapPluginHost::loadState(const PluginStateBlob& blob, QString* error)
{
	std::lock_guard lock(m_mutex);
	const auto* state = static_cast<const clap_plugin_state*>(
		m_stateExtension);
	if (state == nullptr || state->load == nullptr)
	{
		return false;
	}
	MemoryIStream stream;
	stream.data = blob.primary;
	stream.stream.ctx = &stream;
	stream.stream.read = memoryRead;
	if (!state->load(m_plugin, &stream.stream))
	{
		if (error) { *error = QStringLiteral("CLAP state load failed."); }
		return false;
	}
	// Loading a preset or an A/B snapshot changes the plugin's parameter
	// values behind the host's back. Re-read them so parameterValue() and
	// the parameter models do not keep stale values.
	refreshParameters();
	return true;
}

} // namespace lmms

#else

namespace lmms
{

ClapPluginHost::ClapPluginHost() = default;
ClapPluginHost::~ClapPluginHost() = default;
PluginFormat ClapPluginHost::format() const { return PluginFormat::Clap; }
PluginHostCapabilities ClapPluginHost::capabilities() const { return {}; }
bool ClapPluginHost::load(const PluginLoadRequest&, QString*) { return false; }
void ClapPluginHost::unload() {}
bool ClapPluginHost::reconfigure(double, int, QString*) { return false; }
bool ClapPluginHost::isLoaded() const { return false; }
void ClapPluginHost::onMainThread() {}
int ClapPluginHost::nextTimerDelayMs() const { return -1; }
bool ClapPluginHost::registerTimer(uint32_t, uint32_t*) { return false; }
bool ClapPluginHost::unregisterTimer(uint32_t) { return false; }
bool ClapPluginHost::registerPosixFd(int, int32_t) { return false; }
bool ClapPluginHost::modifyPosixFd(int, int32_t) { return false; }
bool ClapPluginHost::unregisterPosixFd(int) { return false; }
void ClapPluginHost::runPosixFds() {}
bool ClapPluginHost::setParameter(uint32_t, double, int) { return false; }
double ClapPluginHost::parameterValue(uint32_t) const { return 0.0; }
QString ClapPluginHost::parameterDisplayValue(uint32_t, double) { return {}; }
void ClapPluginHost::sendMidi(const PluginMidiEvent&) {}
void ClapPluginHost::setTransport(const PluginTransportInfo&) {}
bool ClapPluginHost::isMainThread() const { return false; }
bool ClapPluginHost::isAudioThread() const { return false; }
void ClapPluginHost::refreshLatency() {}
void ClapPluginHost::markDirty() {}
void ClapPluginHost::markParamsRescan() {}
bool ClapPluginHost::process(const PluginProcessBlock&) { return false; }
PluginStateBlob ClapPluginHost::saveState(QString*) { return {}; }
bool ClapPluginHost::loadState(const PluginStateBlob&, QString*) { return false; }

} // namespace lmms

#endif
