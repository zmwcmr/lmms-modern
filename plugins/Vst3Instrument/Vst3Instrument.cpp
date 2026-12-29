/*
 * Vst3Instrument.cpp - VST3 instrument host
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

#include "Vst3Instrument.h"

#include "Vst3PluginHost.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QDomElement>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>

#include "AudioEngine.h"
#include "Engine.h"
#include "InstrumentPlayHandle.h"
#include "InstrumentTrack.h"
#include "MidiEvent.h"
#include "PlayHandle.h"
#include "Song.h"
#include "PluginHostPolicy.h"
#include "Vst3Host.h"
#include "Vst3RemoteHostClient.h"
#include "Vst3SubPluginFeatures.h"
#include "Vst3EditorWindow.h"
#include "Vst3Preset.h"
#include "Vst3InstrumentView.h"

#include "embed.h"
#include "plugin_export.h"

namespace lmms
{

extern "C"
{

Plugin::Descriptor PLUGIN_EXPORT vst3instrument_plugin_descriptor =
{
	LMMS_STRINGIFY(PLUGIN_NAME),
	"VST3",
	QT_TRANSLATE_NOOP("PluginBrowser", "Native VST3 instrument host"),
	"LMMS developers",
	0x0100,
	Plugin::Type::Instrument,
	new PixmapLoader("lmms-plugin-logo"),
	nullptr,
	new Vst3SubPluginFeatures(Plugin::Type::Instrument),
};

}

Vst3Instrument::Vst3Instrument(InstrumentTrack* instrumentTrack,
	const Plugin::Descriptor::SubPluginFeatures::Key* key) :
	HostedInstrument(instrumentTrack, &vst3instrument_plugin_descriptor, key,
		std::make_unique<Vst3PluginHost>(),
		Flag::IsSingleStreamed | Flag::IsMidiBased)
{
	if (key != nullptr)
	{
		m_file = key->attributes.value(QStringLiteral("file"));
		m_classId = key->attributes.value(QStringLiteral("class"));
		setDisplayName(key->displayName());
	}

	const bool loaded = openPlugin(m_file, m_classId);
	Engine::audioEngine()->addPlayHandle(new InstrumentPlayHandle(this, instrumentTrack));
	if (!loaded)
	{
		collectErrorForUI(tr("The VST3 instrument %1 could not be loaded.").arg(m_file));
	}
}

Vst3Instrument::~Vst3Instrument()
{
	if (Engine::audioEngine() != nullptr)
	{
		Engine::audioEngine()->removePlayHandlesOfTypes(instrumentTrack(),
			PlayHandle::Type::NotePlayHandle | PlayHandle::Type::InstrumentPlayHandle);
	}
	closePlugin();
}

QString Vst3Instrument::crashDetails() const
{
	auto* pluginHost = HostedInstrument::host();
	return pluginHost != nullptr
		? pluginHost->hostCrashDetails() : QString();
}




bool Vst3Instrument::openPlugin(const QString& file, const QString& classId)
{
	if (file.isEmpty() || classId.isEmpty())
	{
		return false;
	}

	double sampleRate = 44100.0;
	int blockSize = 4096;
	int bufferedPeriods = 1;
	if (auto* engine = Engine::audioEngine())
	{
		sampleRate = engine->outputSampleRate();
		blockSize = std::max<int>(engine->framesPerPeriod(), 4096);
		bufferedPeriods = remoteAudioBufferPeriods(engine->framesPerAudioBuffer(), engine->framesPerPeriod());
	}

	const PluginHostPolicyDecision hostPolicy =
		PluginHostPolicy::resolve(PluginFormat::Vst3);
	if (hostPolicy.mode == PluginHostMode::Isolated)
	{
		auto remote = std::make_unique<Vst3RemoteHostClient>(bufferedPeriods);
		// The loader thread moves the instrument and its children to the GUI thread.
		remote->setParent(this);
		QString error;
		if (remote->load(file, classId, sampleRate, blockSize, &error))
		{
			m_host = std::move(remote);
		}
		else
		{
			qWarning("VST3 isolated host failed: %s",
				error.toUtf8().constData());
		}
	}
	else
	{
		auto local = std::make_unique<Vst3Host>();
		QString error;
		if (local->load(file, classId, sampleRate, blockSize, &error))
		{
			m_host = std::move(local);
		}
		else
		{
			qWarning("VST3 in-process host failed: %s",
				error.toUtf8().constData());
		}
	}
	if (m_host == nullptr)
	{
		m_parameterModels.initialize(this, nullptr);
		static_cast<Vst3PluginHost*>(HostedInstrument::host())->adopt(nullptr);
		return false;
	}
	static_cast<Vst3PluginHost*>(HostedInstrument::host())->adopt(m_host.get());
	m_parameterModels.initialize(this, m_host.get());
	m_host->setParameterChangeCallback([this](uint32_t id, double value) {
		m_parameterModels.setValueFromHost(id, value);
	});
	m_host->setParameterGestureCallback([this](uint32_t id, bool begin) {
		m_parameterModels.applyParameterGesture(id, begin);
	});

	setDisplayName(m_host->name());
	m_file = file;
	m_classId = classId;
	return true;
}

void Vst3Instrument::closePlugin()
{
	// The editor window calls back into the host from its destructor, and it
	// is created with WA_DeleteOnClose, so close() only schedules the delete.
	// Destroy it now while the host is still valid instead of letting the
	// deferred deletion run after m_host has been freed.
	if (!m_editorWindow.isNull())
	{
		delete m_editorWindow.data();
	}
	m_parameterModels.setQueueCallback({});
	static_cast<Vst3PluginHost*>(HostedInstrument::host())->adopt(nullptr);
	m_host.reset();
}

void Vst3Instrument::requestShowEditor()
{
	showEditor(nullptr);
}




bool Vst3Instrument::prewarmForOfflineRender()
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return false;
	}

	// The plugin may build its engine on a worker thread and drop notes until
	// it exists. Play one note (discarded with the first pass) while giving
	// that worker wall-clock time, then silence it again.
	constexpr int frames = 4096;
	constexpr float silenceFloor = 1e-5f;
	std::vector<float> left(frames, 0.0f);
	std::vector<float> right(frames, 0.0f);
	float* channels[2] = { left.data(), right.data() };
	const std::vector<Vst3HostBase::ProcessOutputBus> outputs = {{ channels, 2 }};
	const auto processPeak = [&] {
		m_host->processBuses({}, outputs, frames);
		float peak = 0.0f;
		for (int i = 0; i < frames; ++i)
		{
			peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
		}
		return peak;
	};

	Vst3HostBase::MidiEvent note;
	note.type = Vst3HostBase::MidiType::NoteOn;
	note.channel = 0;
	note.data1 = 60;
	note.data2 = 100;
	note.value = 100.0f / 127.0f;
	note.sampleOffset = 0;

	QMutexLocker locker(&m_mutex);
	m_host->setPlaying(true);
	m_host->queueMidi(note);
	bool heard = false;
	QElapsedTimer timer;
	timer.start();
	int block = 0;
	while (!heard && timer.elapsed() < 2500)
	{
		// The plugin drops notes until its engine exists; retrigger so one
		// of them lands after it is ready.
		if (block > 0 && block % 5 == 0)
		{
			Vst3HostBase::MidiEvent retriggerOff = note;
			retriggerOff.type = Vst3HostBase::MidiType::NoteOff;
			m_host->queueMidi(retriggerOff);
			m_host->queueMidi(note);
		}
		++block;
		heard = processPeak() > silenceFloor;
		if (!heard)
		{
			QThread::msleep(10);
		}
	}

	Vst3HostBase::MidiEvent off = note;
	off.type = Vst3HostBase::MidiType::NoteOff;
	m_host->queueMidi(off);
	Vst3HostBase::MidiEvent allSoundOff;
	allSoundOff.type = Vst3HostBase::MidiType::ControlChange;
	allSoundOff.channel = 0;
	allSoundOff.data1 = 120;
	allSoundOff.data2 = 0;
	m_host->queueMidi(allSoundOff);
	// A released test note can still have a tail. Drain it before exporting.
	constexpr int maxTailBlocks = 128;
	for (int block = 0; block < maxTailBlocks; ++block)
	{
		if (processPeak() <= silenceFloor)
		{
			break;
		}
	}
	return heard;
}

void Vst3Instrument::showEditor(QWidget* parent)
{
	// Opening without a usable backend would leave an empty window behind
	if (m_host == nullptr || !Vst3EditorWindow::isSupported(m_host.get()))
	{
		return;
	}
	m_editorRequested = true;
	if (!m_editorWindow.isNull())
	{
		m_editorWindow->raiseEditor();
		m_editorWindow->activateEditor();
		return;
	}
	// The editor runs in the plugin's own host process, on the same instance
	// that renders audio, so parameter edits arrive through the host callback
	// set in openPlugin() and no state mirroring is needed.
	m_editorWindow = Vst3EditorWindow::open(m_host.get(), parent,
		displayName());
}




void Vst3Instrument::hideEditor()
{
	m_editorRequested = false;
	if (!m_editorWindow.isNull()) { m_editorWindow->close(); }
}




bool Vst3Instrument::isEditorVisible() const
{
	return m_editorRequested && !m_editorWindow.isNull();
}




bool Vst3Instrument::hasEditor() const
{
	return m_host != nullptr && m_host->hasEditor();
}




bool Vst3Instrument::canUsePresetFiles() const
{
	return m_host != nullptr && !m_classId.isEmpty();
}




bool Vst3Instrument::loadPresetFile(const QString& path, QString* error)
{
	if (m_host == nullptr || m_classId.isEmpty())
	{
		if (error != nullptr) { *error = tr("No VST3 plugin is loaded."); }
		return false;
	}

	Vst3PresetData preset;
	if (!readVst3Preset(path, preset, error))
	{
		return false;
	}

	// A preset of another plugin would be applied as garbage state
	if (!preset.classId.isEmpty()
			&& preset.classId.compare(m_classId, Qt::CaseInsensitive) != 0)
	{
		if (error != nullptr)
		{
			*error = tr("\"%1\" belongs to another VST3 plugin.")
					.arg(QFileInfo(path).fileName());
		}
		return false;
	}

	{
		QMutexLocker locker(&m_mutex);
		if (!m_host->setState(preset.componentState, preset.controllerState))
		{
			if (error != nullptr)
			{
				*error = tr("The plugin rejected the preset.");
			}
			return false;
		}
	}

	m_parameterModels.refreshFromHost();
	// The loaded file no longer corresponds to the listed program.
	setCustomPresetState(true);
	return true;
}




bool Vst3Instrument::savePresetFile(const QString& path, QString* error)
{
	if (m_host == nullptr || m_classId.isEmpty())
	{
		if (error != nullptr) { *error = tr("No VST3 plugin is loaded."); }
		return false;
	}

	Vst3PresetData preset;
	preset.classId = m_classId;
	{
		QMutexLocker locker(&m_mutex);
		preset.componentState = m_host->componentState();
		preset.controllerState = m_host->controllerState();
	}
	if (preset.componentState.isEmpty())
	{
		if (error != nullptr)
		{
			*error = tr("The plugin did not provide any state to save.");
		}
		return false;
	}

	return writeVst3Preset(path, preset, error);
}




QString Vst3Instrument::parameterDisplayString(uint32_t id, double normalised)
{
	return m_host != nullptr
		? m_host->parameterDisplayValue(id, normalised) : QString();
}




void Vst3Instrument::parameterDisplayStrings(
	const std::vector<std::pair<uint32_t, double>>& values)
{
	if (m_host != nullptr && !values.empty())
	{
		m_host->parameterDisplayValues(values);
	}
}




bool Vst3Instrument::canShowEditor() const
{
	return m_host != nullptr && Vst3EditorWindow::isSupported(m_host.get());
}




bool Vst3Instrument::reloadPlugin()
{
	if (m_host == nullptr || m_file.isEmpty() || m_classId.isEmpty())
	{
		return false;
	}
	// A dead host cannot answer a state request; do not block the reload.
	QByteArray component;
	QByteArray controller;
	if (!m_host->hasHostCrashed())
	{
		component = m_host->componentState();
		controller = m_host->controllerState();
	}
	const bool wasVisible = isEditorVisible();
	const QString file = m_file;
	const QString classId = m_classId;
	closePlugin();
	if (!openPlugin(file, classId))
	{
		return false;
	}
	if (!component.isEmpty() || !controller.isEmpty())
	{
		m_host->setState(component, controller);
	}
	m_parameterModels.refreshFromHost();
	if (wasVisible) { showEditor(nullptr); }
	return true;
}




void Vst3Instrument::play(SampleFrame* workingBuffer)
{
	if (workingBuffer == nullptr || Engine::audioEngine() == nullptr)
	{
		return;
	}
	const int frames = Engine::audioEngine()->framesPerPeriod();
	if (frames <= 0)
	{
		return;
	}

	if (!m_mutex.tryLock())
	{
		for (int frame = 0; frame < frames; ++frame)
		{
			workingBuffer[frame][0] = 0.0f;
			workingBuffer[frame][1] = 0.0f;
		}
		return;
	}

	m_parameterModels.queueChanges(frames);
	HostedInstrument::play(workingBuffer);
	m_mutex.unlock();
}

bool Vst3Instrument::handleMidiEvent(const MidiEvent& event,
	const TimePos& time, f_cnt_t offset)
{
	Q_UNUSED(time);
	QMutexLocker locker(&m_mutex);
	if (m_host == nullptr)
	{
		return false;
	}

	if (event.type() == MidiProgramChange
		&& handleHostedProgramChange(event.program()))
	{
		return true;
	}

	Vst3HostBase::MidiEvent midi;
	midi.sampleOffset = static_cast<int>(offset);
	midi.channel = std::clamp<int>(event.channel(), 0, 15);

	switch (event.type())
	{
	case MidiNoteOn:
		if (event.velocity() == 0)
		{
			midi.type = Vst3HostBase::MidiType::NoteOff;
		}
		else
		{
			midi.type = Vst3HostBase::MidiType::NoteOn;
		}
		midi.data1 = event.key();
		midi.value = static_cast<float>(event.velocity()) / 127.0f;
		break;
	case MidiNoteOff:
		midi.type = Vst3HostBase::MidiType::NoteOff;
		midi.data1 = event.key();
		midi.value = static_cast<float>(event.velocity()) / 127.0f;
		break;
	case MidiControlChange:
		midi.type = Vst3HostBase::MidiType::ControlChange;
		midi.data1 = event.controllerNumber();
		midi.data2 = event.controllerValue();
		break;
	case MidiPitchBend:
		midi.type = Vst3HostBase::MidiType::PitchBend;
		midi.data1 = event.pitchBend() & 0x7F;
		midi.data2 = (event.pitchBend() >> 7) & 0x7F;
		break;
	case MidiChannelPressure:
		midi.type = Vst3HostBase::MidiType::ChannelPressure;
		midi.data1 = event.channelPressure();
		break;
	case MidiKeyPressure:
		midi.type = Vst3HostBase::MidiType::PolyPressure;
		midi.data1 = event.key();
		midi.value = static_cast<float>(event.param(1) & 0x7F) / 127.0f;
		break;
	case MidiProgramChange:
		midi.type = Vst3HostBase::MidiType::ProgramChange;
		midi.data1 = event.program();
		break;
	default:
		return false;
	}

	m_host->queueMidi(midi);
	return true;
}

bool Vst3Instrument::setProgram(int index)
{
	QMutexLocker locker(&m_mutex);
	const bool ok = m_host != nullptr && m_host->setProgram(index);
	if (ok) { setCustomPresetState(false); }
	return ok;
}

bool Vst3Instrument::setUnit(int unitId)
{
	QMutexLocker locker(&m_mutex);
	const bool ok = m_host != nullptr && m_host->selectUnit(unitId);
	if (ok) { setCustomPresetState(false); }
	return ok;
}

void Vst3Instrument::setParameterValue(uint32_t id, double value)
{
	QMutexLocker locker(&m_mutex);
	if (m_host != nullptr)
	{
		m_host->setParameterNormalised(id, value);
	}
}

void Vst3Instrument::saveSettings(QDomDocument& doc, QDomElement& parent)
{
	parent.setAttribute(QStringLiteral("file"), m_file);
	parent.setAttribute(QStringLiteral("class"), m_classId);
	m_parameterModels.saveSettings(doc, parent);
	if (hasCustomPresetState())
	{
		parent.setAttribute(QStringLiteral("custompreset"),
			QStringLiteral("1"));
	}

	if (m_host != nullptr && m_host->isLoaded())
	{
		if (m_host->currentProgram() >= 0)
		{
			parent.setAttribute(QStringLiteral("program"), m_host->currentProgram());
		}
		if (m_host->currentUnit() >= 0)
		{
			parent.setAttribute(QStringLiteral("unit"), m_host->currentUnit());
		}
		const auto component = m_host->componentState();
		const auto controller = m_host->controllerState();
		if (component.isEmpty() && controller.isEmpty())
		{
			if (auto* song = Engine::getSong())
			{
				song->reportPluginSaveFailure();
			}
			qWarning() << "Could not save VST3 instrument state for" << m_file;
		}
		else
		{
			if (!component.isEmpty())
			{
				parent.setAttribute(QStringLiteral("componentstate"),
					QString::fromLatin1(component.toBase64()));
			}
			if (!controller.isEmpty())
			{
				parent.setAttribute(QStringLiteral("controllerstate"),
					QString::fromLatin1(controller.toBase64()));
			}
		}
	}
	else
	{
		if (auto* song = Engine::getSong())
		{
			song->reportPluginSaveFailure();
		}
		qWarning() << "VST3 instrument is not loaded while saving its state:" << m_file;
	}
}

void Vst3Instrument::loadSettings(const QDomElement& parent)
{
	const auto file = parent.attribute(QStringLiteral("file"));
	const auto classId = parent.attribute(QStringLiteral("class"));
	if (!file.isEmpty() && !classId.isEmpty()
		&& (m_host == nullptr || file != m_file || classId != m_classId))
	{
		openPlugin(file, classId);
	}

	if (m_host == nullptr)
	{
		return;
	}

	// Select the program/unit before restoring the state: plugins such as
	// Numa Player reset their loaded sound when a unit is selected, so doing
	// this afterwards would discard the state we just applied.
	if (parent.hasAttribute(QStringLiteral("program")))
	{
		setProgram(parent.attribute(QStringLiteral("program")).toInt());
	}
	if (parent.hasAttribute(QStringLiteral("unit")))
	{
		setUnit(parent.attribute(QStringLiteral("unit")).toInt());
	}

	const auto component = QByteArray::fromBase64(
		parent.attribute(QStringLiteral("componentstate")).toLatin1());
	const auto controller = QByteArray::fromBase64(
		parent.attribute(QStringLiteral("controllerstate")).toLatin1());
	if (!component.isEmpty() || !controller.isEmpty())
	{
		m_host->setState(component, controller);
	}
	m_parameterModels.refreshFromHost();
	m_parameterModels.loadSettings(parent);
	// A saved program attribute means the state matches the program list;
	// an explicitly marked custom state must survive a reload.
	setCustomPresetState(
		parent.attribute(QStringLiteral("custompreset")) == QLatin1String("1")
		|| !parent.hasAttribute(QStringLiteral("program")));
}

QString Vst3Instrument::nodeName() const
{
	return vst3instrument_plugin_descriptor.name;
}

gui::PluginView* Vst3Instrument::instantiateView(QWidget* parent)
{
	return new gui::Vst3InstrumentView(this, parent);
}

extern "C"
{

PLUGIN_EXPORT Plugin* lmms_plugin_main(Model* parent, void* data)
{
	return new Vst3Instrument(static_cast<InstrumentTrack*>(parent),
		static_cast<const Plugin::Descriptor::SubPluginFeatures::Key*>(data));
}

}

} // namespace lmms
