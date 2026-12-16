#include <QTemporaryDir>
#include <QtTest>

#include "AudioDevice.h"
#include "ClipView.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "GuiApplication.h"
#include "InstrumentTrack.h"
#include "MidiClip.h"
#include "PositionLine.h"
#include "SampleBuffer.h"
#include "SampleClip.h"
#include "SampleTrack.h"
#include "Song.h"
#include "SongEditor.h"
#include "TimeLineWidget.h"
#include "TrackContentWidget.h"
#include "TrackView.h"

using namespace lmms;
using namespace lmms::gui;

class SongEditorScrollTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		QVERIFY(m_workspace.isValid());
		qputenv("LMMS_PLUGIN_DIR", QFile::encodeName(m_workspace.path()));
		QVERIFY(QDir(m_workspace.path()).mkdir("lv2"));
		qputenv("LV2_PATH", QFile::encodeName(m_workspace.filePath("lv2")));
		const auto data = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../data");
		QDir::setSearchPaths("data", {data});
		QDir::setSearchPaths("resources", {data + "/themes/default"});
		auto* config = ConfigManager::inst();
		config->setWorkingDir(m_workspace.path());
		config->loadConfigFile(m_workspace.filePath("lmmsrc.xml"));
		config->setValue("app", "configured", "1");
		config->setValue("ui", "animations", "0");
		config->setValue("audioengine", "audiodev", "Dummy (no sound output)");
		config->setValue("audioengine", "mididev", "Dummy");
		auto* gui = new GuiApplication;
		Engine::audioEngine()->audioDev()->stopProcessing();
		m_editor = gui->songEditor()->m_editor;
	}

	void scrollingMovesClipsWithoutInvalidatingThem()
	{
		auto* track = new InstrumentTrack(Engine::getSong());
		auto* clip = new MidiClip(track);
		auto* content = m_editor->createTrackView(track)->getTrackContentWidget();
		auto* view = content->clipViewForClip(clip);
		QVERIFY(view);
		m_editor->scrolled(0);
		QVERIFY(!view->grab().isNull());
		QVERIFY(!view->needsUpdate());
		m_editor->scrolled(TimePos::ticksPerBar());
		QCOMPARE(view->x(), -static_cast<int>(m_editor->pixelsPerBar()));
		QVERIFY(!view->needsUpdate());
		m_editor->scrolled(0);
		QCOMPARE(view->x(), 0);
		QVERIFY(!view->needsUpdate());

		clip->setColor(QColor(Qt::red));
		QVERIFY(view->needsUpdate());
		QVERIFY(!view->grab().isNull());
		QVERIFY(!view->needsUpdate());
		const int originalZoom = static_cast<int>(m_editor->pixelsPerBar());
		m_editor->setPixelsPerBar(originalZoom * 2);
		QVERIFY(view->needsUpdate());
		m_editor->setPixelsPerBar(originalZoom);
	}

	void playheadFollowsTheViewport()
	{
		auto* line = m_editor->positionLine();
		const int bar = TimePos::ticksPerBar();
		m_editor->timeLine()->setPlayheadPosition(2 * bar);
		m_editor->scrolled(0);
		const int x = line->x();
		m_editor->scrolled(bar);
		QCOMPARE(line->x(), x - static_cast<int>(m_editor->pixelsPerBar()));
		m_editor->scrolled(3 * bar);
		QVERIFY(line->isHidden());
		m_editor->scrolled(0);
		QVERIFY(!line->isHidden());
		QCOMPARE(line->x(), x);
	}

	void longSampleRepaintsBeyondCachedArea()
	{
		auto* track = new SampleTrack(Engine::getSong());
		auto* clip = new SampleClip(track);
		clip->setSampleBuffer(std::make_shared<SampleBuffer>(
			std::vector<SampleFrame>(64000, SampleFrame(0.5f)), 1000));
		auto* row = m_editor->createTrackView(track);
		// Grabbing a hidden row can trigger a fresh layout on every paint,
		// invalidating the cache before we have a chance to exercise it.
		row->setParent(nullptr);
		row->setAttribute(Qt::WA_DontShowOnScreen);
		row->resize(720, row->height());
		row->show();
		auto* view = row->getTrackContentWidget()->clipViewForClip(clip);
		QVERIFY(view);
		const QRect start(0, 0, 100, view->height());
		QVERIFY(!view->grab(start).isNull());
		const auto far = start.translated(3 * row->width(), 0);
		QVERIFY(view->rect().contains(far));
		for (const auto& area : {far, start})
		{
			QVERIFY(!view->needsUpdate());
			const auto cached = view->grab(area).toImage();
			view->update();
			QCOMPARE(cached, view->grab(area).toImage());
		}
	}

private:
	QTemporaryDir m_workspace;
	SongEditor* m_editor = nullptr;
};

QTEST_MAIN(SongEditorScrollTest)
#include "SongEditorScrollTest.moc"
