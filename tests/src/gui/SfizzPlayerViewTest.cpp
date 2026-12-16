/*
 * SfizzPlayerViewTest.cpp - GUI test for the SFZ Player panel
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

#include <QDir>
#include <QFile>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>

#include "ConfigManager.h"
#include "Engine.h"
#include "GuiApplication.h"
#include "Instrument.h"
#include "InstrumentTrack.h"
#include "InstrumentTrackView.h"
#include "InstrumentTrackWindow.h"
#include "MainWindow.h"
#include "NotePlayHandle.h"
#include "Plugin.h"
#include "SfzUi.h"
#include "SfzUiView.h"
#include "Song.h"
#include "SongEditor.h"
#include "Track.h"
#include "TrackContainerView.h"

using namespace lmms;
using namespace lmms::gui;

namespace
{

bool writeFile(const QString& path, const QByteArray& content)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) { return false; }
	return file.write(content) == content.size();
}

//! Writes a 30x120 sprite sheet with four frames plus a matching view XML
QString makeInstrumentWithUi(const QTemporaryDir& dir)
{
	QImage frames(30, 120, QImage::Format_ARGB32);
	frames.fill(QColor(90, 140, 200));
	if (!frames.save(dir.filePath("knob.png"))) { return QString(); }

	const QString sfz = dir.filePath("inst.sfz");
	if (!writeFile(sfz, "<region> sample=tone.wav lokey=0 hikey=127\n")) { return QString(); }

	const QString xml = dir.filePath("inst.xml");
	if (!writeFile(xml,
			"<GUI w=\"240\" h=\"160\">\n"
			"  <StaticText x=\"8\" y=\"8\" w=\"224\" h=\"18\" text=\"Drums\" color_text=\"#FFFFFFFF\"/>\n"
			"  <Knob param=\"70\" x=\"20\" y=\"40\" image=\"knob.png\" frames=\"4\"/>\n"
			"  <OnOffButton param=\"71\" x=\"80\" y=\"40\" w=\"30\" h=\"30\" image=\"knob.png\"/>\n"
			"</GUI>\n"))
	{
		return QString();
	}

	return sfz;
}

} // namespace

class SfizzPlayerViewTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		// main.cpp normally does this before creating the GUI
		NotePlayHandleManager::init();
		QVERIFY(m_workspace.isValid());
		ConfigManager::inst()->setWorkingDir(m_workspace.path());
		ConfigManager::inst()->setValue("app", "configured", "1");
		ConfigManager::inst()->setValue("audioengine", "audiodev", "Dummy (no sound output)");
		ConfigManager::inst()->setValue("audioengine", "mididev", "Dummy");

		m_gui = new GuiApplication;
		QVERIFY(m_gui->mainWindow() != nullptr);
		m_gui->mainWindow()->show();
		QTest::qWait(150);
	}

	//! Regression: the panel must survive its first paint. A knob bound to a
	//! model of the wrong type has no model at all (Knob is a FloatModel view)
	//! and dereferences a null pointer while painting.
	void panelCanBeShownAndPainted()
	{
		auto* const song = Engine::getSong();
		QVERIFY(song != nullptr);

		auto* const track = dynamic_cast<InstrumentTrack*>(
				Track::create(Track::Type::Instrument, song));
		QVERIFY(track != nullptr);

		Instrument* const instrument = track->loadInstrument("sfizzplayer");
		QVERIFY(instrument != nullptr);
		QCOMPARE(instrument->nodeName(), QString("sfizzplayer"));

		// Creating the track makes the song editor create its view, which owns
		// the instrument window.
		auto* const songEditor = m_gui->songEditor()->m_editor;
		QVERIFY(songEditor != nullptr);

		auto* const trackView = dynamic_cast<InstrumentTrackView*>(
				songEditor->createTrackView(track));
		QVERIFY(trackView != nullptr);

		InstrumentTrackWindow* const window = trackView->getInstrumentTrackWindow();
		QVERIFY(window != nullptr);

		window->show();
		QTest::qWait(100);

		const QPixmap pixmap = window->grab();
		QVERIFY(!pixmap.isNull());
		QVERIFY(pixmap.width() > 0);
		QVERIFY(pixmap.height() > 0);
	}

	//! A file with an ARIA view must be shown through the bitmap panel
	void panelUsesInstrumentUi()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const QString sfz = makeInstrumentWithUi(dir);
		QVERIFY(!sfz.isEmpty());

		auto* const track = dynamic_cast<InstrumentTrack*>(
				Track::create(Track::Type::Instrument, Engine::getSong()));
		QVERIFY(track != nullptr);

		Instrument* const instrument = track->loadInstrument("sfizzplayer");
		QVERIFY(instrument != nullptr);
		instrument->loadFile(sfz);

		auto* const trackView = dynamic_cast<InstrumentTrackView*>(
				m_gui->songEditor()->m_editor->createTrackView(track));
		QVERIFY(trackView != nullptr);

		InstrumentTrackWindow* const window = trackView->getInstrumentTrackWindow();
		QVERIFY(window != nullptr);
		window->show();
		QTest::qWait(100);

		QWidget* const uiView = window->findChild<QWidget*>(QStringLiteral("sfizzUiView"));
		QVERIFY(uiView != nullptr);
		QCOMPARE(uiView->size(), QSize(240, 160));

		QVERIFY(!uiView->grab().isNull());
		QVERIFY(!window->grab().isNull());
	}

	//! Turning a knob has to emit a CC change the plugin can hand to the engine
	void knobTurnsAndButtonsToggle()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());

		QImage frames(30, 120, QImage::Format_ARGB32);
		frames.fill(QColor(90, 140, 200));
		QVERIFY(frames.save(dir.filePath("knob.png")));

		const QString xml = dir.filePath("ui.xml");
		QVERIFY(writeFile(xml,
				"<GUI w=\"240\" h=\"160\">\n"
				"  <Knob param=\"70\" x=\"20\" y=\"40\" image=\"knob.png\" frames=\"4\"/>\n"
				"  <OnOffButton param=\"71\" x=\"80\" y=\"40\" w=\"30\" h=\"30\" image=\"knob.png\"/>\n"
				"</GUI>\n"));

		SfzUi ui;
		QVERIFY(ui.load(xml, 1.0));
		QCOMPARE(ui.elements().size(), 2);

		QHash<int, int> initialValues;
		initialValues.insert(70, 64);
		initialValues.insert(71, 0);
		gui::SfzUiView view(ui, initialValues, {});

		QSignalSpy spy(&view, &gui::SfzUiView::ccChanged);

		const QPoint knobCenter = ui.elements().at(0).rect.center();
		const QPoint global = view.mapToGlobal(knobCenter);
		QWheelEvent wheel(QPointF(knobCenter), QPointF(global), QPoint(), QPoint(0, 120),
				Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
		QApplication::sendEvent(&view, &wheel);

		QCOMPARE(view.valueFor(70), 65);
		QCOMPARE(spy.count(), 1);
		QCOMPARE(spy.at(0).at(0).toInt(), 70);
		QCOMPARE(spy.at(0).at(1).toInt(), 65);

		const QPoint buttonCenter = ui.elements().at(1).rect.center();
		QMouseEvent press(QEvent::MouseButtonPress, buttonCenter, view.mapToGlobal(buttonCenter),
				Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &press);
		QMouseEvent release(QEvent::MouseButtonRelease, buttonCenter, view.mapToGlobal(buttonCenter),
				Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &release);

		QCOMPARE(view.valueFor(71), 127);
		QCOMPARE(spy.count(), 2);
	}

	void cleanupTestCase()
	{
		// Stop the engine and clear the project while the GUI singleton is
		// still alive: Track::~Track() closes its view and the view calls
		// back into the GUI.
		Engine::destroy();
		delete m_gui;
		m_gui = nullptr;
	}

	//! Opt-in: paints a real Sforzando instrument
	//! LMMS_SFZ_UI_SAMPLE=.../SM_Drums_kit.sfz LMMS_SFZ_UI_SCREENSHOT=/tmp/ui.png
	void paintsRealInstrumentUi()
	{
		const QString sfz = qEnvironmentVariable("LMMS_SFZ_UI_SAMPLE");
		if (sfz.isEmpty()) { QSKIP("LMMS_SFZ_UI_SAMPLE is not set"); }
		QVERIFY(QFileInfo::exists(sfz));

		auto* const track = dynamic_cast<InstrumentTrack*>(
				Track::create(Track::Type::Instrument, Engine::getSong()));
		QVERIFY(track != nullptr);

		Instrument* const instrument = track->loadInstrument("sfizzplayer");
		QVERIFY(instrument != nullptr);
		instrument->loadFile(sfz);

		auto* const trackView = dynamic_cast<InstrumentTrackView*>(
				m_gui->songEditor()->m_editor->createTrackView(track));
		QVERIFY(trackView != nullptr);

		InstrumentTrackWindow* const window = trackView->getInstrumentTrackWindow();
		QVERIFY(window != nullptr);
		window->show();
		QTest::qWait(300);

		QWidget* const uiView = window->findChild<QWidget*>(QStringLiteral("sfizzUiView"));
		QVERIFY(uiView != nullptr);

		const QPixmap pixmap = uiView->grab();
		QVERIFY(!pixmap.isNull());
		QCOMPARE(pixmap.size(), uiView->size());

		const QString screenshot = qEnvironmentVariable("LMMS_SFZ_UI_SCREENSHOT");
		if (!screenshot.isEmpty()) { QVERIFY(pixmap.save(screenshot)); }
	}

private:
	QTemporaryDir m_workspace;
	GuiApplication* m_gui = nullptr;
};

QTEST_MAIN(SfizzPlayerViewTest)
#include "SfizzPlayerViewTest.moc"
