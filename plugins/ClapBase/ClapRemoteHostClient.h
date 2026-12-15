/*
 * ClapRemoteHostClient.h - PluginHost client for lmms-clap-host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_CLAP_REMOTE_HOST_CLIENT_H
#define LMMS_CLAP_REMOTE_HOST_CLIENT_H

#include <atomic>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include <QObject>
#include <QProcess>

#include "PluginHost.h"
#include "PluginProcessSupervisor.h"
#include "RemoteAudioPipeline.h"

class QJsonObject;
class QLocalServer;
class QLocalSocket;
class QProcess;
class QSharedMemory;
class QTimer;

namespace lmms
{

std::unique_ptr<PluginHost> makeClapPluginHost(int bufferedPeriods);

class ClapRemoteHostClient : public QObject, public PluginHost
{
public:
	explicit ClapRemoteHostClient(int bufferedPeriods = 1);
	~ClapRemoteHostClient() override;

	PluginFormat format() const override;
	PluginHostCapabilities capabilities() const override;
	bool isProcessIsolated() const override { return true; }

	bool load(const PluginLoadRequest& request,
		QString* error = nullptr) override;
	void unload() override;
	bool isLoaded() const override;
	bool reconfigure(double sampleRate, int maxBlockSize,
		QString* error = nullptr) override;

	bool hasHostCrashed() const override
	{
		return m_crashed.load(std::memory_order_relaxed);
	}
	QString hostCrashMessage() const override;
	void clearHostCrash() override
	{
		m_crashed.store(false, std::memory_order_relaxed);
		clearHostCrashReport();
	}
	//! PID of the DSP host process, 0 when it is not running.
	qint64 hostProcessId() const;

	const std::vector<PluginParameterInfo>& parameters() const override
	{
		return m_parameters;
	}
	bool setParameter(uint32_t id, double value, int sampleOffset = 0) override;
	double parameterValue(uint32_t id) const override;
	//! Plugin-native display text for a parameter value, if available.
	QString parameterDisplayValue(uint32_t id, double value);
	//! Fetch display text for all current parameter values in one round trip.
	void loadParameterDisplays();
	void sendMidi(const PluginMidiEvent& event) override;
	bool process(const PluginProcessBlock& block) override;

	int latencySamples() const override
	{
		return m_latency.load(std::memory_order_relaxed)
			+ m_blockDelay.load(std::memory_order_relaxed);
	}
	void setTempo(double bpm) override;
	void setPlaying(bool playing) override;
	void setTransport(const PluginTransportInfo& info) override;
	//! Called on the main thread when the plugin changes a parameter value.
	void setParameterChangeCallback(
		std::function<void(uint32_t, double)> callback);
	void setParameterGestureCallback(
		std::function<void(uint32_t, bool)> callback);
	void setDirtyCallback(std::function<void()> callback);
	void setParamsRescanCallback(std::function<void()> callback);
	//! Re-fetch the parameter list after a plugin rescan.
	void reloadParameters();
	//! Dispatch queued feedback; call from the GUI thread.
	void dispatchFeedback();

	bool openPluginEditor(quintptr parentWindow = 0,
		QString* error = nullptr) override;
	void closePluginEditor() override;
	bool isPluginEditorOpen() const override { return m_editorOpen; }

	PluginStateBlob saveState(QString* error = nullptr) override;
	bool loadState(const PluginStateBlob& state,
		QString* error = nullptr) override;

	static QString hostExecutable();

private:
	bool start(const PluginLoadRequest& request, QString* error);
	void stop();
	void collectFeedback(const vst3::SharedAudioBlock& block);
	void publishFeedback();
	void onWatchdog();
	void recordCrash(int exitCode, QProcess::ExitStatus exitStatus,
		const QString& message = {});
	void sendMessage(const QJsonObject& message);
	bool appendSocketData();
	bool waitReady(QString* error);

	struct PendingParameter { uint32_t id; double value; int offset; };
	struct Feedback
	{
		uint32_t id = 0;
		double value = 0.0;
		bool isGesture = false;
		bool gestureBegin = false;
	};
	//! Serializes lifecycle/transport state against the audio thread. The
	//! audio thread only ever uses try_lock on this mutex.
	std::mutex m_lifecycleMutex;
	//! Protects the parameter/MIDI/transport queues. Held only for short
	//! copies, never across the request semaphore wait.
	mutable std::mutex m_queueMutex;
	std::mutex m_feedbackMutex;
	std::vector<Feedback> m_pendingFeedback;
	std::function<void(uint32_t, double)> m_parameterChangeCallback;
	std::function<void(uint32_t, bool)> m_gestureCallback;
	std::function<void()> m_dirtyCallback;
	std::function<void()> m_paramsRescanCallback;
	bool m_pendingDirty = false;
	bool m_pendingParamsRescan = false;
	std::vector<Feedback> m_deferredFeedback;
	bool m_deferredDirty = false;
	bool m_deferredParamsRescan = false;

	QTimer* m_watchdog = nullptr;
	PluginProcessSupervisor m_supervisor;
	QLocalServer* m_server = nullptr;
	QLocalSocket* m_socket = nullptr;
	QSharedMemory* m_shared = nullptr;
	vst3::SharedAudio* m_audio = nullptr;
	RemoteAudioPipeline m_pipeline;
	void* m_request = nullptr;
	void* m_done = nullptr;
	QString m_socketName;
	QString m_sharedKey;
	QString m_requestName;
	QString m_doneName;
	QByteArray m_readBuffer;
	std::vector<PluginParameterInfo> m_parameters;
	std::map<uint32_t, double> m_values;
	std::map<uint32_t, std::pair<double, QString>> m_displayCache;
	std::vector<PendingParameter> m_pendingParameters;
	std::vector<PluginMidiEvent> m_pendingMidi;
	double m_tempo = 120.0;
	bool m_playing = false;
	PluginTransportInfo m_transport;
	std::atomic<bool> m_offline{false};
	PluginLoadRequest m_loadRequest;
	QByteArray m_cachedStatePrimary;
	QByteArray m_cachedStateSecondary;
	std::atomic<bool> m_running{false};
	//! CLAP host process died and could not be restarted automatically.
	std::atomic<bool> m_crashed{false};
	bool m_started = false;
	bool m_stopping = false;
	bool m_autoRestart = true;
	std::atomic<int> m_latency{0};
	std::atomic<int> m_blockDelay{0};
	bool m_editorOpen = false;
	int m_blockSize = 512;
	qint64 m_hostPid = 0;
};

} // namespace lmms

#endif
