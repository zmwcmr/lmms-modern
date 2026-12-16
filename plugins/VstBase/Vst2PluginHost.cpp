/*
 * Vst2PluginHost.cpp - PluginHost adapter for VST2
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

#include "Vst2PluginHost.h"

#include <algorithm>
#include <exception>

#include <QDomDocument>
#include <QDomElement>

#include "DataFile.h"
#include "AudioEngine.h"
#include "Engine.h"
#include "LocaleHelper.h"
#include "ParameterCurve.h"
#include "MidiEvent.h"
#include "VstPlugin.h"

namespace lmms
{

namespace
{

void setError(QString* error, const QString& message)
{
	if (error)
	{
		*error = message;
	}
}

double dumpValue(const QMap<QString, QString>& dump, int index)
{
	const QString entry = dump.value(QStringLiteral("param")
		+ QString::number(index));
	if (entry.isEmpty())
	{
		return 0.0;
	}
	return LocaleHelper::toFloat(entry.section(':', 2, -1));
}

} // namespace




Vst2PluginHost::Vst2PluginHost() = default;
Vst2PluginHost::~Vst2PluginHost()
{
	unload();
}




PluginFormat Vst2PluginHost::format() const
{
	return PluginFormat::Vst2;
}




PluginHostCapabilities Vst2PluginHost::capabilities() const
{
	PluginHostCapabilities capabilities;
	// The Vestige editor stays in the VST2 child for now; the generic editor
	// backend is a later stage.
	capabilities.hasEditor = false;
	capabilities.editorMustShareProcess = false;
	capabilities.supportsPrograms = !m_programNames.isEmpty();
	capabilities.supportsUnits = false;
	capabilities.sampleAccurateParameters = true;
	capabilities.supportsMidiOut = false;
	capabilities.multipleBuses = isLoaded() && m_plugin->outputCount() > 2;
	capabilities.parameterKind = PluginParameterKind::FlatIndex;
	capabilities.stateKind = PluginStateKind::Chunk;
	return capabilities;
}




bool Vst2PluginHost::load(const PluginLoadRequest& request, QString* error)
{
	unload();
	setCrashPhase(PluginCrashPhase::Loading);

	if (request.path.isEmpty())
	{
		setError(error, QStringLiteral("No VST2 plugin path given"));
		return false;
	}

	try
	{
		m_plugin = m_factory
			? m_factory(request.path)
			: std::make_unique<VstPlugin>(request.path);
	}
	catch (const std::exception& exception)
	{
		setError(error, QString::fromLocal8Bit(exception.what()));
		m_plugin.reset();
		return false;
	}

	if (!m_plugin || m_plugin->failed())
	{
		setError(error, QStringLiteral("Could not load the VST2 plugin '%1'")
			.arg(request.path));
		m_plugin.reset();
		return false;
	}

	m_crashed.store(false, std::memory_order_relaxed);
	m_crashExitCode.store(0, std::memory_order_relaxed);
	clearHostCrashReport();
	m_pluginPath = request.path;
	QObject::connect(m_plugin.get(),
		QOverload<int>::of(&RemotePlugin::crashed),
		m_plugin.get(), [this](int exitCode) {
			m_crashed.store(true, std::memory_order_relaxed);
			// QProcess reports Crashed before finished(), where the exit
			// code is still zero. Leave the report for the finished()
			// notification so the signal number is preserved.
			if (exitCode == 0 && m_plugin != nullptr
				&& m_plugin->crashExitCode() == 0)
			{
				return;
			}
			m_crashExitCode.store(exitCode, std::memory_order_relaxed);
			PluginCrashReport report;
			report.pluginName = m_plugin != nullptr
				? m_plugin->name() : QString();
			report.pluginPath = m_pluginPath;
			if (m_plugin != nullptr)
			{
				report.hostExecutable = m_plugin->hostExecutable();
				report.hostPid = m_plugin->hostProcessId();
				if (m_plugin->exitStatus() == QProcess::CrashExit)
				{
					report.signalNumber = exitCode;
				}
				else
				{
					report.exitCode = exitCode;
				}
			}
			report.phase = crashPhase();
			report.message = QStringLiteral(
				"The VST2 host process stopped unexpectedly. "
				"The plugin is silent until it is reloaded.");
			recordHostCrash(report);
		}, Qt::DirectConnection);

	m_plugin->loadParameterLabels();
	m_plugin->loadParameterNames();
	m_plugin->loadParameterDisplays();
	m_plugin->loadProgramNames();
	m_programNamesRaw = m_plugin->allProgramNames();
	m_programNames = m_programNamesRaw.split('|', Qt::SkipEmptyParts);
	m_plugin->currentProgram();
	rebuildParameters();
	setCrashPhase(PluginCrashPhase::Idle);
	return true;
}




void Vst2PluginHost::unload()
{
	// Direct crash callbacks read m_plugin and the report fields on the
	// watcher thread. Join it before reset() changes the pointer.
	if (m_plugin) { m_plugin->stopHost(); }
	m_plugin.reset();
	m_crashed.store(false, std::memory_order_relaxed);
	m_crashExitCode.store(0, std::memory_order_relaxed);
	m_parameters.clear();
	m_values.clear();
	m_programNames.clear();
	m_programNamesRaw.clear();
	m_inputFrames.clear();
	m_outputPointers.clear();
	m_lastTempo = -1.0;
	m_pluginPath.clear();
	clearHostCrashReport();
}




bool Vst2PluginHost::isLoaded() const
{
	return m_plugin && !m_plugin->failed();
}




bool Vst2PluginHost::hasHostCrashed() const
{
	return m_crashed.load(std::memory_order_relaxed);
}




QString Vst2PluginHost::hostCrashMessage() const
{
	if (!hasHostCrashed())
	{
		return {};
	}
	const int exitCode = m_crashExitCode.load(std::memory_order_relaxed);
	if (exitCode != 0)
	{
		return QStringLiteral(
			"The VST2 host process stopped unexpectedly (exit code %1). "
			"The plugin is silent until it is reloaded.")
			.arg(exitCode);
	}
	return QStringLiteral(
		"The VST2 host process crashed. "
		"The plugin is silent until it is reloaded.");
}




void Vst2PluginHost::clearHostCrash()
{
	m_crashed.store(false, std::memory_order_relaxed);
	m_crashExitCode.store(0, std::memory_order_relaxed);
	clearHostCrashReport();
}




std::vector<PluginBusInfo> Vst2PluginHost::inputBuses() const
{
	if (!isLoaded() || m_plugin->inputCount() <= 0)
	{
		return {};
	}
	return { PluginBusInfo{ QStringLiteral("Main"),
		std::min(m_plugin->inputCount(), 2), true, PluginBusRole::Main,
		false } };
}




std::vector<PluginBusInfo> Vst2PluginHost::outputBuses() const
{
	if (!isLoaded() || m_plugin->outputCount() <= 0)
	{
		return {};
	}

	// VST2 has no bus grouping: numOutputs counts channels. Expose them as
	// stereo pairs so the generic bus layer can route a drum machine's
	// second pair.
	std::vector<PluginBusInfo> buses;
	const int channels = m_plugin->outputCount();
	int remaining = channels;
	int busIndex = 0;
	while (remaining > 0)
	{
		const int busChannels = std::min(2, remaining);
		buses.push_back(PluginBusInfo{
			busIndex == 0 ? QStringLiteral("Main")
				: QStringLiteral("Output %1").arg(busIndex + 1),
			busChannels, false,
			busIndex == 0 ? PluginBusRole::Main
				: PluginBusRole::Auxiliary,
			false });
		remaining -= busChannels;
		++busIndex;
	}
	return buses;
}




void Vst2PluginHost::rebuildParameters()
{
	m_parameters.clear();
	m_values.clear();
	if (!m_plugin)
	{
		return;
	}

	const auto& dump = m_plugin->parameterDump();
	const auto& labels = m_plugin->allParameterLabels();
	const auto& names = m_plugin->allParameterNames();
	const int count = dump.size();
	m_values = std::vector<std::atomic<double>>(static_cast<std::size_t>(count));
	for (int index = 0; index < count; ++index)
	{
		PluginParameterInfo info;
		info.id = static_cast<uint32_t>(index);
		info.name = index < static_cast<int>(names.size())
			&& !names[static_cast<std::size_t>(index)].isEmpty()
			? names[static_cast<std::size_t>(index)]
			: QStringLiteral("param%1").arg(index);
		info.unit = index < static_cast<int>(labels.size())
			? labels[static_cast<std::size_t>(index)] : QString();
		info.min = 0.0;
		info.max = 1.0;
		info.defaultValue = dumpValue(dump, index);
		info.automatable = true;
		m_parameters.push_back(info);
		m_values[index].store(info.defaultValue, std::memory_order_relaxed);
	}
}




void Vst2PluginHost::refreshValues()
{
	if (!m_plugin)
	{
		return;
	}
	const auto& dump = m_plugin->parameterDump();
	for (std::size_t index = 0; index < m_values.size(); ++index)
	{
		m_values[index].store(dumpValue(dump, static_cast<int>(index)), std::memory_order_relaxed);
	}
}




bool Vst2PluginHost::setParameter(uint32_t id, double value, int sampleOffset)
{
	if (!isLoaded() || id >= m_values.size())
	{
		return false;
	}

	if (sampleOffset > 0)
	{
		m_plugin->setParamEvents(static_cast<int>(id), {{sampleOffset, static_cast<float>(value)}});
	}
	else
	{
		m_plugin->setParam(static_cast<int>(id), static_cast<float>(value));
	}
	noteParameterValue(id, value);
	return true;
}




double Vst2PluginHost::parameterValue(uint32_t id) const
{
	return id < m_values.size() ? m_values[id].load(std::memory_order_relaxed) : 0.0;
}




void Vst2PluginHost::sendMidi(const PluginMidiEvent& event)
{
	if (!isLoaded())
	{
		return;
	}

	MidiEventTypes type = MidiNoteOn;
	switch (event.type)
	{
		case PluginMidiEvent::Type::NoteOn: type = MidiNoteOn; break;
		case PluginMidiEvent::Type::NoteOff: type = MidiNoteOff; break;
		case PluginMidiEvent::Type::ControlChange:
			type = MidiControlChange; break;
		case PluginMidiEvent::Type::PitchBend: type = MidiPitchBend; break;
		case PluginMidiEvent::Type::ChannelPressure:
			type = MidiChannelPressure; break;
		case PluginMidiEvent::Type::PolyPressure:
			type = MidiKeyPressure; break;
		case PluginMidiEvent::Type::ProgramChange:
			type = MidiProgramChange; break;
		case PluginMidiEvent::Type::SysEx:
			type = MidiSysEx;
			break;
	}

	if (event.type == PluginMidiEvent::Type::SysEx)
	{
		m_plugin->processMidiEvent(
			MidiEvent(MidiSysEx, event.sysex.constData(),
				static_cast<std::size_t>(event.sysex.size())),
			event.sampleOffset);
		return;
	}

	m_plugin->processMidiEvent(
		MidiEvent(type, static_cast<int8_t>(event.channel),
			static_cast<int16_t>(event.data1),
			static_cast<int16_t>(event.data2)),
		event.sampleOffset);
}




void Vst2PluginHost::ensureBuffers(int frames)
{
	const auto size = static_cast<std::size_t>(frames);
	if (m_inputFrames.size() < size)
	{
		m_inputFrames.resize(size);
	}
}




bool Vst2PluginHost::process(const PluginProcessBlock& block)
{
	if (!isLoaded() || block.frames <= 0)
	{
		return false;
	}
	setCrashPhase(PluginCrashPhase::Processing);

	const auto* mainInputs = block.inputs;
	int mainInputChannels = block.inputChannels;
	if (block.inputBusCount > 0 && block.inputBuses != nullptr)
	{
		mainInputs = block.inputBuses[0].channels;
		mainInputChannels = block.inputBuses[0].channelCount;
	}
	const bool hasInput = mainInputs != nullptr && mainInputChannels > 0
		&& mainInputs[0] != nullptr;

	m_outputPointers.clear();
	if (block.outputBusCount > 0 && block.outputBuses != nullptr)
	{
		for (int bus = 0; bus < block.outputBusCount; ++bus)
		{
			for (int channel = 0; channel < block.outputBuses[bus].channelCount;
				++channel)
			{
				m_outputPointers.push_back(
					block.outputBuses[bus].channels != nullptr
					? block.outputBuses[bus].channels[channel] : nullptr);
			}
		}
	}
	else if (block.outputs != nullptr)
	{
		for (int channel = 0; channel < block.outputChannels; ++channel)
		{
			m_outputPointers.push_back(block.outputs[channel]);
		}
	}
	if (m_outputPointers.empty() || m_outputPointers[0] == nullptr)
	{
		return false;
	}

	ensureBuffers(block.frames);
	if (hasInput)
	{
		for (int frame = 0; frame < block.frames; ++frame)
		{
			m_inputFrames[static_cast<std::size_t>(frame)][0] =
				mainInputs[0][frame];
			m_inputFrames[static_cast<std::size_t>(frame)][1] =
				mainInputChannels > 1 && mainInputs[1] != nullptr
				? mainInputs[1][frame] : mainInputs[0][frame];
		}
	}

	return m_plugin->processChannels(hasInput ? m_inputFrames.data() : nullptr,
		m_outputPointers.data(), static_cast<int>(m_outputPointers.size()),
		block.frames);
}




int Vst2PluginHost::latencySamples() const
{
	if (!isLoaded())
	{
		return 0;
	}
	// processChannels() now consumes the previous block, so the plugin output
	// is one engine period late even if the plugin reports zero latency.
	const auto* engine = Engine::audioEngine();
	return static_cast<int>(m_plugin->latency())
		+ (engine != nullptr ? static_cast<int>(engine->framesPerPeriod()) : 0);
}




void Vst2PluginHost::setTempo(double bpm)
{
	if (isLoaded())
	{
		m_lastTempo = bpm;
		m_plugin->setTempo(static_cast<bpm_t>(bpm));
	}
}



void Vst2PluginHost::setTransport(const PluginTransportInfo& info)
{
	// HostedInstrument/HostedEffect call setTransport whenever the song
	// position changes, i.e. on every block. Only queue tempo on a change.
	if (!isLoaded())
	{
		return;
	}
	if (info.tempo != m_lastTempo)
	{
		m_lastTempo = info.tempo;
		setTempo(info.tempo);
	}
}




void Vst2PluginHost::sendParameterEvents(uint32_t id,
	const std::vector<ParameterEvent>& events)
{
	if (!isLoaded() || events.empty())
	{
		return;
	}
	m_plugin->setParamEvents(static_cast<int>(id), events);
	noteParameterValue(id, events.back().value);
}




void Vst2PluginHost::refreshParameterValues()
{
	refreshValues();
}




void Vst2PluginHost::noteParameterValue(uint32_t id, double value)
{
	if (id < m_values.size())
	{
		m_values[id].store(value, std::memory_order_relaxed);
	}
}




void Vst2PluginHost::refreshProgramList() const
{
	if (!isLoaded())
	{
		return;
	}
	const QString raw = m_plugin->allProgramNames();
	if (raw == m_programNamesRaw)
	{
		return;
	}
	m_programNamesRaw = raw;
	m_programNames = raw.split('|', Qt::SkipEmptyParts);
}




int Vst2PluginHost::programCount() const
{
	refreshProgramList();
	return static_cast<int>(m_programNames.size());
}




int Vst2PluginHost::currentProgram() const
{
	return isLoaded() ? m_plugin->cachedProgram() : -1;
}




QString Vst2PluginHost::programName(int index) const
{
	refreshProgramList();
	if (index < 0 || index >= m_programNames.size())
	{
		return {};
	}
	return m_programNames[index];
}




bool Vst2PluginHost::setProgram(int index)
{
	refreshProgramList();
	if (!isLoaded() || index < 0 || index >= m_programNames.size())
	{
		return false;
	}
	m_plugin->setProgram(index);
	refreshValues();
	return true;
}




PluginStateBlob Vst2PluginHost::saveState(QString* error)
{
	PluginStateBlob blob;
	if (!isLoaded())
	{
		setError(error, QStringLiteral("No VST2 plugin is loaded"));
		return blob;
	}
	setCrashPhase(PluginCrashPhase::SavingState);

	QDomDocument document;
	QDomElement root = document.createElement(QStringLiteral("vstplugin"));
	document.appendChild(root);
	m_plugin->saveSettings(document, root);
	blob.primary = document.toByteArray();
	return blob;
}




bool Vst2PluginHost::loadState(const PluginStateBlob& state, QString* error)
{
	if (!isLoaded())
	{
		setError(error, QStringLiteral("No VST2 plugin is loaded"));
		return false;
	}
	setCrashPhase(PluginCrashPhase::LoadingState);
	if (state.primary.isEmpty())
	{
		setError(error, QStringLiteral("The VST2 state blob is empty"));
		return false;
	}

	constexpr int maxXmlDepth = 1000;
	constexpr qsizetype maxStateBytes = 64 * 1024 * 1024;
	if (state.primary.size() > maxStateBytes
		|| xmlNestingExceeds(state.primary, maxXmlDepth))
	{
		setError(error, QStringLiteral(
			"The VST2 state is too large or too deeply nested"));
		return false;
	}

	QDomDocument document;
	QString parseError;
	int line = 0;
	int column = 0;
	if (!document.setContent(state.primary, &parseError, &line, &column))
	{
		setError(error, QStringLiteral("Invalid VST2 state XML at %1:%2: %3")
			.arg(line).arg(column).arg(parseError));
		return false;
	}

	m_plugin->loadSettings(document.documentElement());
	refreshValues();
	return true;
}

} // namespace lmms
