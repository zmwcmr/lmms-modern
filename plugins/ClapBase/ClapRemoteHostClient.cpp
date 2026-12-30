/*
 * ClapRemoteHostClient.cpp - PluginHost client for lmms-clap-host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapRemoteHostClient.h"

#include <cerrno>
#include <fcntl.h>
#include <cstring>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QSharedMemory>
#include <QTimer>
#include <QUuid>

#include <semaphore.h>
#include <time.h>

#include "ClapPluginHost.h"
#include "FontHelper.h"
#include "PluginHostPolicy.h"
#include "Vst3SharedAudio.h"

namespace lmms
{

std::unique_ptr<PluginHost> makeClapPluginHost(int bufferedPeriods)
{
	if (PluginHostPolicy::useInProcess(PluginFormat::Clap))
	{
		return std::make_unique<ClapPluginHost>();
	}
	return std::make_unique<ClapRemoteHostClient>(bufferedPeriods);
}

ClapRemoteHostClient::ClapRemoteHostClient(int bufferedPeriods) :
	QObject(nullptr),
	m_supervisor(PluginProcessSupervisor::Mode::Direct, this),
	m_pipeline(bufferedPeriods)
{
	m_pendingMidi.reserve(vst3::maxMidiEvents);
	m_pendingParameters.reserve(vst3::maxParameterEvents);
	m_watchdog = new QTimer(this);
	m_watchdog->setInterval(2000);
	connect(m_watchdog, &QTimer::timeout, this, [this] { onWatchdog(); });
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
	m_autoRestart = qEnvironmentVariableIsEmpty("LMMS_CLAP_REMOTE_RESTART")
		|| qEnvironmentVariableIntValue("LMMS_CLAP_REMOTE_RESTART") != 0;
}

ClapRemoteHostClient::~ClapRemoteHostClient()
{
	stop();
}

QString ClapRemoteHostClient::hostExecutable()
{
	return PluginHostPolicy::findHostExecutable(
		PluginHostPolicy::hostExecutableName(PluginFormat::Clap),
		"LMMS_CLAP_HOST");
}

PluginFormat ClapRemoteHostClient::format() const { return PluginFormat::Clap; }

PluginHostCapabilities ClapRemoteHostClient::capabilities() const
{
	PluginHostCapabilities capabilities;
	capabilities.hasEditor = false;
	capabilities.supportsPrograms = false;
	capabilities.supportsUnits = false;
	capabilities.sampleAccurateParameters = true;
	// The remote client does not report per-port buses yet (it uses the
	// default main stereo bus), so do not advertise multi-bus routing.
	capabilities.multipleBuses = false;
	capabilities.parameterKind = PluginParameterKind::FlatIndex;
	capabilities.stateKind = PluginStateKind::Chunk;
	return capabilities;
}

bool ClapRemoteHostClient::load(const PluginLoadRequest& request,
	QString* error)
{
	stop();
	return start(request, error);
}

void ClapRemoteHostClient::unload()
{
	stop();
}

bool ClapRemoteHostClient::reconfigure(double sampleRate, int maxBlockSize,
	QString* error)
{
	std::lock_guard<std::mutex> lifecycleLock(m_lifecycleMutex);
	if (!m_running || m_socket == nullptr)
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
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("reconfigure"));
	request.insert(QStringLiteral("sampleRate"), nextSampleRate);
	request.insert(QStringLiteral("maxBlockSize"), nextMaxBlockSize);
	sendMessage(request);
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("reconfigured"))
			{
				continue;
			}
			const bool ok = message.value(QStringLiteral("ok")).toBool();
			if (ok)
			{
				m_loadRequest.sampleRate = nextSampleRate;
				m_loadRequest.maxBlockSize = nextMaxBlockSize;
				m_blockSize = nextMaxBlockSize;
				if (message.contains(QStringLiteral("latency")))
				{
					m_latency.store(
						message.value(QStringLiteral("latency")).toInt(),
						std::memory_order_relaxed);
				}
			}
			else if (error != nullptr)
			{
				*error = message.value(QStringLiteral("error")).toString();
			}
			return ok;
		}
		if (!m_socket->waitForReadyRead(5000))
		{
			if (error != nullptr)
			{
				*error = QStringLiteral("The CLAP host did not reconfigure.");
			}
			return false;
		}
		if (!appendSocketData())
		{
			if (error != nullptr)
			{
				*error = QStringLiteral("The CLAP host connection failed.");
			}
			return false;
		}
	}
}

void ClapRemoteHostClient::stop()
{
	// Do not let the audio thread enter process() while the QProcess and the
	// shared segment are being torn down. process() uses try_lock, so this
	// waits only for a block that is already in flight.
	std::lock_guard<std::mutex> lifecycleLock(m_lifecycleMutex);
	m_stopping = true;
	m_running = false;
	m_pipeline.reset();
	m_blockDelay.store(0, std::memory_order_relaxed);
	m_started = false;
	m_editorOpen = false;
	m_readBuffer.clear();
	m_deferredFeedback.clear();
	m_deferredDirty = false;
	m_deferredParamsRescan = false;
	if (m_audio != nullptr) { m_audio->stop.store(true, std::memory_order_relaxed); }
	if (m_watchdog != nullptr) { m_watchdog->stop(); }
	if (m_request != nullptr) { sem_post(static_cast<sem_t*>(m_request)); }
	m_supervisor.stop();
	if (m_socket != nullptr) { delete m_socket; m_socket = nullptr; }
	if (m_server != nullptr) { delete m_server; m_server = nullptr; }
	if (m_shared != nullptr) { m_shared->detach(); delete m_shared; m_shared = nullptr; }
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
	{
		std::lock_guard<std::mutex> queueLock(m_queueMutex);
		m_pendingParameters.clear();
		m_pendingMidi.clear();
		m_values.clear();
	}
	m_parameters.clear();
	m_displayCache.clear();
	{
		std::lock_guard<std::mutex> lock(m_feedbackMutex);
		m_pendingFeedback.clear();
		m_pendingDirty = false;
		m_pendingParamsRescan = false;
	}
	m_audio = nullptr;
}

bool ClapRemoteHostClient::isLoaded() const
{
	// Called from the audio thread. Do not touch QProcess or the shared
	// pointer here: process() validates both again under the lifecycle lock.
	return m_running.load(std::memory_order_acquire);
}




qint64 ClapRemoteHostClient::hostProcessId() const
{
	const qint64 pid = m_supervisor.processId();
	return pid > 0 ? pid : m_hostPid;
}




void ClapRemoteHostClient::recordCrash(int exitCode,
	QProcess::ExitStatus exitStatus, const QString& message)
{
	PluginCrashReport report;
	report.pluginPath = m_loadRequest.path;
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
	report.phase = crashPhase();
	report.message = message.isEmpty()
		? QStringLiteral("The CLAP host process stopped unexpectedly. "
			"The plugin is silent until it is reloaded.")
		: message;
	recordHostCrash(report);
}

bool ClapRemoteHostClient::start(const PluginLoadRequest& request,
	QString* error)
{
	stop();
	std::lock_guard<std::mutex> lifecycleLock(m_lifecycleMutex);
	setCrashPhase(PluginCrashPhase::Loading);
	m_stopping = false;
	m_crashed.store(false, std::memory_order_relaxed);
	m_hostPid = 0;
	m_loadRequest = request;
	m_started = false;
	const auto executable = hostExecutable();
	if (executable.isEmpty())
	{
		if (error) { *error = QStringLiteral("lmms-clap-host was not found."); }
		return false;
	}
	const auto uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
	m_socketName = QStringLiteral("lmms-clap-%1").arg(uuid);
	m_sharedKey = QStringLiteral("lmms-clap-shm-%1").arg(uuid);
	m_requestName = QStringLiteral("/lmms-clap-req-%1").arg(uuid);
	m_doneName = QStringLiteral("/lmms-clap-done-%1").arg(uuid);
	m_blockSize = std::max(1, request.maxBlockSize);

	m_server = new QLocalServer;
	if (!m_server->listen(m_socketName))
	{
		if (error) { *error = m_server->errorString(); }
		return false;
	}
	m_shared = new QSharedMemory(m_sharedKey);
	if (!m_shared->create(vst3::SharedAudio::sizeFor(m_pipeline.slotCount())))
	{
		if (error) { *error = m_shared->errorString(); }
		return false;
	}
	m_audio = vst3::SharedAudio::create(m_shared->data(), m_pipeline.slotCount());
	m_deferredFeedback.reserve(vst3::maxFeedbackEvents * 2);
	m_pendingFeedback.reserve(vst3::maxFeedbackEvents * 4);

	m_request = sem_open(m_requestName.toUtf8().constData(), O_CREAT, 0600, 0);
	m_done = sem_open(m_doneName.toUtf8().constData(), O_CREAT, 0600, 0);
	if (m_request == SEM_FAILED || m_done == SEM_FAILED)
	{
		if (error) { *error = QStringLiteral("Could not create semaphores."); }
		return false;
	}

	const QStringList arguments{m_socketName, m_sharedKey, m_requestName,
		m_doneName, request.path + QLatin1Char('|') + request.classId};
	if (!m_supervisor.start(executable, arguments, 5000))
	{
		if (error) { *error = QStringLiteral("Could not start lmms-clap-host."); }
		return false;
	}
	if (!m_server->waitForNewConnection(5000))
	{
		if (error) { *error = m_server->errorString(); }
		return false;
	}
	m_socket = m_server->nextPendingConnection();
	if (m_socket == nullptr)
	{
		if (error) { *error = QStringLiteral("No CLAP host connection."); }
		return false;
	}

	QJsonObject load;
	load.insert(QStringLiteral("type"), QStringLiteral("load"));
	load.insert(QStringLiteral("path"), request.path);
	load.insert(QStringLiteral("classId"), request.classId);
	load.insert(QStringLiteral("sampleRate"), request.sampleRate);
	load.insert(QStringLiteral("maxBlockSize"), request.maxBlockSize);
	sendMessage(load);
	if (!waitReady(error)) { return false; }
	m_running = true;
	m_started = true;
	m_hostPid = m_supervisor.processId();
	setCrashPhase(PluginCrashPhase::Idle);
	clearHostCrashReport();
	if (m_autoRestart && m_watchdog != nullptr) { m_watchdog->start(); }
	return true;
}

void ClapRemoteHostClient::sendMessage(const QJsonObject& message)
{
	if (m_socket != nullptr)
	{
		m_socket->write(QJsonDocument(message).toJson(
			QJsonDocument::Compact) + '\n');
		m_socket->flush();
	}
}

bool ClapRemoteHostClient::appendSocketData()
{
	if (m_socket == nullptr)
	{
		return false;
	}
	// A broken child can send a line without a newline forever. Cap the
	// pending line and drop the transport instead of growing without bound.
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

bool ClapRemoteHostClient::waitReady(QString* error)
{
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("ready"))
			{
				continue;
			}
			if (!message.value(QStringLiteral("ok")).toBool())
			{
				if (error) { *error = message.value(QStringLiteral("error")).toString(); }
				return false;
			}
			m_latency = message.value(QStringLiteral("latency")).toInt();
			std::lock_guard queueLock(m_queueMutex);
			m_parameters.clear();
			m_values.clear();
			for (const auto& value : message.value(
					QStringLiteral("parameters")).toArray())
			{
				const auto object = value.toObject();
				PluginParameterInfo parameter;
				parameter.id = static_cast<uint32_t>(
					object.value(QStringLiteral("id")).toDouble());
				parameter.name = object.value(QStringLiteral("name")).toString();
				parameter.unit = object.value(QStringLiteral("unit")).toString();
				parameter.min = object.value(QStringLiteral("min")).toDouble();
				parameter.max = object.value(QStringLiteral("max")).toDouble();
				parameter.defaultValue =
					object.value(QStringLiteral("default")).toDouble();
				parameter.stepCount = object.value(QStringLiteral("steps")).toInt();
				m_parameters.push_back(parameter);
				m_values[parameter.id] =
					object.value(QStringLiteral("value")).toDouble();
			}
			return true;
		}
		if (!m_socket->waitForReadyRead(10000)) { return false; }
		if (!appendSocketData()) { return false; }
	}
}

bool ClapRemoteHostClient::setParameter(uint32_t id, double value, int sampleOffset)
{
	std::unique_lock lock(m_queueMutex, std::defer_lock);
	if (m_offline.load(std::memory_order_relaxed)) { lock.lock(); }
	else if (!lock.try_lock()) { return false; }
	if (m_pendingParameters.size() >= vst3::maxParameterEvents) { return false; }
	if (m_values.find(id) == m_values.end()) { return false; }
	m_values[id] = value;
	m_pendingParameters.push_back({id, value, sampleOffset});
	return true;
}

double ClapRemoteHostClient::parameterValue(uint32_t id) const
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	const auto it = m_values.find(id);
	return it != m_values.end() ? it->second : 0.0;
}




void ClapRemoteHostClient::loadParameterDisplays()
{
	if (m_socket == nullptr) { return; }
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("parameter-displays"));
	sendMessage(request);
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("parameter-displays"))
			{
				continue;
			}
			for (const auto& value : message.value(
					QStringLiteral("values")).toArray())
			{
				const auto object = value.toObject();
				const auto id = static_cast<uint32_t>(
					object.value(QStringLiteral("id")).toDouble());
				m_displayCache[id] = {
					object.value(QStringLiteral("value")).toDouble(),
					object.value(QStringLiteral("text")).toString()};
			}
			return;
		}
		if (!m_socket->waitForReadyRead(1000)) { return; }
		if (!appendSocketData()) { return; }
	}
}




QString ClapRemoteHostClient::parameterDisplayValue(uint32_t id, double value)
{
	const auto cached = m_displayCache.find(id);
	if (cached != m_displayCache.end() && cached->second.first == value)
	{
		return cached->second.second;
	}
	if (m_socket == nullptr) { return {}; }
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("parameter-string"));
	request.insert(QStringLiteral("id"), static_cast<double>(id));
	request.insert(QStringLiteral("value"), value);
	sendMessage(request);
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("parameter-string"))
			{
				continue;
			}
			if (static_cast<uint32_t>(
					message.value(QStringLiteral("id")).toDouble()) != id)
			{
				continue;
			}
			const QString text =
				message.value(QStringLiteral("value")).toString();
			m_displayCache[id] = {value, text};
			return text;
		}
		if (!m_socket->waitForReadyRead(1000)) { return {}; }
		if (!appendSocketData()) { return {}; }
	}
}

void ClapRemoteHostClient::sendMidi(const PluginMidiEvent& event)
{
	std::unique_lock lock(m_queueMutex, std::defer_lock);
	if (m_offline.load(std::memory_order_relaxed)) { lock.lock(); }
	else if (!lock.try_lock()) { return; }
	if (m_pendingMidi.size() < vst3::maxMidiEvents) { m_pendingMidi.push_back(event); }
}

// Transport is owned by the render job that fills the next block.
void ClapRemoteHostClient::setTempo(double bpm)
{
	m_tempo = bpm;
	m_transport.tempo = bpm;
}

void ClapRemoteHostClient::setPlaying(bool playing)
{
	m_playing = playing;
	m_transport.playing = playing;
}

void ClapRemoteHostClient::setTransport(const PluginTransportInfo& info)
{
	m_transport = info;
	m_offline.store(info.offline, std::memory_order_relaxed);
	m_tempo = info.tempo;
	m_playing = info.playing;
}

bool ClapRemoteHostClient::process(const PluginProcessBlock& block)
{
	if (block.frames <= 0) { return false; }
	setCrashPhase(PluginCrashPhase::Processing);
	const auto period = m_pipeline.nextPeriod();
	const bool hasOutputBuses = block.outputBusCount > 0 && block.outputBuses != nullptr;
	const int outputBuses = hasOutputBuses ? block.outputBusCount : 1;
	const auto outputBus = [&](int bus) {
		return hasOutputBuses ? block.outputBuses[bus] : PluginBusBlock{block.outputs, block.outputChannels};
	};
	for (int bus = 0; bus < outputBuses; ++bus)
	{
		const auto [channels, count] = outputBus(bus);
		if (channels == nullptr) { continue; }
		for (int channel = 0; channel < count; ++channel)
		{
			if (auto* samples = channels[channel]) { std::fill_n(samples, block.frames, 0.0f); }
		}
	}

	const bool offline = m_offline.load(std::memory_order_relaxed);
	std::unique_lock<std::mutex> lifecycleLock(m_lifecycleMutex, std::defer_lock);
	if (offline) { lifecycleLock.lock(); }
	else if (!lifecycleLock.try_lock()) { return false; }
	if (!m_running || m_audio == nullptr) { return false; }
	const int latency = m_audio->latency.load(std::memory_order_relaxed);
	if (latency >= 0) { m_latency.store(latency, std::memory_order_relaxed); }
	if (!m_pipeline.collect(static_cast<sem_t*>(m_done), period, offline))
	{
		m_running = false;
		return false;
	}

	bool hadResult = false;
	for (auto result = m_pipeline.take(period); result.slot >= 0; result = m_pipeline.take(period))
	{
		const auto& audio = m_audio->block(result.slot);
		collectFeedback(audio);
		if (!result.onTime) { continue; }
		const int copyFrames = std::min(block.frames, audio.nframes);
		for (int bus = 0; bus < outputBuses && bus < audio.outputBusCount; ++bus)
		{
			const auto [channels, count] = outputBus(bus);
			if (channels == nullptr) { continue; }
			for (int channel = 0; channel < std::min(count, audio.outputChannels[bus]); ++channel)
			{
				if (auto* samples = channels[channel])
				{
					std::copy_n(audio.outputBusData[bus][channel], copyFrames, samples);
				}
			}
		}
		hadResult = true;
	}
	publishFeedback();

	const int slot = m_pipeline.inputSlot();
	if (slot < 0) { return hadResult; }
	auto* audio = &m_audio->block(slot);
	{
		std::unique_lock<std::mutex> queueLock(m_queueMutex, std::defer_lock);
		if (offline) { queueLock.lock(); }
		else if (!queueLock.try_lock()) { return hadResult; }

		audio->nframes = std::min(block.frames, vst3::maxBlockSize);
		audio->tempo = m_tempo;
		audio->playing = m_playing ? 1 : 0;
		audio->projectTimeQuarters = m_transport.projectTimeQuarters;
		audio->barPositionQuarters = m_transport.barPositionQuarters;
		audio->projectTimeSamples = m_transport.projectTimeSamples;
		audio->continuousTimeSamples = m_transport.continuousTimeSamples;
		audio->timeSigNumerator = m_transport.timeSigNumerator;
		audio->timeSigDenominator = m_transport.timeSigDenominator;
		audio->cycleActive = m_transport.cycleActive ? 1 : 0;
		audio->cycleStartQuarters = m_transport.cycleStartQuarters;
		audio->cycleEndQuarters = m_transport.cycleEndQuarters;
		audio->offline = m_transport.offline ? 1 : 0;

		const int inputBusCount = block.inputBusCount > 0 ? block.inputBusCount : 1;
		audio->inputBusCount = std::min(inputBusCount, vst3::maxBuses);
		for (int bus = 0; bus < audio->inputBusCount; ++bus)
		{
			const auto* channels = block.inputBusCount > 0 && block.inputBuses != nullptr
				? block.inputBuses[bus].channels : block.inputs;
			const int count = block.inputBusCount > 0 && block.inputBuses != nullptr
				? block.inputBuses[bus].channelCount : block.inputChannels;
			audio->inputChannels[bus] = std::clamp(count, 0, vst3::maxBusChannels);
			for (int channel = 0; channel < audio->inputChannels[bus]; ++channel)
			{
				auto* destination = audio->inputBusData[bus][channel];
				if (channels != nullptr && channels[channel] != nullptr)
				{
					std::copy_n(channels[channel], audio->nframes, destination);
				}
				else { std::fill_n(destination, audio->nframes, 0.0f); }
			}
		}
		const int outputBusCount = outputBuses;
		audio->outputBusCount = std::min(outputBusCount, vst3::maxBuses);
		for (int bus = 0; bus < audio->outputBusCount; ++bus)
		{
			const int count = block.outputBusCount > 0 && block.outputBuses != nullptr
				? block.outputBuses[bus].channelCount : block.outputChannels;
			audio->outputChannels[bus] = std::clamp(count, 0, vst3::maxBusChannels);
		}

		audio->parameterCount = std::min<int>(m_pendingParameters.size(),
			vst3::maxParameterEvents);
		for (int i = 0; i < audio->parameterCount; ++i)
		{
			audio->parameters[i] = {m_pendingParameters[i].id,
				m_pendingParameters[i].offset, m_pendingParameters[i].value};
		}
		audio->midiCount = std::min<int>(m_pendingMidi.size(), vst3::maxMidiEvents);
		for (int i = 0; i < audio->midiCount; ++i)
		{
			const auto& event = m_pendingMidi[i];
			auto& target = audio->midi[i];
			target.type = static_cast<int32_t>(event.type);
			target.channel = event.channel;
			target.data1 = event.data1;
			target.data2 = event.data2;
			target.sampleOffset = event.sampleOffset;
			target.value = event.value;
			target.sysexSize = std::min<int32_t>(
				static_cast<int32_t>(event.sysex.size()),
				static_cast<int32_t>(sizeof(target.sysex)));
			if (target.sysexSize > 0)
			{
				std::memcpy(target.sysex, event.sysex.constData(),
					static_cast<size_t>(target.sysexSize));
			}
		}
		m_pendingParameters.clear();
		m_pendingMidi.clear();
	}
	m_blockDelay.store(audio->nframes * m_pipeline.latencyPeriods(), std::memory_order_relaxed);
	m_pipeline.submitted(period);
	sem_post(static_cast<sem_t*>(m_request));
	return hadResult;
}




void ClapRemoteHostClient::collectFeedback(const vst3::SharedAudioBlock& audio)
{
	for (int i = 0; i < std::min(audio.feedbackCount, vst3::maxFeedbackEvents)
		&& m_deferredFeedback.size() < m_deferredFeedback.capacity(); ++i)
	{
		const auto& event = audio.feedback[i];
		m_deferredFeedback.push_back({event.id, event.value, event.isGesture != 0, event.begin != 0});
	}
	m_deferredDirty |= audio.dirtyFlag != 0;
	m_deferredParamsRescan |= audio.paramsChanged != 0;
}




void ClapRemoteHostClient::publishFeedback()
{
	if (m_deferredFeedback.empty() && !m_deferredDirty && !m_deferredParamsRescan) { return; }
	std::unique_lock<std::mutex> lock(m_feedbackMutex, std::try_to_lock);
	if (!lock.owns_lock()) { return; }
	if (m_pendingFeedback.size() + m_deferredFeedback.size() > m_pendingFeedback.capacity()) { return; }
	m_pendingFeedback.insert(m_pendingFeedback.end(), m_deferredFeedback.begin(), m_deferredFeedback.end());
	m_deferredFeedback.clear();
	m_pendingDirty |= std::exchange(m_deferredDirty, false);
	m_pendingParamsRescan |= std::exchange(m_deferredParamsRescan, false);
}




void ClapRemoteHostClient::setParameterChangeCallback(
	std::function<void(uint32_t, double)> callback)
{
	m_parameterChangeCallback = std::move(callback);
}




void ClapRemoteHostClient::setParameterGestureCallback(
	std::function<void(uint32_t, bool)> callback)
{
	m_gestureCallback = std::move(callback);
}




void ClapRemoteHostClient::setDirtyCallback(std::function<void()> callback)
{
	m_dirtyCallback = std::move(callback);
}




void ClapRemoteHostClient::setParamsRescanCallback(
	std::function<void()> callback)
{
	m_paramsRescanCallback = std::move(callback);
}




void ClapRemoteHostClient::reloadParameters()
{
	if (m_socket == nullptr) { return; }
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("parameters"));
	sendMessage(request);
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("parameters"))
			{
				continue;
			}
			std::lock_guard queueLock(m_queueMutex);
			m_parameters.clear();
			m_values.clear();
			m_displayCache.clear();
			for (const auto& value : message.value(
					QStringLiteral("parameters")).toArray())
			{
				const auto object = value.toObject();
				PluginParameterInfo parameter;
				parameter.id = static_cast<uint32_t>(
					object.value(QStringLiteral("id")).toDouble());
				parameter.name = object.value(QStringLiteral("name")).toString();
				parameter.unit = object.value(QStringLiteral("unit")).toString();
				parameter.min = object.value(QStringLiteral("min")).toDouble();
				parameter.max = object.value(QStringLiteral("max")).toDouble();
				parameter.defaultValue =
					object.value(QStringLiteral("default")).toDouble();
				parameter.stepCount = object.value(QStringLiteral("steps")).toInt();
				m_parameters.push_back(parameter);
				m_values[parameter.id] =
					object.value(QStringLiteral("value")).toDouble();
			}
			return;
		}
		if (!m_socket->waitForReadyRead(1000)) { return; }
		if (!appendSocketData()) { return; }
	}
}




void ClapRemoteHostClient::dispatchFeedback()
{
	std::vector<Feedback> feedback;
	bool dirty = false;
	bool rescan = false;
	{
		std::lock_guard<std::mutex> lock(m_feedbackMutex);
		feedback.assign(m_pendingFeedback.begin(), m_pendingFeedback.end());
		m_pendingFeedback.clear();
		dirty = m_pendingDirty;
		m_pendingDirty = false;
		rescan = m_pendingParamsRescan;
		m_pendingParamsRescan = false;
	}
	if (dirty && m_dirtyCallback) { m_dirtyCallback(); }
	if (rescan)
	{
		reloadParameters();
		if (m_paramsRescanCallback) { m_paramsRescanCallback(); }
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
}

bool ClapRemoteHostClient::openPluginEditor(quintptr, QString* error)
{
	if (m_socket == nullptr) { return false; }
	setCrashPhase(PluginCrashPhase::Editor);
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("open-editor"));
	request.insert(QStringLiteral("scale"), gui::pluginUiScale());
	sendMessage(request);
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("editor"))
			{
				continue;
			}
			m_editorOpen = message.value(QStringLiteral("ok")).toBool();
			if (error) { *error = message.value(QStringLiteral("error")).toString(); }
			return m_editorOpen;
		}
		if (!m_socket->waitForReadyRead(3000)) { return false; }
		if (!appendSocketData()) { return false; }
	}
}

void ClapRemoteHostClient::closePluginEditor()
{
	m_editorOpen = false;
	setCrashPhase(PluginCrashPhase::Idle);
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("close-editor"));
	sendMessage(request);
}

PluginStateBlob ClapRemoteHostClient::saveState(QString* error)
{
	PluginStateBlob blob;
	if (m_socket == nullptr || !m_running)
	{
		if (error) { *error = QStringLiteral("No CLAP plugin is loaded."); }
		return blob;
	}
	setCrashPhase(PluginCrashPhase::SavingState);
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("get-state"));
	sendMessage(request);
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("state"))
			{
				continue;
			}
			blob.primary = QByteArray::fromBase64(
				message.value(QStringLiteral("primary")).toString().toLatin1());
			blob.secondary = QByteArray::fromBase64(
				message.value(QStringLiteral("secondary")).toString().toLatin1());
			m_cachedStatePrimary = blob.primary;
			m_cachedStateSecondary = blob.secondary;
			if (error) { *error = message.value(QStringLiteral("error")).toString(); }
			return blob;
		}
		if (!m_socket->waitForReadyRead(2000))
		{
			if (error)
			{
				*error = QStringLiteral(
					"The CLAP host did not reply while saving state.");
			}
			return blob;
		}
		if (!appendSocketData())
		{
			if (error)
			{
				*error = QStringLiteral(
					"The CLAP host connection closed while saving state.");
			}
			return blob;
		}
	}
}

bool ClapRemoteHostClient::loadState(const PluginStateBlob& state, QString* error)
{
	m_cachedStatePrimary = state.primary;
	m_cachedStateSecondary = state.secondary;
	if (m_socket == nullptr) { return false; }
	setCrashPhase(PluginCrashPhase::LoadingState);
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("set-state"));
	request.insert(QStringLiteral("primary"),
		QString::fromLatin1(state.primary.toBase64()));
	request.insert(QStringLiteral("secondary"),
		QString::fromLatin1(state.secondary.toBase64()));
	sendMessage(request);
	while (true)
	{
		const int newline = m_readBuffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(
				m_readBuffer.left(newline));
			m_readBuffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			if (message.value(QStringLiteral("type")).toString()
					!= QLatin1String("state-loaded"))
			{
				continue;
			}
			if (error) { *error = message.value(QStringLiteral("error")).toString(); }
			const bool ok = message.value(QStringLiteral("ok")).toBool();
			if (ok)
			{
				// The plugin may have rewritten its parameter values while
				// loading the state; refresh the cached list and values.
				reloadParameters();
			}
			return ok;
		}
		if (!m_socket->waitForReadyRead(2000)) { return false; }
		if (!appendSocketData()) { return false; }
	}
}

void ClapRemoteHostClient::onWatchdog()
{
	if (m_stopping || !m_started || m_running) { return; }
	if (m_loadRequest.path.isEmpty() || m_loadRequest.classId.isEmpty())
	{
		return;
	}
	m_crashed.store(true, std::memory_order_relaxed);
	recordCrash(0, QProcess::NormalExit,
		QStringLiteral("The CLAP host stopped responding and was restarted."));
	const auto values = [this] {
		std::lock_guard lock(m_queueMutex);
		return m_values;
	}();
	const auto primary = m_cachedStatePrimary;
	const auto secondary = m_cachedStateSecondary;
	const auto request = m_loadRequest;
	QString error;
	if (start(request, &error))
	{
		if (!primary.isEmpty() || !secondary.isEmpty())
		{
			PluginStateBlob state;
			state.primary = primary;
			state.secondary = secondary;
			loadState(state);
		}
		for (const auto& [id, value] : values)
		{
			setParameter(id, value, 0);
		}
		m_crashed.store(false, std::memory_order_relaxed);
		clearHostCrashReport();
		qWarning("CLAP host restarted");
	}
	else
	{
		m_started = true;
		m_crashed.store(true, std::memory_order_relaxed);
		qWarning("CLAP host restart failed: %s",
			error.toUtf8().constData());
	}
}




QString ClapRemoteHostClient::hostCrashMessage() const
{
	if (!hasHostCrashed())
	{
		return {};
	}
	return QStringLiteral(
		"The CLAP host process crashed and could not be restarted. "
		"The plugin is silent until it is reloaded.");
}

} // namespace lmms
