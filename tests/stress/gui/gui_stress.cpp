/*
 * gui_stress.cpp - one-scenario-per-process GUI stress driver
 *
 * Run with QT_QPA_PLATFORM=offscreen. The Python driver starts a fresh
 * process for every scenario so the GuiApplication singleton cannot leak
 * state between scenarios.
 */

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QList>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QSize>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QWindow>

#include <QtTest>

#include "AutomationEditor.h"
#include "ConfigManager.h"
#include "Effect.h"
#include "EffectChain.h"
#include "EffectRackView.h"
#include "EffectView.h"
#include "Engine.h"
#include "GuiApplication.h"
#include "Instrument.h"
#include "InstrumentTrack.h"
#include "InstrumentTrackView.h"
#include "InstrumentTrackWindow.h"
#include "InstrumentView.h"
#include "LedCheckBox.h"
#include "TabWidget.h"
#include "MainWindow.h"
#include "Mixer.h"
#include "MixerView.h"
#include "NotePlayHandle.h"
#include "PatternEditor.h"
#include "PatternStore.h"
#include "PianoRoll.h"
#include "PluginBrowser.h"
#include "PluginView.h"
#include "ProjectJournal.h"
#include "Song.h"
#include "SongEditor.h"
#include "SubWindow.h"
#include "TrackView.h"
#include "TrackContainerView.h"
#include "TimePos.h"
#include "Track.h"

using namespace lmms;
using namespace lmms::gui;

namespace
{

int g_failures = 0;

bool destructiveLabel(const QString& text)
{
	static const QStringList words = {
		QStringLiteral("save"), QStringLiteral("load"), QStringLiteral("open"),
		QStringLiteral("remove"), QStringLiteral("delete"), QStringLiteral("clear"),
		QStringLiteral("reset"), QStringLiteral("quit"), QStringLiteral("exit"),
		QStringLiteral("export"), QStringLiteral("import"), QStringLiteral("browse"),
		QStringLiteral("settings"), QStringLiteral("preferences"),
		QStringLiteral("close"), QStringLiteral("cancel"),
	};
	const QString lower = text.toLower();
	for (const QString& word : words)
	{
		if (lower.contains(word)) { return true; }
	}
	return false;
}

//! Click a bounded sample of safe controls under root.
void clickControlSoup(QWidget* root, int count, unsigned seed)
{
	if (root == nullptr) { return; }
	std::minstd_rand rng(seed);
	QList<QPointer<QWidget>> targets;
	for (QWidget* widget : root->findChildren<QWidget*>())
	{
		if (!widget->isVisible() || !widget->isEnabled()
			|| widget->width() < 12 || widget->height() < 12)
		{
			continue;
		}
		QString label = widget->toolTip();
		if (auto* button = dynamic_cast<QAbstractButton*>(widget))
		{
			label += QLatin1Char(' ') + button->text();
		}
		else if (auto* combo = dynamic_cast<QComboBox*>(widget))
		{
			label += QLatin1Char(' ') + combo->currentText();
		}
		if (!qEnvironmentVariableIsSet("LMMS_UI_DESTRUCTIVE")
			&& destructiveLabel(label))
		{
			continue;
		}
		const bool safeButton = dynamic_cast<QCheckBox*>(widget) != nullptr
			|| dynamic_cast<QRadioButton*>(widget) != nullptr
			|| (qEnvironmentVariableIsSet("LMMS_UI_DESTRUCTIVE")
				&& dynamic_cast<QPushButton*>(widget) != nullptr);
		if (safeButton
			|| dynamic_cast<QAbstractSlider*>(widget) != nullptr
			|| dynamic_cast<QAbstractSpinBox*>(widget) != nullptr
			|| dynamic_cast<QComboBox*>(widget) != nullptr
			|| dynamic_cast<QLineEdit*>(widget) != nullptr)
		{
			targets.append(widget);
		}
	}
	for (int i = 0; i < count && !targets.isEmpty(); ++i)
	{
		QWidget* widget = targets[rng() % targets.size()].data();
		if (widget == nullptr || !widget->isVisible() || !widget->isEnabled())
		{
			continue;
		}
		QTest::mouseClick(widget, Qt::LeftButton, Qt::NoModifier,
			widget->rect().center());
		QTest::qWait(6);
		if (dynamic_cast<QComboBox*>(widget) != nullptr)
		{
			QTest::keyClick(widget, Qt::Key_Escape);
		}
	}
}

//! Deliberately click Save/Load/Open/Delete/Clear controls once. The
//! campaign uses a copied project and a temporary config, and the modal
//! watchdog dismisses file dialogs. Quit is intentionally excluded.
void clickDestructiveButtons(QWidget* root)
{
	if (!qEnvironmentVariableIsSet("LMMS_UI_DESTRUCTIVE") || root == nullptr)
	{
		return;
	}
	static const QStringList words = {
		QStringLiteral("save"), QStringLiteral("load"), QStringLiteral("open"),
		QStringLiteral("delete"), QStringLiteral("remove"),
		QStringLiteral("clear"), QStringLiteral("reset"),
	};
	for (QAbstractButton* button : root->findChildren<QAbstractButton*>())
	{
		if (!button->isVisible() || !button->isEnabled()) { continue; }
		const QString label = (button->text() + QLatin1Char(' ')
			+ button->toolTip()).toLower();
		bool match = false;
		for (const QString& word : words)
		{
			if (label.contains(word)) { match = true; break; }
		}
		if (!match) { continue; }
		QPointer<QAbstractButton> guarded(button);
		QTest::mouseClick(button, Qt::LeftButton, Qt::NoModifier,
			button->rect().center());
		QTest::qWait(180);
		if (guarded.isNull()) { break; }
	}
}

//! Click the controls of the LMMS instrument window (Plugin, FX, MIDI…)
//! rather than the plugin's own native editor.
void panelStorm(InstrumentTrackWindow* window, LedCheckBox* guiButton)
{
	if (window == nullptr) { return; }
	auto* tabs = window->findChild<TabWidget*>();
	std::minstd_rand rng(7);
	for (int tab = 0; tab < 6; ++tab)
	{
		if (tabs != nullptr) { tabs->setActiveTab(tab); }
		QTest::qWait(60);

		QList<QPointer<QWidget>> targets;
		for (QWidget* widget : window->findChildren<QWidget*>())
		{
			if (!widget->isVisible() || !widget->isEnabled()
				|| widget->width() < 12 || widget->height() < 12)
			{
				continue;
			}
			QString label = widget->toolTip();
			if (auto* button = dynamic_cast<QAbstractButton*>(widget))
			{
				label += QLatin1Char(' ') + button->text();
			}
			else if (auto* combo = dynamic_cast<QComboBox*>(widget))
			{
				label += QLatin1Char(' ') + combo->currentText();
			}
			if (!qEnvironmentVariableIsSet("LMMS_UI_DESTRUCTIVE")
				&& destructiveLabel(label))
			{
				continue;
			}
			// Buttons can open file/save/reload dialogs and block the
			// scenario; knobs, check boxes, combos and fields are safe.
			QString buttonText;
			if (auto* button = dynamic_cast<QAbstractButton*>(widget))
			{
				buttonText = button->text();
			}
			const bool safeButton = dynamic_cast<QCheckBox*>(widget) != nullptr
				|| dynamic_cast<QRadioButton*>(widget) != nullptr
				|| (dynamic_cast<QPushButton*>(widget) != nullptr
					&& (qEnvironmentVariableIsSet("LMMS_UI_DESTRUCTIVE")
						|| buttonText.contains(QStringLiteral("Reload"),
							Qt::CaseInsensitive)
						|| buttonText.contains(QStringLiteral("Parameters"),
							Qt::CaseInsensitive)));
			if (safeButton
				|| dynamic_cast<QAbstractSlider*>(widget) != nullptr
				|| dynamic_cast<QAbstractSpinBox*>(widget) != nullptr
				|| dynamic_cast<QComboBox*>(widget) != nullptr
				|| dynamic_cast<QLineEdit*>(widget) != nullptr)
			{
				targets.append(widget);
			}
		}
		for (int i = 0; i < 12 && !targets.isEmpty(); ++i)
		{
			QWidget* widget = targets[rng() % targets.size()].data();
			if (widget == nullptr || !widget->isVisible() || !widget->isEnabled())
			{
				continue;
			}
			QTest::mouseClick(widget, Qt::LeftButton, Qt::NoModifier,
				widget->rect().center());
			QTest::qWait(8);
			if (dynamic_cast<QComboBox*>(widget) != nullptr)
			{
				QTest::keyClick(widget, Qt::Key_Escape);
			}
		}
		clickDestructiveButtons(window);

		// Cycle any preset/program combos that appeared on this page.
		for (auto* combo : window->findChildren<QComboBox*>())
		{
			if (!combo->isVisible() || combo->count() < 2) { continue; }
			combo->setCurrentIndex((combo->currentIndex() + 1) % combo->count());
			QTest::qWait(20);
		}
		if (guiButton != nullptr && guiButton->isEnabled())
		{
			guiButton->setChecked(false);
			QTest::qWait(80);
			guiButton->setChecked(true);
			QTest::qWait(120);
		}
	}

	// Replace the hosted instrument while its editor and LMMS panel are
	// still alive. This is the teardown path that ordinary random clicks
	// rarely reach.
	if (qEnvironmentVariableIsSet("LMMS_PLUGIN_UI_REPLACE"))
	{
		if (auto* track = window->model())
		{
			track->loadInstrument(QStringLiteral("tripleoscillator"), nullptr,
				true);
			QTest::qWait(300);
		}
	}
}


void check(bool condition, const char* message)
{
	if (!condition)
	{
		++g_failures;
		std::fprintf(stderr, "FAIL: %s\n", message);
	}
}

void installModalWatchdog()
{
	auto* timer = new QTimer(qApp);
	QObject::connect(timer, &QTimer::timeout, []() {
		// Dismiss unexpected modal dialogs, but never LMMS's project-load
		// QProgressDialog: closing that cancels the load and makes
		// load_play_save fail at random.
		auto* modal = QApplication::activeModalWidget();
		if (modal != nullptr)
		{
			// A progress dialog is informational; closing it would cancel
			// the operation it reports on (e.g. project loading).
			if (qobject_cast<QProgressDialog*>(modal) != nullptr)
			{
				return;
			}
			std::fprintf(
				stderr,
				"modal dialog auto-closed: %s / %s\n",
				modal->metaObject()->className(),
				modal->windowTitle().toUtf8().constData());
			modal->close();
		}
	});
	timer->start(100);
}

void createAndDeleteTracks()
{
	auto* song = Engine::getSong();
	const Track::Type types[] = {
		Track::Type::Instrument,
		Track::Type::Sample,
		Track::Type::Automation,
		Track::Type::Pattern,
	};
	for (Track::Type type : types)
	{
		const bool isPattern = type == Track::Type::Pattern;
		TrackContainer* container = isPattern
			? static_cast<TrackContainer*>(Engine::patternStore())
			: static_cast<TrackContainer*>(song);
		gui::TrackContainerView* view = isPattern
			? static_cast<gui::TrackContainerView*>(getGUI()->patternEditor()->m_editor)
			: static_cast<gui::TrackContainerView*>(getGUI()->songEditor()->m_editor);

		Track* track = Track::create(type, container);
		check(track != nullptr, "track creation");
		if (track == nullptr) { continue; }
		QTest::qWait(20);

		// Delete the way the editor does it: drop the view first, then the model.
		gui::TrackView* trackView = nullptr;
		for (gui::TrackView* candidate : view->trackViews())
		{
			if (candidate->getTrack() == track) { trackView = candidate; break; }
		}
		if (trackView != nullptr)
		{
			view->deleteTrackView(trackView);
		}
		else
		{
			container->removeTrack(track);
			delete track;
		}
		QTest::qWait(20);
	}
}

void openAndCloseEditors()
{
	auto* gui = getGUI();
	check(gui != nullptr, "GuiApplication");
	if (gui == nullptr) { return; }

	QWidget* editors[] = {
		gui->songEditor(),
		gui->patternEditor(),
		gui->pianoRoll(),
		gui->automationEditor(),
		gui->mixerView(),
	};
	for (QWidget* editor : editors)
	{
		if (editor == nullptr) { continue; }
		editor->show();
		QTest::qWait(30);
		editor->resize(900, 600);
		QTest::qWait(30);
		editor->hide();
	}
}

void undoRedoStorm()
{
	for (int i = 0; i < 200; ++i)
	{
		Engine::projectJournal()->undo();
		Engine::projectJournal()->redo();
	}
	QTest::qWait(50);
}

void loadPlaySave(const QString& project, const QString& output)
{
	if (project.isEmpty() || !QFileInfo::exists(project)) { return; }
	auto* song = Engine::getSong();
	song->loadProject(project);
	check(!song->isEmpty(), "project loaded");
	if (song->isEmpty()) { return; }
	song->playSong();
	QTest::qWait(500);
	song->stop();
	QTest::qWait(100);
	check(song->saveProjectFile(output), "project saved");
}

void mixerEffects()
{
	auto* mixer = Engine::mixer();
	check(mixer != nullptr, "mixer");
	if (mixer == nullptr) { return; }
	const int index = mixer->createChannel();
	MixerChannel* channel = mixer->mixerChannel(index);
	check(channel != nullptr, "mixer channel");
	if (channel == nullptr) { return; }

	Effect* effect = Effect::instantiate("amplifier", &channel->m_fxChain, nullptr);
	check(effect != nullptr, "effect instantiate");
	if (effect == nullptr) { return; }
	channel->m_fxChain.appendEffect(effect);
	QTest::qWait(50);

	gui::PluginView* view = effect->createView(nullptr);
	if (view != nullptr)
	{
		view->show();
		QTest::qWait(30);
		view->hide();
		delete view;
	}
	channel->m_fxChain.removeEffect(effect);
	delete effect;
	QTest::qWait(30);
}

//! Load a project containing an effect, open the first effect's control
//! dialog, and keep it open for an external click driver.
void effectUi(const QString& project)
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	if (!project.isEmpty() && QFileInfo::exists(project))
	{
		Engine::getSong()->loadProject(project);
		QTest::qWait(600);
	}

	auto* container =
		static_cast<gui::TrackContainerView*>(gui->songEditor()->m_editor);
	EffectView* effectView = nullptr;
	for (gui::TrackView* trackView : container->trackViews())
	{
		auto* instrumentView = dynamic_cast<gui::InstrumentTrackView*>(trackView);
		if (instrumentView == nullptr) { continue; }
		auto* window = instrumentView->getInstrumentTrackWindow();
		if (window == nullptr) { continue; }
		window->show();
		window->raise();
		if (auto* tabs = window->findChild<TabWidget*>())
		{
			// Effects tab.
			tabs->setActiveTab(3);
			QTest::qWait(120);
		}
		auto* rack = window->findChild<EffectRackView*>();
		if (rack == nullptr) { continue; }
		const auto views = rack->findChildren<EffectView*>();
		if (!views.isEmpty())
		{
			effectView = views.first();
			effectView->editControls();
			QTest::qWait(500);
			break;
		}
	}
	check(effectView != nullptr, "effect control dialog");
	if (effectView != nullptr)
	{
		std::printf("effect=%s\n", effectView->effect()->nodeName().toUtf8().constData());
	}
	std::fflush(nullptr);
	int hold = qEnvironmentVariableIntValue("LMMS_EFFECT_UI_SECONDS");
	if (hold <= 0) { hold = 15; }
	QTest::qWait(hold * 1000);
}

void resizeStorm()
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	QWidget* window = gui->mainWindow();
	const QSize sizes[] = {QSize(800, 600), QSize(1280, 800), QSize(1024, 700)};
	for (const QSize& size : sizes)
	{
		window->resize(size);
		QTest::qWait(30);
	}
}

void keyboardSmoke()
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	QWidget* window = gui->mainWindow();
	const Qt::Key keys[] = {
		Qt::Key_Space, Qt::Key_Left, Qt::Key_Right,
		Qt::Key_Up, Qt::Key_Down, Qt::Key_Home, Qt::Key_End,
	};
	for (Qt::Key key : keys)
	{
		QTest::keyClick(window, key);
		QTest::qWait(20);
	}
}

void randomSafeActions()
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	const QStringList blocked = {
		"quit", "exit", "open", "save", "export", "delete", "remove",
		"clear", "reset", "uninstall", "settings", "preferences",
		"import", "load", "browse", "recent", "template", "help", "about",
		"tutorial", "manual", "online", "upgrade", "donate",
	};
	QList<QPointer<QAction>> actions;
	for (QAction* action : gui->mainWindow()->findChildren<QAction*>())
	{
		actions.append(action);
	}
	int triggered = 0;
	for (const QPointer<QAction>& guarded : actions)
	{
		QAction* action = guarded.data();
		if (action == nullptr || !action->isEnabled()) { continue; }
		const QString text = action->text().toLower();
		bool safe = !text.isEmpty();
		for (const QString& word : blocked)
		{
			if (text.contains(word)) { safe = false; break; }
		}
		if (!safe) { continue; }
		action->trigger();
		QTest::qWait(10);
		if (++triggered >= 100) { break; }
	}
	check(triggered > 0, "at least one safe action triggered");
}

//! Exercise the MDI workspace: every editor becomes a SubWindow which can be
//! maximized, restored, pinned on top and detached/reattached.
void subWindowStorm()
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	QWidget* editors[] = {
		gui->songEditor(),
		gui->patternEditor(),
		gui->pianoRoll(),
		gui->automationEditor(),
		gui->mixerView(),
	};
	for (QWidget* editor : editors)
	{
		if (editor == nullptr) { continue; }
		editor->show();
		QTest::qWait(30);
	}

	auto* area = gui->mainWindow()->findChild<QMdiArea*>();
	check(area != nullptr, "MDI workspace");
	if (area == nullptr) { return; }

	for (int round = 0; round < 3; ++round)
	{
		const auto windows = area->subWindowList();
		check(!windows.isEmpty(), "editor subwindows exist");
		for (QMdiSubWindow* window : windows)
		{
			window->showMaximized();
			QTest::qWait(15);
			window->showNormal();
			QTest::qWait(15);
			auto* sub = qobject_cast<gui::SubWindow*>(window);
			if (sub == nullptr) { continue; }
			// Workspace maximize must not use Qt's stock MDI maximize state.
			sub->setWorkspaceMaximized(true);
			QTest::qWait(10);
			sub->setWorkspaceMaximized(false);
			sub->setStaysOnTop(true);
			QTest::qWait(5);
			sub->setStaysOnTop(false);
			QTest::qWait(10);
		}
	}

	const auto windows = area->subWindowList();
	if (!windows.isEmpty())
	{
		auto* sub = qobject_cast<gui::SubWindow*>(windows.last());
		if (sub != nullptr)
		{
			sub->setDetached(true);
			QTest::qWait(60);
			sub->setDetached(false);
			QTest::qWait(60);
		}
	}
}

//! Expand/collapse the plugin browser tree and drive its search filter.
void pluginBrowserStorm()
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	auto* browser = gui->mainWindow()->findChild<gui::PluginBrowser*>();
	check(browser != nullptr, "plugin browser");
	if (browser == nullptr) { return; }

	auto* tree = browser->findChild<QTreeWidget*>();
	auto* search = browser->findChild<QLineEdit*>();
	check(tree != nullptr, "plugin tree");
	check(search != nullptr, "plugin search box");
	if (tree == nullptr || search == nullptr) { return; }

	tree->expandAll();
	QTest::qWait(80);
	tree->collapseAll();
	QTest::qWait(40);

	const QStringList filters = {
		"surge", "sfizz", "no-such-plugin-xyz", QString(),
	};
	for (const QString& filter : filters)
	{
		search->setText(filter);
		QTest::qWait(80);
	}
	search->clear();
	tree->expandAll();
	QTest::qWait(50);
	const int hold = qEnvironmentVariableIntValue("LMMS_BROWSER_SECONDS");
	if (hold > 0) { QTest::qWait(hold * 1000); }
}

//! Keep one project loaded and exercise every main editor with mouse
//! events for a long period.
void uiSoak(const QString& project)
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	if (!project.isEmpty() && QFileInfo::exists(project))
	{
		Engine::getSong()->loadProject(project);
		QTest::qWait(600);
	}

	QWidget* editors[] = {
		gui->songEditor(), gui->patternEditor(), gui->pianoRoll(),
		gui->automationEditor(), gui->mixerView(),
	};
	for (int round = 0; round < 5; ++round)
	{
		for (std::size_t index = 0; index < std::size(editors); ++index)
		{
			QWidget* editor = editors[index];
			if (editor == nullptr) { continue; }
			editor->show();
			editor->raise();
			QTest::qWait(40);
			clickControlSoup(editor, 25,
				static_cast<unsigned>(round * 17 + index + 1));
			QTest::qWait(40);
		}
		pluginBrowserStorm();
		subWindowStorm();
	}

	int hold = qEnvironmentVariableIntValue("LMMS_UI_SOAK_SECONDS");
	if (hold <= 0) { hold = 30; }
	QTest::qWait(hold * 1000);
}

//! Toggle transport recording and step recording on the piano roll. The
//! point is that both paths may run without a MIDI clip and must not crash.
void pianoRollRecording()
{
	auto* gui = getGUI();
	if (gui == nullptr) { return; }
	auto* roll = gui->pianoRoll();
	check(roll != nullptr, "piano roll");
	if (roll == nullptr) { return; }
	roll->show();
	QTest::qWait(120);

	for (int round = 0; round < 3; ++round)
	{
		QMetaObject::invokeMethod(roll, "record", Qt::DirectConnection);
		QTest::qWait(100);
		QMetaObject::invokeMethod(roll, "stopRecording", Qt::DirectConnection);
		QTest::qWait(50);
		QMetaObject::invokeMethod(roll, "toggleStepRecording", Qt::DirectConnection);
		QTest::qWait(40);
		QMetaObject::invokeMethod(roll, "toggleStepRecording", Qt::DirectConnection);
		QTest::qWait(40);
	}
	check(!roll->isRecording(), "recording stopped");
}

//! Load a project, open the first instrument's editor and keep it open so an
//! external driver can screenshot and click the real plugin window.
void pluginUi(const QString& project)
{
	if (project.isEmpty() || !QFileInfo::exists(project))
	{
		std::fprintf(stderr, "plugin_ui: missing project\n");
		return;
	}
	auto* gui = getGUI();
	auto* song = Engine::getSong();
	if (gui == nullptr || song == nullptr) { return; }
	song->loadProject(project);
	QTest::qWait(600);

	InstrumentTrack* instrumentTrack = nullptr;
	for (auto* track : song->tracks())
	{
		instrumentTrack = dynamic_cast<InstrumentTrack*>(track);
		if (instrumentTrack != nullptr) { break; }
	}
	check(instrumentTrack != nullptr, "instrument track in project");
	if (instrumentTrack == nullptr) { return; }

	auto* container =
		static_cast<gui::TrackContainerView*>(gui->songEditor()->m_editor);
	gui::TrackView* trackView = nullptr;
	for (gui::TrackView* candidate : container->trackViews())
	{
		if (candidate->getTrack() == instrumentTrack) { trackView = candidate; break; }
	}
	if (trackView == nullptr)
	{
		trackView = container->createTrackView(instrumentTrack);
	}
	auto* instrumentView = dynamic_cast<gui::InstrumentTrackView*>(trackView);
	check(instrumentView != nullptr, "instrument track view");
	if (instrumentView == nullptr) { return; }

	gui::InstrumentTrackWindow* window = instrumentView->getInstrumentTrackWindow();
	check(window != nullptr, "instrument window");
	if (window == nullptr) { return; }
	window->show();
	window->raise();
	window->activateWindow();
	QTest::qWait(500);
	std::printf("window_id=%llu\n",
			static_cast<unsigned long long>(window->winId()));
	std::printf("window_title=%s\n",
			window->windowTitle().toUtf8().constData());
	if (auto* instrument = instrumentTrack->instrument())
	{
		std::printf("instrument=%s display=%s\n",
				instrument->nodeName().toUtf8().constData(),
				instrument->displayName().toUtf8().constData());
	}
	// Give the plugin time to create its editor before recording the canvas.
	QTest::qWait(800);
	// The embedded plugin canvas, in top-level window coordinates. The outer
	// window is LMMS chrome, so screenshots must crop this rectangle.
	QWidget* canvas = nullptr;
	if (auto* tabs = window->findChild<gui::TabWidget*>())
	{
		// LMMS' TabWidget stacks pages as direct children; the visible page is
		// the plugin canvas.
		for (QWidget* child : tabs->findChildren<QWidget*>(
				QString(), Qt::FindDirectChildrenOnly))
		{
			if (!child->isVisible() || child->width() < 80 || child->height() < 80)
			{
				continue;
			}
			if (canvas == nullptr
					|| child->width() * child->height()
						> canvas->width() * canvas->height())
			{
				canvas = child;
			}
		}
	}
	// findChild<T>() requires T to declare Q_OBJECT in Qt 6, and these two
	// interfaces do not, so locate them with a dynamic cast instead.
	if (canvas == nullptr)
	{
		for (QWidget* child : window->findChildren<QWidget*>())
		{
			if (dynamic_cast<gui::InstrumentView*>(child) != nullptr)
			{
				canvas = child;
				break;
			}
		}
	}
	if (canvas == nullptr)
	{
		for (QWidget* child : window->findChildren<QWidget*>())
		{
			if (dynamic_cast<gui::PluginView*>(child) != nullptr)
			{
				canvas = child;
				break;
			}
		}
	}
	if (canvas != nullptr)
	{
		const QPoint origin = canvas->mapTo(window, QPoint(0, 0));
		std::printf("plugin_rect=%d,%d,%d,%d\n", origin.x(), origin.y(),
				canvas->width(), canvas->height());
		std::printf("plugin_class=%s\n", canvas->metaObject()->className());
	}
	else
	{
		std::printf("plugin_class=none\n");
	}
	// External plugin editors are separate top-level windows; open one the
	// same way the host panel's "Plugin GUI" toggle does.
	bool guiButtonFound = false;
	gui::LedCheckBox* guiButton = nullptr;
	for (auto* led : window->findChildren<gui::LedCheckBox*>())
	{
		if (!led->text().contains(QStringLiteral("Plugin GUI"))) { continue; }
		guiButtonFound = true;
		guiButton = led;
		std::printf("gui_button_enabled=%d\n", led->isEnabled() ? 1 : 0);
		if (led->isEnabled())
		{
			led->setChecked(true);
		}
		break;
	}
	if (!guiButtonFound)
	{
		if (auto* instrument = instrumentTrack->instrument())
		{
			instrument->requestShowEditor();
		}
	}
	QTest::qWait(1500);
	if (auto* instrument = instrumentTrack->instrument())
	{
		for (QWidget* widget : QApplication::topLevelWidgets())
		{
			if (widget == window || !widget->isVisible()) { continue; }
			if (widget->width() < 120 || widget->height() < 80) { continue; }
			std::printf("editor=%llu,%d,%d,%s\n",
					static_cast<unsigned long long>(widget->winId()),
					widget->width(), widget->height(),
					widget->windowTitle().toUtf8().constData());
		}
		for (QWindow* qwindow : QGuiApplication::allWindows())
		{
			if (!qwindow->isVisible()) { continue; }
			if (qwindow->width() < 120 || qwindow->height() < 80) { continue; }
			std::printf("qwindow=%llu,%d,%d,%s\n",
					static_cast<unsigned long long>(qwindow->winId()),
					qwindow->width(), qwindow->height(),
					qwindow->title().toUtf8().constData());
		}
	}
	std::fflush(nullptr);

	// Optional open/close cycles: repeated editor teardown is where the X11
	// embedding and the out-of-process editor host tend to fail.
	const int cycles = qEnvironmentVariableIntValue("LMMS_PLUGIN_UI_CYCLES");
	if (cycles > 0 && guiButton != nullptr && guiButton->isEnabled())
	{
		for (int cycle = 0; cycle < cycles; ++cycle)
		{
			guiButton->setChecked(false);
			QTest::qWait(250);
			guiButton->setChecked(true);
			QTest::qWait(400);
			window->hide();
			QTest::qWait(100);
			window->show();
			QTest::qWait(100);
		}
		std::printf("editor_cycles=%d\n", cycles);
		std::fflush(nullptr);
	}

	if (qEnvironmentVariableIsSet("LMMS_PLUGIN_UI_PANEL"))
	{
		panelStorm(window, guiButton);
	}

	int hold = qEnvironmentVariableIntValue("LMMS_PLUGIN_UI_SECONDS");
	if (hold <= 0) { hold = 15; }
	QTest::qWait(hold * 1000);
}

//! Write a minimal mono WAV and a one-region SFZ into a temp dir.
QString sfizzFixture()
{
	static QTemporaryDir dir;
	if (!dir.isValid()) { return {}; }

	const QString samplePath = dir.filePath("tone.wav");
	QFile sample(samplePath);
	if (!sample.open(QIODevice::WriteOnly)) { return {}; }
	QDataStream out(&sample);
	out.setByteOrder(QDataStream::LittleEndian);
	constexpr int frames = 4410; // 0.1 s at 44.1 kHz
	out.writeRawData("RIFF", 4);
	out << quint32(36 + frames * 2);
	out.writeRawData("WAVEfmt ", 8);
	out << quint32(16) << quint16(1) << quint16(1) << quint32(44100)
		<< quint32(44100 * 2) << quint16(2) << quint16(16);
	out.writeRawData("data", 4);
	out << quint32(frames * 2);
	for (int i = 0; i < frames; ++i)
	{
		out << qint16((i / 20) % 2 ? 6000 : -6000);
	}
	sample.close();

	const QString sfzPath = dir.filePath("kit.sfz");
	QFile sfz(sfzPath);
	if (!sfz.open(QIODevice::WriteOnly | QIODevice::Text)) { return {}; }
	sfz.write("<control>\nlabel_key60=Tone\n<region>\nsample=tone.wav\n"
		"lokey=0\nhikey=127\npitch_keycenter=60\n");
	sfz.close();
	return sfzPath;
}

//! Load the new SFZ player on a track, open its editor and tear it down.
void sfizzEditor()
{
	auto* gui = getGUI();
	auto* song = Engine::getSong();
	if (gui == nullptr || song == nullptr) { return; }
	auto* track = Track::create(Track::Type::Instrument, song);
	check(track != nullptr, "sfizz track created");
	if (track == nullptr) { return; }
	auto* instrumentTrack = dynamic_cast<InstrumentTrack*>(track);
	check(instrumentTrack != nullptr, "instrument track");
	if (instrumentTrack == nullptr) { return; }

	Instrument* instrument = instrumentTrack->loadInstrument("sfizzplayer");
	check(instrument != nullptr, "sfizz instrument loaded");
	if (instrument == nullptr) { return; }

	const QString sfzPath = sfizzFixture();
	check(!sfzPath.isEmpty(), "sfizz fixture");
	if (!sfzPath.isEmpty())
	{
		instrument->loadFile(sfzPath);
		// Loading runs on a worker; poll for the region-derived key labels.
		for (int i = 0; i < 30 && instrument->keyLabels().isEmpty(); ++i)
		{
			QTest::qWait(100);
		}
		check(instrument->keyLabels().value(60) == "Tone", "sfizz key labels");
	}

	// Instrument views need their track window as parent.
	gui::TrackContainerView* container =
		static_cast<gui::TrackContainerView*>(gui->songEditor()->m_editor);
	gui::TrackView* trackView = nullptr;
	for (gui::TrackView* candidate : container->trackViews())
	{
		if (candidate->getTrack() == track) { trackView = candidate; break; }
	}
	check(trackView != nullptr, "sfizz track view");
	auto* instrumentView = dynamic_cast<gui::InstrumentTrackView*>(trackView);
	check(instrumentView != nullptr, "instrument track view");
	if (instrumentView != nullptr)
	{
		gui::InstrumentTrackWindow* window = instrumentView->getInstrumentTrackWindow();
		check(window != nullptr, "instrument window");
		if (window != nullptr)
		{
			window->show();
			QTest::qWait(400);
			window->resize(800, 620);
			QTest::qWait(150);
			window->hide();
			QTest::qWait(100);
		}
	}

	// deleteTrackView also deletes the track model.
	if (trackView != nullptr) { container->deleteTrackView(trackView); }
	QTest::qWait(50);
}


} // namespace

int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	installModalWatchdog();

	QString scenario;
	QString project;
	QString output;
	for (int i = 1; i < argc; ++i)
	{
		const QString arg = QString::fromLocal8Bit(argv[i]);
		if (arg == "--scenario" && i + 1 < argc) { scenario = argv[++i]; }
		else if (arg == "--project" && i + 1 < argc) { project = argv[++i]; }
		else if (arg == "--output" && i + 1 < argc) { output = argv[++i]; }
	}
	if (scenario.isEmpty())
	{
		std::fprintf(stderr, "usage: %s --scenario <name> [--project in.mmp] [--output out.mmp]\n", argv[0]);
		return 2;
	}
	if (output.isEmpty())
	{
		output = QDir::tempPath() + "/lmms-gui-stress-output.mmp";
	}

	// main.cpp normally initializes the note-play-handle cache; this helper
	// talks to the engine directly, so do it here or playing a project
	// dereferences a null cache.
	NotePlayHandleManager::init();

	const QString home = qEnvironmentVariable("LMMS_STRESS_HOME",
		QDir::tempPath() + "/lmms-gui-stress");
	QDir().mkpath(home + "/lmms");
	ConfigManager* config = ConfigManager::inst();
	// Keep the stress helper's configuration (which forces the dummy audio
	// device) out of the user's ~/.lmmsrc.xml. Without this, running a GUI
	// scenario silently leaves the real LMMS without an audio device.
	config->loadConfigFile(home + "/lmmsrc.xml");
	config->setWorkingDir(home + "/lmms/");
	config->setValue("app", "configured", "1");
	config->setValue("audioengine", "audiodev", "Dummy (no sound output)");
	config->setValue("audioengine", "mididev", "Dummy");

	auto* gui = new GuiApplication;
	check(gui->mainWindow() != nullptr, "main window");
	if (gui->mainWindow() == nullptr)
	{
		std::fflush(nullptr);
		std::_Exit(1);
	}
	gui->mainWindow()->show();
	QTest::qWait(150);

	if (scenario == "startup_quit")
	{
		QTest::qWait(200);
	}
	else if (scenario == "track_crud")
	{
		createAndDeleteTracks();
	}
	else if (scenario == "editors")
	{
		openAndCloseEditors();
	}
	else if (scenario == "undo_redo")
	{
		undoRedoStorm();
	}
	else if (scenario == "load_play_save")
	{
		loadPlaySave(project, output);
	}
	else if (scenario == "mixer_effects")
	{
		mixerEffects();
	}
	else if (scenario == "effect_ui")
	{
		effectUi(project);
	}
	else if (scenario == "resize")
	{
		resizeStorm();
	}
	else if (scenario == "keyboard")
	{
		keyboardSmoke();
	}
	else if (scenario == "random_actions")
	{
		randomSafeActions();
	}
	else if (scenario == "subwindows")
	{
		subWindowStorm();
	}
	else if (scenario == "plugin_browser")
	{
		pluginBrowserStorm();
	}
	else if (scenario == "ui_soak")
	{
		uiSoak(project);
	}
	else if (scenario == "piano_roll_record")
	{
		pianoRollRecording();
	}
	else if (scenario == "sfizz_editor")
	{
		sfizzEditor();
	}
	else if (scenario == "plugin_ui")
	{
		pluginUi(project);
	}
	else
	{
		std::fprintf(stderr, "unknown scenario: %s\n", scenario.toUtf8().constData());
		return 2;
	}

	QTest::qWait(100);
	std::printf("scenario=%s failures=%d\n", scenario.toUtf8().constData(), g_failures);
	std::fflush(nullptr);
	// The process intentionally skips static destruction and QApplication
	// teardown: one scenario runs per process and the GUI/engine singletons
	// are not designed to be destroyed in an arbitrary order. This helper is
	// for crash/hang detection; leak checking is done by gui_smoke.py with a
	// real process exit.
	std::_Exit(g_failures == 0 ? 0 : 1);
}
