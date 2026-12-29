/*
 * HostedInstrument.cpp - generic Instrument wrapper for a PluginHost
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

#include "HostedInstrument.h"

#include <algorithm>
#include <cstring>

#include <QCryptographicHash>
#include <QDebug>
#include <QMetaObject>
#include <QThread>
#include <QDir>
#include <QDomElement>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "AudioBuffer.h"
#include "AudioEngine.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "InstrumentTrack.h"
#include "MidiEvent.h"
#include "PluginTransport.h"
#include "Song.h"

namespace lmms
{

namespace
{

void setErrorAttribute(QDomElement& parent, const char* name,
	const QByteArray& value)
{
	if (!value.isEmpty())
	{
		parent.setAttribute(QString::fromLatin1(name),
			QString::fromLatin1(value.toBase64()));
	}
}

QByteArray getStateAttribute(const QDomElement& parent, const char* name)
{
	return QByteArray::fromBase64(
		parent.attribute(QString::fromLatin1(name)).toLatin1());
}

} // namespace




HostedInstrument::HostedInstrument(InstrumentTrack* instrumentTrack,
	const Descriptor* descriptor,
	const Descriptor::SubPluginFeatures::Key* key,
	std::unique_ptr<PluginHost> host,
	Flags flags) :
	Instrument(instrumentTrack, descriptor, key, flags),
	m_host(std::move(host))
{
	if (m_host != nullptr)
	{
		const QString pluginName = key != nullptr && !key->displayName().isEmpty()
			? key->displayName()
			: (descriptor != nullptr && descriptor->name != nullptr
				? QString::fromUtf8(descriptor->name) : QString());
		m_host->setCrashContext(pluginName,
			instrumentTrack != nullptr ? instrumentTrack->name() : QString());
	}
	if (auto* engine = Engine::audioEngine())
	{
		connect(engine, &AudioEngine::sampleRateChanged, this,
			[this] { reconfigureHostForAudioDevice(); });
	}
}




HostedInstrument::~HostedInstrument() = default;




bool HostedInstrument::handleHostedProgramChange(int program)
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return false;
	}
	const PluginFormat format = m_host->format();
	if (format != PluginFormat::Vst2 && format != PluginFormat::Vst3)
	{
		return false;
	}
	const int count = m_host->programCount();
	if (count <= 0 || program < 0 || program >= count)
	{
		return false;
	}
	m_pendingProgramChange.store(program, std::memory_order_release);
	if (QThread::currentThread() == thread())
	{
		applyPendingProgramChange();
	}
	else
	{
		QMetaObject::invokeMethod(this,
			[this] { applyPendingProgramChange(); }, Qt::QueuedConnection);
	}
	return true;
}




void HostedInstrument::applyPendingProgramChange()
{
	const int program =
		m_pendingProgramChange.exchange(-1, std::memory_order_acq_rel);
	if (program < 0 || m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}
	if (program >= m_host->programCount())
	{
		return;
	}
	if (m_host->setProgram(program))
	{
		setCustomPresetState(false);
		m_models.refreshFromHost();
	}
}




void HostedInstrument::reconfigureHostForAudioDevice()
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}
	auto* engine = Engine::audioEngine();
	if (engine == nullptr)
	{
		return;
	}
	QString error;
	if (!m_host->reconfigure(engine->outputSampleRate(),
			static_cast<int>(std::max<f_cnt_t>(1, engine->framesPerPeriod())),
			&error))
	{
		qWarning() << "Could not reconfigure hosted instrument for the new "
				"audio device:" << error;
	}
}




QString HostedInstrument::nodeName() const
{
	return QStringLiteral("hostedinstrument");
}




void HostedInstrument::initializeModels()
{
	if (m_host != nullptr)
	{
		m_host->setCrashContext(displayName(), instrumentTrack() != nullptr
			? instrumentTrack()->name() : QString());
	}
	m_models.initialize(this, m_host.get());
	refreshOutputBusLayout();
	applyDefaultState();
}




void HostedInstrument::refreshOutputBusLayout()
{
	std::lock_guard<std::recursive_mutex> layoutLock(m_layoutMutex);
	m_outputBusCount.store(1, std::memory_order_relaxed);
	m_outputBusStorage.clear();
	m_outputBusBlocks.clear();
	m_outputBusLayoutKnown.store(true, std::memory_order_relaxed);
	if (m_host == nullptr || !m_host->isLoaded())
	{
		m_secondaryBusIndex.store(-1, std::memory_order_relaxed);
		return;
	}

	const auto buses = m_host->outputBuses();
	const int count = std::max(1, static_cast<int>(buses.size()));
	m_outputBusCount.store(count, std::memory_order_relaxed);
	m_outputBusStorage.resize(static_cast<std::size_t>(count - 1));
	m_outputBusBlocks.resize(static_cast<std::size_t>(count));
	// Preserve the buffers registered by the track for unchanged buses.
	m_outputBusBuffers.resize(static_cast<std::size_t>(count));
	const f_cnt_t frames = Engine::audioEngine() != nullptr
		? Engine::audioEngine()->framesPerPeriod() : 0;
	m_outputLeft.resize(static_cast<std::size_t>(frames));
	m_outputRight.resize(static_cast<std::size_t>(frames));
	for (int bus = 1; bus < count; ++bus)
	{
		auto& storage = m_outputBusStorage[static_cast<std::size_t>(bus - 1)];
		storage.channelCount = std::clamp(buses[static_cast<std::size_t>(bus)].channels,
			1, 2);
		storage.channels.resize(static_cast<std::size_t>(storage.channelCount));
		storage.pointers.resize(static_cast<std::size_t>(storage.channelCount));
		for (auto& channel : storage.channels)
		{
			channel.resize(static_cast<std::size_t>(frames));
		}
	}

	const int secondaryBus = m_secondaryBusIndex.load(std::memory_order_relaxed);
	if (secondaryBus < 0 || secondaryBus >= count)
	{
		m_secondaryBusIndex.store(count > 1 ? 1 : -1, std::memory_order_relaxed);
	}
}




void HostedInstrument::play(SampleFrame* workingBuffer)
{
	if (workingBuffer == nullptr || m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}

	const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
	// GUI-triggered layout refreshes may rebuild the bus vectors. Do not wait
	// for them on the audio thread: a late block is safer than a data race.
	std::unique_lock<std::recursive_mutex> layoutLock(m_layoutMutex, std::try_to_lock);
	if (!layoutLock.owns_lock())
	{
		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			workingBuffer[frame][0] = 0.0f;
			workingBuffer[frame][1] = 0.0f;
		}
		return;
	}

	if (m_bypassed.load(std::memory_order_relaxed))
	{
		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			workingBuffer[frame][0] = 0.0f;
			workingBuffer[frame][1] = 0.0f;
		}
		for (auto* buffer : m_outputBusBuffers)
		{
			if (buffer != nullptr && buffer->frames() >= frames)
			{
				buffer->silenceAllChannels();
			}
		}
		if (auto* track = instrumentTrack())
		{
			track->audioBusHandle()->setSourceLatency(0);
		}
		return;
	}

	if (!m_outputBusLayoutKnown.load(std::memory_order_relaxed)
		|| m_outputBusBlocks.empty())
	{
		refreshOutputBusLayout();
	}
	if (m_outputBusBlocks.empty())
	{
		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			workingBuffer[frame][0] = 0.0f;
			workingBuffer[frame][1] = 0.0f;
		}
		return;
	}
	const int outputBusCount = m_outputBusCount.load(std::memory_order_relaxed);
	const int secondaryBus = m_secondaryBusIndex.load(std::memory_order_relaxed);
	if (secondaryBus < 0 || secondaryBus >= outputBusCount)
	{
		m_secondaryBusIndex.store(outputBusCount > 1 ? 1 : -1,
			std::memory_order_relaxed);
	}

	m_outputLeft.resize(static_cast<std::size_t>(frames));
	m_outputRight.resize(static_cast<std::size_t>(frames));

	const PluginTransportInfo info = currentTransportInfo();
	if (!m_transportKnown || !sameTransport(info, m_lastTransport))
	{
		m_host->setTransport(info);
		m_lastTransport = info;
		m_transportKnown = true;
	}

	m_models.queueChanges(frames);

	float* outputs[2] = { m_outputLeft.data(), m_outputRight.data() };
	m_outputBusBlocks[0] = PluginBusBlock{ outputs, 2 };
	for (int bus = 1; bus < outputBusCount; ++bus)
	{
		auto& storage = m_outputBusStorage[static_cast<std::size_t>(bus - 1)];
		for (int channel = 0; channel < storage.channelCount; ++channel)
		{
			auto& data = storage.channels[static_cast<std::size_t>(channel)];
			data.resize(static_cast<std::size_t>(frames));
			storage.pointers[static_cast<std::size_t>(channel)] = data.data();
		}
		m_outputBusBlocks[static_cast<std::size_t>(bus)] = PluginBusBlock{
			storage.pointers.data(), storage.channelCount };
	}

	PluginProcessBlock block;
	block.outputs = outputs;
	block.outputChannels = 2;
	block.frames = frames;
	if (outputBusCount > 1)
	{
		block.outputBuses = m_outputBusBlocks.data();
		block.outputBusCount = outputBusCount;
	}

	if (!m_host->process(block))
	{
		std::fill(m_outputLeft.begin(), m_outputLeft.end(), 0.0f);
		std::fill(m_outputRight.begin(), m_outputRight.end(), 0.0f);
		for (auto& storage : m_outputBusStorage)
		{
			for (auto& channel : storage.channels)
			{
				std::fill(channel.begin(), channel.end(), 0.0f);
			}
		}
	}

	for (f_cnt_t frame = 0; frame < frames; ++frame)
	{
		workingBuffer[frame][0] = m_outputLeft[static_cast<std::size_t>(frame)];
		workingBuffer[frame][1] = m_outputRight[static_cast<std::size_t>(frame)];
	}

	for (int bus = 1; bus < outputBusCount
		&& bus < static_cast<int>(m_outputBusBuffers.size()); ++bus)
	{
		auto* buffer = m_outputBusBuffers[static_cast<std::size_t>(bus)];
		if (buffer == nullptr || buffer->frames() < frames)
		{
			continue;
		}
		auto& storage = m_outputBusStorage[static_cast<std::size_t>(bus - 1)];
		auto group = buffer->groupBuffers(0);
		const float gain = bus == m_secondaryBusIndex.load(
			std::memory_order_relaxed)
			? static_cast<float>(m_secondaryGain.load(
				std::memory_order_relaxed)) : 1.0f;
		for (int channel = 0; channel < group.channels(); ++channel)
		{
			if (storage.channelCount <= 0) { continue; }
			const int sourceChannel = std::min(channel,
				storage.channelCount - 1);
			const auto& source =
				storage.channels[static_cast<std::size_t>(sourceChannel)];
			auto destination = group.buffer(channel);
			for (f_cnt_t frame = 0; frame < frames; ++frame)
			{
				destination[frame] = source[static_cast<std::size_t>(frame)]
					* gain;
			}
		}
		buffer->updateAllSilenceFlags();
	}

	if (auto* track = instrumentTrack())
	{
		track->audioBusHandle()->setSourceLatency(
			static_cast<f_cnt_t>(m_host->latencySamples()));
	}
}




int HostedInstrument::outputBusCount() const
{
	// Called from the GUI timer that keeps the extra outputs in sync. Do not
	// take the layout mutex when the layout is already known: the audio
	// thread holds it for the whole block and would skip a period.
	if (!m_outputBusLayoutKnown.load(std::memory_order_acquire))
	{
		std::lock_guard<std::recursive_mutex> layoutLock(m_layoutMutex);
		if (!m_outputBusLayoutKnown.load(std::memory_order_relaxed))
		{
			const_cast<HostedInstrument*>(this)->refreshOutputBusLayout();
		}
	}
	return m_outputBusCount.load(std::memory_order_relaxed);
}




int HostedInstrument::secondaryOutputBus() const
{
	std::lock_guard<std::recursive_mutex> layoutLock(m_layoutMutex);
	if (!m_outputBusLayoutKnown.load(std::memory_order_relaxed))
	{
		const_cast<HostedInstrument*>(this)->refreshOutputBusLayout();
	}
	return m_secondaryBusIndex.load(std::memory_order_relaxed);
}




void HostedInstrument::setSecondaryOutputBus(int bus)
{
	std::lock_guard<std::recursive_mutex> layoutLock(m_layoutMutex);
	if (!m_outputBusLayoutKnown.load(std::memory_order_relaxed))
	{
		refreshOutputBusLayout();
	}
	m_secondaryBusIndex.store(
		(bus > 0 && bus < m_outputBusCount.load(std::memory_order_relaxed))
			? bus : -1,
		std::memory_order_relaxed);
}




void HostedInstrument::setSecondaryOutputGain(double gain)
{
	m_secondaryGain.store(std::clamp(gain, 0.0, 4.0),
		std::memory_order_relaxed);
}




bool HostedInstrument::supportsMultiOutput() const
{
	std::lock_guard<std::recursive_mutex> layoutLock(m_layoutMutex);
	if (!m_outputBusLayoutKnown.load(std::memory_order_relaxed))
	{
		const_cast<HostedInstrument*>(this)->refreshOutputBusLayout();
	}
	return m_secondaryBusIndex.load(std::memory_order_relaxed) > 0;
}




void HostedInstrument::setOutputBusBuffer(int bus, AudioBuffer* buffer)
{
	if (bus <= 0)
	{
		return;
	}
	std::lock_guard<std::recursive_mutex> layoutLock(m_layoutMutex);
	if (m_outputBusBuffers.size() <= static_cast<std::size_t>(bus))
	{
		m_outputBusBuffers.resize(static_cast<std::size_t>(bus + 1));
	}
	m_outputBusBuffers[static_cast<std::size_t>(bus)] = buffer;
}




bool HostedInstrument::storeSnapshot(int slot)
{
	if (m_host == nullptr || !m_host->isLoaded() || slot < 0 || slot > 1)
	{
		return false;
	}
	m_snapshots[static_cast<std::size_t>(slot)] = m_host->saveState();
	m_hasSnapshot[static_cast<std::size_t>(slot)] = true;
	return true;
}




bool HostedInstrument::recallSnapshot(int slot)
{
	if (m_host == nullptr || !m_host->isLoaded() || slot < 0 || slot > 1
		|| !m_hasSnapshot[static_cast<std::size_t>(slot)])
	{
		return false;
	}
	const bool loaded = m_host->loadState(
		m_snapshots[static_cast<std::size_t>(slot)]);
	if (loaded) { m_models.refreshFromHost(); }
	return loaded;
}




bool HostedInstrument::hasSnapshot(int slot) const
{
	return slot >= 0 && slot <= 1 && m_hasSnapshot[static_cast<std::size_t>(slot)];
}




namespace
{

QString defaultStateFilePath(const QString& id)
{
	const auto base = ConfigManager::inst()->workingDir()
		+ QStringLiteral("plugin-defaults/");
	QDir().mkpath(base);
	const auto hash = QCryptographicHash::hash(id.toUtf8(),
		QCryptographicHash::Sha1).toHex();
	return base + QString::fromLatin1(hash) + QStringLiteral(".state");
}

} // namespace




bool HostedInstrument::saveAsDefault(QString* error)
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		if (error) { *error = tr("No plugin loaded."); }
		return false;
	}
	const auto state = m_host->saveState();
	QFile file(defaultStateFilePath(displayName()));
	if (!file.open(QFile::WriteOnly))
	{
		if (error) { *error = file.errorString(); }
		return false;
	}
	file.write(state.primary.toBase64());
	file.write("\n");
	file.write(state.secondary.toBase64());
	return true;
}




bool HostedInstrument::applyDefaultState()
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return false;
	}
	QFile file(defaultStateFilePath(displayName()));
	if (!file.open(QFile::ReadOnly))
	{
		return false;
	}
	const auto lines = file.readAll().split('\n');
	PluginStateBlob state;
	if (!lines.isEmpty()) { state.primary = QByteArray::fromBase64(lines[0]); }
	if (lines.size() > 1) { state.secondary = QByteArray::fromBase64(lines[1]); }
	if (state.primary.isEmpty() && state.secondary.isEmpty())
	{
		return false;
	}
	return m_host->loadState(state);
}




QStringList HostedInstrument::missingExternalResources() const
{
	QStringList missing;
	if (m_host == nullptr || !m_host->isLoaded()) { return missing; }
	const auto state = m_host->saveState();
	const QByteArray data = state.primary + state.secondary;
	QByteArray candidate;
	auto flush = [&] {
		if (candidate.size() >= 4 && candidate.startsWith('/')
			&& !QFileInfo::exists(QString::fromUtf8(candidate))
			&& !missing.contains(QString::fromUtf8(candidate)))
		{
			missing << QString::fromUtf8(candidate);
		}
		candidate.clear();
	};
	for (const char byte : data)
	{
		const auto value = static_cast<unsigned char>(byte);
		if (value >= 0x20 && value < 0x7f)
		{
			candidate.append(byte);
		}
		else
		{
			flush();
		}
	}
	flush();
	return missing;
}




bool HostedInstrument::relocateExternalResource(const QString& oldPath,
	const QString& newPath, QString* error)
{
	if (m_host == nullptr || !m_host->isLoaded() || oldPath.isEmpty()
		|| newPath.isEmpty())
	{
		return false;
	}
	auto state = m_host->saveState();
	state.primary.replace(oldPath.toUtf8(), newPath.toUtf8());
	state.secondary.replace(oldPath.toUtf8(), newPath.toUtf8());
	if (!m_host->loadState(state))
	{
		if (error) { *error = tr("The plugin could not load the relocated state."); }
		return false;
	}
	m_models.refreshFromHost();
	return true;
}




bool HostedInstrument::handleMidiEvent(const MidiEvent& event,
	const TimePos& time, f_cnt_t offset)
{
	Q_UNUSED(time)
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return false;
	}

	PluginMidiEvent midi;
	midi.sampleOffset = offset;
	midi.channel = event.channel();

	switch (event.type())
	{
		case MidiNoteOn:
			midi.type = PluginMidiEvent::Type::NoteOn;
			midi.data1 = event.param(0);
			midi.data2 = event.param(1);
			midi.value = event.param(1) / 127.0f;
			break;
		case MidiNoteOff:
			midi.type = PluginMidiEvent::Type::NoteOff;
			midi.data1 = event.param(0);
			midi.data2 = event.param(1);
			midi.value = event.param(1) / 127.0f;
			break;
		case MidiControlChange:
			midi.type = PluginMidiEvent::Type::ControlChange;
			midi.data1 = event.param(0);
			midi.data2 = event.param(1);
			break;
		case MidiPitchBend:
			midi.type = PluginMidiEvent::Type::PitchBend;
			midi.data1 = event.param(0) & 0x7F;
			midi.data2 = (event.param(0) >> 7) & 0x7F;
			break;
		case MidiChannelPressure:
			midi.type = PluginMidiEvent::Type::ChannelPressure;
			midi.data1 = event.param(0);
			break;
		case MidiKeyPressure:
			midi.type = PluginMidiEvent::Type::PolyPressure;
			midi.data1 = event.param(0);
			midi.value = event.param(1) / 127.0f;
			break;
		case MidiProgramChange:
			if (handleHostedProgramChange(event.param(0)))
			{
				return true;
			}
			midi.type = PluginMidiEvent::Type::ProgramChange;
			midi.data1 = event.param(0);
			break;
		case MidiSysEx:
			midi.type = PluginMidiEvent::Type::SysEx;
			midi.sysex = QByteArray(event.sysExData(),
				static_cast<int>(event.sysExDataLen()));
			break;
		default:
			return false;
	}

	m_host->sendMidi(midi);
	return true;
}




void HostedInstrument::saveSettings(
	QDomDocument& doc, QDomElement& parent)
{
	m_models.saveSettings(doc, parent);
	saveHostState(doc, parent);
	parent.setAttribute(QStringLiteral("bypassed"),
		m_bypassed.load(std::memory_order_relaxed)
			? QStringLiteral("1") : QStringLiteral("0"));
	parent.setAttribute(QStringLiteral("outputbus"),
		QString::number(m_secondaryBusIndex.load(std::memory_order_relaxed)));
	parent.setAttribute(QStringLiteral("outputgain"),
		QString::number(m_secondaryGain.load(std::memory_order_relaxed)));
}




void HostedInstrument::loadSettings(const QDomElement& parent)
{
	m_models.loadSettings(parent);
	loadHostState(parent);
	m_bypassed.store(parent.attribute(QStringLiteral("bypassed"))
		== QLatin1String("1"), std::memory_order_relaxed);
	if (parent.hasAttribute(QStringLiteral("outputbus")))
	{
		setSecondaryOutputBus(parent.attribute(
			QStringLiteral("outputbus")).toInt());
	}
	if (parent.hasAttribute(QStringLiteral("outputgain")))
	{
		setSecondaryOutputGain(parent.attribute(
			QStringLiteral("outputgain")).toDouble());
	}
	if (m_host != nullptr)
	{
		m_models.refreshFromHost();
	}
}




bool HostedInstrument::isPluginLoaded() const
{
	return m_host != nullptr && m_host->isLoaded();
}




void HostedInstrument::saveHostState(
	QDomDocument& doc, QDomElement& parent) const
{
	Q_UNUSED(doc)
	if (m_host == nullptr || !m_host->isLoaded())
	{
		if (auto* song = Engine::getSong()) { song->reportPluginSaveFailure(); }
		qWarning() << "Hosted instrument plugin is not loaded while saving its state";
		return;
	}
	QString error;
	const auto state = m_host->saveState(&error);
	if (!error.isEmpty())
	{
		if (auto* song = Engine::getSong()) { song->reportPluginSaveFailure(); }
		qWarning() << "Could not save hosted instrument state:" << error;
		return;
	}
	setErrorAttribute(parent, "hoststate", state.primary);
	setErrorAttribute(parent, "hoststate2", state.secondary);
}




void HostedInstrument::loadHostState(const QDomElement& parent)
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}
	PluginStateBlob state;
	state.primary = getStateAttribute(parent, "hoststate");
	state.secondary = getStateAttribute(parent, "hoststate2");
	if (!state.primary.isEmpty() || !state.secondary.isEmpty())
	{
		m_host->loadState(state);
	}
}




f_cnt_t HostedInstrument::latency() const
{
	return m_host != nullptr
		&& !m_bypassed.load(std::memory_order_relaxed)
		? static_cast<f_cnt_t>(m_host->latencySamples()) : 0;
}

} // namespace lmms
