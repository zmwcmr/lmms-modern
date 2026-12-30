/*
 * transport.c - LV2 transport observation plugin for the host tests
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

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <lv2/atom/atom.h>
#include <lv2/core/lv2.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>

#define TRANSPORT_URI "http://lmms.io/lv2/fake-transport"

enum
{
	PORT_IN_L = 0,
	PORT_IN_R = 1,
	PORT_OUT_L = 2,
	PORT_OUT_R = 3,
	PORT_TIME_IN = 4,
	PORT_FREE_WHEELING = 5
};

typedef struct
{
	const float* in[2];
	float* out[2];
	LV2_Atom_Sequence* timeIn;
	const float* freeWheeling;
	const LV2_URID_Map* map;
	LV2_URID atomObject;
	LV2_URID timePosition;
	LV2_URID timeFrame;
	LV2_URID timeBar;
	LV2_URID timeBarBeat;
	LV2_URID timeBeat;
	LV2_URID timeBeatUnit;
	LV2_URID timeBeatsPerBar;
	LV2_URID timeBeatsPerMinute;
	LV2_URID timeSpeed;
} Transport;

static uint32_t readU32(const uint8_t* p)
{
	uint32_t v = 0;
	memcpy(&v, p, sizeof(v));
	return v;
}

static int64_t readI64(const uint8_t* p)
{
	int64_t v = 0;
	memcpy(&v, p, sizeof(v));
	return v;
}

static double readDouble(const uint8_t* p)
{
	double v = 0.0;
	memcpy(&v, p, sizeof(v));
	return v;
}

static float readFloat(const uint8_t* p)
{
	float v = 0.0f;
	memcpy(&v, p, sizeof(v));
	return v;
}

static LV2_Handle instantiate(const LV2_Descriptor* descriptor, double rate,
	const char* bundlePath, const LV2_Feature* const* features)
{
	(void)descriptor;
	(void)rate;
	(void)bundlePath;

	Transport* plugin = (Transport*)calloc(1, sizeof(Transport));
	if (plugin == NULL)
	{
		return NULL;
	}
	for (int i = 0; features != NULL && features[i] != NULL; ++i)
	{
		if (strcmp(features[i]->URI, LV2_URID__map) == 0)
		{
			plugin->map = (const LV2_URID_Map*)features[i]->data;
		}
	}
	if (plugin->map == NULL)
	{
		free(plugin);
		return NULL;
	}
	const LV2_URID_Map* map = plugin->map;
	plugin->atomObject = map->map(map->handle, LV2_ATOM__Object);
	plugin->timePosition = map->map(map->handle, LV2_TIME__Position);
	plugin->timeFrame = map->map(map->handle, LV2_TIME__frame);
	plugin->timeBar = map->map(map->handle, LV2_TIME__bar);
	plugin->timeBarBeat = map->map(map->handle, LV2_TIME__barBeat);
	plugin->timeBeat = map->map(map->handle, LV2_TIME__beat);
	plugin->timeBeatUnit = map->map(map->handle, LV2_TIME__beatUnit);
	plugin->timeBeatsPerBar = map->map(map->handle, LV2_TIME__beatsPerBar);
	plugin->timeBeatsPerMinute =
		map->map(map->handle, LV2_TIME__beatsPerMinute);
	plugin->timeSpeed = map->map(map->handle, LV2_TIME__speed);
	return plugin;
}

static void connect_port(LV2_Handle instance, uint32_t port, void* data)
{
	Transport* plugin = (Transport*)instance;
	switch (port)
	{
		case PORT_IN_L: plugin->in[0] = (const float*)data; break;
		case PORT_IN_R: plugin->in[1] = (const float*)data; break;
		case PORT_OUT_L: plugin->out[0] = (float*)data; break;
		case PORT_OUT_R: plugin->out[1] = (float*)data; break;
		case PORT_TIME_IN:
			plugin->timeIn = (LV2_Atom_Sequence*)data;
			break;
		case PORT_FREE_WHEELING:
			plugin->freeWheeling = (const float*)data;
			break;
		default: break;
	}
}

static void activate(LV2_Handle instance)
{
	(void)instance;
}

static void deactivate(LV2_Handle instance)
{
	(void)instance;
}

static void run(LV2_Handle instance, uint32_t frames)
{
	Transport* plugin = (Transport*)instance;
	for (uint32_t i = 0; i < frames; ++i)
	{
		if (plugin->out[0] != NULL) { plugin->out[0][i] = 0.0f; }
		if (plugin->out[1] != NULL) { plugin->out[1][i] = 0.0f; }
	}
	(void)plugin->in;

	double frame = 0.0;
	double beat = 0.0;
	double barBeat = 0.0;
	double bar = 0.0;
	double bpm = 0.0;
	double speed = 0.0;
	double beatUnit = 0.0;
	double beatsPerBar = 0.0;
	int64_t stamp = -1;
	int found = 0;
	int properties = 0;

	if (plugin->timeIn != NULL
		&& plugin->timeIn->atom.size >= sizeof(LV2_Atom_Sequence_Body))
	{
		const uint8_t* sequence = (const uint8_t*)plugin->timeIn;
		const uint8_t* cursor = sequence + sizeof(LV2_Atom)
			+ sizeof(LV2_Atom_Sequence_Body);
		const uint8_t* end = cursor
			+ (plugin->timeIn->atom.size - sizeof(LV2_Atom_Sequence_Body));
		while (cursor + sizeof(LV2_Atom_Event) <= end)
		{
			const LV2_Atom_Event* event = (const LV2_Atom_Event*)cursor;
			const size_t bodySize = event->body.size;
			if (bodySize > (size_t)(end - cursor) - sizeof(LV2_Atom_Event))
			{
				break;
			}
			const size_t total = sizeof(LV2_Atom_Event) + bodySize;
			const size_t aligned = (total + 7u) & ~(size_t)7u;
			if (cursor + aligned > end)
			{
				break;
			}
			if (event->body.type == plugin->atomObject && bodySize >= 8
				&& readU32(cursor + sizeof(LV2_Atom_Event) + 4)
					== plugin->timePosition)
			{
				const uint8_t* payload = cursor + sizeof(LV2_Atom_Event);
				const uint8_t* payloadEnd = payload + bodySize;
				const uint8_t* p = payload + 8;
				found = 1;
				stamp = event->time.frames;
				while (p + 16 <= payloadEnd)
				{
					const LV2_URID key = readU32(p);
					const uint32_t size = readU32(p + 8);
					const uint8_t* value = p + 16;
					if (size > (size_t)(payloadEnd - value))
					{
						break;
					}
					if (key == plugin->timeFrame && size == 8)
					{
						frame = (double)readI64(value);
					}
					else if (key == plugin->timeBar && size == 8)
					{
						bar = (double)readI64(value);
					}
					else if (key == plugin->timeBarBeat && size == 4)
					{
						barBeat = (double)readFloat(value);
					}
					else if (key == plugin->timeBeat && size == 8)
					{
						beat = readDouble(value);
					}
					else if (key == plugin->timeBeatUnit && size == 4)
					{
						beatUnit = (double)(int32_t)readU32(value);
					}
					else if (key == plugin->timeBeatsPerBar && size == 4)
					{
						beatsPerBar = (double)readFloat(value);
					}
					else if (key == plugin->timeBeatsPerMinute && size == 4)
					{
						bpm = (double)readFloat(value);
					}
					else if (key == plugin->timeSpeed && size == 4)
					{
						speed = (double)readFloat(value);
					}
					++properties;
					const size_t consumed =
						(size_t)(value - payload) + size;
					p = payload + ((consumed + 7u) & ~(size_t)7u);
				}
			}
			cursor += aligned;
		}
	}

	if (frames >= 13 && plugin->out[0] != NULL)
	{
		float* out = plugin->out[0];
		out[0] = (float)frame;
		out[1] = (float)beat;
		out[2] = (float)barBeat;
		out[3] = (float)bpm;
		out[4] = (float)bar;
		out[5] = (float)beatUnit;
		out[6] = (float)beatsPerBar;
		out[7] = (float)speed;
		out[8] = (float)stamp;
		out[9] = plugin->freeWheeling != NULL ? *plugin->freeWheeling : 0.0f;
		out[10] = found != 0 ? 1.0f : 0.0f;
		out[11] = (float)properties;
		out[12] = 4242.0f;
	}
}

static void cleanup(LV2_Handle instance)
{
	free(instance);
}

static const void* extension_data(const char* uri)
{
	(void)uri;
	return NULL;
}

static const LV2_Descriptor descriptor = {
	TRANSPORT_URI,
	instantiate,
	connect_port,
	activate,
	run,
	deactivate,
	cleanup,
	extension_data
};

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index)
{
	return index == 0 ? &descriptor : NULL;
}
