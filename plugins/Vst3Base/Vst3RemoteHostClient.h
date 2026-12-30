/*
 * Vst3RemoteHostClient.h - client for the out-of-process DSP host
 *
 * Copyright (c) 2026 LMMS developers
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

#ifndef LMMS_VST3_REMOTE_HOST_CLIENT_H
#define LMMS_VST3_REMOTE_HOST_CLIENT_H

#include <atomic>
#include <array>
#include <deque>
#include <map>
#include <mutex>
#include <vector>

#include <QHash>

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>

#include "Vst3Host.h"
#include <span>

#include "PluginProcessSupervisor.h"
#include "RemoteAudioPipeline.h"
#include "vst3base_export.h"

class QLocalServer;
class QLocalSocket;
class QProcess;
class QSharedMemory;
class QTimer;

namespace lmms
{

namespace vst3
{
struct SharedAudio;
}

/**
 * Starts `lmms-vst3-host` and exchanges stereo audio, MIDI and parameter
 * changes through a shared memory block. The control socket carries state and
 * lifecycle messages.
 */
class VST3BASE_EXPORT Vst3RemoteHostClient : public QObject, public Vst3HostBase
{
public:
	explicit Vst3RemoteHostClient(int bufferedPeriods = 1);
	~Vst3RemoteHostClient() override;

	bool start(const QString& bundlePath,
		const QString& classId,
		double sampleRate,
		int maxBlockSize,
		const QByteArray& componentState,
		const QByteArray& controllerState,
		QString* error = nullptr);
	void stop();
	bool isRunning() const;

	bool load(const QString& bundlePath,
		const QString& classId,
		double sampleRate,
		int maxBlockSize,
		QString* error = nullptr) override;
	void unload() override;
	bool reconfigure(double sampleRate, int maxBlockSize,
		QString* error = nullptr) override;
	bool isLoaded() const override;
	bool isInstrument() const override;
	bool isProcessIsolated() const override { return true; }

	bool hasHostCrashed() const override
	{
		return m_crashed.load(std::memory_order_relaxed);
	}
	QString hostCrashMessage() const override;
	PluginCrashReport crashReport() const override;
	void clearHostCrash() override
	{
		m_crashed.store(false, std::memory_order_relaxed);
		clearCrashReport();
	}
	QString name() const override { return m_name; }
	QString vendor() const override { return m_vendor; }
	QString version() const override { return m_version; }
	QString bundlePath() const override { return m_bundlePath; }
	QString classId() const override { return m_classId; }

	std::vector<BusInfo> inputBuses() const override;
	std::vector<BusInfo> outputBuses() const override;

	const std::vector<Parameter>& parameters() const override
	{
		return m_parameters;
	}
	bool setParameterNormalised(uint32_t id, double value) override;
	double parameterNormalised(uint32_t id) const override;
	int programCount() const override;
	QString programName(int index) const override;
	int currentProgram() const override;
	bool setProgram(int index) override;
	const std::vector<Unit>& units() const override { return m_units; }
	int currentUnit() const override { return m_currentUnit; }
	bool selectUnit(int unitId) override;

	void queueParameter(uint32_t id, double value, int sampleOffset = 0) override;
	void queueMidi(const MidiEvent& event) override;
	void setTempo(double bpm) override;
	void setPlaying(bool playing) override;
	void setTransport(const PluginTransportInfo& info) override;
	void process(const float* leftIn,
		const float* rightIn,
		float* leftOut,
		float* rightOut,
		int frames) override;
	void processBuses(const std::vector<ProcessInputBus>& inputs,
		const std::vector<ProcessOutputBus>& outputs, int frames) override;

	int latencySamples() const override
	{
		return m_latency + m_blockDelay.load(std::memory_order_relaxed);
	}
	QString parameterDisplayValue(uint32_t id, double normalised) override;
	QHash<uint32_t, QString> parameterDisplayValues(
		const std::vector<std::pair<uint32_t, double>>& values) override;

	bool hasEditor() const override { return m_hasEditor; }
	bool openEditor(void* parentWindow, QString* error = nullptr) override;
	void closeEditor() override;
	bool isEditorOpen() const override { return m_editorOpen; }
	bool editorSize(int& width, int& height) const override;
	bool canResizeEditor() const override { return m_editorResizable; }
	bool editorUsesContentScale() const override { return m_editorContentScale; }
	void resizeEditor(int width, int height) override;
	void setEditorContentScale(float scale) override;
	void focusEditor(bool focused) override;
	void setEditorResizeCallback(std::function<void(int, int)> callback) override;

	void setParameterChangeCallback(
		std::function<void(uint32_t, double)> callback) override;
	void setParameterGestureCallback(ParameterGestureCallback callback) override;

	//! The plugin closed its editor from inside the host process.
	std::function<void()> editorClosed;

	QByteArray componentState() const override;
	QByteArray controllerState() const override;
	bool setState(const QByteArray& componentState,
		const QByteArray& controllerState) override;

	static QString hostExecutable();

	qint64 hostProcessId() const;
	std::function<void()> hostCrashed;
	std::function<void()> hostRestarted;

private:
	bool fillBlock(vst3::SharedAudioBlock& audio, int frames, bool offline);
	void processBusSpans(std::span<const ProcessInputBus> inputs,
		std::span<const ProcessOutputBus> outputs, int frames);
	std::vector<BusInfo> m_inputBuses;
	std::vector<BusInfo> m_outputBuses;

	void sendMessage(const QJsonObject& message);
	void processIncoming();
	//! Fill @p texts for the ids in @p values with one request. The transport
	//! mutex must be held by the caller; unanswered ids are left out.
	void requestDisplayStrings(const QHash<uint32_t, double>& values,
		QHash<uint32_t, QString>& texts);
	bool appendSocketData();
	bool waitForMessage(const QString& type, QJsonObject& out, int timeoutMs);
	bool requestState();
	void ensureProgramsFresh();
	void onWatchdog();
	void startWatchdog();
	void recordCrash(int exitCode, QProcess::ExitStatus exitStatus,
		const QString& message = {});
	void clearCrashReport();
	void setHostCrashPhase(PluginCrashPhase phase)
	{
		m_crashPhase.store(phase, std::memory_order_relaxed);
	}
	PluginCrashPhase hostCrashPhase() const
	{
		return m_crashPhase.load(std::memory_order_relaxed);
	}

	QSharedMemory* m_shared = nullptr;
	vst3::SharedAudio* m_audio = nullptr;
	RemoteAudioPipeline m_pipeline;
	QLocalServer* m_server = nullptr;
	QLocalSocket* m_socket = nullptr;
	PluginProcessSupervisor m_supervisor;
	void* m_request = nullptr;
	void* m_done = nullptr;
	QTimer* m_watchdog = nullptr;
	std::deque<QJsonObject> m_inbox;
	QString m_displayRequestId;
	std::mutex m_transportMutex;
	QString m_key;
	QString m_requestName;
	QString m_doneName;
	double m_sampleRate = 44100.0;
	int m_blockSize = 512;
	qint64 m_hostPid = 0;
	QByteArray m_readBuffer;
	std::vector<Parameter> m_parameters;
	std::map<uint32_t, double> m_parameterValues;
	std::map<uint32_t, std::pair<double, QString>> m_displayCache;
	mutable std::vector<QString> m_programNames;
	std::vector<Unit> m_units;
	mutable int m_currentProgram = -1;
	mutable bool m_programsDirty = false;
	int m_currentUnit = -1;
	std::atomic<int> m_latency{0};
	std::atomic<int> m_blockDelay{0};
	QString m_name;
	QString m_vendor;
	QString m_version;
	QString m_bundlePath;
	QString m_classId;
	bool m_isInstrument = false;
	bool m_hasEditor = false;
	bool m_editorOpen = false;
	bool m_editorResizable = false;
	bool m_editorContentScale = false;
	int m_editorWidth = 0;
	int m_editorHeight = 0;
	std::function<void(int, int)> m_editorResizeCallback;
	std::function<void(uint32_t, double)> m_parameterChangeCallback;
	std::function<void(uint32_t, bool)> m_parameterGestureCallback;
	std::atomic<bool> m_running{false};
	//! DSP host process died and could not be restarted automatically.
	std::atomic<bool> m_crashed{false};
	mutable std::mutex m_crashReportMutex;
	PluginCrashReport m_crashReport;
	std::atomic<PluginCrashPhase> m_crashPhase{
		PluginCrashPhase::Unknown};
	bool m_started = false;
	bool m_stopping = false;
	bool m_autoRestart = true;
	mutable QByteArray m_stateComponent;
	mutable QByteArray m_stateController;
	mutable std::atomic<bool> m_stateValid{false};

	bool enqueueParameter(uint32_t id, double value, int sampleOffset);
	mutable std::mutex m_queueMutex;
	std::vector<MidiEvent> m_pendingMidi;
	struct PendingParameter
	{
		uint32_t id;
		double value;
		int sampleOffset;
	};
	std::vector<PendingParameter> m_pendingParameters;
	double m_tempo = 120.0;
	bool m_playing = false;
	double m_projectTimeQuarters = 0.0;
	double m_barPositionQuarters = 0.0;
	qint64 m_projectTimeSamples = 0;
	qint64 m_continuousTimeSamples = 0;
	int m_timeSigNumerator = 4;
	int m_timeSigDenominator = 4;
	bool m_cycleActive = false;
	double m_cycleStartQuarters = 0.0;
	double m_cycleEndQuarters = 0.0;
	std::atomic<bool> m_offline{false};
};

} // namespace lmms

#endif // LMMS_VST3_REMOTE_HOST_CLIENT_H
