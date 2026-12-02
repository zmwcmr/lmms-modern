/*
 * ClapPluginHost.cpp - minimal CLAP PluginHost adapter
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

#include "ClapPluginHost.h"

#ifdef LMMS_HAVE_CLAP

#include <dlfcn.h>

#include <clap/clap.h>

#include <algorithm>
#include <cstring>

namespace lmms
{

namespace
{

const void* CLAP_ABI hostGetExtension(const clap_host*, const char*)
{
	return nullptr;
}

void CLAP_ABI hostRequestRestart(const clap_host*) {}
void CLAP_ABI hostRequestProcess(const clap_host*) {}
void CLAP_ABI hostRequestCallback(const clap_host*) {}

} // namespace




ClapPluginHost::ClapPluginHost() = default;

ClapPluginHost::~ClapPluginHost()
{
	unload();
}




clap_host* ClapPluginHost::ensureHost()
{
	if (m_host != nullptr) { return m_host.get(); }
	m_host = std::make_unique<clap_host>();
	std::memset(m_host.get(), 0, sizeof(clap_host));
	m_host->clap_version = CLAP_VERSION_INIT;
	m_host->host_data = this;
	m_host->name = "LMMS";
	m_host->vendor = "LMMS";
	m_host->url = "https://lmms.io";
	m_host->version = "1.0";
	m_host->get_extension = hostGetExtension;
	m_host->request_restart = hostRequestRestart;
	m_host->request_process = hostRequestProcess;
	m_host->request_callback = hostRequestCallback;
	return m_host.get();
}




PluginFormat ClapPluginHost::format() const
{
	return PluginFormat::Clap;
}

PluginHostCapabilities ClapPluginHost::capabilities() const
{
	PluginHostCapabilities capabilities;
	capabilities.hasEditor = false;
	capabilities.supportsPrograms = false;
	capabilities.supportsUnits = false;
	capabilities.sampleAccurateParameters = true;
	capabilities.supportsMidiOut = false;
	capabilities.multipleBuses = false;
	capabilities.parameterKind = PluginParameterKind::FlatIndex;
	capabilities.stateKind = PluginStateKind::Chunk;
	return capabilities;
}




bool ClapPluginHost::load(const PluginLoadRequest& request,
	QString* error)
{
	unload();
	if (request.path.isEmpty() || request.classId.isEmpty())
	{
		if (error) { *error = QStringLiteral("No CLAP bundle or class ID."); }
		return false;
	}
	m_library = dlopen(request.path.toUtf8().constData(),
		RTLD_NOW | RTLD_LOCAL);
	if (m_library == nullptr)
	{
		if (error) { *error = QString::fromLocal8Bit(dlerror()); }
		return false;
	}
	m_entry = static_cast<const clap_plugin_entry*>(
		dlsym(m_library, "clap_entry"));
	if (m_entry == nullptr || m_entry->init == nullptr
		|| m_entry->get_factory == nullptr)
	{
		if (error) { *error = QStringLiteral("Bundle has no clap_entry."); }
		unload();
		return false;
	}
	if (!m_entry->init(request.path.toUtf8().constData()))
	{
		if (error) { *error = QStringLiteral("clap_entry.init() failed."); }
		unload();
		return false;
	}
	const auto* factory = static_cast<const clap_plugin_factory*>(
		m_entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
	if (factory == nullptr || factory->create_plugin == nullptr)
	{
		if (error) { *error = QStringLiteral("No CLAP plugin factory."); }
		unload();
		return false;
	}
	m_sampleRate = request.sampleRate > 0.0 ? request.sampleRate : 44100.0;
	m_maxBlockSize = std::max(1, request.maxBlockSize);
	m_plugin = factory->create_plugin(factory, ensureHost(),
		request.classId.toUtf8().constData());
	if (m_plugin == nullptr)
	{
		if (error) { *error = QStringLiteral("CLAP create_plugin() failed."); }
		unload();
		return false;
	}
	if (m_plugin->init != nullptr && !m_plugin->init(m_plugin))
	{
		if (error) { *error = QStringLiteral("CLAP plugin init() failed."); }
		unload();
		return false;
	}
	if (m_plugin->activate != nullptr)
	{
		m_active = m_plugin->activate(m_plugin, m_sampleRate, 1,
			static_cast<uint32_t>(m_maxBlockSize));
	}
	if (m_active && m_plugin->start_processing != nullptr)
	{
		m_plugin->start_processing(m_plugin);
	}
	return true;
}




void ClapPluginHost::unload()
{
	if (m_plugin != nullptr)
	{
		if (m_active && m_plugin->stop_processing != nullptr)
		{
			m_plugin->stop_processing(m_plugin);
		}
		if (m_active && m_plugin->deactivate != nullptr)
		{
			m_plugin->deactivate(m_plugin);
		}
		if (m_plugin->destroy != nullptr) { m_plugin->destroy(m_plugin); }
		m_plugin = nullptr;
	}
	if (m_entry != nullptr && m_entry->deinit != nullptr)
	{
		m_entry->deinit();
	}
	if (m_library != nullptr)
	{
		dlclose(m_library);
		m_library = nullptr;
	}
	m_entry = nullptr;
	m_active = false;
	m_parameters.clear();
}




bool ClapPluginHost::isLoaded() const
{
	return m_plugin != nullptr;
}




bool ClapPluginHost::setParameter(uint32_t, double, int)
{
	return false;
}

double ClapPluginHost::parameterValue(uint32_t) const
{
	return 0.0;
}

void ClapPluginHost::sendMidi(const PluginMidiEvent&)
{
}




bool ClapPluginHost::process(const PluginProcessBlock& block)
{
	if (m_plugin == nullptr || m_plugin->process == nullptr
		|| block.frames <= 0 || block.outputs == nullptr
		|| block.outputChannels <= 0)
	{
		return false;
	}
	const auto* ports = static_cast<const clap_plugin_audio_ports*>(
		m_plugin->get_extension != nullptr
			? m_plugin->get_extension(m_plugin, CLAP_EXT_AUDIO_PORTS)
			: nullptr);
	if (ports == nullptr || ports->get == nullptr) { return false; }

	clap_audio_buffer input = {};
	clap_audio_buffer output = {};
	clap_audio_port_info info = {};
	if (ports->count(m_plugin, false) > 0
		&& ports->get(m_plugin, 0, false, &info)
		&& block.inputs != nullptr && block.inputChannels > 0)
	{
		input.data32 = const_cast<float**>(block.inputs);
		input.channel_count = static_cast<uint32_t>(
			std::min(block.inputChannels, static_cast<int>(info.channel_count)));
	}
	if (!ports->get(m_plugin, 0, true, &info)) { return false; }
	output.data32 = const_cast<float**>(block.outputs);
	output.channel_count = static_cast<uint32_t>(
		std::min(block.outputChannels, static_cast<int>(info.channel_count)));

	clap_process process = {};
	process.frames_count = static_cast<uint32_t>(block.frames);
	process.steady_time = -1;
	process.audio_inputs = &input;
	process.audio_inputs_count = block.inputs != nullptr ? 1 : 0;
	process.audio_outputs = &output;
	process.audio_outputs_count = 1;
	return m_plugin->process(m_plugin, &process)
		== CLAP_PROCESS_CONTINUE;
}




PluginStateBlob ClapPluginHost::saveState(QString*)
{
	return {};
}

bool ClapPluginHost::loadState(const PluginStateBlob&, QString*)
{
	return false;
}

} // namespace lmms

#else

namespace lmms
{

ClapPluginHost::ClapPluginHost() = default;
ClapPluginHost::~ClapPluginHost() = default;
PluginFormat ClapPluginHost::format() const { return PluginFormat::Clap; }
PluginHostCapabilities ClapPluginHost::capabilities() const { return {}; }
bool ClapPluginHost::load(const PluginLoadRequest&, QString*) { return false; }
void ClapPluginHost::unload() {}
bool ClapPluginHost::isLoaded() const { return false; }
bool ClapPluginHost::setParameter(uint32_t, double, int) { return false; }
double ClapPluginHost::parameterValue(uint32_t) const { return 0.0; }
void ClapPluginHost::sendMidi(const PluginMidiEvent&) {}
bool ClapPluginHost::process(const PluginProcessBlock&) { return false; }
PluginStateBlob ClapPluginHost::saveState(QString*) { return {}; }
bool ClapPluginHost::loadState(const PluginStateBlob&, QString*) { return false; }

} // namespace lmms

#endif
