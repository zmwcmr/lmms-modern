/*
 * HostedEffect.h - generic Effect wrapper for a PluginHost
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

#ifndef LMMS_HOSTED_EFFECT_H
#define LMMS_HOSTED_EFFECT_H

#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "Effect.h"
#include "EffectControls.h"
#include "HostedPluginModels.h"
#include "PluginHost.h"
#include "lmms_export.h"

namespace lmms
{

/*! EffectControls for HostedEffect. It owns one FloatModel per parameter and
 *  stores the plugin state next to the models in the effect XML.
 *
 *  The view is intentionally not implemented yet; editor hosting is a later
 *  stage. Existing format plugins keep their own views.
 */
class LMMS_EXPORT HostedEffectControls : public EffectControls
{
public:
	HostedEffectControls(Effect* effect, PluginHost* host);
	~HostedEffectControls() override = default;

	void initializeModels();
	void saveSettings(QDomDocument& doc, QDomElement& element) override;
	void loadSettings(const QDomElement& element) override;

	QString nodeName() const override { return QStringLiteral("hostedeffect"); }
	int controlCount() override
	{
		return std::max(m_models.count(), m_createView ? 1 : 0);
	}
	gui::EffectControlDialog* createView() override
	{
		return m_createView ? m_createView() : nullptr;
	}

	//! Format-specific view factory. Without it the effect has no dialog.
	void setCreateViewCallback(
		std::function<gui::EffectControlDialog*()> callback)
	{
		m_createView = std::move(callback);
	}

	HostedPluginModels& parameterModels() { return m_models; }
	const HostedPluginModels& parameterModels() const { return m_models; }

private:
	PluginHost* m_host;
	HostedPluginModels m_models;
	std::function<gui::EffectControlDialog*()> m_createView;
};

/*! Effect wrapper that owns a PluginHost.
 *
 *  Format plugins subclass this, create the host in their constructor and
 *  call initializeModels() after loading. The base handles the audio block,
 *  parameters, latency and the generic state representation.
 */
class LMMS_EXPORT HostedEffect : public Effect
{
public:
	HostedEffect(const Descriptor* descriptor, Model* parent,
		const Descriptor::SubPluginFeatures::Key* key,
		std::unique_ptr<PluginHost> host);
	~HostedEffect() override = default;

	ProcessStatus processImpl(SampleFrame* buffer,
		const f_cnt_t frames) override;

	EffectControls* controls() override { return &m_controls; }
	f_cnt_t latency() const override;
	bool supportsSidechain() const override
	{
		return m_host != nullptr && m_host->inputBuses().size() > 1;
	}
	//! Plugin input bus (1-based) that receives the mixer sidechain.
	int sidechainBus() const
	{
		return m_sidechainBus.load(std::memory_order_relaxed);
	}
	void setSidechainBus(int bus)
	{
		m_sidechainBus.store(bus, std::memory_order_relaxed);
	}
	bool supportsMultiOutput() const override
	{
		return m_host != nullptr && m_host->outputBuses().size() > 1;
	}
	//! Plugin output bus (1-based) routed to the mixer's extra output.
	int secondaryOutputBus() const
	{
		return m_secondaryOutputBus.load(std::memory_order_relaxed);
	}
	void setSecondaryOutputBus(int bus)
	{
		m_secondaryOutputBus.store(std::max(1, bus),
			std::memory_order_relaxed);
	}
	double secondaryOutputGain() const
	{
		return m_secondaryGain.load(std::memory_order_relaxed);
	}
	void setSecondaryOutputGain(double gain)
	{
		m_secondaryGain.store(std::clamp(gain, 0.0, 4.0),
			std::memory_order_relaxed);
	}

	void initializeModels();

	//! Skip DSP while keeping the plugin and its state loaded.
	bool isBypassed() const
	{
		return m_bypassed.load(std::memory_order_relaxed);
	}
	void setBypassed(bool bypassed)
	{
		m_bypassed.store(bypassed, std::memory_order_relaxed);
	}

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

	//! Re-read parameter models after loading host state.
	virtual void refreshParametersFromHost();

	PluginHost* host() const { return m_host.get(); }
	HostedEffectControls& hostedControls() { return m_controls; }
	bool isPluginLoaded() const override;

private:
	void reconfigureHostForAudioDevice();

	std::unique_ptr<PluginHost> m_host;
	HostedEffectControls m_controls;
	std::vector<float> m_inputLeft;
	std::vector<float> m_inputRight;
	std::vector<float> m_sidechainLeft;
	std::vector<float> m_sidechainRight;
	std::vector<float> m_silenceLeft;
	std::vector<float> m_silenceRight;
	std::vector<PluginBusInfo> m_inputBusInfo;
	std::vector<PluginBusInfo> m_outputBusInfo;
	std::vector<std::array<float*, 2>> m_outputChannels;
	std::vector<PluginBusBlock> m_outputBusBlocks;
	std::vector<PluginBusBlock> m_inputBusBlocks;
	std::atomic<int> m_sidechainBus{1};
	std::vector<std::vector<float>> m_outputBusLeft;
	std::vector<std::vector<float>> m_outputBusRight;
	std::atomic<int> m_secondaryOutputBus{1};
	std::atomic<double> m_secondaryGain{1.0};
	PluginTransportInfo m_lastTransport;
	bool m_transportKnown = false;
	std::atomic<bool> m_bypassed{false};
	std::array<PluginStateBlob, 2> m_snapshots;
	std::array<bool, 2> m_hasSnapshot{};
	bool m_customPresetState = false;
};

} // namespace lmms

#endif // LMMS_HOSTED_EFFECT_H
