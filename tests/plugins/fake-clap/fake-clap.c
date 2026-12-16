/*
 * fake-clap.c - minimal CLAP plugin used by the host tests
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

#include <clap/clap.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
	ParamGain = 1,
	ParamMix = 2,
	ParamMode = 3,
};

typedef struct fake_plugin
{
	clap_plugin_t plugin;
	const clap_host_t* host;
	const clap_host_thread_check_t* threadCheck;
	double gain;
	double mix;
	double mode;
	bool active;
	bool processing;
	bool hasGui;
	bool restartRequested;
	bool newLatency;
} fake_plugin_t;

static fake_plugin_t* self(const clap_plugin_t* plugin)
{
	return (fake_plugin_t*)plugin->plugin_data;
}

static void apply_event(fake_plugin_t* p, const clap_event_header_t* header)
{
	if (header == NULL || header->space_id != CLAP_CORE_EVENT_SPACE_ID
		|| header->type != CLAP_EVENT_PARAM_VALUE)
	{
		return;
	}
	const clap_event_param_value_t* event = (const clap_event_param_value_t*)header;
	switch (event->param_id)
	{
	case ParamGain: p->gain = event->value; break;
	case ParamMix: p->mix = event->value; break;
	case ParamMode: p->mode = event->value; break;
	default: break;
	}
}

static const void* CLAP_ABI plugin_get_extension(
	const clap_plugin_t* plugin, const char* id);

static bool CLAP_ABI plugin_init(const clap_plugin_t* plugin)
{
	fake_plugin_t* p = self(plugin);
	if (p == NULL || p->host == NULL || p->host->get_extension == NULL)
	{
		return false;
	}
	p->threadCheck = (const clap_host_thread_check_t*)p->host->get_extension(
		p->host, CLAP_EXT_THREAD_CHECK);
	return true;
}

static void CLAP_ABI plugin_destroy(const clap_plugin_t* plugin)
{
	free(self(plugin));
}

static bool CLAP_ABI plugin_activate(const clap_plugin_t* plugin,
	double sampleRate, uint32_t minFrames, uint32_t maxFrames)
{
	fake_plugin_t* p = self(plugin);
	if (sampleRate <= 0.0 || minFrames == 0 || maxFrames < minFrames)
	{
		return false;
	}
	p->active = true;
	p->newLatency = p->restartRequested;
	return true;
}

static void CLAP_ABI plugin_deactivate(const clap_plugin_t* plugin)
{
	self(plugin)->active = false;
}

static bool CLAP_ABI plugin_start_processing(const clap_plugin_t* plugin)
{
	fake_plugin_t* p = self(plugin);
	/* start_processing() is an audio-thread call; fail like a strict
	 * plugin (Surge XT) when the host gets this wrong. */
	if (p->threadCheck != NULL
		&& p->threadCheck->is_audio_thread != NULL
		&& !p->threadCheck->is_audio_thread(p->host))
	{
		return false;
	}
	if (!p->active) { return false; }
	p->processing = true;
	return true;
}

static void CLAP_ABI plugin_stop_processing(const clap_plugin_t* plugin)
{
	self(plugin)->processing = false;
}

static void CLAP_ABI plugin_reset(const clap_plugin_t*)
{
}

static clap_process_status CLAP_ABI plugin_process(
	const clap_plugin_t* plugin, const clap_process_t* process)
{
	fake_plugin_t* p = self(plugin);
	if (p == NULL || process == NULL || !p->processing) { return CLAP_PROCESS_ERROR; }

	if (!p->restartRequested && getenv("LMMS_FAKE_CLAP_LATENCY"))
	{
		p->restartRequested = true;
		p->host->request_restart(p->host);
	}

	if (process->in_events != NULL)
	{
		const uint32_t count = process->in_events->size(process->in_events);
		for (uint32_t i = 0; i < count; ++i)
		{
			apply_event(p, process->in_events->get(process->in_events, i));
		}
	}

	if (process->audio_inputs_count == 0 || process->audio_outputs_count == 0)
	{
		return CLAP_PROCESS_CONTINUE;
	}
	const clap_audio_buffer_t* input = &process->audio_inputs[0];
	clap_audio_buffer_t* output = &process->audio_outputs[0];
	const uint32_t frames = process->frames_count;
	for (uint32_t channel = 0; channel < output->channel_count; ++channel)
	{
		float* out = output->data32 != NULL ? output->data32[channel] : NULL;
		if (out == NULL) { continue; }
		const float* in = input->data32 != NULL
			&& channel < input->channel_count ? input->data32[channel] : NULL;
		const double scale = p->gain * p->mix;
		for (uint32_t frame = 0; frame < frames; ++frame)
		{
			const double sample = in != NULL ? in[frame] : 0.0;
			out[frame] = (float)(sample * scale);
		}
	}
	return CLAP_PROCESS_CONTINUE;
}

static const void* CLAP_ABI plugin_get_extension(
	const clap_plugin_t* plugin, const char* id);

static void CLAP_ABI plugin_on_main_thread(const clap_plugin_t*)
{
}

/* Audio ports */

static bool on_main_thread(const fake_plugin_t* p)
{
	return p == NULL || p->threadCheck == NULL
		|| p->threadCheck->is_main_thread == NULL
		|| p->threadCheck->is_main_thread(p->host);
}

static uint32_t CLAP_ABI ports_count(const clap_plugin_t* plugin, bool)
{
	/* Audio-port queries are main-thread-only. Returning zero on the audio
	 * thread makes a host that still queries them fail the host test. */
	return on_main_thread(self(plugin)) ? 1 : 0;
}

static bool CLAP_ABI ports_get(const clap_plugin_t* plugin, uint32_t index,
	bool isInput, clap_audio_port_info_t* info)
{
	if (!on_main_thread(self(plugin))) { return false; }
	if (index != 0 || info == NULL) { return false; }
	memset(info, 0, sizeof(*info));
	info->id = isInput ? 10 : 11;
	snprintf(info->name, sizeof(info->name), "%s", isInput ? "Input" : "Output");
	info->flags = CLAP_AUDIO_PORT_IS_MAIN;
	info->channel_count = 2;
	info->port_type = CLAP_PORT_STEREO;
	info->in_place_pair = CLAP_INVALID_ID;
	return true;
}

static const clap_plugin_audio_ports_t audioPorts = {
	ports_count,
	ports_get,
};

/* Parameters */

static uint32_t CLAP_ABI params_count(const clap_plugin_t*)
{
	return 3;
}

static bool CLAP_ABI params_info(const clap_plugin_t*, uint32_t index,
	clap_param_info_t* info)
{
	if (info == NULL) { return false; }
	memset(info, 0, sizeof(*info));
	switch (index)
	{
	case 0:
		info->id = ParamGain;
		info->flags = CLAP_PARAM_IS_AUTOMATABLE;
		snprintf(info->name, sizeof(info->name), "%s", "Gain");
		info->min_value = 0.0;
		info->max_value = 2.0;
		info->default_value = 1.0;
		return true;
	case 1:
		info->id = ParamMix;
		info->flags = CLAP_PARAM_IS_AUTOMATABLE;
		snprintf(info->name, sizeof(info->name), "%s", "Mix");
		info->min_value = 0.0;
		info->max_value = 1.0;
		info->default_value = 1.0;
		return true;
	case 2:
		info->id = ParamMode;
		info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_STEPPED;
		snprintf(info->name, sizeof(info->name), "%s", "Mode");
		info->min_value = 0.0;
		info->max_value = 2.0;
		info->default_value = 0.0;
		return true;
	default:
		return false;
	}
}

static bool CLAP_ABI params_value(const clap_plugin_t* plugin, clap_id id,
	double* out)
{
	if (out == NULL) { return false; }
	const fake_plugin_t* p = self(plugin);
	switch (id)
	{
	case ParamGain: *out = p->gain; return true;
	case ParamMix: *out = p->mix; return true;
	case ParamMode: *out = p->mode; return true;
	default: return false;
	}
}

static bool CLAP_ABI params_text(const clap_plugin_t*, clap_id id,
	double value, char* buffer, uint32_t capacity)
{
	if (buffer == NULL || capacity == 0) { return false; }
	switch (id)
	{
	case ParamGain:
		snprintf(buffer, capacity, "%.0f %%", value * 100.0);
		return true;
	case ParamMix:
		snprintf(buffer, capacity, "%.0f %%", value * 100.0);
		return true;
	case ParamMode:
		snprintf(buffer, capacity, "%s",
			value < 0.5 ? "Off" : value < 1.5 ? "A" : "B");
		return true;
	default:
		return false;
	}
}

static bool CLAP_ABI params_value_from_text(const clap_plugin_t*, clap_id id,
	const char* text, double* out)
{
	if (text == NULL || out == NULL) { return false; }
	if (id == ParamMode)
	{
		if (strcmp(text, "Off") == 0) { *out = 0.0; return true; }
		if (strcmp(text, "A") == 0) { *out = 1.0; return true; }
		if (strcmp(text, "B") == 0) { *out = 2.0; return true; }
		return false;
	}
	if (id != ParamGain && id != ParamMix) { return false; }
	char* end = NULL;
	const double value = strtod(text, &end);
	if (end == text) { return false; }
	*out = id == ParamGain ? value / 100.0 : value / 100.0;
	return true;
}

static void CLAP_ABI params_flush(const clap_plugin_t* plugin,
	const clap_input_events_t* in, const clap_output_events_t*)
{
	if (in == NULL) { return; }
	const uint32_t count = in->size(in);
	for (uint32_t i = 0; i < count; ++i)
	{
		apply_event(self(plugin), in->get(in, i));
	}
}

static const clap_plugin_params_t params = {
	params_count,
	params_info,
	params_value,
	params_text,
	params_value_from_text,
	params_flush,
};

/* State */

static bool CLAP_ABI state_save(const clap_plugin_t* plugin,
	const clap_ostream_t* stream)
{
	const fake_plugin_t* p = self(plugin);
	const double values[3] = {p->gain, p->mix, p->mode};
	return stream->write(stream, values, sizeof(values))
		== (int64_t)sizeof(values);
}

static bool CLAP_ABI state_load(const clap_plugin_t* plugin,
	const clap_istream_t* stream)
{
	fake_plugin_t* p = self(plugin);
	double values[3] = {};
	if (stream->read(stream, values, sizeof(values))
		!= (int64_t)sizeof(values))
	{
		return false;
	}
	p->gain = values[0];
	p->mix = values[1];
	p->mode = values[2];
	return true;
}

static const clap_plugin_state_t state = {
	state_save,
	state_load,
};

/* Latency and tail */

static uint32_t CLAP_ABI latency_get(const clap_plugin_t* plugin)
{
	return self(plugin)->newLatency ? 96 : 32;
}

static const clap_plugin_latency_t latency = {latency_get};

static uint32_t CLAP_ABI tail_get(const clap_plugin_t*)
{
	return 64;
}

static const clap_plugin_tail_t tail = {tail_get};

/* GUI: enough for the host lifecycle tests; no real window is created. */

static bool CLAP_ABI gui_is_api_supported(const clap_plugin_t*, const char* api,
	bool)
{
	return api != NULL && strcmp(api, CLAP_WINDOW_API_X11) == 0;
}

static bool CLAP_ABI gui_create(const clap_plugin_t*, const char*, bool)
{
	return true;
}

static void CLAP_ABI gui_destroy(const clap_plugin_t*)
{
}

static bool CLAP_ABI gui_set_scale(const clap_plugin_t*, double)
{
	return true;
}

static bool CLAP_ABI gui_get_size(const clap_plugin_t*, uint32_t* width,
	uint32_t* height)
{
	if (width != NULL) { *width = 320; }
	if (height != NULL) { *height = 200; }
	return true;
}

static bool CLAP_ABI gui_can_resize(const clap_plugin_t*)
{
	return true;
}

static bool CLAP_ABI gui_set_size(const clap_plugin_t*, uint32_t, uint32_t)
{
	return true;
}

static bool CLAP_ABI gui_set_parent(const clap_plugin_t*,
	const clap_window_t*)
{
	return true;
}

static bool CLAP_ABI gui_show(const clap_plugin_t*)
{
	return true;
}

static bool CLAP_ABI gui_hide(const clap_plugin_t*)
{
	return true;
}

static const clap_plugin_gui_t gui = {
	.is_api_supported = gui_is_api_supported,
	.create = gui_create,
	.destroy = gui_destroy,
	.set_scale = gui_set_scale,
	.get_size = gui_get_size,
	.can_resize = gui_can_resize,
	.set_size = gui_set_size,
	.set_parent = gui_set_parent,
	.show = gui_show,
	.hide = gui_hide,
};

static const void* CLAP_ABI plugin_get_extension(
	const clap_plugin_t* plugin, const char* id)
{
	if (id == NULL) { return NULL; }
	if (strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0) { return &audioPorts; }
	if (strcmp(id, CLAP_EXT_PARAMS) == 0) { return &params; }
	if (strcmp(id, CLAP_EXT_STATE) == 0) { return &state; }
	if (strcmp(id, CLAP_EXT_LATENCY) == 0) { return &latency; }
	if (strcmp(id, CLAP_EXT_TAIL) == 0) { return &tail; }
	if (strcmp(id, CLAP_EXT_GUI) == 0 && self(plugin)->hasGui)
	{
		return &gui;
	}
	return NULL;
}

/* Factory */

static const char* const instrumentFeatures[] = {
	CLAP_PLUGIN_FEATURE_INSTRUMENT,
	CLAP_PLUGIN_FEATURE_SYNTHESIZER,
	NULL,
};

static const char* const effectFeatures[] = {
	CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
	CLAP_PLUGIN_FEATURE_STEREO,
	NULL,
};

static const clap_plugin_descriptor_t instrumentDescriptor = {
	.clap_version = CLAP_VERSION_INIT,
	.id = "org.lmms.fake.instrument",
	.name = "Fake CLAP Instrument",
	.vendor = "LMMS Tests",
	.url = "https://lmms.io",
	.manual_url = "",
	.support_url = "",
	.version = "1.0.0",
	.description = "Instrument used by the CLAP host tests",
	.features = instrumentFeatures,
};

static const clap_plugin_descriptor_t effectDescriptor = {
	.clap_version = CLAP_VERSION_INIT,
	.id = "org.lmms.fake.effect",
	.name = "Fake CLAP Effect",
	.vendor = "LMMS Tests",
	.url = "https://lmms.io",
	.manual_url = "",
	.support_url = "",
	.version = "1.0.0",
	.description = "Effect used by the CLAP host tests",
	.features = effectFeatures,
};

static uint32_t CLAP_ABI factory_count(const clap_plugin_factory_t*)
{
	return 2;
}

static const clap_plugin_descriptor_t* CLAP_ABI factory_descriptor(
	const clap_plugin_factory_t*, uint32_t index)
{
	if (index == 0) { return &instrumentDescriptor; }
	if (index == 1) { return &effectDescriptor; }
	return NULL;
}

static const clap_plugin_t* CLAP_ABI factory_create(
	const clap_plugin_factory_t*, const clap_host_t* host, const char* id)
{
	const clap_plugin_descriptor_t* descriptor = NULL;
	if (id != NULL && strcmp(id, instrumentDescriptor.id) == 0)
	{
		descriptor = &instrumentDescriptor;
	}
	else if (id != NULL && strcmp(id, effectDescriptor.id) == 0)
	{
		descriptor = &effectDescriptor;
	}
	else
	{
		return NULL;
	}

	fake_plugin_t* p = (fake_plugin_t*)calloc(1, sizeof(*p));
	if (p == NULL) { return NULL; }
	p->plugin.plugin_data = p;
	p->plugin.desc = descriptor;
	p->plugin.init = plugin_init;
	p->plugin.destroy = plugin_destroy;
	p->plugin.activate = plugin_activate;
	p->plugin.deactivate = plugin_deactivate;
	p->plugin.start_processing = plugin_start_processing;
	p->plugin.stop_processing = plugin_stop_processing;
	p->plugin.reset = plugin_reset;
	p->plugin.process = plugin_process;
	p->plugin.get_extension = plugin_get_extension;
	p->plugin.on_main_thread = plugin_on_main_thread;
	p->host = host;
	p->gain = 1.0;
	p->mix = 1.0;
	p->mode = 0.0;
	p->hasGui = descriptor == &instrumentDescriptor;
	return &p->plugin;
}

static const clap_plugin_factory_t factory = {
	factory_count,
	factory_descriptor,
	factory_create,
};

/* Entry */

static bool CLAP_ABI entry_init(const char*)
{
	return true;
}

static void CLAP_ABI entry_deinit(void)
{
}

static const void* CLAP_ABI entry_get_factory(const char* factoryId)
{
	if (factoryId != NULL
		&& strcmp(factoryId, CLAP_PLUGIN_FACTORY_ID) == 0)
	{
		return &factory;
	}
	return NULL;
}

CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
	.clap_version = CLAP_VERSION_INIT,
	.init = entry_init,
	.deinit = entry_deinit,
	.get_factory = entry_get_factory,
};
