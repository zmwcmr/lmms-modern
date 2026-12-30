/*
 * TempoMapTest.cpp - tests for segmented tempo and time signature mapping
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include <QtTest>

#include <QDomDocument>
#include <QDomElement>

#include <cmath>

#include "TempoMap.h"
#include "TimePos.h"

using namespace lmms;

class TempoMapTest : public QObject
{
	Q_OBJECT

private slots:
	void piecewiseConversion()
	{
		TempoMap map;
		map.reset(120.0, 4, 4);
		map.setTempo(192, 240.0);
		map.setTimeSignature(192, 7, 8);
		map.setTempo(360, 60.0);
		map.setTimeSignature(360, 3, 4);
		QCOMPARE(map.segments().size(), std::size_t{3});

		QCOMPARE(map.tempoAt(0), 120.0);
		QCOMPARE(map.tempoAt(191), 120.0);
		QCOMPARE(map.tempoAt(192), 240.0);
		QCOMPARE(map.tempoAt(359), 240.0);
		QCOMPARE(map.tempoAt(360), 60.0);
		QCOMPARE(map.timeSignatureAt(191).numerator(), 4);
		QCOMPARE(map.timeSignatureAt(191).denominator(), 4);
		QCOMPARE(map.timeSignatureAt(192).numerator(), 7);
		QCOMPARE(map.timeSignatureAt(192).denominator(), 8);
		QCOMPARE(map.timeSignatureAt(360).numerator(), 3);
		QCOMPARE(map.timeSignatureAt(360).denominator(), 4);
		QCOMPARE(map.ticksPerBarAt(0), tick_t{192});
		QCOMPARE(map.ticksPerBarAt(192), tick_t{168});
		QCOMPARE(map.ticksPerBarAt(360), tick_t{144});

		constexpr sample_rate_t rate = 48000;
		const double fpt120 = 48000.0 * 60.0 / (120.0 * 48.0);
		const double fpt240 = 48000.0 * 60.0 / (240.0 * 48.0);
		const double fpt60 = 48000.0 * 60.0 / (60.0 * 48.0);
		QVERIFY(std::abs(map.framesPerTickAt(0, rate) - fpt120) < 1e-9);
		QVERIFY(std::abs(map.framesPerTickAt(192, rate) - fpt240) < 1e-9);
		QVERIFY(std::abs(map.framesPerTickAt(360, rate) - fpt60) < 1e-9);

		const double at192 = 192.0 * fpt120;
		const double at360 = at192 + 168.0 * fpt240;
		const double at504 = at360 + 144.0 * fpt60;
		QVERIFY(std::abs(map.framesAtTick(0, rate)) < 1e-9);
		QVERIFY(std::abs(map.framesAtTick(192, rate) - at192) < 1e-6);
		QVERIFY(std::abs(map.framesAtTick(360, rate) - at360) < 1e-6);
		QVERIFY(std::abs(map.framesAtTick(504, rate) - at504) < 1e-6);
		QVERIFY(std::abs(map.secondsAtTick(504, rate) - at504 / rate) < 1e-9);

		QVERIFY(std::abs(map.tickAtFrames(at192, rate) - 192.0) < 1e-6);
		QVERIFY(std::abs(map.tickAtFrames(at360, rate) - 360.0) < 1e-6);
		QVERIFY(std::abs(map.tickAtFrames(at504, rate) - 504.0) < 1e-6);
		QVERIFY(std::abs(map.tickAtFrames(at192 + fpt240 * 10.0, rate)
			- 202.0) < 1e-6);

		QVERIFY(std::abs(map.barPositionQuartersAt(0)) < 1e-9);
		QVERIFY(std::abs(map.barPositionQuartersAt(192) - 4.0) < 1e-9);
		QVERIFY(std::abs(map.barPositionQuartersAt(360) - 7.5) < 1e-9);
		QVERIFY(std::abs(map.barPositionQuartersAt(504) - 10.5) < 1e-9);
	}

	void singleChangesPreserveOtherFields()
	{
		TempoMap map;
		map.reset(120.0, 4, 4);
		map.setTempo(96, 180.0);
		QCOMPARE(map.timeSignatureAt(96).numerator(), 4);
		map.setTimeSignature(96, 7, 8);
		QCOMPARE(map.tempoAt(96), 180.0);
		QCOMPARE(map.tempoAt(0), 120.0);
		QCOMPARE(map.timeSignatureAt(0).numerator(), 4);
		QCOMPARE(map.segments().size(), std::size_t{2});
		QVERIFY(map.removeSegment(96));
		QVERIFY(!map.removeSegment(0));
		QVERIFY(!map.removeSegment(96));
		QCOMPARE(map.segments().size(), std::size_t{1});
		QCOMPARE(map.tempoAt(96), 120.0);
	}

	void roundTripAndInvalidXml()
	{
		TempoMap original;
		original.reset(123.0, 4, 4);
		original.setSegment(192, 76.0, 7, 8);
		original.setSegment(480, 240.0, 3, 4);

		QDomDocument document;
		QDomElement root = document.createElement(QStringLiteral("song"));
		document.appendChild(root);
		original.save(document, root);
		QDomElement mapElement = root.firstChildElement(QStringLiteral("tempomap"));
		QVERIFY(!mapElement.isNull());

		TempoMap restored;
		QVERIFY(restored.load(mapElement));
		QCOMPARE(restored.segments().size(), original.segments().size());
		for (std::size_t i = 0; i < original.segments().size(); ++i)
		{
			QCOMPARE(restored.segments()[i].tick, original.segments()[i].tick);
			QVERIFY(std::abs(restored.segments()[i].bpm
				- original.segments()[i].bpm) < 1e-9);
			QCOMPARE(restored.segments()[i].numerator,
				original.segments()[i].numerator);
			QCOMPARE(restored.segments()[i].denominator,
				original.segments()[i].denominator);
		}

		// Invalid version or missing base stays valid but is rejected.
		TempoMap untouched;
		untouched.reset(111.0, 4, 4);
		QDomElement bad = document.createElement(QStringLiteral("tempomap"));
		bad.setAttribute(QStringLiteral("version"), 9);
		QVERIFY(!untouched.load(bad));
		QCOMPARE(untouched.segments().size(), std::size_t{1});
		QCOMPARE(untouched.tempoAt(0), 111.0);

		// A saved segment list without a tick-0 base keeps the existing base.
		QDomElement noBase = document.createElement(QStringLiteral("tempomap"));
		noBase.setAttribute(QStringLiteral("version"), 1);
		QDomElement segment = document.createElement(QStringLiteral("segment"));
		segment.setAttribute(QStringLiteral("tick"), 48);
		segment.setAttribute(QStringLiteral("bpm"), 200.0);
		segment.setAttribute(QStringLiteral("numerator"), 5);
		segment.setAttribute(QStringLiteral("denominator"), 4);
		noBase.appendChild(segment);
		TempoMap withBase;
		withBase.reset(111.0, 3, 4);
		QVERIFY(withBase.load(noBase));
		QCOMPARE(withBase.segments().size(), std::size_t{2});
		QCOMPARE(withBase.tempoAt(0), 111.0);
		QCOMPARE(withBase.timeSignatureAt(0).numerator(), 3);
		QCOMPARE(withBase.tempoAt(48), 200.0);
		QCOMPARE(withBase.timeSignatureAt(48).numerator(), 5);
	}

	void constantMapMatchesLegacyFormula()
	{
		TempoMap map;
		map.reset(140.0, 4, 4);
		constexpr sample_rate_t rate = 44100;
		for (const tick_t tick : {tick_t{0}, tick_t{1}, tick_t{96}, tick_t{192},
			tick_t{1234}})
		{
			const double expected = static_cast<double>(tick) * rate * 60.0
				/ (140.0 * 48.0);
			QVERIFY(std::abs(map.framesAtTick(tick, rate) - expected) < 1e-6);
			QVERIFY(std::abs(map.barPositionQuartersAt(tick)
				- (tick / 192) * 4.0) < 1e-9);
		}
	}
};

QTEST_GUILESS_MAIN(TempoMapTest)

#include "TempoMapTest.moc"
