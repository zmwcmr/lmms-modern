/*
 * VstSyncController.cpp - manage synchronization between LMMS and VST plugins
 *
 * Copyright (c) 2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
 * Copyright (c) 2013 Mike Choi <rdavidian71/at/gmail/dot/com>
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

#include "VstSyncController.h"

#include <cmath>
#include <stdexcept>

#include <QDebug>

#include "AudioEngine.h"
#include "Engine.h"
#include "Song.h"


namespace lmms
{


VstSyncController::VstSyncController()
{
	try
	{
		m_syncData.create();
	}
	catch (const std::runtime_error& error)
	{
		qCritical() << "Failed to allocate shared memory for VST sync:" << error.what();
		return;
	}

	m_syncData->isPlaying = false;
	m_syncData->isOffline = false;
	m_syncData->reservedPlaybackJumped = false;
	m_syncData->bufferSize = Engine::audioEngine()->framesPerPeriod();
	m_syncData->timeSigNumer = 4;
	m_syncData->timeSigDenom = 4;

	connect(Engine::audioEngine(), &AudioEngine::sampleRateChanged, this, &VstSyncController::updateSampleRate);
	updateSampleRate();
}



void VstSyncController::setAbsolutePosition(double ticks)
{
	if (!m_syncData) { return; }

#ifdef VST_SNC_LATENCY
	m_syncData->ppqPos = ((ticks + 0) / 48.0) - m_syncData->latency;
#else
	m_syncData->ppqPos = ((ticks + 0) / 48.0);
#endif
	if (Song* const song = Engine::getSong(); song != nullptr && ticks >= 0.0)
	{
		const tick_t wholeTick = static_cast<tick_t>(std::floor(ticks));
		const double fracTick = ticks - static_cast<double>(wholeTick);
		const auto sampleRate = Engine::audioEngine()->outputSampleRate();
		m_syncData->samplePos = song->tempoMap().framesAtTick(wholeTick, sampleRate)
			+ fracTick * song->tempoMap().framesPerTickAt(wholeTick, sampleRate);
	}
	else
	{
		m_syncData->samplePos = ticks * Engine::framesPerTick();
	}
}



void VstSyncController::setPlaybackState(bool enabled)
{
	if (!m_syncData) { return; }

	m_syncData->isPlaying = enabled;
}



void VstSyncController::setTempo(double newTempo)
{
	if (!m_syncData) { return; }

	m_syncData->bpm = newTempo;

#ifdef VST_SNC_LATENCY
	m_syncData->latency = m_syncData->bufferSize * newTempo / (static_cast<float>(m_syncData->sampleRate) * 60);
#endif

}



void VstSyncController::setTimeSignature(int num, int denom)
{
	if (!m_syncData) { return; }

	m_syncData->timeSigNumer = num;
	m_syncData->timeSigDenom = denom;
}




void VstSyncController::setTransport(const PluginTransportInfo& info)
{
	if (!m_syncData) { return; }

	m_syncData->bpm = info.tempo;
	m_syncData->ppqPos = info.projectTimeQuarters;
	m_syncData->samplePos = static_cast<double>(info.projectTimeSamples);
	m_syncData->timeSigNumer = info.timeSigNumerator;
	m_syncData->timeSigDenom = info.timeSigDenominator;
	m_syncData->isPlaying = info.playing;
	m_syncData->isOffline = info.offline;
	m_syncData->isCycle = info.cycleActive;
	if (info.cycleActive)
	{
		m_syncData->cycleStart = static_cast<float>(info.cycleStartQuarters);
		m_syncData->cycleEnd = static_cast<float>(info.cycleEndQuarters);
	}
	m_syncData->bufferSize = Engine::audioEngine()->framesPerPeriod();
}



void VstSyncController::startCycle(int startTick, int endTick)
{
	if (!m_syncData) { return; }

	m_syncData->isCycle = true;
	m_syncData->cycleStart = startTick / (float)48;
	m_syncData->cycleEnd = endTick / (float)48;
}



void VstSyncController::stopCycle()
{
	if (!m_syncData) { return; }

	m_syncData->isCycle = false;
}



void VstSyncController::update()
{
	// Capture one seek generation for all plugins in this engine block.
	m_blockJumpGeneration = m_jumpGeneration.load(std::memory_order_relaxed);

	if (!m_syncData) { return; }

	m_syncData->bufferSize = Engine::audioEngine()->framesPerPeriod();
	if (auto* song = Engine::getSong())
	{
		m_syncData->isOffline = song->isExporting();
	}

#ifdef VST_SNC_LATENCY
	m_syncData->latency = m_syncData->bufferSize * m_syncData->bpm / (static_cast<float>(m_syncData->sampleRate) * 60);
#endif
}



void VstSyncController::updateSampleRate()
{
	if (!m_syncData) { return; }

	m_syncData->sampleRate = Engine::audioEngine()->outputSampleRate();

#ifdef VST_SNC_LATENCY
	m_syncData->latency = m_syncData->bufferSize * m_syncData->bpm / (static_cast<float>(m_syncData->sampleRate) * 60);
#endif
}


} // namespace lmms
