/*
 * HostedInstrument.h - generic Instrument wrapper for a PluginHost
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

#ifndef LMMS_HOSTED_INSTRUMENT_H
#define LMMS_HOSTED_INSTRUMENT_H

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "HostedPluginModels.h"
#include "Instrument.h"
#include "PluginHost.h"
#include "lmms_export.h"

namespace lmms
{

/*! Instrument wrapper that owns a PluginHost.
 *
 *  Format plugins subclass this, create the host in their constructor and
 *  call initializeModels() after loading. The base class handles the audio
 *  block, MIDI forwarding, latency, parameter models and a generic state
 *  representation; subclasses override the XML methods when they must keep a
 *  legacy project format (Vestige, VST3, LV2).
 */
class LMMS_EXPORT HostedInstrument : public Instrument
{
public:
	HostedInstrument(InstrumentTrack* instrumentTrack,
		const Descriptor* descriptor,
		const Descriptor::SubPluginFeatures::Key* key,
		std::unique_ptr<PluginHost> host,
		Flags flags = Flag::NoFlags);
	~HostedInstrument() override;

	void play(SampleFrame* workingBuffer) override;
	bool supportsMultiOutput() const override;
	void setOutputBusBuffer(int bus, AudioBuffer* buffer) override;
	bool handleMidiEvent(const MidiEvent& event,
		const TimePos& time = TimePos(), f_cnt_t offset = 0) override;

	void saveSettings(QDomDocument& doc, QDomElement& parent) override;
	void loadSettings(const QDomElement& parent) override;

	f_cnt_t latency() const override;
	QString nodeName() const override;
	bool isPluginLoaded() const override;
	gui::PluginView* instantiateView(QWidget*) override { return nullptr; }

	//! Build the parameter models; call after the host is loaded.
	void initializeModels();

	//! Skip DSP while keeping the plugin and its state loaded.
	bool isBypassed() const { return m_bypassed.load(std::memory_order_relaxed); }
	void setBypassed(bool bypassed)
	{
		m_bypassed.store(bypassed, std::memory_order_relaxed);
	}

	//! Number of output buses reported by the plugin (>= 1).
	int outputBusCount() const;
	//! Plugin output bus routed to the track's second mixer output.
	//! -1 disables the extra output.
	int secondaryOutputBus() const;
	void setSecondaryOutputBus(int bus);
	double secondaryOutputGain() const
	{
		return m_secondaryGain.load(std::memory_order_relaxed);
	}
	void setSecondaryOutputGain(double gain);

	//! A/B state snapshots for the current session.
	bool storeSnapshot(int slot);
	bool recallSnapshot(int slot);
	bool hasSnapshot(int slot) const;

	//! True when the current state came from a preset file or a project
	//! state, i.e. it does not correspond to the listed program.
	bool hasCustomPresetState() const { return m_customPresetState; }
	void setCustomPresetState(bool custom) { m_customPresetState = custom; }

	//! Save the current state as the default for new instances.
	bool saveAsDefault(QString* error = nullptr);
	//! Load the default state if one was saved (call after loading the plugin).
	bool applyDefaultState();
	//! Absolute paths found in the state that no longer exist (heuristic).
	QStringList missingExternalResources() const;
	//! Replace an absolute path in the saved state and reload it.
	bool relocateExternalResource(const QString& oldPath,
		const QString& newPath, QString* error = nullptr);

	PluginHost* host() const { return m_host.get(); }
	HostedPluginModels& parameterModels() { return m_models; }
	const HostedPluginModels& parameterModels() const { return m_models; }

protected:
	//! Re-read the plugin bus layout after loading or reloading it.
	void refreshOutputBusLayout();
	void saveHostState(QDomDocument& doc, QDomElement& parent) const;
	void loadHostState(const QDomElement& parent);
	//! Route a MIDI Program Change to the host program list when available.
	//! Returns false when the event must go to the plugin as MIDI instead.
	bool handleHostedProgramChange(int program);

private:
	void reconfigureHostForAudioDevice();
	void applyPendingProgramChange();
	std::atomic<int> m_pendingProgramChange{-1};


	std::unique_ptr<PluginHost> m_host;
	HostedPluginModels m_models;
	struct OutputBusStorage
	{
		std::vector<std::vector<float>> channels;
		std::vector<float*> pointers;
		int channelCount = 0;
	};
	std::vector<float> m_outputLeft;
	std::vector<float> m_outputRight;
	//! Storage for buses 1..N-1; bus 0 uses m_outputLeft/Right.
	std::vector<OutputBusStorage> m_outputBusStorage;
	std::vector<PluginBusBlock> m_outputBusBlocks;
	//! [bus] -> buffer owned by the track's AudioBusHandle
	std::vector<AudioBuffer*> m_outputBusBuffers;
	std::atomic<bool> m_bypassed{false};
	std::array<PluginStateBlob, 2> m_snapshots;
	std::array<bool, 2> m_hasSnapshot{};
	bool m_customPresetState = false;
	mutable std::atomic<int> m_outputBusCount{1};
	std::atomic<int> m_secondaryBusIndex{-1};
	std::atomic<double> m_secondaryGain{1.0};
	mutable std::atomic<bool> m_outputBusLayoutKnown{false};
	//! Protects the output-bus vectors against GUI-triggered layout refresh.
	//! The audio thread only uses try_lock and skips the block on contention.
	mutable std::recursive_mutex m_layoutMutex;
	PluginTransportInfo m_lastTransport;
	bool m_transportKnown = false;
};

} // namespace lmms

#endif // LMMS_HOSTED_INSTRUMENT_H
