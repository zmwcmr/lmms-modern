/*
 * HostedPluginModelsTest.cpp - tests for the generic parameter bridge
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

#include <cmath>

#include <QDomDocument>
#include <QDomElement>

#include "AutomatableModel.h"
#include "AutomationClip.h"
#include "AutomationTrack.h"
#include "Controller.h"
#include "ControllerConnection.h"
#include "Engine.h"
#include "FakePluginHost.h"
#include "HostedPluginModels.h"
#include "MidiController.h"
#include "Model.h"
#include "Song.h"

using namespace lmms;

class HostedPluginModelsTest : public QObject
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

	void createsModels()
	{
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);

		QCOMPARE(models.count(), 2);
		QCOMPARE(models.settingPrefix(), QStringLiteral("param"));
		QCOMPARE(models.model(0)->value(), 0.5f);
		QCOMPARE(models.model(1)->value(), 25.0f);
		QCOMPARE(models.model(1)->maxValue(), 100.0f);
		QCOMPARE(models.parameter(0).id, 7u);
	}

	void queuesChanges()
	{
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);

		models.model(0)->setValue(0.75f);
		models.queueChanges(64);
		QCOMPARE(host.m_calls.size(), 1u);
		QCOMPARE(host.m_calls[0].id, 7u);
		QCOMPARE(host.m_calls[0].value, 0.75);
		QCOMPARE(host.m_calls[0].sampleOffset, 0);
	}

	void queuesAutomationAtFrameOffsets()
	{
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);

		auto* const model = models.model(0);
		QVERIFY(model != nullptr);
		AutomationTrack track(Engine::getSong());
		AutomationClip clip(&track);
		QVERIFY(clip.addObject(model));
		QVERIFY(model->isAutomated());

		// Two automation ticks inside the same audio period keep their frame
		// positions instead of collapsing into one block-start change.
		model->setValueAtFrame(0.2f, 0);
		model->setValueAtFrame(0.8f, 32);
		models.queueChanges(64);

		QCOMPARE(host.m_calls.size(), 2u);
		QCOMPARE(host.m_calls[0].id, 7u);
		QCOMPARE(host.m_calls[0].sampleOffset, 0);
		QVERIFY(std::abs(host.m_calls[0].value - 0.2) < 0.01);
		QCOMPARE(host.m_calls[1].id, 7u);
		QCOMPARE(host.m_calls[1].sampleOffset, 32);
		QVERIFY(std::abs(host.m_calls[1].value - 0.8) < 0.01);
	}

	void hostFeedbackRespectsAutomation()
	{
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);
		auto* const model = models.model(0);
		QVERIFY(model != nullptr);
		AutomationTrack track(Engine::getSong());
		AutomationClip clip(&track);
		QVERIFY(clip.addObject(model));
		model->setValueAtFrame(0.8f, 0);

		models.setValueFromHost(7, 0.1);
		QVERIFY(std::abs(model->value() - 0.8f) < 0.01f);
	}

	void controllerCurveUsesFrameOffsets()
	{
		class CurveController : public Controller
		{
		public:
			CurveController() :
				Controller(ControllerType::Dummy, nullptr, QString())
			{
				setSampleExact(true);
				m_bufferLastUpdated = -1;
			}

		protected:
			void updateValueBuffer() override
			{
				if (m_bufferLastUpdated == s_periods) { return; }
				const int length = m_valueBuffer.length();
				for (int frame = 0; frame < length; ++frame)
				{
					m_valueBuffer[frame] = length > 1
						? 0.2f + 0.6f * frame / (length - 1) : 0.2f;
				}
				m_bufferLastUpdated = s_periods;
			}
		};

		CurveController controller;
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);
		auto* const model = models.model(0);
		QVERIFY(model != nullptr);
		model->setControllerConnection(new ControllerConnection(&controller));

		const int frames = Engine::audioEngine()->framesPerPeriod();
		models.queueChanges(frames);
		QVERIFY(host.m_calls.size() >= 2u);
		QCOMPARE(host.m_calls.front().id, 7u);
		QCOMPARE(host.m_calls.front().sampleOffset, 0);
		QVERIFY(std::abs(host.m_calls.front().value - 0.2) < 0.05);
		QCOMPARE(host.m_calls.back().sampleOffset, frames - 1);
		QVERIFY(std::abs(host.m_calls.back().value - 0.8) < 0.05);
	}

	void refreshesFromHost()
	{
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);

		host.m_values[7] = 0.25;
		models.refreshFromHost();
		QCOMPARE(models.model(0)->value(), 0.25f);
	}

	void controllerConnectionRoundTrips()
	{
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);
		auto* const model = models.model(0);
		QVERIFY(model != nullptr);
		model->setControllerConnection(new ControllerConnection(
			new MidiController(Engine::getSong())));

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		models.saveSettings(document, root);

		Model restoredParent(nullptr);
		FakePluginHost restoredHost;
		HostedPluginModels restored;
		restored.initialize(&restoredParent, &restoredHost);
		restored.loadSettings(root);
		auto* const restoredModel = restored.model(0);
		QVERIFY(restoredModel != nullptr);
		QVERIFY(restoredModel->controllerConnection() != nullptr);
		QVERIFY(dynamic_cast<MidiController*>(
			restoredModel->controllerConnection()->getController()) != nullptr);
	}

	void roundTripsXml()
	{
		Model parent(nullptr);
		FakePluginHost host;
		HostedPluginModels models;
		models.initialize(&parent, &host);

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		models.saveSettings(document, root);
		QVERIFY(root.hasAttribute(QStringLiteral("param7")));
		QVERIFY(root.hasAttribute(QStringLiteral("param9")));

		models.model(0)->setValue(0.1f);
		models.loadSettings(root);
		QCOMPARE(models.model(0)->value(), 0.5f);
		QCOMPARE(models.model(1)->value(), 25.0f);
	}
};

QTEST_GUILESS_MAIN(HostedPluginModelsTest)

#include "HostedPluginModelsTest.moc"
