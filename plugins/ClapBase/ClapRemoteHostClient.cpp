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

#include "ClapPluginHost.h"
#include "Vst3SharedAudio.h"

namespace lmms
{

namespace
{

QString runtimePath()
{
	return QDir(QCoreApplication::applicationDirPath()).filePath(
		QStringLiteral("lmms-clap-host"));
}

} // namespace

std::unique_ptr<PluginHost> makeClapPluginHost()
{
	if (qEnvironmentVariableIsSet("LMMS_CLAP_INPROCESS")
		|| ClapRemoteHostClient::hostExecutable().isEmpty())
	{
		return std::make_unique<ClapPluginHost>();
	}
	return std::make_unique<ClapRemoteHostClient>();
}

ClapRemoteHostClient::ClapRemoteHostClient() :
	QObject(nullptr)
{
	m_watchdog = new QTimer(this);
	m_watchdog->setInterval(2000);
	connect(m_watchdog, &QTimer::timeout, this, [this] { onWatchdog(); });
	m_autoRestart = qEnvironmentVariableIsEmpty("LMMS_CLAP_REMOTE_RESTART")
		|| qEnvironmentVariableIntValue("LMMS_CLAP_REMOTE_RESTART") != 0;
}

ClapRemoteHostClient::~ClapRemoteHostClient()
{
	stop();
}

QString ClapRemoteHostClient::hostExecutable()
{
	const auto override = qEnvironmentVariable("LMMS_CLAP_HOST");
	if (!override.isEmpty() && QFileInfo::exists(override))
	{
		return override;
	}
	const auto candidate = runtimePath();
	if (QFileInfo::exists(candidate)) { return candidate; }
	if (const QByteArray pluginDir = qgetenv("LMMS_PLUGIN_DIR");
		!pluginDir.isEmpty())
	{
		const auto fromEnv = QDir(QString::fromLocal8Bit(pluginDir)).filePath(
			QStringLiteral("lmms-clap-host"));
		if (QFileInfo::exists(fromEnv)) { return fromEnv; }
	}
	const auto plugins = QDir(QCoreApplication::applicationDirPath()).filePath(
		QStringLiteral("plugins/lmms-clap-host"));
	return QFileInfo::exists(plugins) ? plugins : QString();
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

void ClapRemoteHostClient::stop()
{
	// Do not let the audio thread enter process() while the QProcess and the
	// shared segment are being torn down. process() uses try_lock, so this
	// waits only for a block that is already in flight.
	std::lock_guard<std::mutex> lifecycleLock(m_lifecycleMutex);
	m_stopping = true;
	m_running = false;
	m_blockPending = false;
	m_blockDelay.store(0, std::memory_order_relaxed);
	m_started = false;
	m_editorOpen = false;
	m_readBuffer.clear();
	if (m_watchdog != nullptr) { m_watchdog->stop(); }
	if (m_request != nullptr) { sem_post(static_cast<sem_t*>(m_request)); }
	if (m_process != nullptr)
	{
		m_process->terminate();
		if (!m_process->waitForFinished(1000)) { m_process->kill(); }
		delete m_process;
		m_process = nullptr;
	}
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

bool ClapRemoteHostClient::start(const PluginLoadRequest& request,
	QString* error)
{
	stop();
	std::lock_guard<std::mutex> lifecycleLock(m_lifecycleMutex);
	m_stopping = false;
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
	if (!m_shared->create(sizeof(vst3::SharedAudio)))
	{
		if (error) { *error = m_shared->errorString(); }
		return false;
	}
	m_audio = m_shared->data();
	std::memset(m_audio, 0, sizeof(vst3::SharedAudio));

	m_request = sem_open(m_requestName.toUtf8().constData(), O_CREAT, 0600, 0);
	m_done = sem_open(m_doneName.toUtf8().constData(), O_CREAT, 0600, 0);
	if (m_request == SEM_FAILED || m_done == SEM_FAILED)
	{
		if (error) { *error = QStringLiteral("Could not create semaphores."); }
		return false;
	}

	m_process = new QProcess;
	m_process->setProcessChannelMode(QProcess::ForwardedChannels);
	m_process->setProgram(executable);
	m_process->setArguments({m_socketName, m_sharedKey, m_requestName,
		m_doneName, request.path + QLatin1Char('|') + request.classId});
	m_process->start();
	if (!m_process->waitForStarted(5000))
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
	std::lock_guard<std::mutex> lock(m_queueMutex);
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
	std::lock_guard<std::mutex> lock(m_queueMutex);
	m_pendingMidi.push_back(event);
}

void ClapRemoteHostClient::setTempo(double bpm)
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	m_tempo = bpm;
	m_transport.tempo = bpm;
}

void ClapRemoteHostClient::setPlaying(bool playing)
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	m_playing = playing;
	m_transport.playing = playing;
}

void ClapRemoteHostClient::setTransport(const PluginTransportInfo& info)
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	m_transport = info;
	m_tempo = info.tempo;
	m_playing = info.playing;
}

bool ClapRemoteHostClient::process(const PluginProcessBlock& block)
{
	if (block.frames <= 0) { return false; }

	// The GUI may be saving state or tearing the host down. Never wait for
	// it: a skipped block is rendered as silence by the caller.
	std::unique_lock<std::mutex> lifecycleLock(m_lifecycleMutex, std::try_to_lock);
	if (!lifecycleLock.owns_lock() || !m_running || m_audio == nullptr)
	{
		return false;
	}

	auto* audio = static_cast<vst3::SharedAudio*>(m_audio);
	const auto zeroOutputs = [&] {
		const int outputBuses = block.outputBusCount > 0 ? block.outputBusCount : 1;
		for (int bus = 0; bus < outputBuses; ++bus)
		{
			const auto* channels = block.outputBuses != nullptr
				? block.outputBuses[bus].channels : block.outputs;
			const int count = block.outputBuses != nullptr
				? block.outputBuses[bus].channelCount : block.outputChannels;
			if (channels == nullptr) { continue; }
			for (int channel = 0; channel < count; ++channel)
			{
				if (channels[channel] != nullptr)
				{
					std::memset(channels[channel], 0,
						sizeof(float) * static_cast<size_t>(block.frames));
				}
			}
		}
	};
	zeroOutputs();

	bool hadResult = false;
	if (m_blockPending)
	{
		if (!collectBlock())
		{
			return false;
		}
		// The previous block is one engine period late; copy it before
		// overwriting the shared output area with the next request.
		const int copyFrames = std::min(block.frames, m_pendingFrames);
		const int outputBuses = block.outputBusCount > 0 ? block.outputBusCount : 1;
		for (int bus = 0; bus < outputBuses
			&& bus < m_pendingOutputBusCount; ++bus)
		{
			const auto* channels = block.outputBuses != nullptr
				? block.outputBuses[bus].channels : block.outputs;
			const int count = std::min(
				block.outputBuses != nullptr ? block.outputBuses[bus].channelCount
					: block.outputChannels,
				m_pendingOutputChannels[static_cast<size_t>(bus)]);
			if (channels == nullptr) { continue; }
			for (int channel = 0; channel < count; ++channel)
			{
				if (channels[channel] != nullptr)
				{
					std::memcpy(channels[channel],
						audio->outputBusData[bus][channel],
						sizeof(float) * static_cast<size_t>(copyFrames));
				}
			}
		}
		hadResult = true;
	}
	{
		// Keep the queue lock only while copying into the shared segment. The
		// semaphore wait below must not hold it: the GUI may update parameters
		// or send MIDI during that time.
		std::unique_lock<std::mutex> queueLock(m_queueMutex, std::try_to_lock);
		if (!queueLock.owns_lock())
		{
			return hadResult;
		}

		audio->nframes = std::min(block.frames, vst3::maxBlockSize);
		audio->tempo = m_tempo;
		audio->playing = m_playing ? 1 : 0;
		audio->projectTimeQuarters = m_transport.projectTimeQuarters;
		audio->barPositionQuarters = m_transport.barPositionQuarters;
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
			audio->inputBusInfo[bus].channels = std::min(count, vst3::maxBusChannels);
			for (int channel = 0; channel < audio->inputBusInfo[bus].channels; ++channel)
			{
				if (channels != nullptr && channels[channel] != nullptr)
				{
					std::memcpy(audio->inputBusData[bus][channel], channels[channel],
						sizeof(float) * static_cast<size_t>(audio->nframes));
				}
			}
		}
		const int outputBusCount = block.outputBusCount > 0 ? block.outputBusCount : 1;
		audio->outputBusCount = std::min(outputBusCount, vst3::maxBuses);
		for (int bus = 0; bus < audio->outputBusCount; ++bus)
		{
			const int count = block.outputBusCount > 0 && block.outputBuses != nullptr
				? block.outputBuses[bus].channelCount : block.outputChannels;
			audio->outputBusInfo[bus].channels = std::min(count, vst3::maxBusChannels);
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
	// Feedback belongs to the block whose result was collected above. Read it
	// before submitting the next request, while the child is not writing.
	const int feedbackCount = std::min(audio->feedbackCount,
		vst3::maxFeedbackEvents);
	if (feedbackCount > 0)
	{
		std::vector<Feedback> incoming;
		incoming.reserve(static_cast<size_t>(feedbackCount));
		for (int index = 0; index < feedbackCount; ++index)
		{
			const auto& event = audio->feedback[index];
			incoming.push_back({event.id, event.value,
				event.isGesture != 0, event.begin != 0});
		}
		audio->feedbackCount = 0;
		std::lock_guard<std::mutex> lock(m_feedbackMutex);
		m_pendingFeedback.insert(m_pendingFeedback.end(),
			incoming.begin(), incoming.end());
	}
	if (audio->dirtyFlag != 0)
	{
		audio->dirtyFlag = 0;
		std::lock_guard<std::mutex> lock(m_feedbackMutex);
		m_pendingDirty = true;
	}
	if (audio->paramsChanged != 0)
	{
		audio->paramsChanged = 0;
		std::lock_guard<std::mutex> lock(m_feedbackMutex);
		m_pendingParamsRescan = true;
	}

	m_pendingOutputBusCount = audio->outputBusCount;
	for (int bus = 0; bus < m_pendingOutputBusCount; ++bus)
	{
		m_pendingOutputChannels[static_cast<size_t>(bus)] =
			audio->outputBusInfo[bus].channels;
	}
	m_pendingFrames = audio->nframes;
	m_blockDelay.store(audio->nframes, std::memory_order_relaxed);
	m_blockPending = true;
	sem_post(static_cast<sem_t*>(m_request));
	return hadResult;
}




bool ClapRemoteHostClient::collectBlock()
{
	if (!m_blockPending || m_done == nullptr)
	{
		return false;
	}
	int result;
	do
	{
		result = sem_trywait(static_cast<sem_t*>(m_done));
	}
	while (result != 0 && errno == EINTR);
	if (result != 0)
	{
		if (errno != EAGAIN)
		{
			m_running = false;
		}
		return false;
	}
	m_blockPending = false;
	return true;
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
		feedback.swap(m_pendingFeedback);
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
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("open-editor"));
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
	QJsonObject request;
	request.insert(QStringLiteral("type"), QStringLiteral("close-editor"));
	sendMessage(request);
}

PluginStateBlob ClapRemoteHostClient::saveState(QString* error)
{
	PluginStateBlob blob;
	if (m_socket == nullptr) { return blob; }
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
		if (!m_socket->waitForReadyRead(2000)) { return blob; }
		if (!appendSocketData()) { return blob; }
	}
}

bool ClapRemoteHostClient::loadState(const PluginStateBlob& state, QString* error)
{
	m_cachedStatePrimary = state.primary;
	m_cachedStateSecondary = state.secondary;
	if (m_socket == nullptr) { return false; }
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
			return message.value(QStringLiteral("ok")).toBool();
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
	const auto values = m_values;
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
		qWarning("CLAP host restarted");
	}
	else
	{
		m_started = true;
		qWarning("CLAP host restart failed: %s",
			error.toUtf8().constData());
	}
}

} // namespace lmms
