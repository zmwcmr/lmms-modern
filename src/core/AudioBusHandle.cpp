/*
 * AudioBusHandle.cpp - ThreadableJob between PlayHandle and MixerChannel
 *
 * Copyright (c) 2004-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
 * Copyright (c) 2025 Johannes Lorenz <jlsf2013$users.sourceforge.net, $=@>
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

#include "AudioBusHandle.h"

#include <QDebug>

#include <QMutexLocker>

#include <algorithm>

#include "AudioDevice.h"
#include "AudioEngine.h"
#include "EffectChain.h"
#include "Mixer.h"
#include "Engine.h"
#include "MixHelpers.h"

namespace lmms
{

AudioBusHandle::AudioBusHandle(const QString& name, bool hasEffectChain,
	FloatModel* volumeModel, FloatModel* panningModel,
	BoolModel* mutedModel) :
	m_bufferUsage(false),
	m_buffer(Engine::audioEngine()->framesPerPeriod()),
	m_extOutputEnabled(false),
	m_nextMixerChannel(0),
	m_name(name),
	m_effects(hasEffectChain ? new EffectChain(nullptr) : nullptr),
	m_volumeModel(volumeModel),
	m_panningModel(panningModel),
	m_mutedModel(mutedModel)
{
	m_buffer.allocateInterleavedBuffer();

	Engine::audioEngine()->addAudioBusHandle(this);
	setExtOutputEnabled(true);
}




AudioBusHandle::~AudioBusHandle()
{
	setExtOutputEnabled(false);
	Engine::audioEngine()->removeAudioBusHandle(this);
}




void AudioBusHandle::setExtOutputEnabled(bool enabled)
{
	if (enabled != m_extOutputEnabled)
	{
		m_extOutputEnabled = enabled;
		if (m_extOutputEnabled)
		{
			Engine::audioEngine()->audioDev()->registerPort(this);
		}
		else
		{
			Engine::audioEngine()->audioDev()->unregisterPort(this);
		}
	}
}




void AudioBusHandle::setName(const QString& newName)
{
	m_name = newName;
	Engine::audioEngine()->audioDev()->renamePort(this);
}




bool AudioBusHandle::processEffects()
{
	if (m_effects)
	{
		bool more = m_effects->processAudioBuffer(m_buffer);
		return more;
	}
	return false;
}


f_cnt_t AudioBusHandle::latency() const
{
	return m_sourceLatency.load(std::memory_order_relaxed)
		+ (m_effects ? m_effects->latency() : 0);
}




void AudioBusHandle::applyDelay(f_cnt_t frames)
{
	m_delayLine.process(m_buffer.groupBuffers(0), frames);
	if (m_delayFrames) { m_buffer.updateAllSilenceFlags(); }
	const int count = std::min(secondaryOutputCount(),
		static_cast<int>(m_secondaryDelayLines.size()));
	for (int index = 0; index < count; ++index)
	{
		m_secondaryDelayLines[static_cast<std::size_t>(index)]->process(
			m_secondaryBuffers[static_cast<std::size_t>(index)]->groupBuffers(0),
			frames);
		if (m_delayFrames) { m_secondaryBuffers[index]->updateAllSilenceFlags(); }
	}
}




void AudioBusHandle::doProcessing()
{
	// The job queue normally guarantees a job is processed once per period,
	// but a duplicate queue entry can let a second worker (or the renderer
	// thread processing jobs inline) enter while the first one still mixes.
	// The two would race on m_processingPlayHandles and corrupt the heap.
	if (m_inProcessing.exchange(true, std::memory_order_acquire))
	{
		qWarning() << "AudioBusHandle::doProcessing() re-entered for" << m_name;
		return;
	}
	struct ProcessingGuard
	{
		std::atomic<bool>& flag;
		~ProcessingGuard() { flag.store(false, std::memory_order_release); }
	} processingGuard{m_inProcessing};

	const f_cnt_t fpp = Engine::audioEngine()->framesPerPeriod();

	// Secondary buffers are written directly by the instrument. Consume each
	// exactly once even on mute or when the next plugin block is skipped.
	struct ClearOutputs
	{
		const std::vector<AudioBuffer*>& outputs;
		~ClearOutputs() { for (auto* output : outputs) { output->silenceAllChannels(); } }
	} clearOutputs{m_secondaryBuffers};

	if (m_mutedModel && m_mutedModel->value())
	{
		m_buffer.silenceAllChannels();
		for (auto* buffer : m_secondaryBuffers) { buffer->silenceAllChannels(); }
		applyDelay(fpp);
		return;
	}

	// clear the buffer
	m_buffer.silenceAllChannels();

	// Take a snapshot of the play-handle list while holding the lock. A
	// PlayHandle may create sub-notes (chords/arpeggios) during processing,
	// so holding the lock for the whole loop would deadlock.
	{
		QMutexLocker lockGuard(&m_playHandleLock);
		m_processingPlayHandles = m_playHandles;
	}

	//qDebug( "Playhandles: %d", m_playHandles.size() );
	for (PlayHandle* ph : m_processingPlayHandles) // now we mix all playhandle buffers into our internal buffer
	{
		if (ph->buffer())
		{
			if (ph->usesBuffer()
				&& (ph->type() == PlayHandle::Type::NotePlayHandle
					|| !MixHelpers::isSilent(ph->buffer(), fpp)))
			{
				m_bufferUsage = true;

				// Writing to temporary interleaved buffer until PlayHandle and MixHelpers switch to planar
				MixHelpers::add(m_buffer.interleavedBuffer().asSampleFrames().data(), ph->buffer(), fpp);
			}
			ph->releaseBuffer(); 	// gets rid of playhandle's buffer and sets
									// pointer to null, so if it doesn't get re-acquired we know to skip it next time
		}
	}
	m_processingPlayHandles.clear();

	if (m_bufferUsage)
	{
		// PlayHandle buffers were written to the temporary interleaved buffer
		auto buffer = m_buffer.interleavedBuffer();

		// handle volume and panning
		// has both vol and pan models
		if (m_volumeModel && m_panningModel)
		{
			ValueBuffer* volBuf = m_volumeModel->valueBuffer();
			ValueBuffer* panBuf = m_panningModel->valueBuffer();

			// both vol and pan have s.ex.data:
			if (volBuf && panBuf)
			{
				for (f_cnt_t f = 0; f < fpp; ++f)
				{
					float v = volBuf->values()[f] * 0.01f;
					float p = panBuf->values()[f] * 0.01f;
					buffer[f][0] *= (p <= 0 ? 1.0f : 1.0f - p) * v;
					buffer[f][1] *= (p >= 0 ? 1.0f : 1.0f + p) * v;
				}
			}

			// only vol has s.ex.data:
			else if (volBuf)
			{
				float p = m_panningModel->value() * 0.01f;
				float l = (p <= 0 ? 1.0f : 1.0f - p);
				float r = (p >= 0 ? 1.0f : 1.0f + p);
				for (f_cnt_t f = 0; f < fpp; ++f)
				{
					float v = volBuf->values()[f] * 0.01f;
					buffer[f][0] *= v * l;
					buffer[f][1] *= v * r;
				}
			}

			// only pan has s.ex.data:
			else if (panBuf)
			{
				float v = m_volumeModel->value() * 0.01f;
				for (f_cnt_t f = 0; f < fpp; ++f)
				{
					float p = panBuf->values()[f] * 0.01f;
					buffer[f][0] *= (p <= 0 ? 1.0f : 1.0f - p) * v;
					buffer[f][1] *= (p >= 0 ? 1.0f : 1.0f + p) * v;
				}
			}

			// neither has s.ex.data:
			else
			{
				float p = m_panningModel->value() * 0.01f;
				float v = m_volumeModel->value() * 0.01f;
				for (f_cnt_t f = 0; f < fpp; ++f)
				{
					buffer[f][0] *= (p <= 0 ? 1.0f : 1.0f - p) * v;
					buffer[f][1] *= (p >= 0 ? 1.0f : 1.0f + p) * v;
				}
			}
		}

		// has vol model only
		else if (m_volumeModel)
		{
			ValueBuffer* volBuf = m_volumeModel->valueBuffer();

			if (volBuf)
			{
				for (f_cnt_t f = 0; f < fpp; ++f)
				{
					float v = volBuf->values()[f] * 0.01f;
					buffer[f][0] *= v;
					buffer[f][1] *= v;
				}
			}
			else
			{
				float v = m_volumeModel->value() * 0.01f;
				for (f_cnt_t f = 0; f < fpp; ++f)
				{
					buffer[f][0] *= v;
					buffer[f][1] *= v;
				}
			}
		}

		// Copy from temporary interleaved buffer to the main planar buffer
		// so they stay in sync
		toPlanar(buffer, m_buffer.groupBuffers(0));

		const auto sanitized = Engine::audioEngine()->sanitizationEnabled() ? m_buffer.sanitizeAll() : false;
		m_corrupted.store(sanitized, std::memory_order_relaxed);

		// Update silence status of all channels for instrument output
		m_buffer.updateAllSilenceFlags();
	}
	// as of now there's no situation where we only have panning model but no volume model
	// if we have neither, we don't have to do anything here - just pass the audio as is

	// handle effects
	const bool anyOutputAfterEffects = processEffects();
	applyDelay(fpp);
	if (m_nextMixerChannel >= 0)
	{
		Engine::mixer()->markChannelMultiOutput(m_nextMixerChannel,
			secondaryOutputCount());
	}
	if (m_nextMixerChannel >= 0
		&& (anyOutputAfterEffects || m_bufferUsage || secondaryOutputEnabled() || m_buffer.hasAnySignal()))
	{
		// TODO: improve the flow here - convert to pull model
		Engine::mixer()->mixToChannel(m_buffer, m_secondaryBuffers,
			m_nextMixerChannel); // send output to mixer
		m_bufferUsage = false;
	}
}


AudioBuffer* AudioBusHandle::secondaryOutputBuffer(int bus)
{
	if (bus <= 0 || bus > secondaryOutputCount())
	{
		return nullptr;
	}
	return m_secondaryBuffers[static_cast<std::size_t>(bus - 1)];
}




void AudioBusHandle::setSecondaryOutputCount(int count)
{
	count = std::max(0, count);
	if (static_cast<int>(m_secondaryStorage.size()) < count)
	{
		const auto fpp = Engine::audioEngine()->framesPerPeriod();
		while (static_cast<int>(m_secondaryStorage.size()) < count)
		{
			auto buffer = std::make_unique<AudioBuffer>(fpp);
			buffer->allocateInterleavedBuffer();
			m_secondaryStorage.push_back(std::move(buffer));
			auto line = std::make_unique<DelayLine>();
			line->setDelayFrames(m_delayFrames);
			m_secondaryDelayLines.push_back(std::move(line));
		}
	}
	m_secondaryBuffers.resize(static_cast<std::size_t>(count));
	for (int index = 0; index < count; ++index)
	{
		m_secondaryBuffers[static_cast<std::size_t>(index)] =
			m_secondaryStorage[static_cast<std::size_t>(index)].get();
	}
	m_secondaryOutputCount.store(count, std::memory_order_relaxed);
}




void AudioBusHandle::addPlayHandle(PlayHandle* handle)
{
	QMutexLocker lockGuard(&m_playHandleLock);
	m_playHandles.append(handle);
}


void AudioBusHandle::removePlayHandle(PlayHandle* handle)
{
	QMutexLocker lockGuard(&m_playHandleLock);
	if (auto it = std::ranges::find(m_playHandles, handle); it != m_playHandles.end())
	{
		m_playHandles.erase(it);
	}
}

} // namespace lmms
