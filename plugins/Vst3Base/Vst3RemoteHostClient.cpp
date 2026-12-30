/*
 * Vst3RemoteHostClient.cpp - client for the out-of-process DSP host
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

#include "Vst3RemoteHostClient.h"
#include "../../include/PluginTransportInfo.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <cstring>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>
#include <QUuid>
#include <QSharedMemory>

#include <fcntl.h>
#include <new>
#include <semaphore.h>
#include <time.h>

#include "PluginHostPolicy.h"
#include "Vst3SharedAudio.h"

namespace lmms
{

Vst3RemoteHostClient::Vst3RemoteHostClient(int bufferedPeriods) :
	m_pipeline(bufferedPeriods),
	m_supervisor(PluginProcessSupervisor::Mode::Direct, this)
{
	m_pendingMidi.reserve(vst3::maxMidiEvents);
	m_pendingParameters.reserve(vst3::maxParameterEvents);
	m_watchdog = new QTimer(this);
	m_watchdog->setInterval(2000);
	connect(m_watchdog, &QTimer::timeout, this,
		&Vst3RemoteHostClient::onWatchdog);
	connect(&m_supervisor, &PluginProcessSupervisor::crashed, this,
		[this] {
			const int exitCode = m_supervisor.exitCode();
			const QProcess::ExitStatus exitStatus =
				m_supervisor.exitStatus();
			if (!m_stopping
				&& (exitStatus == QProcess::CrashExit || exitCode != 0))
			{
				m_crashed.store(true, std::memory_order_relaxed);
				recordCrash(exitCode, exitStatus);
			}
			m_running = false;
		}, Qt::DirectConnection);
}

Vst3RemoteHostClient::~Vst3RemoteHostClient()
{
	stop();
}

bool Vst3RemoteHostClient::start(const QString& bundlePath,
	const QString& classId,
	double sampleRate,
	int maxBlockSize,
	const QByteArray& componentState,
	const QByteArray& controllerState,
	QString* error)
{
	stop();

	setHostCrashPhase(PluginCrashPhase::Loading);
	m_stopping = false;
	m_crashed.store(false, std::memory_order_relaxed);
	m_hostPid = 0;
	m_bundlePath = bundlePath;
	m_classId = classId;
	m_sampleRate = sampleRate;
	m_blockSize = maxBlockSize;
	m_stateComponent = componentState;
	m_stateController = controllerState;
	m_stateValid = !componentState.isEmpty() || !controllerState.isEmpty();
	m_autoRestart = qEnvironmentVariableIsEmpty("LMMS_VST3_REMOTE_RESTART")
		|| qEnvironmentVariableIntValue("LMMS_VST3_REMOTE_RESTART") != 0;
	const auto host = hostExecutable();
	if (host.isEmpty())
	{
		if (error != nullptr)
		{
			*error = tr("lmms-vst3-host was not found");
		}
		return false;
	}

	const auto unique = QStringLiteral("%1-%2")
		.arg(QCoreApplication::applicationPid())
		.arg(reinterpret_cast<quintptr>(this));
	m_key = QStringLiteral("lmms-vst3-dsp-") + unique;
	m_requestName = QStringLiteral("/lmms-vst3-req-") + unique;
	m_doneName = QStringLiteral("/lmms-vst3-done-") + unique;

	m_shared = new QSharedMemory(m_key, this);
	if (!m_shared->create(vst3::SharedAudio::sizeFor(m_pipeline.slotCount())))
	{
		if (error != nullptr)
		{
			*error = tr("Unable to create the shared audio segment: %1")
				.arg(m_shared->errorString());
		}
		stop();
		return false;
	}
	m_audio = vst3::SharedAudio::create(m_shared->data(), m_pipeline.slotCount());

	sem_unlink(m_requestName.toUtf8().constData());
	sem_unlink(m_doneName.toUtf8().constData());
	m_request = sem_open(m_requestName.toUtf8().constData(), O_CREAT | O_EXCL,
		0600, 0);
	m_done = sem_open(m_doneName.toUtf8().constData(), O_CREAT | O_EXCL, 0600, 0);
	if (m_request == SEM_FAILED || m_done == SEM_FAILED)
	{
		if (error != nullptr)
		{
			*error = tr("Unable to create the host semaphores");
		}
		stop();
		return false;
	}

	m_server = new QLocalServer(this);
	if (!m_server->listen(m_key))
	{
		if (error != nullptr)
		{
			*error = tr("Unable to create the DSP host socket");
		}
		stop();
		return false;
	}

	// The editor view is created in this child process, so it needs an X11
	// platform; inherit offscreen (headless render) as is.
	auto environment = QProcessEnvironment::systemEnvironment();
	if (!environment.value(QStringLiteral("DISPLAY")).isEmpty()
		&& environment.value(QStringLiteral("QT_QPA_PLATFORM"))
			!= QLatin1String("offscreen"))
	{
		environment.insert(QStringLiteral("QT_QPA_PLATFORM"),
			QStringLiteral("xcb"));
	}
	m_supervisor.process()->setProcessEnvironment(environment);
	const QStringList arguments{
		m_key,
		m_key,
		m_requestName,
		m_doneName,
		bundlePath,
		classId,
		QString::number(sampleRate),
		QString::number(std::max(1, maxBlockSize)),
	};
	if (!m_supervisor.start(host, arguments, 5000))
	{
		if (error != nullptr)
		{
			*error = tr("Unable to start lmms-vst3-host");
		}
		stop();
		return false;
	}

	if (!m_server->waitForNewConnection(5000))
	{
		if (error != nullptr)
		{
			*error = tr("The DSP host did not connect");
		}
		stop();
		return false;
	}
	m_socket = m_server->nextPendingConnection();
	if (m_socket == nullptr)
	{
		if (error != nullptr)
		{
			*error = tr("The DSP host socket is invalid");
		}
		stop();
		return false;
	}
	connect(m_socket, &QLocalSocket::readyRead, this,
		&Vst3RemoteHostClient::processIncoming);

	QJsonObject state;
	state.insert(QStringLiteral("type"), QStringLiteral("state"));
	state.insert(QStringLiteral("component"),
		QString::fromLatin1(componentState.toBase64()));
	state.insert(QStringLiteral("controller"),
		QString::fromLatin1(controllerState.toBase64()));
	sendMessage(state);

	QJsonObject ready;
	if (!waitForMessage(QStringLiteral("ready"), ready, 10000))
	{
		if (error != nullptr)
		{
			*error = tr("The DSP host did not become ready");
		}
		stop();
		return false;
	}

	if (ready.value(QStringLiteral("type")).toString() == QLatin1String("error"))
	{
		if (error != nullptr)
		{
			*error = ready.value(QStringLiteral("message")).toString();
		}
		stop();
		return false;
	}

	m_latency = ready.value(QStringLiteral("latency")).toInt();
	m_parameters.clear();
	for (const auto& value : ready.value(QStringLiteral("parameters")).toArray())
	{
		const auto object = value.toObject();
		Vst3Host::Parameter parameter;
		parameter.id = static_cast<uint32_t>(
			object.value(QStringLiteral("id")).toDouble());
		parameter.name = object.value(QStringLiteral("name")).toString();
		parameter.unit = object.value(QStringLiteral("unit")).toString();
		parameter.unitId = object.value(QStringLiteral("unitId")).toInt(-1);
		parameter.stepCount = object.value(QStringLiteral("stepCount")).toInt();
		parameter.flags = object.value(QStringLiteral("flags")).toInt();
		parameter.defaultNormalised = object.value(QStringLiteral("default")).toDouble();
		parameter.automatable = (parameter.flags & 1) != 0;
		parameter.readOnly = (parameter.flags & 2) != 0;
		parameter.hidden = (parameter.flags & 16) != 0;
		m_parameterValues[parameter.id] =
			object.value(QStringLiteral("value")).toDouble(
				parameter.defaultNormalised);
		m_parameters.push_back(std::move(parameter));
	}

	m_name = ready.value(QStringLiteral("name")).toString();
	m_vendor = ready.value(QStringLiteral("vendor")).toString();
	m_version = ready.value(QStringLiteral("version")).toString();
	m_isInstrument = ready.value(QStringLiteral("isInstrument")).toBool();
	m_hasEditor = ready.value(QStringLiteral("hasEditor")).toBool();
	m_editorResizable = ready.value(QStringLiteral("resizable")).toBool();
	m_editorContentScale =
		ready.value(QStringLiteral("contentScale")).toBool();
	m_programNames.clear();
	for (const auto& value : ready.value(QStringLiteral("programs")).toArray())
	{
		m_programNames.push_back(value.toString());
	}
	m_currentProgram = ready.value(QStringLiteral("currentProgram")).toInt(-1);
	m_programsDirty = false;
	m_units.clear();
	for (const auto& value : ready.value(QStringLiteral("units")).toArray())
	{
		const auto object = value.toObject();
		Unit unit;
		unit.id = object.value(QStringLiteral("id")).toInt();
		unit.parentId = object.value(QStringLiteral("parentId")).toInt(-1);
		unit.name = object.value(QStringLiteral("name")).toString();
		m_units.push_back(std::move(unit));
	}
	m_currentUnit = ready.value(QStringLiteral("currentUnit")).toInt(-1);
	m_inputBuses.clear();
	m_outputBuses.clear();
	if (m_audio != nullptr)
	{
		const auto readBus = [](const vst3::SharedBusInfo& source, bool isInput) {
			BusInfo bus;
			bus.channels = std::max(0, source.channels);
			bus.isInput = isInput;
			bus.isMain = source.isMain != 0;
			bus.active = true;
			bus.name = QString::fromUtf8(source.name);
			return bus;
		};
		for (int i = 0; i < std::min(m_audio->inputBusCount,
			vst3::maxBuses); ++i)
		{
			m_inputBuses.push_back(readBus(m_audio->inputBusInfo[i], true));
		}
		for (int i = 0; i < std::min(m_audio->outputBusCount,
			vst3::maxBuses); ++i)
		{
			m_outputBuses.push_back(readBus(m_audio->outputBusInfo[i], false));
		}
	}
	m_stateValid = false;

	m_running = true;
	m_started = true;
	m_hostPid = m_supervisor.processId();
	setHostCrashPhase(PluginCrashPhase::Idle);
	clearCrashReport();
	if (m_autoRestart && m_watchdog != nullptr)
	{
		m_watchdog->start();
	}
	return true;
}

void Vst3RemoteHostClient::stop()
{
	std::lock_guard<std::mutex> transportLock(m_transportMutex);
	m_stopping = true;
	m_editorOpen = false;
	m_inbox.clear();
	if (m_watchdog != nullptr)
	{
		m_watchdog->stop();
	}
	m_running = false;
	m_pipeline.reset();
	m_blockDelay.store(0, std::memory_order_relaxed);
	if (m_audio != nullptr)
	{
		m_audio->stop.store(true, std::memory_order_relaxed);
	}
	if (m_request != nullptr)
	{
		sem_post(static_cast<sem_t*>(m_request));
	}
	if (m_socket != nullptr)
	{
		QJsonObject message;
		message.insert(QStringLiteral("type"), QStringLiteral("close"));
		sendMessage(message);
		m_socket->disconnectFromServer();
		m_socket->deleteLater();
		m_socket = nullptr;
	}
	m_supervisor.stop();
	if (m_server != nullptr)
	{
		m_server->close();
		delete m_server;
		m_server = nullptr;
	}
	if (m_request != nullptr)
	{
		sem_close(static_cast<sem_t*>(m_request));
		sem_unlink(m_requestName.toUtf8().constData());
		m_request = nullptr;
	}
	if (m_done != nullptr)
	{
		sem_close(static_cast<sem_t*>(m_done));
		sem_unlink(m_doneName.toUtf8().constData());
		m_done = nullptr;
	}
	if (m_shared != nullptr)
	{
		m_shared->detach();
		delete m_shared;
		m_shared = nullptr;
		m_audio = nullptr;
	}
	m_parameters.clear();
	{
		std::lock_guard lock(m_queueMutex);
		m_parameterValues.clear();
		m_pendingMidi.clear();
		m_pendingParameters.clear();
	}
	m_displayCache.clear();
	m_programNames.clear();
	m_programsDirty = false;
	m_units.clear();
	m_readBuffer.clear();
	m_stateComponent.clear();
	m_stateController.clear();
	m_stateValid = false;
	m_latency = 0;
	m_currentProgram = -1;
	m_currentUnit = -1;
	m_name.clear();
	m_vendor.clear();
	m_version.clear();
	m_isInstrument = false;
	m_hasEditor = false;
	m_editorResizable = false;
	m_editorContentScale = false;
	m_started = false;
	m_stopping = false;
}

bool Vst3RemoteHostClient::isRunning() const
{
	return m_running;
}

bool Vst3RemoteHostClient::load(const QString& bundlePath,
	const QString& classId,
	double sampleRate,
	int maxBlockSize,
	QString* error)
{
	return start(bundlePath, classId, sampleRate, maxBlockSize,
		QByteArray(), QByteArray(), error);
}

void Vst3RemoteHostClient::unload()
{
	stop();
}

bool Vst3RemoteHostClient::reconfigure(double sampleRate, int maxBlockSize,
	QString* error)
{
	if (!m_running || m_socket == nullptr)
	{
		if (error != nullptr)
		{
			*error = tr("No VST3 plugin is loaded");
		}
		return false;
	}
	const double nextSampleRate =
		sampleRate > 0.0 ? sampleRate : 44100.0;
	const int nextMaxBlockSize = maxBlockSize > 0 ? maxBlockSize : 512;
	std::lock_guard<std::mutex> transportLock(m_transportMutex);
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("reconfigure"));
	message.insert(QStringLiteral("sampleRate"), nextSampleRate);
	message.insert(QStringLiteral("maxBlockSize"), nextMaxBlockSize);
	sendMessage(message);
	QJsonObject reply;
	if (!waitForMessage(QStringLiteral("reconfigured"), reply, 5000))
	{
		if (error != nullptr)
		{
			*error = tr("The VST3 DSP host did not reconfigure");
		}
		return false;
	}
	if (!reply.value(QStringLiteral("ok")).toBool())
	{
		if (error != nullptr)
		{
			*error = reply.value(QStringLiteral("error")).toString();
		}
		return false;
	}
	m_sampleRate = nextSampleRate;
	m_blockSize = nextMaxBlockSize;
	if (reply.contains(QStringLiteral("latency")))
	{
		m_latency = reply.value(QStringLiteral("latency")).toInt();
	}
	return true;
}

bool Vst3RemoteHostClient::isLoaded() const
{
	return m_running;
}

bool Vst3RemoteHostClient::isInstrument() const
{
	return m_isInstrument;
}




std::vector<Vst3RemoteHostClient::BusInfo> Vst3RemoteHostClient::inputBuses() const
{
	if (!isLoaded())
	{
		return {};
	}
	return m_inputBuses;
}




std::vector<Vst3RemoteHostClient::BusInfo> Vst3RemoteHostClient::outputBuses() const
{
	if (!isLoaded())
	{
		return {};
	}
	return m_outputBuses;
}

bool Vst3RemoteHostClient::setParameterNormalised(uint32_t id, double value)
{
	return enqueueParameter(id, std::clamp(value, 0.0, 1.0), 0);
}

double Vst3RemoteHostClient::parameterNormalised(uint32_t id) const
{
	std::lock_guard lock(m_queueMutex);
	const auto it = m_parameterValues.find(id);
	return it != m_parameterValues.end() ? it->second : 0.0;
}

void Vst3RemoteHostClient::ensureProgramsFresh()
{
	if (!m_programsDirty)
	{
		return;
	}
	m_programsDirty = false;
	if (!m_running || m_socket == nullptr)
	{
		return;
	}
	std::lock_guard<std::mutex> transportLock(m_transportMutex);
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("get-programs"));
	sendMessage(request);
	QJsonObject reply;
	if (!waitForMessage(QStringLiteral("programs"), reply, 5000))
	{
		return;
	}
	m_programNames.clear();
	for (const auto& value : reply.value(QStringLiteral("programs")).toArray())
	{
		m_programNames.push_back(value.toString());
	}
	m_currentProgram = reply.value(QStringLiteral("currentProgram")).toInt(-1);
}




int Vst3RemoteHostClient::programCount() const
{
	const_cast<Vst3RemoteHostClient*>(this)->ensureProgramsFresh();
	return static_cast<int>(m_programNames.size());
}

QString Vst3RemoteHostClient::programName(int index) const
{
	const_cast<Vst3RemoteHostClient*>(this)->ensureProgramsFresh();
	if (index < 0 || static_cast<size_t>(index) >= m_programNames.size())
	{
		return {};
	}
	return m_programNames[static_cast<size_t>(index)];
}

int Vst3RemoteHostClient::currentProgram() const
{
	const_cast<Vst3RemoteHostClient*>(this)->ensureProgramsFresh();
	return m_currentProgram;
}

bool Vst3RemoteHostClient::setProgram(int index)
{
	if (!m_running || index < 0 || index >= programCount())
	{
		return false;
	}
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("program"));
	message.insert(QStringLiteral("index"), index);
	sendMessage(message);
	m_currentProgram = index;
	m_stateValid = false;
	return true;
}

bool Vst3RemoteHostClient::selectUnit(int unitId)
{
	if (!m_running)
	{
		return false;
	}
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("unit"));
	message.insert(QStringLiteral("unit"), unitId);
	sendMessage(message);
	m_currentUnit = unitId;
	m_stateValid = false;
	return true;
}

QByteArray Vst3RemoteHostClient::componentState() const
{
	auto* const self = const_cast<Vst3RemoteHostClient*>(this);
	if (!self->requestState())
	{
		return {};
	}
	return m_stateComponent;
}

QByteArray Vst3RemoteHostClient::controllerState() const
{
	auto* const self = const_cast<Vst3RemoteHostClient*>(this);
	if (!self->requestState())
	{
		return {};
	}
	return m_stateController;
}

bool Vst3RemoteHostClient::setState(
	const QByteArray& componentState, const QByteArray& controllerState)
{
	if (!m_running)
	{
		return false;
	}
	setHostCrashPhase(PluginCrashPhase::LoadingState);
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("state"));
	message.insert(QStringLiteral("component"),
		QString::fromLatin1(componentState.toBase64()));
	message.insert(QStringLiteral("controller"),
		QString::fromLatin1(controllerState.toBase64()));
	sendMessage(message);
	m_stateValid = false;
	return requestState();
}

void Vst3RemoteHostClient::queueParameter(
	uint32_t id, double value, int sampleOffset)
{
	enqueueParameter(id, value, sampleOffset);
}

bool Vst3RemoteHostClient::enqueueParameter(uint32_t id, double value, int sampleOffset)
{
	std::unique_lock lock(m_queueMutex, std::defer_lock);
	if (m_offline.load(std::memory_order_relaxed)) { lock.lock(); }
	else if (!lock.try_lock()) { return false; }
	auto it = m_parameterValues.find(id);
	if (it == m_parameterValues.end() || m_pendingParameters.size() >= vst3::maxParameterEvents) { return false; }
	m_pendingParameters.push_back({id, value, sampleOffset});
	it->second = value;
	m_stateValid = false;
	return true;
}

void Vst3RemoteHostClient::queueMidi(const Vst3Host::MidiEvent& event)
{
	std::unique_lock lock(m_queueMutex, std::defer_lock);
	if (m_offline.load(std::memory_order_relaxed)) { lock.lock(); }
	else if (!lock.try_lock()) { return; }
	if (m_pendingMidi.size() < vst3::maxMidiEvents) { m_pendingMidi.push_back(event); }
}

// Transport is owned by the render job that fills the next block.
void Vst3RemoteHostClient::setTempo(double bpm)
{
	m_tempo = bpm > 0.0 ? bpm : 120.0;
}

void Vst3RemoteHostClient::setTransport(const PluginTransportInfo& info)
{
	m_tempo = info.tempo > 0.0 ? info.tempo : 120.0;
	m_playing = info.playing;
	m_projectTimeQuarters = info.projectTimeQuarters;
	m_barPositionQuarters = info.barPositionQuarters;
	m_projectTimeSamples = info.projectTimeSamples;
	m_continuousTimeSamples = info.continuousTimeSamples;
	m_timeSigNumerator = std::clamp(info.timeSigNumerator, 1, 32);
	m_timeSigDenominator = std::clamp(info.timeSigDenominator, 1, 32);
	m_cycleActive = info.cycleActive;
	m_cycleStartQuarters = info.cycleStartQuarters;
	m_cycleEndQuarters = info.cycleEndQuarters;
	m_offline.store(info.offline, std::memory_order_relaxed);
}




void Vst3RemoteHostClient::setPlaying(bool playing)
{
	m_playing = playing;
}

bool Vst3RemoteHostClient::fillBlock(vst3::SharedAudioBlock& audio, int frames, bool offline)
{
	std::unique_lock<std::mutex> lock(m_queueMutex, std::defer_lock);
	if (offline) { lock.lock(); }
	else if (!lock.try_lock()) { return false; }
	audio.nframes = frames;
	audio.tempo = m_tempo;
	audio.playing = m_playing ? 1 : 0;
	audio.projectTimeQuarters = m_projectTimeQuarters;
	audio.barPositionQuarters = m_barPositionQuarters;
	audio.projectTimeSamples = m_projectTimeSamples;
	audio.continuousTimeSamples = m_continuousTimeSamples;
	audio.timeSigNumerator = m_timeSigNumerator;
	audio.timeSigDenominator = m_timeSigDenominator;
	audio.cycleActive = m_cycleActive ? 1 : 0;
	audio.cycleStartQuarters = m_cycleStartQuarters;
	audio.cycleEndQuarters = m_cycleEndQuarters;
	audio.offline = offline ? 1 : 0;
	const int midiCount = std::min(static_cast<int>(m_pendingMidi.size()),
		vst3::maxMidiEvents);
	audio.midiCount = midiCount;
	for (int index = 0; index < midiCount; ++index)
	{
		const auto& source = m_pendingMidi[static_cast<size_t>(index)];
		auto& target = audio.midi[index];
		target.type = static_cast<int32_t>(source.type);
		target.channel = source.channel;
		target.data1 = source.data1;
		target.data2 = source.data2;
		target.sampleOffset = source.sampleOffset;
		target.value = source.value;
		target.sysexSize = std::min<int32_t>(
			static_cast<int32_t>(source.sysex.size()),
			static_cast<int32_t>(sizeof(target.sysex)));
		if (target.sysexSize > 0)
		{
			std::memcpy(target.sysex, source.sysex.constData(),
				static_cast<size_t>(target.sysexSize));
		}
	}
	const int parameterCount = std::min(
		static_cast<int>(m_pendingParameters.size()),
		vst3::maxParameterEvents);
	audio.parameterCount = parameterCount;
	for (int index = 0; index < parameterCount; ++index)
	{
		const auto& source = m_pendingParameters[static_cast<size_t>(index)];
		auto& target = audio.parameters[index];
		target.id = source.id;
		target.value = source.value;
		target.sampleOffset = source.sampleOffset;
	}
	m_pendingMidi.clear();
	m_pendingParameters.clear();
	return true;
}




void Vst3RemoteHostClient::process(const float* leftIn, const float* rightIn,
	float* leftOut, float* rightOut, int frames)
{
	const float* inputs[] = {leftIn, rightIn != nullptr ? rightIn : leftIn};
	float* outputs[] = {leftOut, rightOut};
	const ProcessInputBus input{inputs, 2};
	const ProcessOutputBus output{outputs, 2};
	processBusSpans({&input, 1}, {&output, 1}, frames);
}




void Vst3RemoteHostClient::processBuses(
	const std::vector<ProcessInputBus>& inputs,
	const std::vector<ProcessOutputBus>& outputs, int frames)
{
	processBusSpans(inputs, outputs, frames);
}




void Vst3RemoteHostClient::processBusSpans(std::span<const ProcessInputBus> inputs,
	std::span<const ProcessOutputBus> outputs, int frames)
{
	if (frames <= 0) { return; }
	setHostCrashPhase(PluginCrashPhase::Processing);
	const auto period = m_pipeline.nextPeriod();
	for (const auto& output : outputs)
	{
		if (output.channels == nullptr) { continue; }
		for (int channel = 0; channel < output.channelCount; ++channel)
		{
			if (auto* samples = output.channels[channel]) { std::fill_n(samples, frames, 0.0f); }
		}
	}
	frames = std::min(frames, vst3::maxBlockSize);

	const bool offline = m_offline.load(std::memory_order_relaxed);
	std::unique_lock<std::mutex> transportLock(m_transportMutex, std::defer_lock);
	if (offline) { transportLock.lock(); }
	else if (!transportLock.try_lock()) { return; }
	if (!m_running || m_audio == nullptr) { return; }
	const int latency = m_audio->latency.load(std::memory_order_relaxed);
	if (latency >= 0) { m_latency.store(latency, std::memory_order_relaxed); }
	if (!m_pipeline.collect(static_cast<sem_t*>(m_done), period, offline))
	{
		m_running = false;
		return;
	}

	for (auto result = m_pipeline.take(period); result.slot >= 0; result = m_pipeline.take(period))
	{
		if (!result.onTime) { continue; }
		const auto& audio = m_audio->block(result.slot);
		const int copyFrames = std::min(frames, audio.nframes);
		const auto outputBusCount = std::min(outputs.size(), static_cast<std::size_t>(m_audio->outputBusCount));
		for (std::size_t bus = 0; bus < outputBusCount; ++bus)
		{
			const auto& output = outputs[bus];
			if (output.channels == nullptr) { continue; }
			const int channels = std::min(output.channelCount, m_audio->outputBusInfo[bus].channels);
			for (int channel = 0; channel < channels; ++channel)
			{
				if (auto* samples = output.channels[channel])
				{
					std::copy_n(audio.outputBusData[bus][channel], copyFrames, samples);
				}
			}
		}
	}

	const int slot = m_pipeline.inputSlot();
	if (slot < 0) { return; }
	auto& audio = m_audio->block(slot);
	if (!fillBlock(audio, frames, offline)) { return; }
	for (int bus = 0; bus < m_audio->inputBusCount; ++bus)
	{
		for (int channel = 0; channel < m_audio->inputBusInfo[bus].channels; ++channel)
		{
			const float* samples = nullptr;
			if (static_cast<std::size_t>(bus) < inputs.size() && inputs[bus].channels != nullptr
				&& channel < inputs[bus].channelCount)
			{
				samples = inputs[bus].channels[channel];
			}
			auto* destination = audio.inputBusData[bus][channel];
			if (samples != nullptr) { std::copy_n(samples, frames, destination); }
			else { std::fill_n(destination, frames, 0.0f); }
		}
	}
	for (int bus = 0; bus < m_audio->outputBusCount; ++bus)
	{
		for (int channel = 0; channel < m_audio->outputBusInfo[bus].channels; ++channel)
		{
			std::fill_n(audio.outputBusData[bus][channel], frames, 0.0f);
		}
	}
	m_blockDelay.store(frames * m_pipeline.latencyPeriods(), std::memory_order_relaxed);
	m_pipeline.submitted(period);
	sem_post(static_cast<sem_t*>(m_request));
}




qint64 Vst3RemoteHostClient::hostProcessId() const
{
	const qint64 pid = m_supervisor.processId();
	return pid > 0 ? pid : m_hostPid;
}




void Vst3RemoteHostClient::recordCrash(int exitCode,
	QProcess::ExitStatus exitStatus, const QString& message)
{
	PluginCrashReport report;
	report.pluginName = m_name;
	report.pluginPath = m_bundlePath;
	report.hostExecutable = m_supervisor.process()->program();
	report.hostPid = hostProcessId();
	if (exitStatus == QProcess::CrashExit)
	{
		report.signalNumber = exitCode;
	}
	else
	{
		report.exitCode = exitCode;
	}
	report.phase = hostCrashPhase();
	report.message = message.isEmpty()
		? tr("The VST3 DSP host process stopped unexpectedly. "
			"The plugin is silent until it is reloaded.")
		: message;
	std::lock_guard<std::mutex> lock(m_crashReportMutex);
	if (!m_crashReport.crashed)
	{
		report.crashed = true;
		report.timestamp = QDateTime::currentDateTime();
		m_crashReport = report;
	}
}




void Vst3RemoteHostClient::clearCrashReport()
{
	std::lock_guard<std::mutex> lock(m_crashReportMutex);
	m_crashReport = PluginCrashReport{};
}




PluginCrashReport Vst3RemoteHostClient::crashReport() const
{
	std::lock_guard<std::mutex> lock(m_crashReportMutex);
	return m_crashReport;
}




void Vst3RemoteHostClient::onWatchdog()
{
	if (m_stopping || !m_started || m_running)
	{
		return;
	}
	m_crashed.store(true, std::memory_order_relaxed);
	recordCrash(0, QProcess::NormalExit,
		tr("The VST3 DSP host stopped responding and was restarted."));
	if (hostCrashed)
	{
		hostCrashed();
	}
	const auto bundle = m_bundlePath;
	const auto classId = m_classId;
	const auto component = m_stateComponent;
	const auto controller = m_stateController;
	QString error;
	if (start(bundle, classId, m_sampleRate, m_blockSize,
			component, controller, &error))
	{
		m_crashed.store(false, std::memory_order_relaxed);
		clearCrashReport();
		if (hostRestarted)
		{
			hostRestarted();
		}
	}
	else
	{
		m_started = true;
		m_crashed.store(true, std::memory_order_relaxed);
		qWarning("VST3 DSP host restart failed: %s", error.toUtf8().constData());
	}
}




QString Vst3RemoteHostClient::hostCrashMessage() const
{
	if (!hasHostCrashed())
	{
		return {};
	}
	return QStringLiteral(
		"The VST3 DSP host crashed and could not be restarted. "
		"The plugin is silent until it is reloaded.");
}

QString Vst3RemoteHostClient::hostExecutable()
{
	return PluginHostPolicy::findHostExecutable(
		PluginHostPolicy::hostExecutableName(PluginFormat::Vst3),
		"LMMS_VST3_HOST");
}

bool Vst3RemoteHostClient::requestState()
{
	setHostCrashPhase(PluginCrashPhase::SavingState);
	std::lock_guard<std::mutex> transportLock(m_transportMutex);
	if (m_stateValid)
	{
		return true;
	}
	if (m_socket == nullptr
		|| m_socket->state() != QLocalSocket::ConnectedState)
	{
		return false;
	}
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("get-state"));
	sendMessage(request);

	QJsonObject message;
	if (!waitForMessage(QStringLiteral("state"), message, 10000))
	{
		return false;
	}
	m_stateComponent = QByteArray::fromBase64(
		message.value(QStringLiteral("component")).toString().toLatin1());
	m_stateController = QByteArray::fromBase64(
		message.value(QStringLiteral("controller")).toString().toLatin1());
	for (const auto& value : message.value(QStringLiteral("values")).toArray())
	{
		const auto object = value.toObject();
		const auto id = static_cast<uint32_t>(
			object.value(QStringLiteral("id")).toDouble());
		std::lock_guard lock(m_queueMutex);
		m_parameterValues[id] = object.value(QStringLiteral("value")).toDouble();
	}
	m_stateValid = true;
	return true;
}

void Vst3RemoteHostClient::processIncoming()
{
	if (m_socket == nullptr)
	{
		return;
	}
	if (!appendSocketData()) { return; }
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline < 0)
		{
			break;
		}
		const auto document = QJsonDocument::fromJson(m_readBuffer.left(newline));
		m_readBuffer.remove(0, newline + 1);
		if (!document.isObject())
		{
			continue;
		}
		const auto message = document.object();
		const auto type = message.value(QStringLiteral("type")).toString();
		if (type == QLatin1String("ready") || type == QLatin1String("state")
			|| type == QLatin1String("reconfigured")
			|| type == QLatin1String("programs")
			|| type == QLatin1String("error") || type == QLatin1String("editor")
			|| (type == QLatin1String("parameter-strings")
				&& !m_displayRequestId.isEmpty()
				&& message.value(QStringLiteral("requestId")).toString() == m_displayRequestId))
		{
			if (m_inbox.size() < 64)
			{
				m_inbox.push_back(message);
			}
		}
		else if (type == QLatin1String("editor-resize"))
		{
			m_editorWidth = message.value(QStringLiteral("width")).toInt();
			m_editorHeight = message.value(QStringLiteral("height")).toInt();
			if (m_editorResizeCallback)
			{
				m_editorResizeCallback(m_editorWidth, m_editorHeight);
			}
		}
		else if (type == QLatin1String("editor-closed"))
		{
			m_editorOpen = false;
			if (editorClosed)
			{
				editorClosed();
			}
		}
		else if (type == QLatin1String("gesture"))
		{
			const auto id = static_cast<uint32_t>(
				message.value(QStringLiteral("id")).toDouble());
			if (m_parameterGestureCallback)
			{
				m_parameterGestureCallback(id,
					message.value(QStringLiteral("begin")).toBool());
			}
		}
		else if (type == QLatin1String("parameter"))
		{
			const auto id = static_cast<uint32_t>(
				message.value(QStringLiteral("id")).toDouble());
			const double value = message.value(QStringLiteral("value")).toDouble();
			{
				std::lock_guard lock(m_queueMutex);
				m_parameterValues[id] = value;
			}
			if (message.contains(QStringLiteral("program")))
			{
				m_currentProgram =
					message.value(QStringLiteral("program")).toInt(-1);
			}
			m_stateValid = false;
			if (m_parameterChangeCallback)
			{
				m_parameterChangeCallback(id, value);
			}
		}
		else if (type == QLatin1String("host-restart"))
		{
			if (message.contains(QStringLiteral("latency")))
			{
				m_latency = message.value(QStringLiteral("latency")).toInt();
			}
			m_programsDirty = true;
		}
	}
}

bool Vst3RemoteHostClient::appendSocketData()
{
	if (m_socket == nullptr)
	{
		return false;
	}
	constexpr qint64 maxReadBufferBytes = 64 * 1024 * 1024;
	if (m_readBuffer.size() + m_socket->bytesAvailable() > maxReadBufferBytes)
	{
		m_readBuffer.clear();
		m_socket->abort();
		return false;
	}
	m_readBuffer += m_socket->readAll();
	return true;
}

bool Vst3RemoteHostClient::waitForMessage(
	const QString& type, QJsonObject& out, int timeoutMs)
{
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < timeoutMs)
	{
		for (auto it = m_inbox.begin(); it != m_inbox.end(); ++it)
		{
			const auto messageType = it->value(QStringLiteral("type")).toString();
			if (messageType == type || messageType == QLatin1String("error"))
			{
				out = *it;
				m_inbox.erase(it);
				return true;
			}
		}
		if (m_socket == nullptr
			|| m_socket->state() != QLocalSocket::ConnectedState)
		{
			return false;
		}
		if (m_socket->waitForReadyRead(100))
		{
			processIncoming();
		}
	}
	return false;
}

bool Vst3RemoteHostClient::openEditor(void* parentWindow, QString* error)
{
	if (!m_running || !m_hasEditor)
	{
		if (error != nullptr)
		{
			*error = tr("This plugin has no editor");
		}
		return false;
	}
	if (m_editorOpen)
	{
		return true;
	}
	setHostCrashPhase(PluginCrashPhase::Editor);
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("open-editor"));
	message.insert(QStringLiteral("window"),
		static_cast<double>(reinterpret_cast<quintptr>(parentWindow)));
	sendMessage(message);

	QJsonObject reply;
	if (!waitForMessage(QStringLiteral("editor"), reply, 30000))
	{
		if (error != nullptr)
		{
			*error = tr("The plugin host did not open the editor");
		}
		return false;
	}
	if (!reply.value(QStringLiteral("ok")).toBool())
	{
		if (error != nullptr)
		{
			*error = reply.value(QStringLiteral("error")).toString();
		}
		return false;
	}
	m_editorWidth = reply.value(QStringLiteral("width")).toInt();
	m_editorHeight = reply.value(QStringLiteral("height")).toInt();
	m_editorResizable = reply.value(QStringLiteral("resizable")).toBool();
	m_editorContentScale = reply.value(QStringLiteral("contentScale")).toBool();
	m_editorOpen = true;
	return true;
}

void Vst3RemoteHostClient::closeEditor()
{
	if (!m_editorOpen)
	{
		return;
	}
	m_editorOpen = false;
	setHostCrashPhase(PluginCrashPhase::Idle);
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("close-editor"));
	sendMessage(message);
}

bool Vst3RemoteHostClient::editorSize(int& width, int& height) const
{
	if (!m_editorOpen)
	{
		return false;
	}
	width = m_editorWidth;
	height = m_editorHeight;
	return true;
}

void Vst3RemoteHostClient::resizeEditor(int width, int height)
{
	if (!m_editorOpen)
	{
		return;
	}
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("resize-editor"));
	message.insert(QStringLiteral("width"), width);
	message.insert(QStringLiteral("height"), height);
	sendMessage(message);
}

void Vst3RemoteHostClient::setEditorContentScale(float scale)
{
	if (!m_editorOpen)
	{
		return;
	}
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("editor-scale"));
	message.insert(QStringLiteral("scale"), static_cast<double>(scale));
	sendMessage(message);
}

void Vst3RemoteHostClient::focusEditor(bool focused)
{
	if (!m_editorOpen)
	{
		return;
	}
	QJsonObject message;
	message.insert(QStringLiteral("type"), QStringLiteral("focus-editor"));
	message.insert(QStringLiteral("focus"), focused);
	sendMessage(message);
}

void Vst3RemoteHostClient::setEditorResizeCallback(
	std::function<void(int, int)> callback)
{
	m_editorResizeCallback = std::move(callback);
}

void Vst3RemoteHostClient::setParameterChangeCallback(
	std::function<void(uint32_t, double)> callback)
{
	m_parameterChangeCallback = std::move(callback);
}




void Vst3RemoteHostClient::setParameterGestureCallback(
	ParameterGestureCallback callback)
{
	m_parameterGestureCallback = std::move(callback);
}

QString Vst3RemoteHostClient::parameterDisplayValue(uint32_t id,
	double normalised)
{
	std::lock_guard<std::mutex> lock(m_transportMutex);
	const auto cached = m_displayCache.find(id);
	if (cached != m_displayCache.end() && cached->second.first == normalised)
	{
		return cached->second.second;
	}

	QHash<uint32_t, double> values;
	values.insert(id, normalised);
	QHash<uint32_t, QString> texts;
	requestDisplayStrings(values, texts);
	const auto text = texts.find(id);
	return text != texts.end()
		? text.value() : Vst3HostBase::parameterDisplayValue(id, normalised);
}

QHash<uint32_t, QString> Vst3RemoteHostClient::parameterDisplayValues(
	const std::vector<std::pair<uint32_t, double>>& values)
{
	std::lock_guard<std::mutex> lock(m_transportMutex);
	QHash<uint32_t, QString> result;
	QHash<uint32_t, double> missing;
	for (const auto& [id, normalised] : values)
	{
		const auto cached = m_displayCache.find(id);
		if (cached != m_displayCache.end()
			&& cached->second.first == normalised)
		{
			result.insert(id, cached->second.second);
		}
		else
		{
			missing.insert(id, normalised);
		}
	}
	if (missing.isEmpty())
	{
		return result;
	}
	requestDisplayStrings(missing, result);
	for (auto it = missing.cbegin(); it != missing.cend(); ++it)
	{
		if (!result.contains(it.key()))
		{
			result.insert(it.key(),
				Vst3HostBase::parameterDisplayValue(it.key(), it.value()));
		}
	}
	return result;
}

void Vst3RemoteHostClient::requestDisplayStrings(
	const QHash<uint32_t, double>& values, QHash<uint32_t, QString>& texts)
{
	if (values.isEmpty() || m_socket == nullptr
		|| m_socket->state() != QLocalSocket::ConnectedState)
	{
		return;
	}

	QJsonArray items;
	for (auto it = values.cbegin(); it != values.cend(); ++it)
	{
		QJsonObject item;
		item.insert(QStringLiteral("id"), static_cast<double>(it.key()));
		item.insert(QStringLiteral("value"), it.value());
		items.append(item);
	}
	QJsonObject request;
	m_displayRequestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	request.insert(QStringLiteral("type"), QStringLiteral("parameter-strings"));
	request.insert(QStringLiteral("requestId"), m_displayRequestId);
	request.insert(QStringLiteral("items"), items);
	sendMessage(request);

	QHash<uint32_t, double> pending = values;
	QElapsedTimer timer;
	timer.start();
	while (!pending.isEmpty() && timer.elapsed() < 1000)
	{
		processIncoming();
		for (auto it = m_inbox.begin(); it != m_inbox.end();)
		{
			if (it->value(QStringLiteral("type")).toString()
					!= QLatin1String("parameter-strings"))
			{
				++it;
				continue;
			}
			const auto replyItems =
				it->value(QStringLiteral("items")).toArray();
			for (const auto& entry : replyItems)
			{
				const auto object = entry.toObject();
				const auto id = static_cast<uint32_t>(
					object.value(QStringLiteral("id")).toDouble());
				const auto wanted = pending.find(id);
				if (wanted == pending.end()) { continue; }
				const QString text =
					object.value(QStringLiteral("text")).toString();
				m_displayCache[id] = {wanted.value(), text};
				texts.insert(id, text);
				pending.erase(wanted);
			}
			it = m_inbox.erase(it);
		}
		if (pending.isEmpty()) { break; }
		if (!m_socket->waitForReadyRead(100)) { continue; }
	}
	m_displayRequestId.clear();
}

void Vst3RemoteHostClient::sendMessage(const QJsonObject& message)
{
	if (m_socket != nullptr && m_socket->state() == QLocalSocket::ConnectedState)
	{
		m_socket->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
		m_socket->flush();
	}
}

} // namespace lmms
