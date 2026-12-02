/*
 * AudioAlsa.cpp - device-class which implements ALSA-PCM-output
 *
 * Copyright (c) 2004-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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


#include "AudioAlsa.h"

#ifdef LMMS_HAVE_ALSA

#include <algorithm>

#include "AudioEngine.h"
#include "ConfigManager.h"
#include "LmmsCommonMacros.h"
#include "endian_handling.h"

namespace lmms
{

namespace
{
//! How long one write may poll for buffer space before we treat the device as
//! stalled. Bounds the audio thread even when a server suspends the stream.
constexpr int PlaybackPollTimeoutMs = 200;

//! Consecutive polls without progress before the stream is restarted.
//! 25 * 200 ms = 5 s, the same bail-out window Ardour's ALSA backend uses.
constexpr int MaxConsecutiveStalls = 25;

//! Number of underruns between progress messages, so a flapping stream does
//! not flood the log while the counter still stays accurate.
constexpr std::uint64_t UnderrunLogInterval = 50;
} // namespace

AudioAlsa::AudioAlsa( bool & _success_ful, AudioEngine*  _audioEngine ) :
	AudioDevice(std::clamp<ch_cnt_t>(
		ConfigManager::inst()->value("audioalsa", "channels").toInt(),
		DEFAULT_CHANNELS,
		DEFAULT_CHANNELS), _audioEngine),
	m_handle( nullptr ),
	m_hwParams( nullptr ),
	m_swParams(nullptr)
{
	_success_ful = false;

	if( setenv( "PULSE_ALSA_HOOK_CONF", "/dev/null", 0 ) )
	{
		fprintf( stderr,
		"Could not avoid possible interception by PulseAudio\n" );
	}

	if (int err = snd_pcm_open(&m_handle, probeDevice().toLatin1().constData(), SND_PCM_STREAM_PLAYBACK, 0); err < 0)
	{
		printf( "Playback open error: %s\n", snd_strerror( err ) );
		return;
	}

	snd_pcm_hw_params_malloc( &m_hwParams );
	snd_pcm_sw_params_malloc( &m_swParams );

	if (int err = setHWParams(channels(), SND_PCM_ACCESS_RW_INTERLEAVED); err < 0)
	{
		printf( "Setting of hwparams failed: %s\n",
							snd_strerror( err ) );
		return;
	}
	if (int err = setSWParams(); err < 0)
	{
		printf( "Setting of swparams failed: %s\n",
							snd_strerror( err ) );
		return;
	}

	// set FD_CLOEXEC flag for all file descriptors so forked processes
	// do not inherit them
	int count = snd_pcm_poll_descriptors_count( m_handle );
	auto ufds = new pollfd[count];
	snd_pcm_poll_descriptors( m_handle, ufds, count );
	for (int i = 0; i < std::max(3, count); ++i)
	{
		const int fd = ( i >= count ) ? ufds[0].fd+i : ufds[i].fd;
		int oldflags = fcntl( fd, F_GETFD, 0 );
		if( oldflags < 0 )
			continue;
		oldflags |= FD_CLOEXEC;
		fcntl( fd, F_SETFD, oldflags );
	}
	delete[] ufds;
	_success_ful = true;
}




AudioAlsa::~AudioAlsa()
{
	if( m_handle != nullptr )
	{
		snd_pcm_close( m_handle );
	}

	if( m_hwParams != nullptr )
	{
		snd_pcm_hw_params_free( m_hwParams );
	}

	if( m_swParams != nullptr )
	{
		snd_pcm_sw_params_free( m_swParams );
	}
}




QString AudioAlsa::probeDevice()
{
	QString dev = ConfigManager::inst()->value( "audioalsa", "device" );
	if( dev == "" )
	{
		if( getenv( "AUDIODEV" ) != nullptr )
		{
			return getenv( "AUDIODEV" );
		}
		return "default";
	}
	return dev;
}




AudioAlsa::DeviceInfoCollection AudioAlsa::getAvailableDevices()
{
	DeviceInfoCollection deviceInfos;

	char** hints = nullptr;

	/* Enumerate sound devices */
	int err = snd_device_name_hint(-1, "pcm", (void***)&hints);
	if (err != 0)
	{
		return deviceInfos;
	}

	char** n = hints;
	while (*n != nullptr)
	{
		char *name = snd_device_name_get_hint(*n, "NAME");
		char *description = snd_device_name_get_hint(*n, "DESC");

		if (name != 0 && description != 0)
		{
			deviceInfos.push_back(DeviceInfo(QString(name), QString(description)));
		}

		free(name);
		free(description);

		n++;
	}

	//Free the hint buffer
	snd_device_name_free_hint((void**)hints);

	return deviceInfos;
}




int AudioAlsa::writeFrames(const float* samples, snd_pcm_uframes_t frames)
{
	int stalledPolls = 0;

	while (frames > 0)
	{
		if (!AudioDevice::isRunning()) { return -EINTR; }

		const auto written = snd_pcm_writei(m_handle, samples, frames);
		if (written > 0)
		{
			frames -= written;
			samples += written * channels();
			stalledPolls = 0;
			continue;
		}
		if (written == -EINTR) { continue; }
		if (written != -EAGAIN) { return written == 0 ? -EIO : static_cast<int>(written); }

		// The buffer is full. Poll with a bound instead of letting
		// snd_pcm_writei() block: a suspended server (PipeWire parks the stream
		// and never drains it) would otherwise park this thread forever, and
		// stopProcessing() would then wait for a thread that never returns.
		const auto pollResult = snd_pcm_wait(m_handle, PlaybackPollTimeoutMs);
		if (pollResult < 0) { return static_cast<int>(pollResult); }

		// Count every retry, not only timeouts: a poll that reports readiness
		// without any progress must not turn into a busy loop either.
		if (++stalledPolls >= MaxConsecutiveStalls) { return -ETIMEDOUT; }
	}

	return 0;
}



int AudioAlsa::fillPlaybackBuffer(const float* silence)
{
	snd_pcm_uframes_t filled = 0;
	int stalledPolls = 0;

	while (filled < m_bufferSize)
	{
		if (!AudioDevice::isRunning()) { return -EINTR; }

		const auto available = snd_pcm_avail_update(m_handle);
		if (available < 0 && available != -EAGAIN) { return static_cast<int>(available); }

		if (available > 0)
		{
			const auto frames = std::min(static_cast<snd_pcm_uframes_t>(available), m_bufferSize - filled);
			const auto result = snd_pcm_writei(m_handle, silence + filled * channels(), frames);
			if (result > 0)
			{
				filled += result;
				stalledPolls = 0;
				continue;
			}
			if (result < 0 && result != -EAGAIN && result != -EINTR) { return static_cast<int>(result); }
		}

		// The stream is prepared but stopped, so the driver cannot drain it:
		// whatever the device accepted so far is all we get. One period is
		// enough to start without immediately underrunning again, and stopping
		// here keeps drivers that accept slightly less than the full buffer
		// from failing the whole recovery.
		if (filled >= m_periodSize) { break; }

		if (snd_pcm_wait(m_handle, PlaybackPollTimeoutMs) < 0) { return -EIO; }
		if (++stalledPolls >= MaxConsecutiveStalls) { return -ETIMEDOUT; }
	}

	return 0;
}



int AudioAlsa::recoverPlayback(int error, const float* silence)
{
	// A stalled device is recovered the same way as an underrun: rebuild the
	// queue and restart the stream.
	if (error == -EPIPE || error == -ETIMEDOUT) { return prepareAndStartPlayback(silence); }

#ifdef ESTRPIPE
	if (error == -ESTRPIPE)
	{
		while (AudioDevice::isRunning())
		{
			const auto result = snd_pcm_resume(m_handle);
			if (result >= 0) { return 0; }
			if (result != -EAGAIN) { return prepareAndStartPlayback(silence); }
			QThread::msleep(100);
		}
		return 0;
	}
#endif
	return error;
}



int AudioAlsa::prepareAndStartPlayback(const float* silence)
{
	if (const auto error = snd_pcm_prepare(m_handle); error < 0) { return error; }

	// Disable auto-start just for recovery. Some devices read a burst of samples
	// on start, so prime the existing PCM buffer before explicitly starting it.
	snd_pcm_sw_params_t* recoveryParams;
	snd_pcm_sw_params_alloca(&recoveryParams);
	snd_pcm_sw_params_copy(recoveryParams, m_swParams);
	snd_pcm_uframes_t boundary;
	if (const auto error = snd_pcm_sw_params_get_boundary(recoveryParams, &boundary); error < 0) { return error; }
	if (const auto error = snd_pcm_sw_params_set_start_threshold(m_handle, recoveryParams, boundary); error < 0)
	{
		return error;
	}
	int result = snd_pcm_sw_params(m_handle, recoveryParams);
	if (result >= 0) { result = fillPlaybackBuffer(silence); }
	if (result >= 0 && AudioDevice::isRunning()) { result = snd_pcm_start(m_handle); }

	const auto restoreError = snd_pcm_sw_params(m_handle, m_swParams);
	return result < 0 ? result : restoreError;
}




void AudioAlsa::startProcessingImpl()
{
	start(QThread::HighPriority);
}




void AudioAlsa::stopProcessingImpl()
{
	stopProcessingThread( this );
}

void AudioAlsa::run() noexcept LMMS_NONBLOCKING
{
	if (const auto error = snd_pcm_prepare(m_handle); error < 0)
	{
		qWarning("Could not prepare ALSA playback: %s", snd_strerror(error));
		return;
	}
	if (const auto error = snd_pcm_sw_params(m_handle, m_swParams); error < 0)
	{
		qWarning("Could not configure ALSA playback: %s", snd_strerror(error));
		return;
	}

	// Every write in this thread polls with a bound, so no call may block
	// indefinitely on a stalled device.
	if (const auto error = snd_pcm_nonblock(m_handle, 1); error < 0)
	{
		qWarning("Could not switch ALSA playback to non-blocking mode: %s", snd_strerror(error));
		return;
	}

	const auto framesPerAudioBuffer = audioEngine()->framesPerAudioBuffer();
	auto buf = std::vector<float>(framesPerAudioBuffer * channels());
	const auto silence = std::vector<float>(m_bufferSize * channels(), 0.f);
	while (AudioDevice::isRunning())
	{
		audioEngine()->renderNextBuffer({buf.data(), channels(), framesPerAudioBuffer});

		const auto error = writeFrames(buf.data(), framesPerAudioBuffer);
		if (error >= 0) { continue; }

		if (error == -EPIPE)
		{
			const auto total = ++m_underrunCount;
			if (total == 1 || total % UnderrunLogInterval == 0)
			{
				qWarning("ALSA playback underrun (%llu total), restarting the stream",
					static_cast<unsigned long long>(total));
			}
		}
		else if (error == -ETIMEDOUT)
		{
			++m_stallCount;
			qWarning("ALSA playback consumed no data, restarting the stream");
		}

		if (!AudioDevice::isRunning()) { break; }

		if (const auto recoveryError = recoverPlayback(error, silence.data()); recoveryError < 0)
		{
			qWarning("ALSA playback stopped after %llu underruns and %llu stalls: %s",
				static_cast<unsigned long long>(m_underrunCount.load()),
				static_cast<unsigned long long>(m_stallCount.load()),
				snd_strerror(recoveryError));
			break;
		}
	}
	snd_pcm_drop(m_handle);
	snd_pcm_nonblock(m_handle, 0);
}




int AudioAlsa::setHWParams( const ch_cnt_t _channels, snd_pcm_access_t _access )
{
	// choose all parameters
	if (int err = snd_pcm_hw_params_any(m_handle, m_hwParams); err < 0)
	{
		printf( "Broken configuration for playback: no configurations "
				"available: %s\n", snd_strerror( err ) );
		return err;
	}

	// set the interleaved read/write format
	if (int err = snd_pcm_hw_params_set_access(m_handle, m_hwParams, _access); err < 0)
	{
		printf( "Access type not available for playback: %s\n",
							snd_strerror( err ) );
		return err;
	}

	// set the sample format
	if (int err = snd_pcm_hw_params_set_format(m_handle, m_hwParams, SND_PCM_FORMAT_FLOAT); err < 0)
	{
		printf("Failed to set PCM format: %s", snd_strerror(err));
		return err;
	}

	// set the count of channels
	if (int err = snd_pcm_hw_params_set_channels(m_handle, m_hwParams, _channels); err < 0)
	{
		printf( "Channel count (%i) not available for playbacks: %s\n"
				"(Does your soundcard not support surround?)\n",
					_channels, snd_strerror( err ) );
		return err;
	}

	// set the sample rate
	if (int err = snd_pcm_hw_params_set_rate(m_handle, m_hwParams, sampleRate(), 0); err < 0)
	{
		if (int err = snd_pcm_hw_params_set_rate(m_handle, m_hwParams, audioEngine()->baseSampleRate(), 0); err < 0)
		{
			printf( "Could not set sample rate: %s\n",
							snd_strerror( err ) );
			return err;
		}
	}

	m_periodSize = audioEngine()->framesPerPeriod();
	m_bufferSize = m_periodSize * 8;
	int dir;
	if (int err = snd_pcm_hw_params_set_period_size_near(m_handle, m_hwParams, &m_periodSize, &dir); err < 0)
	{
		printf( "Unable to set period size %lu for playback: %s\n",
					m_periodSize, snd_strerror( err ) );
		return err;
	}
	if (int err = snd_pcm_hw_params_set_buffer_size_near(m_handle, m_hwParams, &m_bufferSize); err < 0)
	{
		printf( "Unable to set buffer size %lu for playback: %s\n",
					m_bufferSize, snd_strerror( err ) );
		return ( err );
	}

	// write the parameters to device
	if (int err = snd_pcm_hw_params(m_handle, m_hwParams); err < 0)
	{
		printf( "Unable to set hw params for playback: %s\n",
							snd_strerror( err ) );
		return ( err );
	}

	if (const auto error = snd_pcm_get_params(m_handle, &m_bufferSize, &m_periodSize); error < 0) { return error; }
	if (2 * m_periodSize > m_bufferSize)
	{
		printf("Buffer too small for ALSA playback\n");
		return -EINVAL;
	}

	return 0;
}




int AudioAlsa::setSWParams()
{
	// get the current swparams
	if (int err = snd_pcm_sw_params_current(m_handle, m_swParams); err < 0)
	{
		printf( "Unable to determine current swparams for playback: %s"
						"\n", snd_strerror( err ) );
		return err;
	}

	// start the transfer when a period is full
	if (int err = snd_pcm_sw_params_set_start_threshold(m_handle, m_swParams, m_periodSize); err < 0)
	{
		printf( "Unable to set start threshold mode for playback: %s\n",
							snd_strerror( err ) );
		return err;
	}

	// allow the transfer when at least m_periodSize samples can be
	// processed
	if (int err = snd_pcm_sw_params_set_avail_min(m_handle, m_swParams, m_periodSize); err < 0)
	{
		printf( "Unable to set avail min for playback: %s\n",
							snd_strerror( err ) );
		return err;
	}

	// align all transfers to 1 sample
	
#if SND_LIB_VERSION < ((1<<16)|(0)|16)
	if( ( err = snd_pcm_sw_params_set_xfer_align( m_handle,
							m_swParams, 1 ) ) < 0 )
	{
		printf( "Unable to set transfer align for playback: %s\n",
							snd_strerror( err ) );
		return err;
	}
#endif

	// write the parameters to the playback device
	if (int err = snd_pcm_sw_params(m_handle, m_swParams); err < 0)
	{
		printf( "Unable to set sw params for playback: %s\n",
							snd_strerror( err ) );
		return err;
	}

	return 0;	// all ok
}

} // namespace lmms

#endif // LMMS_HAVE_ALSA
