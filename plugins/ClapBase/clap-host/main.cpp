/*
 * main.cpp - out-of-process CLAP host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdio>

#include <QCoreApplication>
#include <QMetaObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSharedMemory>
#include <QTextStream>

#include <semaphore.h>

#include <X11/Xlib.h>

#include "ClapPluginHost.h"
#include "X11EditorWindow.h"
#include "Vst3SharedAudio.h"

namespace
{

sem_t* g_request = SEM_FAILED;
sem_t* g_done = SEM_FAILED;
std::atomic<bool> g_stop{false};
std::unique_ptr<lmms::X11EditorWindow> g_editor;

void stopHandler(int)
{
	g_stop = true;
	if (g_request != SEM_FAILED) { sem_post(g_request); }
}

void sendMessage(QLocalSocket& socket, const QJsonObject& message)
{
	socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
	socket.flush();
}

bool readMessage(QLocalSocket& socket, QJsonObject& message, QByteArray& buffer)
{
	while (true)
	{
		const int newline = buffer.indexOf('\n');
		if (newline >= 0)
		{
			const auto document = QJsonDocument::fromJson(buffer.left(newline));
			buffer.remove(0, newline + 1);
			if (!document.isObject()) { continue; }
			message = document.object();
			return true;
		}
		if (!socket.waitForReadyRead(10000)) { return false; }
		buffer += socket.readAll();
	}
}

int ignoreXError(Display*, XErrorEvent*) { return 0; }

void handleMessages(QLocalSocket& socket, lmms::ClapPluginHost* host)
{
	static QByteArray pending;
	if (socket.bytesAvailable() == 0) { socket.waitForReadyRead(0); }
	pending += socket.readAll();
	while (true)
	{
		const int newline = pending.indexOf('\n');
		if (newline < 0) { break; }
		const auto line = pending.left(newline);
		pending.remove(0, newline + 1);
		{
			const auto document = QJsonDocument::fromJson(line);
			if (!document.isObject()) { continue; }
			const auto message = document.object();
			const auto type = message.value(QStringLiteral("type")).toString();
			if (type == QLatin1String("get-state"))
			{
				QString error;
				const auto state = host->saveState(&error);
				QJsonObject reply;
				reply.insert(QStringLiteral("type"), QStringLiteral("state"));
				reply.insert(QStringLiteral("primary"),
					QString::fromLatin1(state.primary.toBase64()));
				reply.insert(QStringLiteral("secondary"),
					QString::fromLatin1(state.secondary.toBase64()));
				reply.insert(QStringLiteral("error"), error);
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("parameters"))
			{
				QJsonArray parameters;
				for (const auto& parameter : host->parameters())
				{
					QJsonObject object;
					object.insert(QStringLiteral("id"),
						static_cast<double>(parameter.id));
					object.insert(QStringLiteral("name"), parameter.name);
					object.insert(QStringLiteral("unit"), parameter.unit);
					object.insert(QStringLiteral("min"), parameter.min);
					object.insert(QStringLiteral("max"), parameter.max);
					object.insert(QStringLiteral("default"),
						parameter.defaultValue);
					object.insert(QStringLiteral("steps"), parameter.stepCount);
					object.insert(QStringLiteral("value"),
						host->parameterValue(parameter.id));
					parameters.append(object);
				}
				QJsonObject reply;
				reply.insert(QStringLiteral("type"), QStringLiteral("parameters"));
				reply.insert(QStringLiteral("parameters"), parameters);
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("parameter-displays"))
			{
				QJsonArray values;
				for (const auto& parameter : host->parameters())
				{
					const double value = host->parameterValue(parameter.id);
					QJsonObject object;
					object.insert(QStringLiteral("id"),
						static_cast<double>(parameter.id));
					object.insert(QStringLiteral("value"), value);
					object.insert(QStringLiteral("text"),
						host->parameterDisplayValue(parameter.id, value));
					values.append(object);
				}
				QJsonObject reply;
				reply.insert(QStringLiteral("type"),
					QStringLiteral("parameter-displays"));
				reply.insert(QStringLiteral("values"), values);
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("parameter-string"))
			{
				const auto id = static_cast<uint32_t>(
					message.value(QStringLiteral("id")).toDouble());
				const double value =
					message.value(QStringLiteral("value")).toDouble();
				QJsonObject reply;
				reply.insert(QStringLiteral("type"),
					QStringLiteral("parameter-string"));
				reply.insert(QStringLiteral("id"), static_cast<double>(id));
				reply.insert(QStringLiteral("value"),
					host->parameterDisplayValue(id, value));
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("open-editor"))
			{
				QString error;
				bool ok = false;
				if (!host->hasEditor())
				{
					error = QStringLiteral("The CLAP plugin has no GUI.");
				}
				else if (host->editorUsesFloatingWindow())
				{
					// The plugin owns its own floating X11 window; do not
					// create an empty container around it.
					ok = host->openEditor(0, &error);
				}
				else
				{
					if (!g_editor) { g_editor = std::make_unique<lmms::X11EditorWindow>(); }
					if (g_editor->open({"CLAP editor", 80, 80, 800, 600,
						0, false, true}))
					{
						XSetErrorHandler(ignoreXError);
						g_editor->closeRequested = [host] {
							host->closeEditor();
							if (g_editor) { g_editor->close(); }
						};
						g_editor->resized = [host](int width, int height) {
							if (host->canResizeEditor())
							{
								host->resizeEditor(width, height);
							}
						};
						host->setEditorResizeCallback([](int width, int height) {
							if (!g_editor) { return false; }
							g_editor->resize(width, height);
							return true;
						});
						host->setEditorShowCallback([] {
							if (!g_editor) { return false; }
							g_editor->show();
							return true;
						});
						host->setEditorHideCallback([] {
							if (!g_editor) { return false; }
							g_editor->hide();
							return true;
						});
						host->setEditorClosedCallback([](bool) {
							if (!g_editor) { return; }
							auto* editor = g_editor.get();
							QMetaObject::invokeMethod(editor,
								[editor] { editor->close(); },
								Qt::QueuedConnection);
						});
						ok = host->openEditor(g_editor->window(), &error);
						if (ok)
						{
							int width = 0;
							int height = 0;
							if (host->editorSize(width, height))
							{
								g_editor->resize(width, height);
								if (!host->canResizeEditor())
								{
									g_editor->setFixedSize(width, height);
								}
							}
							g_editor->show();
						}
						else { g_editor->close(); }
					}
					else { error = QStringLiteral("Could not create the X11 window."); }
				}
				QJsonObject reply;
				reply.insert(QStringLiteral("type"), QStringLiteral("editor"));
				reply.insert(QStringLiteral("ok"), ok);
				reply.insert(QStringLiteral("error"), error);
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("close-editor"))
			{
				host->closeEditor();
				if (g_editor) { g_editor->close(); }
			}
			else if (type == QLatin1String("set-state"))
			{
				lmms::PluginStateBlob state;
				state.primary = QByteArray::fromBase64(
					message.value(QStringLiteral("primary")).toString().toLatin1());
				state.secondary = QByteArray::fromBase64(
					message.value(QStringLiteral("secondary")).toString().toLatin1());
				QString error;
				const bool ok = host->loadState(state, &error);
				QJsonObject reply;
				reply.insert(QStringLiteral("type"), QStringLiteral("state-loaded"));
				reply.insert(QStringLiteral("ok"), ok);
				reply.insert(QStringLiteral("error"), error);
				sendMessage(socket, reply);
			}
		}
	}
}

} // namespace

int main(int argc, char** argv)
{
	QCoreApplication application(argc, argv);
	const auto arguments = application.arguments();
	if (arguments.size() < 6)
	{
		QTextStream(stderr) << "Usage: lmms-clap-host <socket> <shm> <request> "
			"<done> <plugin|interface>\n";
		return 1;
	}
	QLocalSocket socket;
	socket.connectToServer(arguments.at(1));
	if (!socket.waitForConnected(5000)) { return 2; }

	g_request = sem_open(arguments.at(3).toUtf8().constData(), 0);
	g_done = sem_open(arguments.at(4).toUtf8().constData(), 0);
	if (g_request == SEM_FAILED || g_done == SEM_FAILED) { return 3; }

	QSharedMemory shared(arguments.at(2));
	if (!shared.attach()) { return 4; }
	auto* const audio = static_cast<lmms::vst3::SharedAudio*>(shared.data());
	auto* const host = new lmms::ClapPluginHost;
	host->setParameterChangeCallback([audio](uint32_t id, double value) {
		if (audio->feedbackCount >= lmms::vst3::maxFeedbackEvents) { return; }
		auto& event = audio->feedback[audio->feedbackCount++];
		event = {};
		event.id = id;
		event.value = value;
	});
	host->setParameterGestureCallback([audio](uint32_t id, bool begin) {
		if (audio->feedbackCount >= lmms::vst3::maxFeedbackEvents) { return; }
		auto& event = audio->feedback[audio->feedbackCount++];
		event = {};
		event.id = id;
		event.isGesture = 1;
		event.begin = begin ? 1 : 0;
	});
	host->setDirtyCallback([audio] { audio->dirtyFlag = 1; });
	host->setParamsRescanCallback([audio] { audio->paramsChanged = 1; });

	QByteArray readBuffer;
	QJsonObject load;
	if (!readMessage(socket, load, readBuffer)) { return 5; }
	lmms::PluginLoadRequest request;
	request.path = load.value(QStringLiteral("path")).toString();
	request.classId = load.value(QStringLiteral("classId")).toString();
	request.sampleRate = load.value(QStringLiteral("sampleRate")).toDouble(44100.0);
	request.maxBlockSize = load.value(QStringLiteral("maxBlockSize")).toInt(512);
	QString error;
	const bool loaded = host->load(request, &error);

	QJsonObject ready;
	ready.insert(QStringLiteral("type"), QStringLiteral("ready"));
	ready.insert(QStringLiteral("ok"), loaded);
	ready.insert(QStringLiteral("error"), error);
	QJsonArray parameters;
	for (const auto& parameter : host->parameters())
	{
		QJsonObject object;
		object.insert(QStringLiteral("id"), static_cast<double>(parameter.id));
		object.insert(QStringLiteral("name"), parameter.name);
		object.insert(QStringLiteral("unit"), parameter.unit);
		object.insert(QStringLiteral("min"), parameter.min);
		object.insert(QStringLiteral("max"), parameter.max);
		object.insert(QStringLiteral("default"), parameter.defaultValue);
		object.insert(QStringLiteral("steps"), parameter.stepCount);
		object.insert(QStringLiteral("value"), host->parameterValue(parameter.id));
		parameters.append(object);
	}
	ready.insert(QStringLiteral("parameters"), parameters);
	ready.insert(QStringLiteral("latency"), host->latencySamples());
	sendMessage(socket, ready);

	signal(SIGTERM, stopHandler);
	signal(SIGINT, stopHandler);

	while (!g_stop)
	{
		handleMessages(socket, host);
		QCoreApplication::processEvents();
		host->onMainThread();
		int waitMs = 50;
		const int timerDelay = host->nextTimerDelayMs();
		if (timerDelay >= 0) { waitMs = std::min(waitMs, std::max(1, timerDelay)); }
		// POSIX descriptors registered by the plugin (e.g. its X11 connection)
		// have to be polled often enough for the GUI to stay responsive.
		if (host->hasRegisteredPosixFds()) { waitMs = std::min(waitMs, 10); }
		timespec waitTime = {};
		clock_gettime(CLOCK_REALTIME, &waitTime);
		waitTime.tv_nsec += static_cast<long>(waitMs) * 1000000L;
		while (waitTime.tv_nsec >= 1000000000)
		{
			waitTime.tv_sec += 1;
			waitTime.tv_nsec -= 1000000000;
		}
		if (sem_timedwait(g_request, &waitTime) != 0)
		{
			if (errno == EINTR || errno == ETIMEDOUT) { continue; }
			break;
		}
		if (g_stop) { break; }

		lmms::PluginTransportInfo transport;
		transport.tempo = audio->tempo > 0.0 ? audio->tempo : 120.0;
		transport.playing = audio->playing != 0;
		transport.projectTimeQuarters = audio->projectTimeQuarters;
		transport.barPositionQuarters = audio->barPositionQuarters;
		transport.timeSigNumerator = audio->timeSigNumerator;
		transport.timeSigDenominator = audio->timeSigDenominator;
		transport.cycleActive = audio->cycleActive != 0;
		transport.cycleStartQuarters = audio->cycleStartQuarters;
		transport.cycleEndQuarters = audio->cycleEndQuarters;
		transport.offline = audio->offline != 0;
		host->setTransport(transport);

		for (int i = 0; i < std::min(audio->parameterCount,
				lmms::vst3::maxParameterEvents); ++i)
		{
			host->setParameter(audio->parameters[i].id,
				audio->parameters[i].value, audio->parameters[i].sampleOffset);
		}
		for (int i = 0; i < std::min(audio->midiCount,
				lmms::vst3::maxMidiEvents); ++i)
		{
			const auto& source = audio->midi[i];
			lmms::PluginMidiEvent event;
			event.type = static_cast<lmms::PluginMidiEvent::Type>(
				std::clamp(source.type, 0, 7));
			event.sampleOffset = source.sampleOffset;
			event.channel = source.channel;
			event.data1 = source.data1;
			event.data2 = source.data2;
			event.value = source.value;
			host->sendMidi(event);
		}

		std::vector<float*> inputs;
		std::vector<float*> outputs;
		std::vector<lmms::PluginBusBlock> inputBuses;
		std::vector<lmms::PluginBusBlock> outputBuses;
		// The per-bus blocks point into these vectors. Reserve up front so a
		// later push cannot reallocate and leave earlier blocks dangling.
		inputs.reserve(static_cast<std::size_t>(audio->inputBusCount) * 2);
		outputs.reserve(static_cast<std::size_t>(audio->outputBusCount) * 2);
		for (int bus = 0; bus < audio->inputBusCount; ++bus)
		{
			inputs.push_back(audio->inputBusData[bus][0]);
			inputs.push_back(audio->inputBusData[bus][1]);
			inputBuses.push_back({&inputs[inputs.size() - 2],
				audio->inputBusInfo[bus].channels});
		}
		for (int bus = 0; bus < audio->outputBusCount; ++bus)
		{
			outputs.push_back(audio->outputBusData[bus][0]);
			outputs.push_back(audio->outputBusData[bus][1]);
			outputBuses.push_back({&outputs[outputs.size() - 2],
				audio->outputBusInfo[bus].channels});
		}
		lmms::PluginProcessBlock block;
		block.frames = audio->nframes;
		block.outputs = outputs.data();
		block.outputChannels = 2;
		if (!inputBuses.empty())
		{
			block.inputBuses = inputBuses.data();
			block.inputBusCount = static_cast<int>(inputBuses.size());
		}
		if (!outputBuses.empty())
		{
			block.outputBuses = outputBuses.data();
			block.outputBusCount = static_cast<int>(outputBuses.size());
		}
		host->process(block);
		host->onMainThread();
		sem_post(g_done);
	}

	host->closeEditor();
	if (g_editor) { g_editor->close(); g_editor.reset(); }
	host->unload();
	delete host;
	sem_close(g_request);
	sem_close(g_done);
	return 0;
}
