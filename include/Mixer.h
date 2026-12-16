/*
 * Mixer.h - effect-mixer for LMMS
 *
 * Copyright (c) 2008-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#ifndef LMMS_MIXER_H
#define LMMS_MIXER_H

#include "AudioBuffer.h"
#include "DelayLine.h"
#include "EffectChain.h"
#include "JournallingObject.h"
#include "MixerChannelLcdModel.h"
#include "Model.h"
#include "ThreadableJob.h"

#include <atomic>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include <QColor>

namespace lmms
{


class MixerRoute;
using MixerRouteVector = std::vector<MixerRoute*>;

class MixerChannel : public ThreadableJob
{
public:
	MixerChannel(int idx, Model* _parent);
	virtual ~MixerChannel();

	EffectChain m_fxChain;

	// set to true if any effect in the channel is enabled and running
	bool m_stillRunning;

	float m_peakLeft;
	float m_peakRight;
	AudioBuffer m_buffer;
	AudioBuffer m_secondaryOutputBuffer;
	//! Extra outputs of the instrument/sample bus feeding this channel
	std::vector<std::unique_ptr<AudioBuffer>> m_inputSecondaryBuffers;
	std::atomic<int> m_sourceMultiOutputCount{0};
	bool m_muteBeforeSolo = false;
	BoolModel m_muteModel;
	BoolModel m_soloModel;
	FloatModel m_volumeModel;
	QString m_name;
	QMutex m_lock;
	bool m_queued; // are we queued up for rendering yet?
	bool m_muted; // are we muted? updated per period so we don't have to call m_muteModel.value() twice

	// pointers to other channels that this one sends to
	MixerRouteVector m_sends;

	// pointers to other channels that send to this one
	MixerRouteVector m_receives;

	int index() const { return m_channelIndex; }
	void setIndex(int index) { m_channelIndex = index; }
	friend class Mixer;

	//! Optional sidechain input for this channel's effect chain.
	void setSidechainSource(MixerChannel* source);
	MixerChannel* sidechainSource() const { return m_sidechainSource; }
	int sidechainSourceIndex() const
	{
		return m_sidechainSource != nullptr ? m_sidechainSource->index() : -1;
	}

	//! Sum of the effect-chain latencies on this channel, in samples
	f_cnt_t latency() const { return m_fxChain.latency(); }

	//! True when an effect in this channel can consume a sidechain bus.
	bool hasSidechainInput() const { return m_fxChain.hasSidechainInput(); }
	//! True when an effect or the source instrument can produce a second
	//! output bus.
	bool hasMultiOutput() const
	{
		return m_sourceMultiOutputCount.load(std::memory_order_relaxed) > 0
			|| m_fxChain.hasMultiOutput();
	}
	int multiOutputCount() const
	{
		return m_sourceMultiOutputCount.load(std::memory_order_relaxed);
	}
	int multiOutputTargetCount() const
	{
		return static_cast<int>(m_multiOutputTargets.size());
	}
	//! True when this channel must wait for another channel before processing.
	bool hasDependencies() const
	{
		return !m_receives.empty() || m_sidechainSource != nullptr
			|| !m_multiOutputSources.empty();
	}

	//! Route one extra stereo output (1-based bus) into another channel.
	void setMultiOutputTarget(int bus, MixerChannel* target);
	MixerChannel* multiOutputTarget(int bus) const;
	int multiOutputTargetIndex(int bus) const;
	void clearMultiOutputTargets();

	bool isMaster() { return m_channelIndex == 0; }

	bool requiresProcessing() const override { return true; }
	void unmuteForSolo();
	void unmuteSenderForSolo();
	void unmuteReceiverForSolo();

	auto color() const -> const std::optional<QColor>& { return m_color; }
	void setColor(const std::optional<QColor>& color) { m_color = color; }

	std::atomic_size_t m_dependenciesMet;
	void incrementDeps();
	void processed();

private:
	std::size_t dependencyCount() const
	{
		return m_receives.size() + (m_sidechainSource != nullptr ? 1 : 0)
			+ m_multiOutputSources.size();
	}

	void doProcessing() override;
	int m_channelIndex;
	std::optional<QColor> m_color;
	// Allocate once when connecting a route, never from the mixer job.
	struct RouteDelay
	{
		RouteDelay();
		const AudioBuffer& process(const AudioBuffer& input, f_cnt_t frames);
		AudioBuffer buffer;
		DelayLine line;
	};
	std::unique_ptr<RouteDelay> m_sidechainDelay;
	MixerChannel* m_sidechainSource = nullptr;
	std::vector<MixerChannel*> m_sidechainReceivers;
	//! bus (1-based) -> target channel
	std::vector<MixerChannel*> m_multiOutputTargets;
	struct AuxiliaryInput
	{
		MixerChannel* source;
		int bus;
		// Instrument outputs precede the channel FX, effect outputs follow it.
		std::unique_ptr<RouteDelay> instrument;
		std::unique_ptr<RouteDelay> effect;
	};
	std::vector<AuxiliaryInput> m_multiOutputSources;
	//! one entry per source/bus pair, so dependencyCount matches
	std::vector<MixerChannel*> m_multiOutputReceivers;
};

class MixerRoute : public QObject
{
	Q_OBJECT
public:
	MixerRoute( MixerChannel * from, MixerChannel * to, float amount );
	~MixerRoute() override = default;

	mix_ch_t senderIndex() const
	{
		return m_from->index();
	}

	mix_ch_t receiverIndex() const
	{
		return m_to->index();
	}

	//! Delay required to align this send with other paths into the receiver
	void setDelayFrames(f_cnt_t delay) { m_delayLine.setDelayFrames(delay); }
	f_cnt_t delayFrames() const { return m_delayLine.delayFrames(); }
	AudioBuffer& delayedBuffer() { return m_delayedBuffer; }
	DelayLine& delayLine() { return m_delayLine; }

	FloatModel * amount()
	{
		return &m_amount;
	}

	MixerChannel * sender() const
	{
		return m_from;
	}

	MixerChannel * receiver() const
	{
		return m_to;
	}

	void updateName();

	private:
		MixerChannel * m_from;
		MixerChannel * m_to;
		FloatModel m_amount;
		AudioBuffer m_delayedBuffer;
		DelayLine m_delayLine;
};


class LMMS_EXPORT Mixer : public Model, public JournallingObject
{
	Q_OBJECT
public:
	Mixer();
	~Mixer() override;

	void mixToChannel(const AudioBuffer& buffer,
		const std::vector<AudioBuffer*>& secondaries, mix_ch_t dest);
	//! Record how many extra outputs feed this channel.
	void markChannelMultiOutput(mix_ch_t dest, int count);

	void prepareMasterMix();
	void masterMix( SampleFrame* _buf );

	void saveSettings( QDomDocument & _doc, QDomElement & _parent ) override;
	void loadSettings( const QDomElement & _this ) override;

	QString nodeName() const override
	{
		return "mixer";
	}

	MixerChannel * mixerChannel( int _ch )
	{
		return m_mixerChannels[_ch];
	}

	// make the output of channel fromChannel go to the input of channel toChannel
	// it is safe to call even if the send already exists
	MixerRoute * createChannelSend(mix_ch_t fromChannel, mix_ch_t toChannel,
						   float amount = 1.0f);
	MixerRoute * createRoute( MixerChannel * from, MixerChannel * to, float amount );

	// delete the connection made by createChannelSend
	void deleteChannelSend(mix_ch_t fromChannel, mix_ch_t toChannel);
	void deleteChannelSend( MixerRoute * route );

	// determine if adding a send from sendFrom to
	// sendTo would result in an infinite mixer loop.
	bool isInfiniteLoop(mix_ch_t fromChannel, mix_ch_t toChannel);
	bool checkInfiniteLoop( MixerChannel * from, MixerChannel * to );
	//! Does an existing route from @a start (inclusive) reach @a goal?
	bool routeReaches(MixerChannel* start, MixerChannel* goal) const;

	// return the FloatModel of fromChannel sending its output to the input of
	// toChannel. NULL if there is no send.
	FloatModel * channelSendModel(mix_ch_t fromChannel, mix_ch_t toChannel);

	void registerChannelModel(MixerChannelLcdModel* model);
	void unregisterChannelModel(MixerChannelLcdModel* model);

	// add a new channel to the mixer.
	// returns the index of the channel that was just added
	int createChannel();

	// delete a channel from the mixer.
	void deleteChannel(int index);

	// delete all the mixer channels except master and remove all effects
	void clear();

	// re-arrange channels
	void moveChannelLeft(int index);
	void moveChannelRight(int index);

	// reset a channel's name, fx, sends, etc
	void clearChannel(mix_ch_t channelIndex);

	// rename channels when moving etc. if they still have their original name
	void validateChannelName( int index, int oldIndex );

	//! Route one channel's output into another channel's effect sidechain.
	//! @param source channel index, or -1 to clear
	bool setChannelSidechain(int channel, int source);
	int channelSidechain(int channel) const;
	//! Route one extra stereo output (1-based bus) into another channel.
	bool setChannelMultiOutput(int channel, int bus, int target);
	bool setChannelMultiOutput(int channel, int target)
	{
		return setChannelMultiOutput(channel, 1, target);
	}
	int channelMultiOutput(int channel, int bus = 1) const;
	int channelMultiOutputCount(int channel) const;

	// check if the index channel receives audio from any other channel
	// or from any instrument or sample track
	bool isChannelInUse(int index);

	void toggledSolo();
	void activateSolo();
	void deactivateSolo();

	//! Align the track buses that feed the same mixer channel
	void updateLatencyCompensation();

	//! Total latency from the timeline to the final output, in samples
	f_cnt_t totalLatency() const;

	inline mix_ch_t numChannels() const
	{
		return m_mixerChannels.size();
	}

	MixerRouteVector m_mixerRoutes;

signals:
	void channelCreated(int index);
	void channelDeleted(int index);
	void channelsSwapped(int fromIndex, int toIndex);

private:
	// the mixer channels in the mixer. index 0 is always master.
	std::vector<MixerChannel*> m_mixerChannels;
	//! Maximum input latency per channel, rebuilt between mixer rounds
	std::vector<f_cnt_t> m_latencyByChannel;
	//! Output latency per channel (input latency + channel FX chain)
	std::vector<f_cnt_t> m_outputLatencyByChannel;
	//! Whether the last graph update exceeded the delay-line capacity
	bool m_latencySaturated = false;
	std::vector<MixerChannelLcdModel*> m_channelModels;

	// make sure we have at least num channels
	void allocateChannelsTo(int num);

	int m_lastSoloed;
} ;


} // namespace lmms

#endif // LMMS_MIXER_H
