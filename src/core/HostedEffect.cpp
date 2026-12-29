/*
 * HostedEffect.cpp - generic Effect wrapper for a PluginHost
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

#include "HostedEffect.h"

#include "PluginTransport.h"

#include <algorithm>

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QDomElement>
#include <QFile>
#include <QFileInfo>

#include <array>
#include <algorithm>

#include "AudioBuffer.h"
#include "AudioEngine.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "Song.h"

namespace lmms
{

namespace
{

void saveStateAttribute(QDomElement& element, const char* name,
	const QByteArray& value)
{
	if (!value.isEmpty())
	{
		element.setAttribute(QString::fromLatin1(name),
			QString::fromLatin1(value.toBase64()));
	}
}

QByteArray stateAttribute(const QDomElement& element, const char* name)
{
	return QByteArray::fromBase64(
		element.attribute(QString::fromLatin1(name)).toLatin1());
}

QString defaultStateFilePath(const QString& id)
{
	const auto base = ConfigManager::inst()->workingDir()
		+ QStringLiteral("plugin-defaults/");
	QDir().mkpath(base);
	const auto hash = QCryptographicHash::hash(id.toUtf8(),
		QCryptographicHash::Sha1).toHex();
	return base + QString::fromLatin1(hash) + QStringLiteral(".state");
}

} // namespace




HostedEffectControls::HostedEffectControls(Effect* effect, PluginHost* host) :
	EffectControls(effect),
	m_host(host)
{
}




void HostedEffectControls::initializeModels()
{
	m_models.initialize(this, m_host);
}




void HostedEffectControls::saveSettings(
	QDomDocument& doc, QDomElement& element)
{
	m_models.saveSettings(doc, element);
	if (m_host != nullptr && m_host->isLoaded())
	{
		QString error;
		const auto state = m_host->saveState(&error);
		if (!error.isEmpty())
		{
			if (auto* song = Engine::getSong())
			{
				song->reportPluginSaveFailure();
			}
			qWarning() << "Could not save hosted effect state:" << error;
		}
		else
		{
			saveStateAttribute(element, "hoststate", state.primary);
			saveStateAttribute(element, "hoststate2", state.secondary);
		}
	}
	else
	{
		if (auto* song = Engine::getSong()) { song->reportPluginSaveFailure(); }
		qWarning() << "Hosted effect plugin is not loaded while saving its state";
	}
	if (auto* hosted = dynamic_cast<HostedEffect*>(effect()))
	{
		element.setAttribute(QStringLiteral("bypassed"),
			hosted->isBypassed() ? QStringLiteral("1") : QStringLiteral("0"));
		element.setAttribute(QStringLiteral("sidechainbus"),
			QString::number(hosted->sidechainBus()));
		element.setAttribute(QStringLiteral("secondarybus"),
			QString::number(hosted->secondaryOutputBus()));
		element.setAttribute(QStringLiteral("secondarygain"),
			QString::number(hosted->secondaryOutputGain()));
	}
}




void HostedEffectControls::loadSettings(const QDomElement& element)
{
	m_models.loadSettings(element);
	if (m_host != nullptr && m_host->isLoaded())
	{
		PluginStateBlob state;
		state.primary = stateAttribute(element, "hoststate");
		state.secondary = stateAttribute(element, "hoststate2");
		if (!state.primary.isEmpty() || !state.secondary.isEmpty())
		{
			m_host->loadState(state);
		}
		m_models.refreshFromHost();
	}
	if (auto* hosted = dynamic_cast<HostedEffect*>(effect()))
	{
		hosted->setBypassed(element.attribute(QStringLiteral("bypassed"))
			== QLatin1String("1"));
		if (element.hasAttribute(QStringLiteral("sidechainbus")))
		{
			hosted->setSidechainBus(element.attribute(
				QStringLiteral("sidechainbus")).toInt());
		}
		if (element.hasAttribute(QStringLiteral("secondarybus")))
		{
			hosted->setSecondaryOutputBus(element.attribute(
				QStringLiteral("secondarybus")).toInt());
		}
		if (element.hasAttribute(QStringLiteral("secondarygain")))
		{
			hosted->setSecondaryOutputGain(element.attribute(
				QStringLiteral("secondarygain")).toDouble());
		}
	}
}




HostedEffect::HostedEffect(const Descriptor* descriptor, Model* parent,
	const Descriptor::SubPluginFeatures::Key* key,
	std::unique_ptr<PluginHost> host) :
	Effect(descriptor, parent, key),
	m_host(std::move(host)),
	m_controls(this, m_host.get())
{
	if (m_host != nullptr)
	{
		const QString pluginName = key != nullptr && !key->displayName().isEmpty()
			? key->displayName()
			: (descriptor != nullptr && descriptor->name != nullptr
				? QString::fromUtf8(descriptor->name) : QString());
		m_host->setCrashContext(pluginName,
			parent != nullptr ? parent->displayName() : QString());
	}
	if (auto* engine = Engine::audioEngine())
	{
		connect(engine, &AudioEngine::sampleRateChanged, this,
			[this] { reconfigureHostForAudioDevice(); });
	}
}




void HostedEffect::reconfigureHostForAudioDevice()
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return;
	}
	auto* engine = Engine::audioEngine();
	if (engine == nullptr)
	{
		return;
	}
	QString error;
	if (!m_host->reconfigure(engine->outputSampleRate(),
			static_cast<int>(std::max<f_cnt_t>(1, engine->framesPerPeriod())),
			&error))
	{
		qWarning() << "Could not reconfigure hosted effect for the new "
				"audio device:" << error;
	}
}




void HostedEffect::initializeModels()
{
	if (m_host != nullptr)
	{
		m_host->setCrashContext(displayName(),
			parentModel() != nullptr ? parentModel()->displayName() : QString());
	}
	m_controls.initializeModels();
	if (m_host == nullptr)
	{
		return;
	}

	// Cache the bus layout and allocate the scratch vectors once. processImpl()
	// is called from the audio thread and must not construct vectors per block.
	m_inputBusInfo = m_host->inputBuses();
	m_outputBusInfo = m_host->outputBuses();
	const int outputBusCount = std::clamp(
		static_cast<int>(m_outputBusInfo.size()), 1, 4);
	const f_cnt_t frames = Engine::audioEngine() != nullptr
		? Engine::audioEngine()->framesPerPeriod() : 0;
	m_outputBusLeft.resize(static_cast<std::size_t>(outputBusCount));
	m_outputBusRight.resize(static_cast<std::size_t>(outputBusCount));
	m_outputChannels.resize(static_cast<std::size_t>(outputBusCount));
	m_outputBusBlocks.resize(static_cast<std::size_t>(outputBusCount));
	for (auto& bus : m_outputBusLeft)
	{
		bus.resize(static_cast<std::size_t>(frames));
	}
	for (auto& bus : m_outputBusRight)
	{
		bus.resize(static_cast<std::size_t>(frames));
	}
	m_inputBusBlocks.resize(static_cast<std::size_t>(
		std::max(2, static_cast<int>(m_inputBusInfo.size()))));
	if (applyDefaultState())
	{
		refreshParametersFromHost();
	}
}




bool HostedEffect::storeSnapshot(int slot)
{
	if (m_host == nullptr || !m_host->isLoaded() || slot < 0 || slot > 1)
	{
		return false;
	}
	m_snapshots[static_cast<std::size_t>(slot)] = m_host->saveState();
	m_hasSnapshot[static_cast<std::size_t>(slot)] = true;
	return true;
}




bool HostedEffect::recallSnapshot(int slot)
{
	if (m_host == nullptr || !m_host->isLoaded() || slot < 0 || slot > 1
		|| !m_hasSnapshot[static_cast<std::size_t>(slot)])
	{
		return false;
	}
	const bool loaded = m_host->loadState(
		m_snapshots[static_cast<std::size_t>(slot)]);
	if (loaded) { refreshParametersFromHost(); }
	return loaded;
}




bool HostedEffect::hasSnapshot(int slot) const
{
	return slot >= 0 && slot <= 1
		&& m_hasSnapshot[static_cast<std::size_t>(slot)];
}




bool HostedEffect::saveAsDefault(QString* error)
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		if (error) { *error = tr("No plugin loaded."); }
		return false;
	}
	const auto state = m_host->saveState();
	QFile file(defaultStateFilePath(displayName()));
	if (!file.open(QFile::WriteOnly))
	{
		if (error) { *error = file.errorString(); }
		return false;
	}
	file.write(state.primary.toBase64());
	file.write("\n");
	file.write(state.secondary.toBase64());
	return true;
}




bool HostedEffect::applyDefaultState()
{
	if (m_host == nullptr || !m_host->isLoaded())
	{
		return false;
	}
	QFile file(defaultStateFilePath(displayName()));
	if (!file.open(QFile::ReadOnly))
	{
		return false;
	}
	const auto lines = file.readAll().split('\n');
	PluginStateBlob state;
	if (!lines.isEmpty()) { state.primary = QByteArray::fromBase64(lines[0]); }
	if (lines.size() > 1) { state.secondary = QByteArray::fromBase64(lines[1]); }
	if (state.primary.isEmpty() && state.secondary.isEmpty())
	{
		return false;
	}
	return m_host->loadState(state);
}




QStringList HostedEffect::missingExternalResources() const
{
	QStringList missing;
	if (m_host == nullptr || !m_host->isLoaded()) { return missing; }
	const auto state = m_host->saveState();
	const QByteArray data = state.primary + state.secondary;
	QByteArray candidate;
	auto flush = [&] {
		if (candidate.size() >= 4 && candidate.startsWith('/')
			&& !QFileInfo::exists(QString::fromUtf8(candidate))
			&& !missing.contains(QString::fromUtf8(candidate)))
		{
			missing << QString::fromUtf8(candidate);
		}
		candidate.clear();
	};
	for (const char byte : data)
	{
		const auto value = static_cast<unsigned char>(byte);
		if (value >= 0x20 && value < 0x7f)
		{
			candidate.append(byte);
		}
		else
		{
			flush();
		}
	}
	flush();
	return missing;
}




bool HostedEffect::relocateExternalResource(const QString& oldPath,
	const QString& newPath, QString* error)
{
	if (m_host == nullptr || !m_host->isLoaded() || oldPath.isEmpty()
		|| newPath.isEmpty())
	{
		return false;
	}
	auto state = m_host->saveState();
	state.primary.replace(oldPath.toUtf8(), newPath.toUtf8());
	state.secondary.replace(oldPath.toUtf8(), newPath.toUtf8());
	if (!m_host->loadState(state))
	{
		if (error)
		{
			*error = tr("The plugin could not load the relocated state.");
		}
		return false;
	}
	refreshParametersFromHost();
	return true;
}




void HostedEffect::refreshParametersFromHost()
{
	m_controls.parameterModels().refreshFromHost();
}




bool HostedEffect::isPluginLoaded() const
{
	return m_host != nullptr && m_host->isLoaded();
}




Effect::ProcessStatus HostedEffect::processImpl(
	SampleFrame* buffer, const f_cnt_t frames)
{
	if (buffer == nullptr || frames <= 0 || m_host == nullptr
		|| !m_host->isLoaded()
		|| m_bypassed.load(std::memory_order_relaxed))
	{
		return ProcessStatus::Continue;
	}

	// Effects can be tempo-synced too (delays, LFO effects)
	const PluginTransportInfo transport = currentTransportInfo();
	if (!m_transportKnown || !sameTransport(transport, m_lastTransport))
	{
		m_host->setTransport(transport);
		m_lastTransport = transport;
		m_transportKnown = true;
	}

	const auto count = static_cast<std::size_t>(frames);
	m_inputLeft.resize(count);
	m_inputRight.resize(count);
	m_sidechainLeft.resize(count);
	m_sidechainRight.resize(count);
	m_silenceLeft.assign(count, 0.0f);
	m_silenceRight.assign(count, 0.0f);
	if (m_outputBusInfo.empty())
	{
		m_outputBusInfo = m_host->outputBuses();
	}
	const auto& outputInfos = m_outputBusInfo;
	constexpr int maxOutputBuses = 4;
	const int outputBusCount = std::clamp(
		static_cast<int>(outputInfos.size()), 1, maxOutputBuses);
	m_outputBusLeft.resize(static_cast<std::size_t>(outputBusCount));
	m_outputBusRight.resize(static_cast<std::size_t>(outputBusCount));
	m_outputChannels.resize(static_cast<std::size_t>(outputBusCount));
	m_outputBusBlocks.resize(static_cast<std::size_t>(outputBusCount));
	for (int bus = 0; bus < outputBusCount; ++bus)
	{
		m_outputBusLeft[static_cast<std::size_t>(bus)].assign(count, 0.0f);
		m_outputBusRight[static_cast<std::size_t>(bus)].assign(count, 0.0f);
	}

	for (std::size_t frame = 0; frame < count; ++frame)
	{
		m_inputLeft[frame] = buffer[frame][0];
		m_inputRight[frame] = buffer[frame][1];
		m_sidechainLeft[frame] = 0.0f;
		m_sidechainRight[frame] = 0.0f;
	}

	if (const auto* sidechain = sidechainBuffer();
		sidechain != nullptr && sidechain->frames() >= frames)
	{
		const auto group = sidechain->groupBuffers(0);
		if (group.channels() > 0)
		{
			std::copy_n(group.buffer(0).data(), count, m_sidechainLeft.begin());
		}
		if (group.channels() > 1)
		{
			std::copy_n(group.buffer(1).data(), count, m_sidechainRight.begin());
		}
		else
		{
			std::copy(m_sidechainLeft.begin(), m_sidechainLeft.end(),
				m_sidechainRight.begin());
		}
	}

	m_controls.parameterModels().queueChanges(frames);

	float* inputs[2] = { m_inputLeft.data(), m_inputRight.data() };
	float* sidechain[2] = { m_sidechainLeft.data(), m_sidechainRight.data() };
	float* silence[2] = { m_silenceLeft.data(), m_silenceRight.data() };
	for (int bus = 0; bus < outputBusCount; ++bus)
	{
		const auto index = static_cast<std::size_t>(bus);
		m_outputChannels[index] = {
			m_outputBusLeft[index].data(), m_outputBusRight[index].data() };
		m_outputBusBlocks[index] =
			PluginBusBlock{ m_outputChannels[index].data(), 2 };
	}
	float* outputs[2] = {
		m_outputBusLeft[0].data(), m_outputBusRight[0].data() };
	m_inputBusBlocks.clear();
	m_inputBusBlocks.push_back(PluginBusBlock{ inputs, 2 });
	if (m_inputBusInfo.empty())
	{
		m_inputBusInfo = m_host->inputBuses();
	}
	const auto& inputInfos = m_inputBusInfo;
	const int inputBusCount = std::max(2, static_cast<int>(inputInfos.size()));
	for (int bus = 1; bus < inputBusCount; ++bus)
	{
		m_inputBusBlocks.push_back(PluginBusBlock{
			bus == m_sidechainBus.load(std::memory_order_relaxed)
				? sidechain : silence, 2 });
	}
	PluginProcessBlock block;
	block.inputs = inputs;
	block.outputs = outputs;
	block.inputChannels = 2;
	block.outputChannels = 2;
	block.frames = frames;
	if (inputInfos.size() > 1)
	{
		block.inputBuses = m_inputBusBlocks.data();
		block.inputBusCount = static_cast<int>(m_inputBusBlocks.size());
	}
	block.outputBuses = m_outputBusBlocks.data();
	block.outputBusCount = static_cast<int>(m_outputBusBlocks.size());

	if (!m_host->process(block))
	{
		return ProcessStatus::Continue;
	}

	if (outputBusCount > 1 && secondaryOutputBuffer() != nullptr
		&& secondaryOutputBuffer()->frames() >= frames)
	{
		const int selected = std::clamp(
			m_secondaryOutputBus.load(std::memory_order_relaxed),
			1, outputBusCount - 1);
		const auto& left =
			m_outputBusLeft[static_cast<std::size_t>(selected)];
		const auto& right =
			m_outputBusRight[static_cast<std::size_t>(selected)];
		const float gain = static_cast<float>(
			m_secondaryGain.load(std::memory_order_relaxed));
		auto group = secondaryOutputBuffer()->groupBuffers(0);
		if (group.channels() > 0)
		{
			for (std::size_t frame = 0; frame < count; ++frame)
			{
				group.buffer(0)[frame] = left[frame] * gain;
			}
		}
		if (group.channels() > 1)
		{
			for (std::size_t frame = 0; frame < count; ++frame)
			{
				group.buffer(1)[frame] = right[frame] * gain;
			}
		}
	}

	const float dry = dryLevel();
	const float wet = wetLevel();
	const auto& mainLeft = m_outputBusLeft[0];
	const auto& mainRight = m_outputBusRight[0];
	for (std::size_t frame = 0; frame < count; ++frame)
	{
		buffer[frame][0] = dry * buffer[frame][0] + wet * mainLeft[frame];
		buffer[frame][1] = dry * buffer[frame][1] + wet * mainRight[frame];
	}
	return ProcessStatus::Continue;
}




f_cnt_t HostedEffect::latency() const
{
	return m_host != nullptr
		&& !m_bypassed.load(std::memory_order_relaxed)
		? static_cast<f_cnt_t>(m_host->latencySamples()) : 0;
}

} // namespace lmms
