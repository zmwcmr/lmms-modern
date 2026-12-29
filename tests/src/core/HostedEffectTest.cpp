/*
 * HostedEffectTest.cpp - tests for the generic effect wrapper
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

#include <QtTest>

#include <QDomDocument>
#include <QDomElement>

#include <vector>

#include "AudioBuffer.h"
#include "AutomatableModel.h"
#include "EffectChain.h"
#include "Engine.h"
#include "FakePluginHost.h"
#include "HostedEffect.h"
#include "Plugin.h"
#include "SampleFrame.h"
#include "Song.h"

using namespace lmms;

namespace
{

class SidechainProbeEffect : public Effect
{
public:
	SidechainProbeEffect() :
		Effect(&descriptor, nullptr, nullptr)
	{
	}

	ProcessStatus processImpl(SampleFrame*, const f_cnt_t) override
	{
		m_received = sidechainBuffer();
		return ProcessStatus::Continue;
	}

	EffectControls* controls() override { return nullptr; }

	const AudioBuffer* received() const { return m_received; }

	static Plugin::Descriptor descriptor;

private:
	const AudioBuffer* m_received = nullptr;
};

Plugin::Descriptor SidechainProbeEffect::descriptor{
	"sidechainprobe", "Sidechain Probe", "test", "LMMS", 1,
	Plugin::Type::Effect, nullptr, ""
};

} // namespace

class HostedEffectTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		Engine::init(true);
	}

	void cleanupTestCase()
	{
		Engine::destroy();
	}

	void processesAndControlsParameters()
	{
		static const Plugin::Descriptor descriptor{
			"hostedeffecttest", "Hosted Effect Test", "test", "LMMS", 1,
			Plugin::Type::Effect, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		HostedEffect effect(&descriptor, nullptr, nullptr, std::move(host));
		effect.initializeModels();

		constexpr f_cnt_t frames = 64;
		std::vector<SampleFrame> buffer(
			static_cast<std::size_t>(frames), SampleFrame(1.0f));

		effect.processImpl(buffer.data(), frames);
		for (f_cnt_t frame = 0; frame < frames; ++frame)
		{
			QCOMPARE(buffer[static_cast<std::size_t>(frame)][0], 0.5f);
			QCOMPARE(buffer[static_cast<std::size_t>(frame)][1], 0.5f);
		}

		QCOMPARE(effect.controls()->controlCount(), 2);
		QCOMPARE(effect.latency(), 42);

		effect.hostedControls().parameterModels().model(0)->setValue(0.75f);
		effect.hostedControls().parameterModels().queueChanges(frames);
		QCOMPARE(hostPtr->m_calls.size(), 1u);
		QCOMPARE(hostPtr->m_calls[0].id, 7u);
	}

	void passesSidechainBus()
	{
		static const Plugin::Descriptor descriptor{
			"hostedeffecttest", "Hosted Effect Test", "test", "LMMS", 1,
			Plugin::Type::Effect, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		hostPtr->m_inputBuses.push_back(PluginBusInfo{
			QStringLiteral("Sidechain"), 2, true,
			PluginBusRole::Sidechain, true });
		HostedEffect effect(&descriptor, nullptr, nullptr, std::move(host));
		effect.initializeModels();

		constexpr f_cnt_t frames = 64;
		AudioBuffer sidechain(frames, 2);
		auto sideView = sidechain.groupBuffers(0);
		for (ch_cnt_t channel = 0; channel < 2; ++channel)
		{
			std::fill(sideView.buffer(channel).begin(),
				sideView.buffer(channel).end(), 0.25f);
		}
		effect.setSidechainBuffer(&sidechain);

		std::vector<SampleFrame> buffer(
			static_cast<std::size_t>(frames), SampleFrame(1.0f));
		effect.processImpl(buffer.data(), frames);
		QCOMPARE(hostPtr->m_lastInputBusCount, 2);
		QCOMPARE(hostPtr->m_lastSidechainSample, 0.25f);
	}

	void passesMultiOutputBus()
	{
		static const Plugin::Descriptor descriptor{
			"hostedeffecttest", "Hosted Effect Test", "test", "LMMS", 1,
			Plugin::Type::Effect, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		hostPtr->m_outputBuses.push_back(PluginBusInfo{
			QStringLiteral("Aux 1"), 2, false,
			PluginBusRole::Auxiliary, false });
		HostedEffect effect(&descriptor, nullptr, nullptr, std::move(host));
		effect.initializeModels();
		QVERIFY(effect.supportsMultiOutput());

		constexpr f_cnt_t frames = 64;
		AudioBuffer second(frames, 2);
		effect.setSecondaryOutputBuffer(&second);

		std::vector<SampleFrame> buffer(
			static_cast<std::size_t>(frames), SampleFrame(1.0f));
		effect.processImpl(buffer.data(), frames);
		auto secondView = second.groupBuffers(0);
		for (ch_cnt_t channel = 0; channel < 2; ++channel)
		{
			for (f_cnt_t frame = 0; frame < frames; ++frame)
			{
				QCOMPARE(secondView.buffer(channel)[frame], 0.25f);
			}
		}
	}

	void effectChainDeliversSidechain()
	{
		EffectChain chain(nullptr);
		auto* const probe = new SidechainProbeEffect();
		chain.appendEffect(probe);

		AudioBuffer main(64, 2);
		main.allocateInterleavedBuffer();
		auto mainView = main.groupBuffers(0);
		for (ch_cnt_t channel = 0; channel < 2; ++channel)
		{
			std::fill(mainView.buffer(channel).begin(),
				mainView.buffer(channel).end(), 1.0f);
		}
		main.updateAllSilenceFlags();
		AudioBuffer sidechain(64, 2);
		chain.setSidechainBuffer(&sidechain);
		QVERIFY(chain.processAudioBuffer(main));
		QCOMPARE(probe->received(), &sidechain);
	}

	void reconfiguresOnAudioDeviceChange()
	{
		static const Plugin::Descriptor descriptor{
			"hostedeffecttest", "Hosted Effect Test", "test", "LMMS", 1,
			Plugin::Type::Effect, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		HostedEffect effect(&descriptor, nullptr, nullptr, std::move(host));
		effect.initializeModels();

		auto* engine = Engine::audioEngine();
		QVERIFY(engine != nullptr);
		emit engine->sampleRateChanged();

		QCOMPARE(hostPtr->m_reconfigurations.size(), 1u);
		QCOMPARE(hostPtr->m_reconfigurations.front().sampleRate,
			static_cast<double>(engine->outputSampleRate()));
		QCOMPARE(hostPtr->m_reconfigurations.front().maxBlockSize,
			static_cast<int>(engine->framesPerPeriod()));
	}

	void snapshotsAndPortableState()
	{
		static const Plugin::Descriptor descriptor{
			"hostedeffecttest", "Hosted Effect Test", "test", "LMMS", 1,
			Plugin::Type::Effect, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		hostPtr->m_stateData = QByteArrayLiteral("/missing/sample.wav");
		HostedEffect effect(&descriptor, nullptr, nullptr, std::move(host));
		effect.initializeModels();

		QVERIFY(effect.missingExternalResources().contains(
			QStringLiteral("/missing/sample.wav")));
		QString error;
		QVERIFY(effect.relocateExternalResource(
			QStringLiteral("/missing/sample.wav"),
			QStringLiteral("/found/sample.wav"), &error));
		QVERIFY(hostPtr->m_loadedState.contains("/found/sample.wav"));

		hostPtr->m_stateData = QByteArrayLiteral("snapshot");
		QVERIFY(effect.storeSnapshot(0));
		QVERIFY(effect.hasSnapshot(0));
		hostPtr->m_stateData = QByteArrayLiteral("changed");
		QVERIFY(effect.recallSnapshot(0));
		QCOMPARE(hostPtr->m_loadedState, QByteArrayLiteral("snapshot"));
		effect.setCustomPresetState(true);
		QVERIFY(effect.hasCustomPresetState());
	}

	void roundTripsState()
	{
		static const Plugin::Descriptor descriptor{
			"hostedeffecttest", "Hosted Effect Test", "test", "LMMS", 1,
			Plugin::Type::Effect, nullptr, ""
		};

		auto host = std::make_unique<FakePluginHost>();
		auto* const hostPtr = host.get();
		HostedEffect effect(&descriptor, nullptr, nullptr, std::move(host));
		effect.initializeModels();
		effect.hostedControls().parameterModels().model(0)->setValue(0.25f);

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		effect.hostedControls().saveSettings(document, root);
		QVERIFY(root.hasAttribute(QStringLiteral("param7")));
		QVERIFY(root.hasAttribute(QStringLiteral("hoststate")));

		effect.hostedControls().parameterModels().model(0)->setValue(0.75f);
		hostPtr->m_values[7] = 0.25;
		effect.hostedControls().loadSettings(root);
		QCOMPARE(effect.hostedControls().parameterModels().model(0)->value(),
			0.25f);
	}

	void reportsFailedStateSave()
	{
		static const Plugin::Descriptor descriptor{
			"hostedeffecttest", "Hosted Effect Test", "test", "LMMS", 1,
			Plugin::Type::Effect, nullptr, ""
		};
		auto host = std::make_unique<FakePluginHost>();
		host->m_failStateSave = true;
		HostedEffect effect(&descriptor, nullptr, nullptr, std::move(host));
		effect.initializeModels();

		auto* song = Engine::getSong();
		QVERIFY(song != nullptr);
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		QVERIFY(song->saveProjectFile(dir.filePath(QStringLiteral("baseline.mmp"))));
		QVERIFY(!song->pluginSaveFailed());

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		effect.hostedControls().saveSettings(document, root);
		QVERIFY(song->pluginSaveFailed());
		QVERIFY(!root.hasAttribute(QStringLiteral("hoststate")));
	}
};

QTEST_GUILESS_MAIN(HostedEffectTest)

#include "HostedEffectTest.moc"
