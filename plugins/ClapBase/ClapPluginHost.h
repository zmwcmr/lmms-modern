/*
 * ClapPluginHost.h - minimal CLAP PluginHost adapter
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

#ifndef LMMS_CLAP_PLUGIN_HOST_H
#define LMMS_CLAP_PLUGIN_HOST_H

#include <atomic>
#include <chrono>
#include <functional>
#include <utility>
#include <map>
#include <mutex>
#include <thread>
#include <memory>
#include <vector>

#include "PluginHost.h"
#include "lmms_export.h"

struct clap_host;
struct clap_plugin;
struct clap_plugin_entry;

namespace lmms
{

/*! Minimal in-process CLAP host.
 *
 *  This first slice covers bundle loading, plugin instantiation, activation
 *  and stereo audio processing. Parameters, state, events and the editor are
 *  filled in by the following H3 steps.
 */
class LMMS_EXPORT ClapPluginHost : public PluginHost
{
public:
	ClapPluginHost();
	~ClapPluginHost() override;

	PluginFormat format() const override;
	PluginHostCapabilities capabilities() const override;

	bool load(const PluginLoadRequest& request,
		QString* error = nullptr) override;
	void unload() override;
	bool isLoaded() const override;
	bool reconfigure(double sampleRate, int maxBlockSize,
		QString* error = nullptr) override;
	std::vector<PluginBusInfo> inputBuses() const override;
	std::vector<PluginBusInfo> outputBuses() const override;

	const std::vector<PluginParameterInfo>& parameters() const override
	{
		return m_parameters;
	}
	bool setParameter(uint32_t id, double value,
		int sampleOffset = 0) override;
	double parameterValue(uint32_t id) const override;
	//! Plugin-native display text for a parameter value, if available.
	QString parameterDisplayValue(uint32_t id, double value);

	void sendMidi(const PluginMidiEvent& event) override;
	bool process(const PluginProcessBlock& block) override;

	bool openPluginEditor(quintptr parentWindow = 0,
		QString* error = nullptr) override
	{
		return openEditor(parentWindow, error);
	}
	void closePluginEditor() override { closeEditor(); }
	bool isPluginEditorOpen() const override { return isEditorOpen(); }
	void onMainThread();
	bool hasEditor() const;
	bool supportsEmbeddedEditor() const;
	bool supportsFloatingEditor() const;
	bool editorUsesFloatingWindow() const
	{
		return supportsFloatingEditor() && !supportsEmbeddedEditor();
	}
	//! Milliseconds until the next host timer is due, or -1 when idle.
	int nextTimerDelayMs() const;
	bool registerTimer(uint32_t periodMs, uint32_t* timerId);
	bool unregisterTimer(uint32_t timerId);
	//! True when the plugin registered POSIX file descriptors to poll.
	bool hasRegisteredPosixFds() const { return !m_posixFds.empty(); }
	bool registerPosixFd(int fd, int32_t flags);
	bool modifyPosixFd(int fd, int32_t flags);
	bool unregisterPosixFd(int fd);
	//! Called on the main thread when the plugin changes a parameter value.
	void setParameterChangeCallback(
		std::function<void(uint32_t, double)> callback)
	{
		m_parameterChangeCallback = std::move(callback);
	}
	void setTransport(const PluginTransportInfo& info) override;
	void setDirtyCallback(std::function<void()> callback)
	{
		m_dirtyCallback = std::move(callback);
	}
	void setParamsRescanCallback(std::function<void()> callback)
	{
		m_paramsRescanCallback = std::move(callback);
	}
	//! Invoked after the plugin reported its initial size and before
	//! clap.gui.show(), so the host window can adopt that size first.
	void setEditorPrepareCallback(std::function<void(int, int)> callback)
	{
		m_editorPrepareCallback = std::move(callback);
	}
	void setEditorResizeCallback(std::function<bool(int, int)> callback)
	{
		m_editorResizeCallback = std::move(callback);
	}
	void setEditorShowCallback(std::function<bool()> callback)
	{
		m_editorShowCallback = std::move(callback);
	}
	void setEditorHideCallback(std::function<bool()> callback)
	{
		m_editorHideCallback = std::move(callback);
	}
	void setEditorClosedCallback(std::function<void(bool)> callback)
	{
		m_editorClosedCallback = std::move(callback);
	}
	bool requestEditorResize(int width, int height)
	{
		return m_editorResizeCallback
			&& m_editorResizeCallback(width, height);
	}
	bool requestEditorShow()
	{
		return m_editorShowCallback && m_editorShowCallback();
	}
	bool requestEditorHide()
	{
		return m_editorHideCallback && m_editorHideCallback();
	}
	void notifyEditorClosed(bool wasDestroyed)
	{
		if (!m_editorOpen) { return; }
		m_editorOpen = false;
		if (m_editorClosedCallback) { m_editorClosedCallback(wasDestroyed); }
	}
	bool openEditor(quintptr parentWindow = 0, QString* error = nullptr);
	void closeEditor();
	bool isEditorOpen() const { return m_editorOpen; }
	bool editorSize(int& width, int& height) const;
	bool canResizeEditor() const;
	void resizeEditor(int width, int height);
	//! Interface scale handed to clap.gui.set_scale() right after create().
	void setEditorScale(double scale) { m_editorScale = scale; }
	int latencySamples() const override { return m_latency; }
	int tailSamples() const { return m_tail; }

	void setParameterGestureCallback(
		std::function<void(uint32_t, bool)> callback)
	{
		m_gestureCallback = std::move(callback);
	}

	PluginStateBlob saveState(QString* error = nullptr) override;
	bool loadState(const PluginStateBlob& state,
		QString* error = nullptr) override;

	bool isMainThread() const;
	bool isAudioThread() const;
	void refreshLatency();
	void requestRestart() { m_restartRequested.store(true, std::memory_order_release); }
	void markDirty();
	void markParamsRescan();

private:
	clap_host* ensureHost();
	void refreshParameters();
	void scanNoteInputs();
	void destroyPlugin();
	void runPosixFds();
	void applyRenderMode(bool offline);

	struct HostTimer
	{
		uint32_t id = 0;
		uint32_t periodMs = 0;
		std::chrono::steady_clock::time_point due;
	};

	struct ParameterFeedback
	{
		uint32_t id = 0;
		double value = 0.0;
		bool isGesture = false;
		bool gestureBegin = false;
	};

	void* m_library = nullptr;
	const clap_plugin_entry* m_entry = nullptr;
	const clap_plugin* m_plugin = nullptr;
	const void* m_paramsExtension = nullptr;
	const void* m_stateExtension = nullptr;
	std::unique_ptr<clap_host> m_host;
	std::vector<PluginParameterInfo> m_parameters;
	std::map<uint32_t, double> m_values;
	struct PendingParam { uint32_t id; double value; int sampleOffset; };
	std::vector<PendingParam> m_pendingParams;
	std::vector<PluginMidiEvent> m_pendingMidi;
	std::vector<PluginBusInfo> m_audioInputs;
	std::vector<PluginBusInfo> m_audioOutputs;
	int m_noteInput = -1;
	int m_midiInput = -1;
	bool m_notesUseMidi = false;
	double m_sampleRate = 44100.0;
	int m_maxBlockSize = 512;
	bool m_active = false;
	bool m_processingStarted = false;
	std::atomic<int> m_latency{0};
	std::atomic<bool> m_restartRequested{false};
	int m_tail = 0;
	std::function<void(uint32_t, bool)> m_gestureCallback;
	const void* m_guiExtension = nullptr;
	bool m_editorCreated = false;
	bool m_editorOpen = false;
	double m_editorScale = 1.0;
	std::vector<HostTimer> m_timers;
	uint32_t m_nextTimerId = 1;
	std::map<int, int32_t> m_posixFds;
	std::vector<ParameterFeedback> m_pendingFeedback;
	std::function<void(uint32_t, double)> m_parameterChangeCallback;
	std::function<void()> m_dirtyCallback;
	std::function<void()> m_paramsRescanCallback;
	std::function<bool(int, int)> m_editorResizeCallback;
	std::function<void(int, int)> m_editorPrepareCallback;
	std::function<bool()> m_editorShowCallback;
	std::function<bool()> m_editorHideCallback;
	std::function<void(bool)> m_editorClosedCallback;
	PluginTransportInfo m_transport;
	bool m_transportValid = false;
	const void* m_renderExtension = nullptr;
	const void* m_latencyExtension = nullptr;
	std::atomic<bool> m_offline{false};
	std::atomic<bool> m_hasPendingRenderMode{false};
	std::atomic<bool> m_pendingDirty{false};
	std::atomic<bool> m_pendingParamsRescan{false};
	std::thread::id m_mainThreadId;
	std::atomic<std::thread::id> m_audioThreadId{};
	mutable std::recursive_mutex m_mutex;
	auto processingLock()
	{
		std::unique_lock lock(m_mutex, std::defer_lock);
		if (m_offline.load(std::memory_order_relaxed)) { lock.lock(); }
		else { (void)lock.try_lock(); }
		return lock;
	}
};

} // namespace lmms

#endif
