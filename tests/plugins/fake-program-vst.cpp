/*
 * fake-program-vst.cpp - minimal VST2 instrument with changeable programs
 *
 * Used to verify host <-> plugin program index and program list synchronisation.
 */

#include <aeffectx.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

namespace
{

audioMasterCallback g_host = nullptr;
AEffect g_effect{};
int g_currentProgram = 0;
int g_programRevision = 0;

const char* programNameAt(int index)
{
	static const char* const initial[] = { "Init", "Bass", "Pad" };
	static const char* const revised[] = { "Init", "Lead", "Pad", "Keys" };
	const int count = g_programRevision == 0 ? 3 : 4;
	if (index < 0 || index >= count)
	{
		return nullptr;
	}
	return g_programRevision == 0 ? initial[index] : revised[index];
}

void processReplacing(AEffect*, float** /*inputs*/, float** outputs, int32_t frames)
{
	if (outputs)
	{
		for (int channel = 0; channel < 2; ++channel)
		{
			if (outputs[channel])
			{
				std::memset(outputs[channel], 0, sizeof(float) * frames);
			}
		}
	}
}

intptr_t VST_CALL_CONV dispatcher(AEffect*, int32_t opcode, int32_t index,
	intptr_t value, void* ptr, float)
{
	switch (opcode)
	{
	case effOpen:
	case effSetSampleRate:
	case effSetBlockSize:
	case effMainsChanged:
	case effEditClose:
		return 0;
	case effGetVstVersion:
		return 2400;
	case effGetProgram:
		return g_currentProgram;
	case effSetProgram:
	{
		const int requested = static_cast<int>(value);
		g_currentProgram = std::clamp(requested, 0, 2);
		if (g_currentProgram == 2 && g_programRevision == 0)
		{
			g_programRevision = 1;
			g_effect.numPrograms = 4;
			if (g_host != nullptr)
			{
				g_host(&g_effect, audioMasterUpdateDisplay, 0, 0,
					nullptr, 0.0f);
			}
		}
		return 0;
	}
	case effGetProgramName:
	{
		if (ptr == nullptr)
		{
			return 0;
		}
		const char* const name = programNameAt(g_currentProgram);
		if (name != nullptr)
		{
			std::strncpy(static_cast<char*>(ptr), name, 23);
			static_cast<char*>(ptr)[23] = 0;
		}
		return 0;
	}
	case effGetProgramNameIndexed:
	{
		if (ptr == nullptr)
		{
			return 0;
		}
		const char* const name = programNameAt(index);
		if (name == nullptr)
		{
			return 0;
		}
		std::strncpy(static_cast<char*>(ptr), name, 23);
		static_cast<char*>(ptr)[23] = 0;
		return 1;
	}
	default:
		return 0;
	}
}

} // namespace

extern "C" __attribute__((visibility("default")))
AEffect* VSTPluginMain(audioMasterCallback host)
{
	g_host = host;
	g_currentProgram = 0;
	g_programRevision = 0;
	std::memset(&g_effect, 0, sizeof(g_effect));
	g_effect.magic = kEffectMagic;
	g_effect.dispatcher = dispatcher;
	g_effect.processReplacing = processReplacing;
	g_effect.numPrograms = 3;
	g_effect.numParams = 0;
	g_effect.numInputs = 0;
	g_effect.numOutputs = 2;
	g_effect.flags = effFlagsCanReplacing | effFlagsIsSynth;
	g_effect.uniqueID = 0x50524F47; // 'PROG'
	return &g_effect;
}
