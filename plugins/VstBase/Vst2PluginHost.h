/*
 * Vst2PluginHost.h - PluginHost adapter for VST2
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

#ifndef LMMS_VST2_PLUGIN_HOST_H
#define LMMS_VST2_PLUGIN_HOST_H

#include <functional>
#include <memory>
#include <atomic>
#include <vector>

#include <QStringList>

#include "PluginHost.h"
#include "SampleFrame.h"
#include "vstbase_export.h"

namespace lmms
{

class VstPlugin;
struct ParameterEvent;

/*! PluginHost adapter for the remote VST2 host.
 *
 *  The adapter owns one VstPlugin, which in turn owns the platform-specific
 *  host process (native 64-bit, 32-bit Wine, ...). Parameter IDs are the flat
 *  VST program parameter indices. The values are cached from the parameter
 *  dump so the audio thread never performs a synchronous plugin round-trip;
 *  changes made inside the plugin UI are picked up on the next state or
 *  program refresh.
 */
class VSTBASE_EXPORT Vst2PluginHost : public PluginHost
{
public:
	Vst2PluginHost();
	~Vst2PluginHost() override;

	PluginFormat format() const override;
	PluginHostCapabilities capabilities() const override;
	bool isProcessIsolated() const override { return true; }

	//! Optional factory for subclasses of VstPlugin (Vestige uses one to
	//! provide its MDI subwindow editor).
	using PluginFactory = std::function<std::unique_ptr<VstPlugin>(const QString&)>;
	void setPluginFactory(PluginFactory factory) { m_factory = std::move(factory); }
	VstPlugin* nativePlugin() const { return m_plugin.get(); }

	bool load(const PluginLoadRequest& request,
		QString* error = nullptr) override;
	void unload() override;
	bool isLoaded() const override;

	bool hasHostCrashed() const override;
	QString hostCrashMessage() const override;
	void clearHostCrash() override;

	std::vector<PluginBusInfo> inputBuses() const override;
	std::vector<PluginBusInfo> outputBuses() const override;

	const std::vector<PluginParameterInfo>& parameters() const override
	{
		return m_parameters;
	}
	bool setParameter(uint32_t id, double value,
		int sampleOffset = 0) override;
	double parameterValue(uint32_t id) const override;

	void sendMidi(const PluginMidiEvent& event) override;
	bool process(const PluginProcessBlock& block) override;

	int latencySamples() const override;
	void setTempo(double bpm) override;
	void setTransport(const PluginTransportInfo& info) override;

	//! Send a parameter curve; also keeps the cached value in sync.
	void sendParameterEvents(uint32_t id,
		const std::vector<ParameterEvent>& events);
	//! Re-read all parameter values from the plugin dump.
	void refreshParameterValues();
	//! Update the cached value after a plugin-originated change.
	void noteParameterValue(uint32_t id, double value);

	int programCount() const override;
	int currentProgram() const override;
	QString programName(int index) const override;
	bool setProgram(int index) override;

	PluginStateBlob saveState(QString* error = nullptr) override;
	bool loadState(const PluginStateBlob& state,
		QString* error = nullptr) override;

private:
	void rebuildParameters();
	void refreshValues();
	void refreshProgramList() const;
	void ensureBuffers(int frames);

	PluginFactory m_factory;
	std::unique_ptr<VstPlugin> m_plugin;
	//! Crash state copied from the child-process signal so the GUI can read
	//! it without touching m_plugin from another thread.
	std::atomic<bool> m_crashed{false};
	std::atomic<int> m_crashExitCode{0};
	std::vector<PluginParameterInfo> m_parameters;
	std::vector<std::atomic<double>> m_values;
	mutable QStringList m_programNames;
	mutable QString m_programNamesRaw;
	std::vector<SampleFrame> m_inputFrames;
	std::vector<float*> m_outputPointers;
	double m_lastTempo = -1.0;
	QString m_pluginPath;
};

} // namespace lmms

#endif // LMMS_VST2_PLUGIN_HOST_H
