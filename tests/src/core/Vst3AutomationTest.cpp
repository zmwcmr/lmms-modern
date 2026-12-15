/*
 * Vst3AutomationTest.cpp - VST3 parameter automation save/load test
 *
 * Copyright (c) 2026 LMMS developers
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

#include <cmath>
#include <vector>

#include <QDomDocument>
#include <QDomElement>
#include <QtTest>

#include "AutomationClip.h"
#include "AutomationTrack.h"
#include "ControllerConnection.h"
#include "Engine.h"
#include "MidiController.h"
#include "Model.h"
#include "TimePos.h"
#include "Song.h"
#include "Vst3Host.h"
#include "Vst3ParameterModels.h"

class Vst3AutomationTest : public QObject
{
	Q_OBJECT
private slots:
	void initTestCase()
	{
		lmms::Engine::init(true);
	}

	void cleanupTestCase()
	{
		lmms::Engine::destroy();
	}

	void parameterAutomationUsesFrameOffsets()
	{
		lmms::Vst3Host host;
		QString error;
		QVERIFY2(host.load(QStringLiteral(VST3_FAKE_BUNDLE),
			QStringLiteral(VST3_FAKE_CLASS), 48000.0, 512, &error),
			qPrintable(error));
		lmms::Model parent(nullptr);
		lmms::Vst3ParameterModels models;
		models.initialize(&parent, &host);
		QCOMPARE(models.count(), 1);
		auto* const model = models.model(0);
		QVERIFY(model != nullptr);

		lmms::AutomationTrack automationTrack(lmms::Engine::getSong());
		lmms::AutomationClip clip(&automationTrack);
		QVERIFY(clip.addObject(model));

		struct QueuedEvent
		{
			uint32_t id;
			double value;
			int frame;
		};
		std::vector<QueuedEvent> events;
		models.setQueueCallback([&events](uint32_t id, double value,
			int frame) {
			events.push_back({id, value, frame});
		});
		model->setValueAtFrame(0.2f, 0);
		model->setValueAtFrame(0.75f, 24);
		models.queueChanges(64);

		QCOMPARE(events.size(), std::size_t(2));
		QCOMPARE(events[0].id, 1u);
		QCOMPARE(events[0].frame, 0);
		QVERIFY(std::abs(events[0].value - 0.2) < 0.01);
		QCOMPARE(events[1].id, 1u);
		QCOMPARE(events[1].frame, 24);
		QVERIFY(std::abs(events[1].value - 0.75) < 0.01);
	}

	void hostFeedbackRespectsAutomation()
	{
		lmms::Vst3Host host;
		QString error;
		QVERIFY2(host.load(QStringLiteral(VST3_FAKE_BUNDLE),
			QStringLiteral(VST3_FAKE_CLASS), 48000.0, 512, &error),
			qPrintable(error));
		lmms::Model parent(nullptr);
		lmms::Vst3ParameterModels models;
		models.initialize(&parent, &host);
		auto* const model = models.model(0);
		QVERIFY(model != nullptr);
		lmms::AutomationTrack track(lmms::Engine::getSong());
		lmms::AutomationClip clip(&track);
		QVERIFY(clip.addObject(model));
		model->setValueAtFrame(0.75f, 0);

		models.setValueFromHost(1, 0.1);
		QVERIFY(std::abs(model->value() - 0.75f) < 0.01f);
	}

	void controllerConnectionRoundTrips()
	{
		lmms::Vst3Host host;
		QString error;
		QVERIFY2(host.load(QStringLiteral(VST3_FAKE_BUNDLE),
			QStringLiteral(VST3_FAKE_CLASS), 48000.0, 512, &error),
			qPrintable(error));
		lmms::Model parent(nullptr);
		lmms::Vst3ParameterModels models;
		models.initialize(&parent, &host);
		auto* const model = models.model(0);
		QVERIFY(model != nullptr);
		model->setControllerConnection(new lmms::ControllerConnection(
			new lmms::MidiController(lmms::Engine::getSong())));

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("root"));
		document.appendChild(root);
		models.saveSettings(document, root);

		lmms::Model restoredParent(nullptr);
		lmms::Vst3ParameterModels restored;
		restored.initialize(&restoredParent, &host);
		restored.loadSettings(root);
		auto* const restoredModel = restored.model(0);
		QVERIFY(restoredModel != nullptr);
		QVERIFY(restoredModel->controllerConnection() != nullptr);
		QVERIFY(dynamic_cast<lmms::MidiController*>(
			restoredModel->controllerConnection()->getController()) != nullptr);
	}

	void parameterAutomationRoundTrip()
	{
		lmms::Vst3Host host;
		QString error;
		QVERIFY2(host.load(QStringLiteral(VST3_FAKE_BUNDLE),
			QStringLiteral(VST3_FAKE_CLASS), 48000.0, 512, &error),
			qPrintable(error));
		QCOMPARE(host.parameters().size(), size_t(1));

		lmms::Model parent(nullptr);
		lmms::Vst3ParameterModels models;
		models.initialize(&parent, &host);
		QCOMPARE(models.count(), 1);
		auto* const model = models.model(0);
		QVERIFY(model != nullptr);

		lmms::AutomationTrack automationTrack(lmms::Engine::getSong());
		lmms::AutomationClip clip(&automationTrack);
		QVERIFY(clip.addObject(model));
		clip.putValue(lmms::TimePos(0), 0.75f);
		model->setValue(0.75f, true);
		QVERIFY(model->isAutomated());

		QDomDocument document;
		QDomElement parentElement = document.createElement(QStringLiteral("root"));
		document.appendChild(parentElement);
		models.saveSettings(document, parentElement);
		QVERIFY(!parentElement.firstChildElement(QStringLiteral("vst3p1")).isNull());

		model->setValue(0.2f);
		models.loadSettings(parentElement);
		QCOMPARE(model->value(), 0.75f);

		lmms::Vst3ParameterModels manualModels;
		manualModels.initialize(&parent, &host);
		QCOMPARE(manualModels.count(), 1);
		auto* const manualModel = manualModels.model(0);
		QVERIFY(manualModel != nullptr);
		manualModel->setValue(0.75f);
		manualModels.queueChanges(64);
		std::vector<float> left(64);
		std::vector<float> right(64);
		host.process(nullptr, nullptr, left.data(), right.data(), 64);
		QVERIFY(std::abs(host.parameterNormalised(1) - 0.75) < 0.01);
	}
};

QTEST_MAIN(Vst3AutomationTest)
#include "Vst3AutomationTest.moc"
