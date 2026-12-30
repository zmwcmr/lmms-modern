/*
 * main.cpp - out-of-process VST3 DSP host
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

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSharedMemory>
#include <QTextStream>

#include <fcntl.h>
#include <poll.h>
#include <semaphore.h>
#include <unistd.h>

#include "Vst3Host.h"
#include "../../../include/PluginTransportInfo.h"
#include "Vst3SharedAudio.h"

namespace
{

sem_t* g_request = SEM_FAILED;
sem_t* g_done = SEM_FAILED;
std::atomic<bool> g_stop{false};

void stopHandler(int)
{
	g_stop = true;
	if (g_request != SEM_FAILED)
	{
		sem_post(g_request);
	}
}

void watchClientDisconnect(const QLocalSocket& socket)
{
	// The launching thread can exit when a new track finishes loading.
	// The control connection stays open for the lifetime of the client.
	const int fd = fcntl(static_cast<int>(socket.socketDescriptor()), F_DUPFD_CLOEXEC, 0);
	if (fd < 0)
	{
		return;
	}
	std::thread([fd] {
		pollfd client{fd, POLLRDHUP, 0};
		int result;
		do
		{
			result = poll(&client, 1, -1);
		}
		while (result < 0 && errno == EINTR);
		close(fd);
		if (result > 0 && (client.revents & (POLLRDHUP | POLLHUP | POLLERR)))
		{
			// Exit even if the plugin is blocking the main thread.
			std::_Exit(EXIT_SUCCESS);
		}
	}).detach();
}

void sendMessage(QLocalSocket& socket, const QJsonObject& message)
{
	if (socket.state() != QLocalSocket::ConnectedState)
	{
		return;
	}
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
			if (document.isObject())
			{
				message = document.object();
				return true;
			}
			continue;
		}
		if (!socket.waitForReadyRead(10000))
		{
			return false;
		}
		buffer += socket.readAll();
	}
}

} // namespace

int main(int argc, char* argv[])
{
#ifndef LMMS_BUILD_WIN32
	// LMMS owns SIGINT: a terminal Ctrl-C must not kill this helper before
	// the parent can shut it down cleanly (that stalled the GUI shutdown).
	std::signal(SIGINT, SIG_IGN);
#endif
	QApplication application(argc, argv);
	const auto arguments = application.arguments();
	if (arguments.size() < 9)
	{
		QTextStream(stderr)
			<< "Usage: lmms-vst3-host <socket> <shm-key> <request-sem> "
			   "<done-sem> <bundle> <class-id> <sample-rate> <block-size>\n";
		return 2;
	}

	const auto socketName = arguments.at(1);
	const auto sharedKey = arguments.at(2);
	const auto requestName = arguments.at(3);
	const auto doneName = arguments.at(4);
	const auto bundlePath = arguments.at(5);
	const auto classId = arguments.at(6);
	const double sampleRate = arguments.at(7).toDouble();
	const int blockSize = arguments.at(8).toInt();

	g_request = sem_open(requestName.toUtf8().constData(), 0);
	g_done = sem_open(doneName.toUtf8().constData(), 0);
	if (g_request == SEM_FAILED || g_done == SEM_FAILED)
	{
		QTextStream(stderr) << "Unable to open the host semaphores\n";
		return 1;
	}

	QSharedMemory shared(sharedKey);
	if (!shared.attach())
	{
		QTextStream(stderr) << "Unable to attach the shared audio segment\n";
		return 1;
	}
	if (shared.size() < static_cast<int>(sizeof(lmms::vst3::SharedAudio)))
	{
		QTextStream(stderr) << "Shared audio segment is too small\n";
		return 1;
	}
	auto* const audio = static_cast<lmms::vst3::SharedAudio*>(shared.data());
	if (!audio->valid(shared.size()))
	{
		QTextStream(stderr) << "Shared audio segment has an incompatible layout\n";
		return 1;
	}

	QLocalSocket socket;
	socket.connectToServer(socketName);
	if (!socket.waitForConnected(5000))
	{
		QTextStream(stderr) << "Unable to connect to the DSP client\n";
		return 1;
	}
	watchClientDisconnect(socket);

	QByteArray readBuffer;
	QJsonObject stateMessage;
	if (!readMessage(socket, stateMessage, readBuffer)
		|| stateMessage.value(QStringLiteral("type")).toString()
			!= QLatin1String("state"))
	{
		QTextStream(stderr) << "No initial plugin state received\n";
		return 1;
	}

	lmms::Vst3Host host;
	host.setRestartComponentCallback([&host, &socket, audio](int32_t flags) {
		// Vst3Host dispatches restarts on its owner thread after reactivation.
		QJsonObject message;
		message.insert(QStringLiteral("type"), QStringLiteral("host-restart"));
		message.insert(QStringLiteral("flags"), flags);
		audio->latency.store(host.latencySamples(), std::memory_order_relaxed);
		message.insert(QStringLiteral("latency"), host.latencySamples());
		sendMessage(socket, message);
	});
	QString error;
	if (!host.load(bundlePath, classId, sampleRate, blockSize, &error))
	{
		QJsonObject message;
		message.insert(QStringLiteral("type"), QStringLiteral("error"));
		message.insert(QStringLiteral("message"), error);
		sendMessage(socket, message);
		return 1;
	}

	const auto component = QByteArray::fromBase64(
		stateMessage.value(QStringLiteral("component")).toString().toLatin1());
	const auto controller = QByteArray::fromBase64(
		stateMessage.value(QStringLiteral("controller")).toString().toLatin1());
	if (!component.isEmpty() || !controller.isEmpty())
	{
		host.setState(component, controller);
	}

	const auto writeBusInfo = [](lmms::vst3::SharedBusInfo& target,
		const lmms::Vst3HostBase::BusInfo& source, bool isInput) {
		target.channels = std::clamp(source.channels, 0,
			lmms::vst3::maxBusChannels);
		target.isMain = source.isMain ? 1 : 0;
		target.isSidechain = QString(source.name).contains(
			QStringLiteral("side"), Qt::CaseInsensitive) ? 1 : 0;
		const auto name = source.name.toUtf8();
		std::snprintf(target.name, sizeof(target.name), "%s", name.constData());
	};
	audio->inputBusCount = std::min(static_cast<int>(host.inputBuses().size()),
		lmms::vst3::maxBuses);
	audio->outputBusCount = std::min(static_cast<int>(host.outputBuses().size()),
		lmms::vst3::maxBuses);
	for (int i = 0; i < audio->inputBusCount; ++i)
	{
		writeBusInfo(audio->inputBusInfo[i],
			host.inputBuses()[static_cast<size_t>(i)], true);
	}
	for (int i = 0; i < audio->outputBusCount; ++i)
	{
		writeBusInfo(audio->outputBusInfo[i],
			host.outputBuses()[static_cast<size_t>(i)], false);
	}

	QJsonArray parameters;
	for (const auto& parameter : host.parameters())
	{
		QJsonObject object;
		object.insert(QStringLiteral("id"), static_cast<double>(parameter.id));
		object.insert(QStringLiteral("name"), parameter.name);
		object.insert(QStringLiteral("unit"), parameter.unit);
		object.insert(QStringLiteral("unitId"), parameter.unitId);
		object.insert(QStringLiteral("stepCount"), parameter.stepCount);
		object.insert(QStringLiteral("flags"), parameter.flags);
		object.insert(QStringLiteral("default"), parameter.defaultNormalised);
		object.insert(QStringLiteral("value"), host.parameterNormalised(parameter.id));
		parameters.append(object);
	}
	QJsonArray programs;
	for (int index = 0; index < host.programCount(); ++index)
	{
		programs.append(host.programName(index));
	}
	QJsonArray units;
	for (const auto& unit : host.units())
	{
		QJsonObject object;
		object.insert(QStringLiteral("id"), unit.id);
		object.insert(QStringLiteral("parentId"), unit.parentId);
		object.insert(QStringLiteral("name"), unit.name);
		units.append(object);
	}
	QJsonObject readyMessage;
	readyMessage.insert(QStringLiteral("type"), QStringLiteral("ready"));
	readyMessage.insert(QStringLiteral("name"), host.name());
	readyMessage.insert(QStringLiteral("vendor"), host.vendor());
	readyMessage.insert(QStringLiteral("version"), host.version());
	readyMessage.insert(QStringLiteral("isInstrument"), host.isInstrument());
	readyMessage.insert(QStringLiteral("hasEditor"), host.hasEditor());
	readyMessage.insert(QStringLiteral("resizable"), host.canResizeEditor());
	readyMessage.insert(QStringLiteral("contentScale"),
		host.editorUsesContentScale());
	readyMessage.insert(QStringLiteral("latency"), host.latencySamples());
	readyMessage.insert(QStringLiteral("parameters"), parameters);
	readyMessage.insert(QStringLiteral("programs"), programs);
	readyMessage.insert(QStringLiteral("currentProgram"), host.currentProgram());
	readyMessage.insert(QStringLiteral("units"), units);
	readyMessage.insert(QStringLiteral("currentUnit"), host.currentUnit());
	sendMessage(socket, readyMessage);

	// The editor view lives in this same process and instance, so the plugin's
	// own UI (including on-screen keyboards) drives the processor that renders
	// audio. State changes made there need no extra synchronization.
	host.setEditorResizeCallback([&socket](int width, int height) {
		QJsonObject message;
		message.insert(QStringLiteral("type"), QStringLiteral("editor-resize"));
		message.insert(QStringLiteral("width"), width);
		message.insert(QStringLiteral("height"), height);
		sendMessage(socket, message);
	});
	host.setParameterChangeCallback([&host, &socket](uint32_t id, double value) {
		QJsonObject message;
		message.insert(QStringLiteral("type"), QStringLiteral("parameter"));
		message.insert(QStringLiteral("id"), static_cast<double>(id));
		message.insert(QStringLiteral("value"), value);
		message.insert(QStringLiteral("program"), host.currentProgram());
		sendMessage(socket, message);
	});
	host.setParameterGestureCallback([&socket](uint32_t id, bool begin) {
		QJsonObject message;
		message.insert(QStringLiteral("type"), QStringLiteral("gesture"));
		message.insert(QStringLiteral("id"), static_cast<double>(id));
		message.insert(QStringLiteral("begin"), begin);
		sendMessage(socket, message);
	});

	signal(SIGTERM, stopHandler);
	signal(SIGINT, stopHandler);

	std::thread audioThread([&host, audio] {
		std::array<std::array<float*, lmms::vst3::maxBusChannels>,
			lmms::vst3::maxBuses> inputPointers{};
		std::array<std::array<float*, lmms::vst3::maxBusChannels>,
			lmms::vst3::maxBuses> outputPointers{};
		std::vector<lmms::Vst3HostBase::ProcessInputBus> inputs;
		std::vector<lmms::Vst3HostBase::ProcessOutputBus> outputs;
		inputs.reserve(audio->inputBusCount);
		outputs.reserve(audio->outputBusCount);
		int nextSlot = 0;
		while (!g_stop)
		{
			if (sem_wait(g_request) != 0)
			{
				break;
			}
			if (g_stop || audio->stop.load(std::memory_order_relaxed))
			{
				break;
			}
			auto& block = audio->block(nextSlot);
			nextSlot = (nextSlot + 1) % audio->slotCount;
			for (int bus = 0; bus < lmms::vst3::maxBuses; ++bus)
			{
				for (int channel = 0; channel < lmms::vst3::maxBusChannels;
					++channel)
				{
					inputPointers[bus][channel] = block.inputBusData[bus][channel];
					outputPointers[bus][channel] = block.outputBusData[bus][channel];
				}
			}
			int frames = block.nframes;
			frames = std::clamp(frames, 1, lmms::vst3::maxBlockSize);
			lmms::PluginTransportInfo transport;
			transport.tempo = block.tempo > 0.0 ? block.tempo : 120.0;
			transport.playing = block.playing != 0;
			transport.projectTimeQuarters = block.projectTimeQuarters;
			transport.barPositionQuarters = block.barPositionQuarters;
			transport.projectTimeSamples = block.projectTimeSamples;
			transport.continuousTimeSamples = block.continuousTimeSamples;
			transport.timeSigNumerator = block.timeSigNumerator;
			transport.timeSigDenominator = block.timeSigDenominator;
			transport.cycleActive = block.cycleActive != 0;
			transport.cycleStartQuarters = block.cycleStartQuarters;
			transport.cycleEndQuarters = block.cycleEndQuarters;
			transport.offline = block.offline != 0;
			host.setTransport(transport);
			for (int i = 0; i < std::min(block.parameterCount,
					lmms::vst3::maxParameterEvents); ++i)
			{
				const auto& parameter = block.parameters[i];
				host.queueParameter(parameter.id, parameter.value,
					parameter.sampleOffset);
			}
			for (int i = 0; i < std::min(block.midiCount,
					lmms::vst3::maxMidiEvents); ++i)
			{
				const auto& source = block.midi[i];
				lmms::Vst3Host::MidiEvent event;
				event.type = static_cast<lmms::Vst3Host::MidiType>(
					std::clamp(source.type, 0, 7));
				event.sampleOffset = source.sampleOffset;
				event.channel = source.channel;
				event.data1 = source.data1;
				event.data2 = source.data2;
				event.value = source.value;
				if (source.sysexSize > 0)
				{
					event.sysex = QByteArray(
						reinterpret_cast<const char*>(source.sysex),
						std::min<int32_t>(source.sysexSize,
							static_cast<int32_t>(sizeof(source.sysex))));
				}
				host.queueMidi(event);
			}
			inputs.clear();
			outputs.clear();
			for (int bus = 0; bus < audio->inputBusCount; ++bus)
			{
				inputs.push_back({ inputPointers[bus].data(),
					audio->inputBusInfo[bus].channels });
			}
			for (int bus = 0; bus < audio->outputBusCount; ++bus)
			{
				outputs.push_back({ outputPointers[bus].data(),
					audio->outputBusInfo[bus].channels });
			}
			host.processBuses(inputs, outputs, frames);
			sem_post(g_done);
		}
	});

	QObject::connect(&socket, &QLocalSocket::readyRead, [&] {
		readBuffer += socket.readAll();
		while (true)
		{
			const int newline = readBuffer.indexOf('\n');
			if (newline < 0)
			{
				break;
			}
			const auto document = QJsonDocument::fromJson(readBuffer.left(newline));
			readBuffer.remove(0, newline + 1);
			if (!document.isObject())
			{
				continue;
			}
			const auto message = document.object();
			const auto type = message.value(QStringLiteral("type")).toString();
			if (type == QLatin1String("close"))
			{
				g_stop = true;
				audio->stop.store(true, std::memory_order_relaxed);
				sem_post(g_request);
				application.quit();
			}
			else if (type == QLatin1String("parameter"))
			{
				host.setParameterNormalised(
					static_cast<uint32_t>(message.value(QStringLiteral("id")).toDouble()),
					message.value(QStringLiteral("value")).toDouble());
			}
			else if (type == QLatin1String("parameter-displays"))
			{
				QJsonArray values;
				for (const auto& parameter : host.parameters())
				{
					const double value = host.parameterNormalised(parameter.id);
					QJsonObject entry;
					entry.insert(QStringLiteral("id"),
						static_cast<double>(parameter.id));
					entry.insert(QStringLiteral("value"), value);
					entry.insert(QStringLiteral("text"),
						host.parameterDisplayValue(parameter.id, value));
					values.append(entry);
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
				QJsonObject reply;
				reply.insert(QStringLiteral("type"),
					QStringLiteral("parameter-string"));
				reply.insert(QStringLiteral("id"),
					static_cast<double>(id));
				reply.insert(QStringLiteral("text"),
					host.parameterDisplayValue(id,
						message.value(QStringLiteral("value")).toDouble()));
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("parameter-strings"))
			{
				QJsonArray items;
				const auto requested =
					message.value(QStringLiteral("items")).toArray();
				const int count = std::min<int>(
					static_cast<int>(requested.size()), 100000);
				for (int index = 0; index < count; ++index)
				{
					const auto item = requested[index].toObject();
					const auto id = static_cast<uint32_t>(
						item.value(QStringLiteral("id")).toDouble());
					QJsonObject replyItem;
					replyItem.insert(QStringLiteral("id"),
						static_cast<double>(id));
					replyItem.insert(QStringLiteral("text"),
						host.parameterDisplayValue(id,
							item.value(QStringLiteral("value")).toDouble()));
					items.append(replyItem);
				}
				QJsonObject reply;
				reply.insert(QStringLiteral("type"),
					QStringLiteral("parameter-strings"));
				reply.insert(QStringLiteral("requestId"), message.value(QStringLiteral("requestId")));
				reply.insert(QStringLiteral("items"), items);
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("get-state"))
			{
				QJsonArray values;
				for (const auto& parameter : host.parameters())
				{
					QJsonObject value;
					value.insert(QStringLiteral("id"), static_cast<double>(parameter.id));
					value.insert(QStringLiteral("value"),
						host.parameterNormalised(parameter.id));
					values.append(value);
				}
				QJsonObject message;
				message.insert(QStringLiteral("type"), QStringLiteral("state"));
				message.insert(QStringLiteral("component"),
					QString::fromLatin1(host.componentState().toBase64()));
				message.insert(QStringLiteral("controller"),
					QString::fromLatin1(host.controllerState().toBase64()));
				message.insert(QStringLiteral("values"), values);
				sendMessage(socket, message);
			}
			else if (type == QLatin1String("program"))
			{
				host.setProgram(message.value(QStringLiteral("index")).toInt());
			}
			else if (type == QLatin1String("get-programs"))
			{
				QJsonArray programs;
				for (int index = 0; index < host.programCount(); ++index)
				{
					programs.append(host.programName(index));
				}
				QJsonObject reply;
				reply.insert(QStringLiteral("type"), QStringLiteral("programs"));
				reply.insert(QStringLiteral("programs"), programs);
				reply.insert(QStringLiteral("currentProgram"),
					host.currentProgram());
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("unit"))
			{
				host.selectUnit(message.value(QStringLiteral("unit")).toInt());
			}
			else if (type == QLatin1String("state"))
			{
				const auto comp = QByteArray::fromBase64(
					message.value(QStringLiteral("component")).toString().toLatin1());
				const auto ctrl = QByteArray::fromBase64(
					message.value(QStringLiteral("controller")).toString().toLatin1());
				host.setState(comp, ctrl);
			}
			else if (type == QLatin1String("reconfigure"))
			{
				QString reconfigureError;
				const bool ok = host.reconfigure(
					message.value(QStringLiteral("sampleRate")).toDouble(),
					message.value(QStringLiteral("maxBlockSize")).toInt(),
					&reconfigureError);
				QJsonObject reply;
				reply.insert(QStringLiteral("type"),
					QStringLiteral("reconfigured"));
				reply.insert(QStringLiteral("ok"), ok);
				reply.insert(QStringLiteral("error"), reconfigureError);
				audio->latency.store(host.latencySamples(), std::memory_order_relaxed);
				reply.insert(QStringLiteral("latency"), host.latencySamples());
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("open-editor"))
			{
				const auto window = static_cast<quintptr>(
					message.value(QStringLiteral("window")).toDouble());
				QString editorError;
				const bool ok = host.openEditor(
					reinterpret_cast<void*>(window), &editorError);
				int width = 0;
				int height = 0;
				if (ok)
				{
					host.editorSize(width, height);
				}
				QJsonObject reply;
				reply.insert(QStringLiteral("type"), QStringLiteral("editor"));
				reply.insert(QStringLiteral("ok"), ok);
				reply.insert(QStringLiteral("width"), width);
				reply.insert(QStringLiteral("height"), height);
				reply.insert(QStringLiteral("error"), editorError);
				reply.insert(QStringLiteral("resizable"), host.canResizeEditor());
				reply.insert(QStringLiteral("contentScale"),
					host.editorUsesContentScale());
				sendMessage(socket, reply);
			}
			else if (type == QLatin1String("close-editor"))
			{
				host.closeEditor();
				QJsonObject closed;
				closed.insert(QStringLiteral("type"), QStringLiteral("editor-closed"));
				sendMessage(socket, closed);
			}
			else if (type == QLatin1String("resize-editor"))
			{
				host.resizeEditor(
					message.value(QStringLiteral("width")).toInt(),
					message.value(QStringLiteral("height")).toInt());
			}
			else if (type == QLatin1String("focus-editor"))
			{
				host.focusEditor(message.value(QStringLiteral("focus")).toBool());
			}
			else if (type == QLatin1String("editor-scale"))
			{
				host.setEditorContentScale(
					message.value(QStringLiteral("scale")).toDouble());
			}
		}
	});
	QObject::connect(&socket, &QLocalSocket::disconnected, &application, [&] {
		g_stop = true;
		audio->stop.store(true, std::memory_order_relaxed);
		sem_post(g_request);
		application.quit();
	});

	const int result = application.exec();
	g_stop = true;
	audio->stop.store(true, std::memory_order_relaxed);
	sem_post(g_request);
	if (audioThread.joinable())
	{
		audioThread.join();
	}
	sem_close(g_request);
	sem_close(g_done);
	return result;
}
