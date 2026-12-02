#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest>

#include "AudioDevice.h"
#include "ConfigManager.h"
#include "Engine.h"
#include "GuiApplication.h"
#include "InstrumentTrack.h"
#include "MainWindow.h"
#include "MidiClip.h"
#include "PianoRoll.h"
#include "Song.h"

class PianoRollRecordingTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		QVERIFY(m_workspace.isValid());
		qputenv("LMMS_PLUGIN_DIR", QFile::encodeName(m_workspace.path()));
		qputenv("LV2_PATH", QFile::encodeName(m_workspace.path()));
		const auto data = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../data");
		QDir::setSearchPaths("data", {data});
		QDir::setSearchPaths("resources", {data + "/themes/default"});
		auto* config = lmms::ConfigManager::inst();
		config->setWorkingDir(m_workspace.path());
		config->loadConfigFile(m_workspace.filePath("lmmsrc.xml"));
		config->setValue("app", "configured", "1");
		config->setValue("ui", "animations", "0");
		config->setValue("audioengine", "audiodev", "Dummy (no sound output)");
		config->setValue("audioengine", "mididev", "Dummy");
		m_gui = new lmms::gui::GuiApplication;
		// The assertions drive the widgets directly; keep the audio device
		// from rendering while the GUI is being built and torn down.
		lmms::Engine::audioEngine()->audioDev()->stopProcessing();
		m_track = new lmms::InstrumentTrack(lmms::Engine::getSong());
		m_clip = new lmms::MidiClip(m_track);
		m_roll = m_gui->pianoRoll();
		QVERIFY(m_roll != nullptr);
		m_roll->setCurrentMidiClip(m_clip);
		// The assertions inspect state and render individual buttons; showing
		// the MDI workspace in offscreen mode is not needed and crashes some
		// Qt 5.15 builds while the first paint is processed.
	}

	void cleanupTestCase()
	{
		// Match main(): stop rendering before the widgets are destroyed.
		lmms::Engine::audioEngine()->audioDev()->stopProcessing();
		m_roll->stop();
		m_roll->setCurrentMidiClip(nullptr);
		delete m_track;
		m_track = nullptr;
		// Deliver the track-removal notifications while the views still exist.
		// Otherwise Engine::destroy() processes them against destroyed views.
		QCoreApplication::processEvents();
		delete m_gui;
		m_gui = nullptr;
		// Do not call Engine::destroy() here: it clears the song and delivers
		// queued track-removal events to views destroyed with the GUI, which
		// crashes some Qt 5.15 builds. The process exits after this function.
	}

	void realTimeRecordIndicatorsFollowTheActiveMode()
	{
		auto* record = button("recordButton");
		auto* accompany = button("recordAccompanyButton");
		QVERIFY(record);
		QVERIFY(accompany);

		m_roll->record();
		QVERIFY(m_roll->isRecording());
		QVERIFY(record->property("lmmsRecordingActive").toBool());
		QVERIFY(!accompany->property("lmmsRecordingActive").toBool());
		QVERIFY(hasRedIcon(record));

		m_roll->recordAccompany();
		QVERIFY(m_roll->isRecording());
		QVERIFY(!record->property("lmmsRecordingActive").toBool());
		QVERIFY(accompany->property("lmmsRecordingActive").toBool());
		QVERIFY(hasRedIcon(accompany));

		lmms::Engine::getSong()->stop();
		QVERIFY(!m_roll->isRecording());
		QVERIFY(!accompany->property("lmmsRecordingActive").toBool());
		QVERIFY(!hasRedIcon(accompany));

		m_roll->record();
		QVERIFY(m_roll->isRecording());
		QVERIFY(record->property("lmmsRecordingActive").toBool());
		m_roll->stop();
		QVERIFY(!record->property("lmmsRecordingActive").toBool());
		QVERIFY(!hasRedIcon(record));
	}

	void ignoredRequestWhilePausedKeepsTheOriginalIndicator()
	{
		auto* record = button("recordButton");
		auto* accompany = button("recordAccompanyButton");
		m_roll->record();
		lmms::Engine::getSong()->togglePause();
		QVERIFY(lmms::Engine::getSong()->isPaused());
		m_roll->recordAccompany();
		QVERIFY(m_roll->isRecording());
		QVERIFY(record->property("lmmsRecordingActive").toBool());
		QVERIFY(!accompany->property("lmmsRecordingActive").toBool());
		lmms::Engine::getSong()->togglePause();
		m_roll->recordAccompany();
		QVERIFY(!record->property("lmmsRecordingActive").toBool());
		QVERIFY(accompany->property("lmmsRecordingActive").toBool());
		m_roll->stop();
	}

	void noClipDoesNotLightRecordingButtons()
	{
		m_roll->setCurrentMidiClip(nullptr);
		m_roll->record();
		QVERIFY(!m_roll->isRecording());
		QVERIFY(!button("recordButton")->property("lmmsRecordingActive").toBool());
		m_roll->recordAccompany();
		QVERIFY(!m_roll->isRecording());
		QVERIFY(!button("recordAccompanyButton")->property("lmmsRecordingActive").toBool());
		m_roll->setCurrentMidiClip(m_clip);
	}

	void stepRecordIsRedOnPressAndWhileActive()
	{
		auto* step = button("stepRecordButton");
		QVERIFY(step);
		QVERIFY(!step->property("lmmsRecordingActive").toBool());
		QTest::mousePress(step, Qt::LeftButton);
		QVERIFY(hasRedIcon(step));
		QTest::mouseRelease(step, Qt::LeftButton);
		QVERIFY(step->property("lmmsRecordingActive").toBool());
		QVERIFY(hasRedIcon(step));
		step->click();
		QVERIFY(!step->property("lmmsRecordingActive").toBool());
		QVERIFY(!hasRedIcon(step));
	}

private:
	QToolButton* button(const char* name) const { return m_roll->findChild<QToolButton*>(name); }
	static bool hasRedIcon(QToolButton* button)
	{
		const auto image = button->grab().toImage();
		for (int y = 0; y < image.height(); ++y)
		{
			for (int x = 0; x < image.width(); ++x)
			{
				const auto color = image.pixelColor(x, y);
				if (color.red() > 160 && color.red() > color.green() * 1.5
					&& color.red() > color.blue() * 1.5) { return true; }
			}
		}
		return false;
	}

	QTemporaryDir m_workspace;
	lmms::gui::GuiApplication* m_gui = nullptr;
	lmms::gui::PianoRollWindow* m_roll = nullptr;
	lmms::InstrumentTrack* m_track = nullptr;
	lmms::MidiClip* m_clip = nullptr;
};

QTEST_MAIN(PianoRollRecordingTest)
#include "PianoRollRecordingTest.moc"
