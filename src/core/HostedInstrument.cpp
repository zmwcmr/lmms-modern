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

#include <QDomElement>

#include "AudioBuffer.h"
#include "AudioEngine.h"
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
}




HostedInstrument::~HostedInstrument() = default;




QString HostedInstrument::nodeName() const
{
	return QStringLiteral("hostedinstrument");
}




void HostedInstrument::initializeModels()
{
	m_models.initialize(this, m_host.get());
	refreshOutputBusLayout();
}




void HostedInstrument::refreshOutputBusLayout()
{
	m_secondaryOutputChannels = 0;
	m_outputBusLayoutKnown = true;
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}
	const auto buses = m_host->outputBuses();
	if (buses.size() > 1 && !buses[1].optional)
	{
		m_secondaryOutputChannels = std::min(buses[1].channels, 2);
	}
}




void HostedInstrument::play(SampleFrame* workingBuffer)
{
	if (workingBuffer == nullptr || m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}

	const f_cnt_t frames = Engine::audioEngine()->framesPerPeriod();
	if (m_bypassed)
	{
		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			workingBuffer[frame][0] = 0.0f;
			workingBuffer[frame][1] = 0.0f;
		}
		if (m_secondaryOutputBuffer != nullptr
			&& m_secondaryOutputBuffer->frames() >= frames)
		{
			m_secondaryOutputBuffer->silenceAllChannels();
		}
		if (auto* track = instrumentTrack())
		{
			track->audioBusHandle()->setSourceLatency(0);
		}
		return;
	}

	if (!m_outputBusLayoutKnown)
	{
		refreshOutputBusLayout();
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

	const bool hasSecondOutput = m_secondaryOutputChannels > 0;
	const int secondChannels = m_secondaryOutputChannels;
	if (hasSecondOutput)
	{
		m_secondaryLeft.resize(static_cast<std::size_t>(frames));
		m_secondaryRight.resize(static_cast<std::size_t>(frames));
	}

	float* outputs[2] = { m_outputLeft.data(), m_outputRight.data() };
	float* secondary[2] = { m_secondaryLeft.data(), m_secondaryRight.data() };
	PluginBusBlock outputBusesBlock[2] = {
		PluginBusBlock{ outputs, 2 },
		PluginBusBlock{ secondary, secondChannels },
	};
	PluginProcessBlock block;
	block.outputs = outputs;
	block.outputChannels = 2;
	block.frames = frames;
	if (hasSecondOutput)
	{
		block.outputBuses = outputBusesBlock;
		block.outputBusCount = 2;
	}

	if (!m_host->process(block))
	{
		std::fill(m_outputLeft.begin(), m_outputLeft.end(), 0.0f);
		std::fill(m_outputRight.begin(), m_outputRight.end(), 0.0f);
		if (hasSecondOutput)
		{
			std::fill(m_secondaryLeft.begin(), m_secondaryLeft.end(), 0.0f);
			std::fill(m_secondaryRight.begin(), m_secondaryRight.end(), 0.0f);
		}
	}

	for (f_cnt_t frame = 0; frame < frames; ++frame)
	{
		workingBuffer[frame][0] = m_outputLeft[static_cast<std::size_t>(frame)];
		workingBuffer[frame][1] = m_outputRight[static_cast<std::size_t>(frame)];
	}

	if (m_secondaryOutputBuffer != nullptr
		&& m_secondaryOutputBuffer->frames() >= frames)
	{
		auto group = m_secondaryOutputBuffer->groupBuffers(0);
		if (hasSecondOutput)
		{
			if (group.channels() > 0)
			{
				std::copy_n(m_secondaryLeft.data(),
					static_cast<std::size_t>(frames), group.buffer(0).begin());
			}
			if (group.channels() > 1)
			{
				std::copy_n(secondChannels >= 2 ? m_secondaryRight.data()
					: m_secondaryLeft.data(),
					static_cast<std::size_t>(frames), group.buffer(1).begin());
			}
		}
		else
		{
			m_secondaryOutputBuffer->silenceAllChannels();
		}
		m_secondaryOutputBuffer->updateAllSilenceFlags();
	}

	if (auto* track = instrumentTrack())
	{
		track->audioBusHandle()->setSourceLatency(
			static_cast<f_cnt_t>(m_host->latencySamples()));
	}
}




bool HostedInstrument::supportsMultiOutput() const
{
	if (!m_outputBusLayoutKnown)
	{
		const_cast<HostedInstrument*>(this)->refreshOutputBusLayout();
	}
	return m_secondaryOutputChannels > 0;
}




void HostedInstrument::setSecondaryOutputBuffer(AudioBuffer* buffer)
{
	m_secondaryOutputBuffer = buffer;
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
		m_bypassed ? QStringLiteral("1") : QStringLiteral("0"));
}




void HostedInstrument::loadSettings(const QDomElement& parent)
{
	m_models.loadSettings(parent);
	loadHostState(parent);
	m_bypassed = parent.attribute(QStringLiteral("bypassed"))
		== QLatin1String("1");
	if (m_host != nullptr)
	{
		m_models.refreshFromHost();
	}
}




void HostedInstrument::saveHostState(
	QDomDocument& doc, QDomElement& parent) const
{
	Q_UNUSED(doc)
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}
	const auto state = m_host->saveState();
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
	return m_host != nullptr && !m_bypassed ? static_cast<f_cnt_t>(
		m_host->latencySamples()) : 0;
}

} // namespace lmms
