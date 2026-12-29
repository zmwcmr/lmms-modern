/*
 * MainWindow.cpp - implementation of LMMS-main-window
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

#include "MainWindow.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDomElement>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMdiArea>
#include <QDebug>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include "AboutDialog.h"
#include "AutomationEditor.h"
#include "ControllerRackView.h"
#include "DeprecationHelper.h"
#include "embed.h"
#include "Engine.h"
#include "ExportProjectDialog.h"
#include "FileBrowser.h"
#include "FileDialog.h"
#include "Metronome.h"
#include "MixerView.h"
#include "FontHelper.h"
#include "GuiApplication.h"
#include "ImportFilter.h"
#include "InstrumentTrackView.h"
#include "InstrumentTrackWindow.h"
#include "EditorShortcuts.h"
#include "MicrotunerConfig.h"
#include "NeonToolButtons.h"
#include "PathUtil.h"
#include "PatternEditor.h"
#include "PianoRoll.h"
#include "PianoView.h"
#include "PluginBrowser.h"
#include "PluginFactory.h"
#include "PluginView.h"
#include "ProjectJournal.h"
#include "ProjectNotes.h"
#include "ProjectRenderer.h"
#include "RecentProjectsMenu.h"
#include "RemotePluginBase.h"
#include "RoundedCorners.h"
#include "SetupDialog.h"
#include "SideBar.h"
#include "SongEditor.h"
#include "SubWindow.h"
#include "TemplatesMenu.h"
#include "TextFloat.h"
#include "ToolButton.h"
#include "ToolPlugin.h"
#include "VersionedSaveDialog.h"

#include "lmmsversion.h"


namespace lmms::gui
{

namespace
{
//! A click this soon after LMMS is re-activated is treated as "bring the
//! window back", not as the second click on an already focused window.
constexpr int AppReactivationWindowMs = 500;

//! Covers the fractional device-pixel edge of a translucent window. The fill
//! path is grown by one device pixel so antialiasing cannot leave a hairline of
//! the desktop along the right and bottom edges under fractional scaling.
QRectF deviceAlignedRect(const QWidget& widget)
{
	const qreal edge = 1.0 / widget.devicePixelRatioF();
	return QRectF(widget.rect()).adjusted(-edge, -edge, edge, edge);
}


//! Resize grip for the frameless main window: asks the window manager to run
//! its own resize loop, so edge dragging behaves like a native frame.
class WindowResizeHandle : public QWidget
{
public:
	WindowResizeHandle(QWidget* parent, Qt::Edges edges, Qt::CursorShape cursor) :
		QWidget(parent),
		m_edges(edges)
	{
		setCursor(cursor);
		setAttribute(Qt::WA_NoSystemBackground);
	}

protected:
	void mousePressEvent(QMouseEvent* event) override
	{
		if (event->button() == Qt::LeftButton)
		{
			if (auto* handle = window()->windowHandle())
			{
				handle->startSystemResize(m_edges);
				return;
			}
		}
		QWidget::mousePressEvent(event);
	}

private:
	Qt::Edges m_edges;
};

QString withShortcutHint(const QString& text, const QKeySequence& shortcut, bool forMenu)
{
	if (shortcut.isEmpty()) { return text; }
	const auto sequence = shortcut.toString(QKeySequence::NativeText);
	return forMenu ? text + QLatin1Char('\t') + sequence
				   : text + QStringLiteral(" (%1)").arg(sequence);
}

//! Turns a menu label into a plain status-bar sentence.
QString statusTipFor(const QString& text)
{
	QString tip = text;
	tip.remove(QLatin1Char('&'));
	if (tip.endsWith(QLatin1String("..."))) { tip.chop(3); }
	return tip;
}

//! Dims the main window while an application-modal dialog is open. The modal
//! dialog is a separate top-level window that window managers can still push
//! behind the main window when it is clicked, which makes the blocked main
//! window look usable. The shield makes the blocked state obvious and puts the
//! dialog back in front when the user clicks the dimmed area.
class ModalShield : public QWidget
{
public:
	explicit ModalShield(QWidget* parent) : QWidget(parent)
	{
		setAttribute(Qt::WA_NoSystemBackground);
		setFocusPolicy(Qt::NoFocus);
		setAccessibleName(tr("Main window blocked by a dialog"));
		hide();
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.fillRect(rect(), QColor(0, 0, 0, 120));
	}

	void mousePressEvent(QMouseEvent*) override
	{
		if (auto* modal = QApplication::activeModalWidget())
		{
			modal->raise();
			modal->activateWindow();
		}
	}
};

} // namespace


MainWindow::MainWindow() :
	m_workspace( nullptr ),
	m_toolsMenu( nullptr ),
	m_autoSaveTimer( this ),
	m_viewMenu( nullptr ),
	m_metronomeToggle( 0 ),
	m_session( SessionState::Normal )
{
	setAttribute( Qt::WA_DeleteOnClose );

	auto main_widget = new QWidget(this);
	auto vbox = new QVBoxLayout(main_widget);
	vbox->setSpacing( 0 );
	vbox->setContentsMargins(0, 0, 0, 0);

	auto w = new QWidget(main_widget);
	auto hbox = new QHBoxLayout(w);
	hbox->setSpacing( 0 );
	hbox->setContentsMargins(0, 0, 0, 0);

	auto sideBar = new SideBar(Qt::Vertical, w);

	auto splitter = new SideBarSplitter(Qt::Horizontal, w);
	splitter->setObjectName(QStringLiteral("sideBarSplitter"));
	splitter->setChildrenCollapsible( false );

	ConfigManager* confMgr = ConfigManager::inst();
	bool sideBarOnRight = confMgr->value("ui", "sidebaronright").toInt();

	emit initProgress(tr("Preparing plugin browser"));
	sideBar->appendTab( new PluginBrowser( splitter ) );
	emit initProgress(tr("Preparing file browsers"));

	sideBar->appendTab(new FileBrowser(FileBrowser::Type::Favorites, ConfigManager::inst()->favoriteItems().join("*"), FileItem::defaultFilters(), tr("My favorites"),
		embed::getIconPixmap("star").transformed(QTransform().rotate(90)), splitter, false, "", ""));

	sideBar->appendTab(new FileBrowser(FileBrowser::Type::Normal,
		confMgr->userProjectsDir() + "*" + confMgr->factoryProjectsDir(), "*.mmp *.mmpz *.xml *.mid *.mpt",
		tr("My projects"), embed::getIconPixmap("project_file").transformed(QTransform().rotate(90)), splitter, false,
		confMgr->userProjectsDir(), confMgr->factoryProjectsDir()));

	sideBar->appendTab(new FileBrowser(FileBrowser::Type::Normal,
		confMgr->userSamplesDir() + "*" + confMgr->factorySamplesDir(), FileItem::defaultFilters(), tr("My samples"),
		embed::getIconPixmap("sample_file").transformed(QTransform().rotate(90)), splitter, false,
		confMgr->userSamplesDir(), confMgr->factorySamplesDir()));

	sideBar->appendTab(new FileBrowser(FileBrowser::Type::Normal,
		confMgr->userPresetsDir() + "*" + confMgr->factoryPresetsDir(), "*.xpf *.cs.xml *.xiz *.lv2", tr("My presets"),
		embed::getIconPixmap("preset_file").transformed(QTransform().rotate(90)), splitter, false,
		confMgr->userPresetsDir(), confMgr->factoryPresetsDir()));

	sideBar->appendTab(new FileBrowser(FileBrowser::Type::Normal, QDir::homePath(), FileItem::defaultFilters(),
		tr("My home"), embed::getIconPixmap("home").transformed(QTransform().rotate(90)), splitter, false));

	QStringList root_paths;
	QString title = tr("Root directory");
	bool dirs_as_items = false;

#ifdef LMMS_BUILD_APPLE
	title = tr( "Volumes" );
	root_paths += "/Volumes";
#elif defined(LMMS_BUILD_WIN32)
	title = tr( "My computer" );
	dirs_as_items = true;
#endif

#if ! defined(LMMS_BUILD_APPLE)
	QFileInfoList drives = QDir::drives();
	for( const QFileInfo & drive : drives )
	{
		root_paths += drive.absolutePath();
	}
#endif

	sideBar->appendTab(new FileBrowser(FileBrowser::Type::Normal, root_paths.join("*"), FileItem::defaultFilters(), title,
		embed::getIconPixmap("computer").transformed(QTransform().rotate(90)), splitter, dirs_as_items));

	m_workspace = new MovableQMdiArea(splitter);

	// Load background
	emit initProgress(tr("Loading background picture"));
	QString backgroundPicFile = ConfigManager::inst()->backgroundPicFile();
	QImage backgroundPic;
	if( !backgroundPicFile.isEmpty() )
	{
		backgroundPic = QImage( backgroundPicFile );
	}
	if( !backgroundPicFile.isNull() )
	{
		m_workspace->setBackground( backgroundPic );
	}
	else
	{
		m_workspace->setBackground( Qt::NoBrush );
	}

	m_workspace->setOption( QMdiArea::DontMaximizeSubWindowOnActivation );
	// Plugin UIs can be larger than the workspace. Keep the scroll bars
	// available so every part of such a window remains reachable; the
	// scroll bars only appear when a subwindow actually extends past the
	// viewport.
	m_workspace->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	m_workspace->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	auto workspacePanel = new SideBarWorkspace(splitter, m_workspace);
	splitter->setWorkspace(workspacePanel);

	hbox->addWidget(sideBar);
	hbox->addWidget(splitter);
	// If the user wants the sidebar on the right, we move the workspace and
	// the splitter to the "left" side, or the first widgets in their list
	if (sideBarOnRight)
	{
		splitter->insertWidget(0, workspacePanel);
		hbox->insertWidget(0, splitter);
	}

	// create global-toolbar at the top of our window
	m_toolBar = new QWidget( main_widget );
	m_toolBar->setObjectName( "mainToolbar" );
	m_toolBar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

	m_toolBarLayout = new QHBoxLayout(m_toolBar);
	m_toolBarLayout->setContentsMargins(5, 2, 5, 2);
	m_toolBarLayout->setSpacing(2);
	m_toolBarLayout->addStretch();

	vbox->addWidget( m_toolBar );
	vbox->addWidget( w );
	setCentralWidget( main_widget );

	// Status bar, used for hints while hovering controls and short messages
	// such as the result of saving or loading a project. Menu actions use
	// their status tips; buttons fall back to their tooltips.
	statusBar()->setSizeGripEnabled(false);

	m_updateTimer.start( 1000 / 60, this );  // 60 fps

	if( ConfigManager::inst()->value( "ui", "enableautosave" ).toInt() )
	{
		// connect auto save
		connect(&m_autoSaveTimer, SIGNAL(timeout()), this, SLOT(autoSave()));
		m_autoSaveInterval = ConfigManager::inst()->value(
					"ui", "saveinterval" ).toInt() < 1 ?
						DEFAULT_AUTO_SAVE_INTERVAL :
				ConfigManager::inst()->value(
					"ui", "saveinterval" ).toInt();

		// The auto save function mustn't run until there is a project
		// to save or it will run over recover.mmp if you hesitate at the
		// recover messagebox for a minute. It is now started in main.
		// See autoSaveTimerReset() in MainWindow.h
	}

	connect( Engine::getSong(), SIGNAL(playbackStateChanged()),
				this, SLOT(updatePlayPauseIcons()));

	connect(Engine::getSong(), SIGNAL(modified()), SLOT(onSongModified()));
	connect(Engine::getSong(), SIGNAL(projectFileNameChanged()), SLOT(onProjectFileNameChanged()));

	maximized = isMaximized();
	new QShortcut(windowLayoutShortcuts().value(QStringLiteral("layout_fullscreen")), this, SLOT(toggleFullscreen()));

	if (ConfigManager::inst()->value("tooltips", "disabled").toInt())
	{
		qApp->installEventFilter(this);
	}

	installEventFilter(this);

	// A toolbar click that re-activates LMMS from another application must
	// bring the editor forward; it is not the second click that closes it.
	connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
		if (state == Qt::ApplicationActive && m_applicationState != Qt::ApplicationActive)
		{
			m_appReactivation.start();
		}
		m_applicationState = state;
	});

}




MainWindow::~MainWindow()
{
	for( PluginView *view : m_tools )
	{
		delete view->model();
		delete view;
	}
	// TODO: Close tools
	// dependencies are such that the editors must be destroyed BEFORE Song is deletect in Engine::destroy
	//   see issue #2015 on github
	delete getGUI()->automationEditor();
	delete getGUI()->pianoRoll();
	delete getGUI()->songEditor();
	// destroy engine which will do further cleanups etc.
	Engine::destroy();
}




namespace
{

//! Keeps a toolbar toggle in sync with the window it opens or hides, so the
//! button lights up while that window is on screen.
class WindowToggleSync : public QObject
{
public:
	WindowToggleSync(QAbstractButton* button, QWidget* window) :
		QObject(button), m_button(button), m_window(window)
	{
	}

protected:
	bool eventFilter(QObject* object, QEvent* event) override
	{
		if (object == m_window && (event->type() == QEvent::Show || event->type() == QEvent::Hide))
		{
			setCheckedFromWindow();
		}
		return false;
	}

private:
	void setCheckedFromWindow()
	{
		const QSignalBlocker blocker(m_button);
		m_button->setChecked(m_window->isVisible());
	}

	QAbstractButton* const m_button;
	QWidget* const m_window;
};

} // namespace


void MainWindow::finalize()
{
	resetWindowTitle();
	setWindowIcon( embed::getIconPixmap( "icon_small" ) );

	const auto menuShortcuts = mainMenuShortcuts({});
	auto addAction = [this, &menuShortcuts](QMenu* menu, std::string_view icon, const QString& text,
		const QString& shortcutId, auto(MainWindow::* slot)()) -> QAction*
	{
		const auto shortcut = menuShortcuts.value(shortcutId);
#if (QT_VERSION >= QT_VERSION_CHECK(6, 3, 0))
		auto* action = menu->addAction(embed::getIconPixmap(icon), text, shortcut, this, slot);
#else
		auto* action = menu->addAction(embed::getIconPixmap(icon), text, this, slot, shortcut);
#endif
		action->setStatusTip(statusTipFor(text));
		return action;
	};

	// project-popup-menu
	auto project_menu = new QMenu(this);
	menuBar()->setFont(bodyFont(menuBar()->font()));
	menuBar()->addMenu( project_menu )->setText( tr( "&File" ) );

	addAction(project_menu, "project_new", tr("&New"),
		QStringLiteral("file_new"), &MainWindow::createNewProject);

	auto templates_menu = new TemplatesMenu( this );
	project_menu->addMenu(templates_menu);

	addAction(project_menu, "project_open", tr("&Open..."),
		QStringLiteral("file_open"), &MainWindow::openProject);

	project_menu->addMenu(new RecentProjectsMenu(this));

	addAction(project_menu, "project_save", tr("&Save"),
		QStringLiteral("file_save"), &MainWindow::saveProject);

	addAction(project_menu, "project_save", tr("Save &as..."),
		QStringLiteral("file_save_as"), &MainWindow::saveProjectAs);

	addAction(project_menu, "project_save", tr("Save as new &version"),
		QStringLiteral("file_save_new_version"), &MainWindow::saveProjectAsNewVersion);

	auto* saveTemplateAction = project_menu->addAction(embed::getIconPixmap("project_save"),
		tr("Save as default template"), this, &MainWindow::saveProjectAsDefaultTemplate);
	saveTemplateAction->setStatusTip(tr("Save the current project as the default template"));

	project_menu->addSeparator();

	auto* importAction = project_menu->addAction(embed::getIconPixmap("project_import"),
		tr("Import..."), this, &MainWindow::onImportProject);
	importAction->setStatusTip(tr("Import a MIDI or Hydrogen project"));

	auto* findMissingMediaAction = project_menu->addAction(
		embed::getIconPixmap("project_open"),
		tr("Find missing &files..."), this, &MainWindow::findMissingMedia);
	findMissingMediaAction->setStatusTip(
		tr("List missing media files and locate them again"));

	addAction(project_menu, "project_export", tr("E&xport..."),
		QStringLiteral("file_export"), &MainWindow::onExportProject);

	addAction(project_menu, "project_export", tr("Export &tracks..."),
		QStringLiteral("file_export_tracks"), &MainWindow::onExportProjectTracks);

	addAction(project_menu, "midi_file", tr("Export &MIDI..."),
		QStringLiteral("file_export_midi"), &MainWindow::onExportProjectMidi);

	project_menu->addSeparator();

	auto* quitAction = project_menu->addAction(embed::getIconPixmap("exit"), tr("&Quit"),
		qApp, SLOT(closeAllWindows()));
	quitAction->setShortcut(menuShortcuts.value(QStringLiteral("file_quit")));
	quitAction->setStatusTip(tr("Quit LMMS"));

	auto edit_menu = new QMenu(this);
	menuBar()->addMenu( edit_menu )->setText( tr( "&Edit" ) );

	m_undoAction = addAction(edit_menu, "edit_undo", tr("Undo"),
		QStringLiteral("edit_undo"), &MainWindow::undo);

	m_redoAction = addAction(edit_menu, "edit_redo", tr("Redo"),
		QStringLiteral("edit_redo"), &MainWindow::redo);

	m_undoAction->setShortcutContext(Qt::ApplicationShortcut);
	m_redoAction->setShortcutContext(Qt::ApplicationShortcut);

	edit_menu->addSeparator();
	auto* scalesAction = edit_menu->addAction(embed::getIconPixmap("microtuner"),
		tr("Scales and keymaps"), this, SLOT(toggleMicrotunerWin()));
	scalesAction->setStatusTip(tr("Open the scales and keymaps editor"));
	auto* settingsAction = edit_menu->addAction(embed::getIconPixmap("setup_general"),
		tr("Settings"), this, SLOT(showSettingsDialog()));
	settingsAction->setStatusTip(tr("Open the LMMS settings"));

	connect(edit_menu, SIGNAL(aboutToShow()), this, SLOT(updateUndoRedoButtons()));

	m_windowShortcuts = windowToggleShortcuts(menuShortcuts.values());

	m_viewMenu = new QMenu( this );
	menuBar()->addMenu( m_viewMenu )->setText( tr( "&View" ) );
	connect( m_viewMenu, SIGNAL(aboutToShow()),
		 this, SLOT(updateViewMenu()));
	connect( m_viewMenu, SIGNAL(triggered(QAction*)), this,
		SLOT(updateConfig(QAction*)));
	updateViewMenu();


	m_toolsMenu = new QMenu( this );
	for( const Plugin::Descriptor* desc : getPluginFactory()->descriptors(Plugin::Type::Tool) )
	{
		m_toolsMenu->addAction( desc->logo->pixmap(), desc->displayName );
		m_tools.push_back( ToolPlugin::instantiate( desc->name, /*this*/nullptr )
						   ->createView(this) );
	}
	if( !m_toolsMenu->isEmpty() )
	{
		menuBar()->addMenu( m_toolsMenu )->setText( tr( "&Tools" ) );
		connect( m_toolsMenu, SIGNAL(triggered(QAction*)),
					this, SLOT(showTool(QAction*)));
	}


	// help-popup-menu
	auto help_menu = new QMenu(this);
	menuBar()->addMenu( help_menu )->setText( tr( "&Help" ) );
	// May use offline help
	QAction* helpAction = nullptr;
	if( true )
	{
		helpAction = help_menu->addAction( embed::getIconPixmap( "help" ),
						tr( "Online help" ),
						this, SLOT(browseHelp()));
	}
	else
	{
		helpAction = help_menu->addAction( embed::getIconPixmap( "help" ),
							tr( "Help" ),
							this, SLOT(help()));
	}
	helpAction->setStatusTip(tr("Open the LMMS documentation"));

	help_menu->addSeparator();
	auto* aboutAction = help_menu->addAction( embed::getIconPixmap( "icon_small" ),
		tr( "About" ), this, SLOT(aboutLMMS()));
	aboutAction->setStatusTip(tr("About LMMS"));

	// create tool-buttons
	auto project_new = new ToolButton(
		embed::getIconPixmap("project_new"), tr("Create new project"), this, SLOT(createNewProject()), m_toolBar);

	auto project_new_from_template = new ToolButton(embed::getIconPixmap("project_new_from_template"),
		tr("Create new project from template"), this, SLOT(emptySlot()), m_toolBar);
	project_new_from_template->setMenu( templates_menu );
	project_new_from_template->setPopupMode( ToolButton::InstantPopup );

	auto project_open = new ToolButton(
		embed::getIconPixmap("project_open"), tr("Open existing project"), this, SLOT(openProject()), m_toolBar);

	auto project_open_recent = new ToolButton(embed::getIconPixmap("project_open_recent"),
		tr("Recently opened projects"), this, SLOT(emptySlot()), m_toolBar);
	project_open_recent->setMenu( new RecentProjectsMenu(this) );
	project_open_recent->setPopupMode( ToolButton::InstantPopup );

	auto project_save = new ToolButton(
		embed::getIconPixmap("project_save"), tr("Save current project"), this, SLOT(saveProject()), m_toolBar);

	auto project_export = new ToolButton(
		embed::getIconPixmap("project_export"), tr("Export current project"), this, SLOT(onExportProject()), m_toolBar);

	m_metronomeToggle = new ToolButton(
				embed::getIconPixmap( "metronome" ),
				tr( "Metronome" ),
				this, SLOT(onToggleMetronome()),
							m_toolBar );
	m_metronomeToggle->setCheckable(true);
	m_metronomeToggle->setChecked(Engine::getSong()->metronome().active());

	const auto windowButton = [this](std::string_view icon, const QString& text, const char* slot,
		const QString& id, QWidget* window)
	{
		const auto sequence = m_windowShortcuts.value(id);
		auto* button = new ToolButton(embed::getIconPixmap(icon), withShortcutHint(text, sequence, false), this, slot, m_toolBar);
		button->setShortcut(sequence);
		// The button is a three-state window toggle: closed, open behind another
		// editor, or open and in front. The window is the source of truth for
		// "open"; the front editor drives the accent and halo.
		button->setCheckable(true);
		button->setChecked(window->isVisible());
		button->setProperty("lmmsWindowToggle", true);
		button->setProperty("lmmsWindowActive", false);
		m_windowToggles.append({window, button});
		window->installEventFilter(new WindowToggleSync(button, window));
		window->installEventFilter(this);
		connect(button, &QAbstractButton::clicked, button, [button, window] {
			QTimer::singleShot(0, button, [button, window] {
				const QSignalBlocker blocker(button);
				button->setChecked(window->isVisible());
			});
		});
		return button;
	};

	m_songEditorButton = windowButton("songeditor", tr("Song Editor"),
		SLOT(toggleSongEditorWin()), QStringLiteral("window_song_editor"), getGUI()->songEditor());
	m_patternEditorButton = windowButton("pattern_track_btn", tr("Pattern Editor"),
		SLOT(togglePatternEditorWin()), QStringLiteral("window_pattern_editor"), getGUI()->patternEditor());
	auto* piano_roll_window = windowButton("piano", tr("Piano Roll"),
		SLOT(togglePianoRollWin()), QStringLiteral("window_piano_roll"), getGUI()->pianoRoll());
	auto* automation_editor_window = windowButton("automation", tr("Automation Editor"),
		SLOT(toggleAutomationEditorWin()), QStringLiteral("window_automation_editor"), getGUI()->automationEditor());
	auto* mixer_window = windowButton("mixer", tr("Mixer"),
		SLOT(toggleMixerWin()), QStringLiteral("window_mixer"), getGUI()->mixerView());
	auto* controllers_window = windowButton("controller", tr("Show/hide Controller Rack"),
		SLOT(toggleControllerRack()), QStringLiteral("window_controller_rack"), getGUI()->getControllerRackView());
	auto* project_notes_window = windowButton("project_notes", tr("Show/hide Project Notes"),
		SLOT(toggleProjectNotesWin()), QStringLiteral("window_project_notes"), getGUI()->getProjectNotes());

	// Attached editors change front when the workspace activates another
	// sub-window; update the three-state toggle icons with them. While a
	// detached editor or a dialog is the active window the workspace state is
	// not what the user sees in front, so leave the last editor in place.
	connect(m_workspace, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow* sub) {
		auto* active = QApplication::activeWindow();
		if (active && active != this)
		{
			if (isWindowToggleWindow(active)) { m_activeEditorWindow = active; }
			updateWindowToggleStates();
			return;
		}
		if (auto* window = qobject_cast<SubWindow*>(sub) ? static_cast<SubWindow*>(sub)->widget() : nullptr)
		{
			m_activeEditorWindow = window;
		}
		else if (active == this)
		{
			m_activeEditorWindow = nullptr;
		}
		updateWindowToggleStates();
	});

	int buttonIndex = 0;
	for (auto* button : {project_new, project_new_from_template, project_open, project_open_recent,
		project_save, project_export})
	{
		m_toolBarLayout->insertWidget(buttonIndex++, button, 0, Qt::AlignVCenter);
	}
	m_toolBarLayout->insertSpacing(buttonIndex++, 8);
	for (auto* button : {m_songEditorButton, m_patternEditorButton, piano_roll_window,
		automation_editor_window, mixer_window, controllers_window, project_notes_window})
	{
		m_toolBarLayout->insertWidget(buttonIndex++, button, 0, Qt::AlignVCenter);
	}
	m_toolBarLayout->insertSpacing(buttonIndex++, 8);
	m_toolBarLayout->insertWidget(buttonIndex, m_metronomeToggle, 0, Qt::AlignVCenter);
	for (auto* button : m_toolBar->findChildren<ToolButton*>(QString{}, Qt::FindDirectChildrenOnly))
	{
		if (!button->menu()) { button->setHoverTransitionEnabled(true); }
		// ui-spec §2.4: the project toolbar holds action buttons and the window
		// toggles; the metronome is another persistent toggle.
		button->setProperty("lmmsRole", button->isCheckable() ? "toggle" : "action");
		button->setProperty("lmmsSize", "regular");
		// The project toolbar is a plain QWidget, so it does not get the light
		// from installNeonToolButtons().
		installNeonToolButton(button);
	}

	// The settings are available from the menu; a first start does not open
	// them. Remember that the configuration has been seen so nothing offers it
	// again later.
	if (!ConfigManager::inst()->value("app", "configured").toInt())
	{
		ConfigManager::inst()->setValue("app", "configured", "1");
	}

	// Look whether the audio engine failed to start the audio device selected by the
	// user and is using AudioDummy as a fallback or the audio device is set to
	// invalid one. An empty name means "use the default device", so it is fine.
	const auto audioDev = ConfigManager::inst()->value("audioengine", "audiodev");
	if (Engine::audioEngine()->audioDevStartFailed()
		|| (!audioDev.isEmpty() && !AudioEngine::isAudioDevNameValid(audioDev)))
	{
		QMessageBox::critical(this, "Audio device setup failed",
			tr("Failed to setup audio device for playback. Try adjusting your audio device settings (e.g. the sample rate), then restart LMMS."));

		// if so, offer the audio settings section of the setup dialog
		SetupDialog sd(this, SetupDialog::ConfigTab::AudioSettings);
		sd.exec();
	}

	// Add editor subwindows
	addWindowedWidget(getGUI()->automationEditor());
	addWindowedWidget(getGUI()->patternEditor());
	addWindowedWidget(getGUI()->pianoRoll());
	addWindowedWidget(getGUI()->songEditor());

	getGUI()->automationEditor()->parentWidget()->hide();
	getGUI()->patternEditor()->parentWidget()->move(610, 5);
	getGUI()->patternEditor()->parentWidget()->hide();
	getGUI()->pianoRoll()->parentWidget()->move(5, 5);
	getGUI()->pianoRoll()->parentWidget()->hide();
	getGUI()->songEditor()->parentWidget()->move(5, 5);
	getGUI()->songEditor()->parentWidget()->show();

	// reset window title every time we change the state of a subwindow to show the correct title
	for( const QMdiSubWindow * subWindow : workspace()->subWindowList() )
	{
		connect( subWindow, SIGNAL(windowStateChanged(Qt::WindowStates,Qt::WindowStates)), this, SLOT(resetWindowTitle()));
	}

	applyOwnWindowFrame();

	// The Song Editor is the first editor in front.
	m_activeEditorWindow = getGUI()->songEditor();
	updateWindowToggleStates();
}


void MainWindow::applyOwnWindowFrame()
{
	m_ownWindowFrame = ConfigManager::inst()->value("ui", "ownwindowframe", "1").toInt();
	if (!m_ownWindowFrame) { return; }

	// The title bar and frame are drawn by LMMS; the window manager only keeps
	// the move/resize loops.
	setWindowFlag(Qt::FramelessWindowHint, true);

	m_translucentFrame = supportsTranslucentCorners();
	if (m_translucentFrame)
	{
		setAttribute(Qt::WA_TranslucentBackground, true);
		setAutoFillBackground(false);
	}

	m_windowHeader = new QWidget(this);
	m_windowTitleBar = new QWidget(m_windowHeader);
	m_windowTitleBar->setProperty("lmmsWindowTitle", true);
	m_windowTitleBar->setFixedHeight(30);
	m_windowTitleBar->installEventFilter(this);

	auto* titleLayout = new QHBoxLayout(m_windowTitleBar);
	titleLayout->setContentsMargins(8, 0, 6, 0);
	titleLayout->setSpacing(6);

	m_windowIconLabel = new QLabel(m_windowTitleBar);
	m_windowIconLabel->setPixmap(embed::getIconPixmap("icon_small", 16, 16));
	m_windowIconLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
	titleLayout->addWidget(m_windowIconLabel);

	// The title is not in the layout: it is centred across the whole title bar
	// by updateWindowTitleLabel(), with the icon on the left and the window
	// buttons on the right.
	m_windowTitleLabel = new QLabel(m_windowTitleBar);
	m_windowTitleLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
	m_windowTitleLabel->setAlignment(Qt::AlignCenter);
	titleLayout->addStretch(1);

	const auto addTitleButton = [&](const char* iconName, const QString& tip, const char* objectName) {
		auto* button = new QPushButton(m_windowTitleBar);
		button->setFixedSize(26, 26);
		button->setFocusPolicy(Qt::NoFocus);
		button->setToolTip(tip);
		if (objectName) { button->setObjectName(objectName); }
		// Keep the pixmap in a label so HiDPI images are not downscaled.
		const auto pixmap = embed::getIconPixmap(iconName, 14, 14);
		const auto iconSize = embed::logicalSize(pixmap);
		auto* icon = new QLabel(button);
		icon->setPixmap(pixmap);
		icon->setAttribute(Qt::WA_TransparentForMouseEvents);
		icon->setGeometry((button->width() - iconSize.width()) / 2,
			(button->height() - iconSize.height()) / 2, iconSize.width(), iconSize.height());
		titleLayout->addWidget(button, 0, Qt::AlignVCenter);
		return button;
	};
	m_windowMinimizeButton = addTitleButton("minimize", tr("Minimize"), nullptr);
	m_windowMaximizeButton = addTitleButton("maximize", tr("Maximize"), nullptr);
	m_windowCloseButton = addTitleButton("close", tr("Close"), "mainWindowCloseButton");
	connect(m_windowMinimizeButton, &QPushButton::clicked, this, &QWidget::showMinimized);
	connect(m_windowMaximizeButton, &QPushButton::clicked, this, &MainWindow::toggleWindowMaximized);
	connect(m_windowCloseButton, &QPushButton::clicked, this, &QWidget::close);

	// Put the title bar above the existing menu bar.
	auto* headerLayout = new QVBoxLayout(m_windowHeader);
	headerLayout->setContentsMargins(0, 0, 0, 0);
	headerLayout->setSpacing(0);
	headerLayout->addWidget(m_windowTitleBar);
	auto* menu = menuBar();
	menu->setParent(m_windowHeader);
	headerLayout->addWidget(menu);
	setMenuWidget(m_windowHeader);
	menu->show();

	if (m_translucentFrame)
	{
		if (auto* bar = statusBar()) { bar->installEventFilter(this); }
	}

	// Edge grips: without the system frame there is nothing to resize the
	// window with.
	const auto addHandle = [&](Qt::Edges edges, Qt::CursorShape cursor) {
		auto* handle = new WindowResizeHandle(this, edges, cursor);
		handle->show();
		handle->raise();
		m_windowResizeHandles.append(handle);
	};
	addHandle(Qt::TopEdge, Qt::SizeVerCursor);
	addHandle(Qt::BottomEdge, Qt::SizeVerCursor);
	addHandle(Qt::LeftEdge, Qt::SizeHorCursor);
	addHandle(Qt::RightEdge, Qt::SizeHorCursor);
	addHandle(Qt::TopEdge | Qt::LeftEdge, Qt::SizeFDiagCursor);
	addHandle(Qt::TopEdge | Qt::RightEdge, Qt::SizeBDiagCursor);
	addHandle(Qt::BottomEdge | Qt::LeftEdge, Qt::SizeBDiagCursor);
	addHandle(Qt::BottomEdge | Qt::RightEdge, Qt::SizeFDiagCursor);

	updateWindowFrameLayout();
	updateWindowFrameMask();
	updateWindowTitleLabel();
	updateWindowMaximizeButton();
}




void MainWindow::updateWindowFrameLayout()
{
	if (m_windowResizeHandles.size() != 8) { return; }

	const int edge = 4;
	const int corner = 8;
	const int w = width();
	const int h = height();
	const QRect rects[8] = {
		{corner, 0, w - 2 * corner, edge},
		{corner, h - edge, w - 2 * corner, edge},
		{0, corner, edge, h - 2 * corner},
		{w - edge, corner, edge, h - 2 * corner},
		{0, 0, corner, corner},
		{w - corner, 0, corner, corner},
		{0, h - corner, corner, corner},
		{w - corner, h - corner, corner, corner},
	};
	for (int i = 0; i < 8; ++i)
	{
		m_windowResizeHandles[i]->setGeometry(rects[i]);
		m_windowResizeHandles[i]->raise();
	}
}




void MainWindow::paintTransparentFrame(QWidget* widget)
{
	const bool rounded = !isMaximized() && !isFullScreen();
	const qreal radius = rounded ? WindowCornerRadius : 0.0;
	const QRectF bounds = QRectF(widget->rect());
	const QRectF r = rounded ? deviceAlignedRect(*widget) : bounds;
	const bool titleBar = widget == m_windowTitleBar;
	const QColor surface = titleBar ? QColor("#2b3035") : QColor("#262b30");

	QPainter painter(widget);
	painter.setCompositionMode(QPainter::CompositionMode_Source);
	if (radius <= 0.0)
	{
		// Fill the whole bar without antialiasing. A translucent window whose
		// maximized geometry lands on a fractional device pixel otherwise keeps
		// a hairline of the desktop visible along the edge.
		painter.fillRect(bounds, surface);
		painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
		if (!titleBar)
		{
			painter.setPen(QColor("#2b3035"));
			painter.drawLine(QPointF(bounds.left(), 0.5), QPointF(bounds.right(), 0.5));
		}
		return;
	}

	// Clear the styled background left underneath the rounded corners.
	painter.fillRect(bounds, Qt::transparent);
	painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setPen(Qt::NoPen);
	painter.setBrush(surface);

	// Round only the outer corners: the title bar's bottom edge meets the menu
	// bar, the status bar's top edge meets the window body. Circular arcs keep
	// these corners identical to the mask and the MDI window shapes.
	const qreal d = 2.0 * radius;
	QPainterPath path;
	if (titleBar)
	{
		path.moveTo(r.left(), r.bottom());
		path.lineTo(r.left(), r.top() + radius);
		path.arcTo(QRectF(r.left(), r.top(), d, d), 180.0, -90.0);
		path.lineTo(r.right() - radius, r.top());
		path.arcTo(QRectF(r.right() - d, r.top(), d, d), 90.0, -90.0);
		path.lineTo(r.right(), r.bottom());
	}
	else
	{
		path.moveTo(r.left(), r.top());
		path.lineTo(r.left(), r.bottom() - radius);
		path.arcTo(QRectF(r.left(), r.bottom() - d, d, d), 180.0, 90.0);
		path.lineTo(r.right() - radius, r.bottom());
		path.arcTo(QRectF(r.right() - d, r.bottom() - d, d, d), 270.0, 90.0);
		path.lineTo(r.right(), r.top());
	}
	path.closeSubpath();
	painter.fillPath(path, surface);

	if (!titleBar)
	{
		painter.setPen(QColor("#2b3035"));
		painter.drawLine(QPointF(bounds.left(), 0.5), QPointF(bounds.right(), 0.5));
	}
}




void MainWindow::updateWindowFrameMask()
{
	if (!m_ownWindowFrame)
	{
		if (!mask().isEmpty()) { clearMask(); }
		return;
	}

	const bool rounded = !isMaximized() && !isFullScreen();

	// A composited window can blend the title bar and status bar into its surroundings.
	if (m_translucentFrame)
	{
		// The title bar and status bar paint their own rounded chrome (see
		// paintTransparentFrame) so the corners stay transparent.
		if (!mask().isEmpty()) { clearMask(); }
		if (m_windowTitleBar) { m_windowTitleBar->update(); }
		if (auto* bar = statusBar()) { bar->update(); }
		return;
	}

	if (!rounded)
	{
		if (!mask().isEmpty()) { clearMask(); }
		return;
	}

	QPainterPath shape;
	shape.addRoundedRect(QRectF(rect()), WindowCornerRadius, WindowCornerRadius);
	setMask(QRegion(shape.toFillPolygon().toPolygon()));
}




void MainWindow::updateWindowTitleLabel()
{
	if (!m_windowTitleLabel || !m_windowTitleBar) { return; }

	const int barWidth = m_windowTitleBar->width();
	const int left = m_windowIconLabel ? m_windowIconLabel->geometry().right() + 8 : 8;
	const int right = m_windowMinimizeButton
		? m_windowMinimizeButton->geometry().left() - 8 : barWidth - 8;
	const int centre = barWidth / 2;
	// Elide symmetrically so the text stays centred even when the icon and the
	// window buttons take different amounts of room.
	const int half = qMax(0, qMin(centre - left, right - centre));
	const QRect area(centre - half, 0, 2 * half, m_windowTitleBar->height());
	m_windowTitleLabel->setGeometry(area);

	const QFontMetrics metrics = m_windowTitleLabel->fontMetrics();
	m_windowTitleLabel->setText(metrics.elidedText(windowTitle(), Qt::ElideRight,
		qMax(0, area.width() - 8)));
}




void MainWindow::updateWindowMaximizeButton()
{
	if (!m_windowMaximizeButton) { return; }
	auto* icon = m_windowMaximizeButton->findChild<QLabel*>();
	if (!icon) { return; }
	const auto pixmap = embed::getIconPixmap(isMaximized() ? "restore" : "maximize", 14, 14);
	const auto iconSize = embed::logicalSize(pixmap);
	icon->setPixmap(pixmap);
	icon->setGeometry((m_windowMaximizeButton->width() - iconSize.width()) / 2,
		(m_windowMaximizeButton->height() - iconSize.height()) / 2,
		iconSize.width(), iconSize.height());
	m_windowMaximizeButton->setToolTip(isMaximized() ? tr("Restore") : tr("Maximize"));
}




void MainWindow::toggleWindowMaximized()
{
	if (isMaximized()) { showNormal(); }
	else { showMaximized(); }
}




void MainWindow::addWidgetToToolBar(QWidget* widget)
{
	m_toolBarLayout->insertWidget(m_toolBarLayout->count() - 1, widget, 0, Qt::AlignVCenter);
}




void MainWindow::addSpacingToToolBar( int _size )
{
	m_toolBarLayout->insertSpacing(m_toolBarLayout->count() - 1, _size);
}




SubWindow* MainWindow::addWindowedWidget(QWidget *w, Qt::WindowFlags windowFlags)
{
	// wrap the widget in our own *custom* window that patches some errors in QMdiSubWindow
	auto win = new SubWindow(m_workspace->viewport(), windowFlags);
	connect(this, &MainWindow::detachAllSubWindows, win, &SubWindow::setDetached);
	win->setWidget(w);

	if (w)
	{
		// TODO: somehow make this work on any setWidget
		connect(w, &QWidget::destroyed, win, &SubWindow::deleteLater);

		if (w->sizeHint().isValid())
		{
			auto titleBarHeight = win->titleBarHeight();
			auto frameWidth = win->frameWidth();
			QSize delta(2* frameWidth, titleBarHeight + frameWidth);
			win->resize(delta + w->sizeHint());
		}
	}

	m_workspace->addSubWindow(win);
	return win;
}



void MainWindow::setAllSubWindowsDetached(bool detached)
{
	emit detachAllSubWindows(detached);
}


void MainWindow::resetWindowTitle()
{
	QString title(tr( "Untitled" ));

	if( Engine::getSong()->projectFileName() != "" )
	{
		title = QFileInfo( Engine::getSong()->projectFileName()
							).completeBaseName();
	}

	if( Engine::getSong()->isModified() )
	{
		title += '*';
	}

	if( getSession() == SessionState::Recover )
	{
		title += " - " + tr( "Recover session. Please save your work!" );
	}

	setWindowTitle( title + " - " + tr( "LMMS %1" ).arg( LMMS_VERSION ) );
	updateWindowTitleLabel();
}


bool MainWindow::isTimelineEditorButton(const QWidget* widget) const
{
	return widget == m_songEditorButton || widget == m_patternEditorButton;
}


void MainWindow::showStatusHint(const QString& text)
{
	m_statusHint = text;
	statusBar()->showMessage(text);
}


void MainWindow::clearStatusHint(const QString& text)
{
	// Only clear the bar if no other control has replaced our hint in the
	// meantime, otherwise moving from one control to the next would flicker.
	if (m_statusHint != text) { return; }

	m_statusHint.clear();
	statusBar()->clearMessage();
}




bool MainWindow::mayChangeProject(bool stopPlayback)
{
	if( stopPlayback )
	{
		Engine::getSong()->stop();
	}

	if( !Engine::getSong()->isModified() && getSession() != SessionState::Recover )
	{
		return( true );
	}

	// Separate message strings for modified and recovered files
	QString messageTitleRecovered = tr( "Recovered project not saved" );
	QString messageRecovered = tr( "This project was recovered from the "
					"previous session. It is currently "
					"unsaved and will be lost if you don't "
					"save it. Do you want to save it now?" );

	QString messageTitleUnsaved = tr( "Project not saved" );
	QString messageUnsaved = tr( "The current project was modified since "
					"last saving. Do you want to save it "
								"now?" );

	const auto& title = getSession() == SessionState::Recover
		? messageTitleRecovered
		: messageTitleUnsaved;

	const auto& text = getSession() == SessionState::Recover
		? messageRecovered
		: messageUnsaved;

	const auto buttons = QMessageBox::Save
		| QMessageBox::Discard
		| QMessageBox::Cancel;

	auto mb = QMessageBox{QMessageBox::Question, title, text, buttons, this};
	int answer = mb.exec();

	if( answer == QMessageBox::Save )
	{
		return( saveProject() );
	}
	else if( answer == QMessageBox::Discard )
	{
		if( getSession() == SessionState::Recover )
		{
			sessionCleanup();
		}
		return( true );
	}

	return( false );
}




void MainWindow::clearKeyModifiers()
{
	m_keyMods.m_ctrl = false;
	m_keyMods.m_shift = false;
	m_keyMods.m_alt = false;
}




void MainWindow::saveWidgetState(QWidget* w, QDomElement& de)
{
	// TODO: Only use one of these
	auto win = qobject_cast<SubWindow*>(w);
	if (!win)
	{
		// Fall back on parent
		win = qobject_cast<SubWindow*>(w->parentWidget());
		if (!win)
		{
			// Still could not find the window - soft fail
			return;
		}
	}

	de.setAttribute("visible", bool{win->widget() && win->widget()->isVisible()});
	de.setAttribute("maximized", win->isMaximized() || win->isWorkspaceMaximized());

	QRect normalGeometry = win->getTrueNormalGeometry();
	de.setAttribute("x", normalGeometry.x());
	de.setAttribute("y", normalGeometry.y() );
	de.setAttribute("width", normalGeometry.width());
	de.setAttribute("height", normalGeometry.height());
}

void MainWindow::restoreWidgetState(QWidget* w, const QDomElement& de)
{
	// TODO: Only use one of these
	auto win = qobject_cast<SubWindow*>(w);
	if (!win)
	{
		// Fall back on parent
		win = qobject_cast<SubWindow*>(w->parentWidget());

		// Still could not find the window - soft fail
		if (!win) { return; }
	}

	const auto normalGeometry = QRect{
		de.attribute("x").toInt(),
		de.attribute("y").toInt(),
		de.attribute("width").toInt(),
		de.attribute("height").toInt(),
	};

	// First restore the window, as attempting to resize a maximized window can cause graphical glitches.
	win->setWindowState(win->windowState() & ~(Qt::WindowMaximized | Qt::WindowMinimized));

	// Then resize it. `QWidget::setGeometry` adjusts the size if it is invalid / under the minimum size.
	win->setGeometry(normalGeometry);

	// Set the window to its correct "maximized?" state. LMMS fills the
	// workspace itself instead of using Qt's MDI maximize.
	win->setWorkspaceMaximized(de.attribute("maximized").toInt());

	if (const auto visible = de.attribute("visible"); !visible.isEmpty())
	{
		win->setVisible(visible.toInt());
	}
}

void MainWindow::emptySlot()
{
}



void MainWindow::createNewProject()
{
	if( mayChangeProject(true) )
	{
		Engine::getSong()->createNewProject();
	}
}




void MainWindow::openProject()
{
	if( mayChangeProject(false) )
	{
		FileDialog ofd( this, tr( "Open project" ), "", tr( "LMMS (*.mmp *.mmpz)" ) );

		ofd.setDirectory( ConfigManager::inst()->userProjectsDir() );
		ofd.setFileMode( FileDialog::ExistingFiles );
		if( ofd.exec () == QDialog::Accepted &&
						!ofd.selectedFiles().isEmpty() )
		{
			loadProjectFile(ofd.selectedFiles()[0]);
		}
	}
}




void MainWindow::loadProjectFile(const QString& filename)
{
	Song* song = Engine::getSong();

	song->stop();
	statusBar()->showMessage(tr("Loading %1...").arg(QFileInfo(filename).fileName()));
	// Loading blocks the event loop, so paint the message before starting.
	statusBar()->repaint();
	setCursor(Qt::WaitCursor);
	song->loadProject(filename);
	setCursor(Qt::ArrowCursor);
	statusBar()->showMessage(tr("Loaded: %1").arg(filename), 4000);
}




bool MainWindow::saveProject()
{
	if( Engine::getSong()->projectFileName() == "" )
	{
		return( saveProjectAs() );
	}
	else if( this->guiSaveProject() )
	{
		if( getSession() == SessionState::Recover )
		{
			sessionCleanup();
		}
		return true;
	}
	return false;
}




bool MainWindow::saveProjectAs()
{
	bool useMmpz = (ConfigManager::inst()->value("app", "nommpz").toInt() == 0);

	auto optionsWidget = new SaveOptionsWidget(Engine::getSong()->getSaveOptions());

	QString sfdSaveTypes = QString();
	{
		QString mmpz = tr("LMMS Project") + " (*.mmpz);;";
		QString mmp = tr("LMMS Uncompressed Project") + " (*.mmp);;";

		if (useMmpz) // Default to compressed
		{
			sfdSaveTypes += mmpz + mmp;
		}
		else
		{
			sfdSaveTypes += mmp + mmpz;
		}

		sfdSaveTypes += tr("LMMS Project Template") + " (*.mpt)";
	}

	VersionedSaveDialog sfd(this, optionsWidget, tr("Save Project"), "", sfdSaveTypes);

	QString f = Engine::getSong()->projectFileName();
	if( f != "" )
	{
		sfd.setDirectory( QFileInfo( f ).absolutePath() );
		sfd.selectFile( QFileInfo( f ).fileName() );
	}
	else
	{
		sfd.setDirectory( ConfigManager::inst()->userProjectsDir() );
	}

	// Don't write over file with suffix if no suffix is provided.
	QString suffix = useMmpz ? "mmpz" : "mmp";
	sfd.setDefaultSuffix( suffix );

	if( sfd.exec () == FileDialog::Accepted &&
		!sfd.selectedFiles().isEmpty() && sfd.selectedFiles()[0] != "" )
	{
		QString fname = sfd.selectedFiles()[0] ;
		if( sfd.selectedNameFilter().contains( "(*.mpt)" ) )
		{
			// Remove the default suffix
			fname.remove( "." + suffix );
			if( !sfd.selectedFiles()[0].endsWith( ".mpt" ) )
			{
				if( VersionedSaveDialog::fileExistsQuery( fname + ".mpt",
						tr( "Save project template" ) ) )
				{
					fname += ".mpt";
				}
			}
		}
		if( this->guiSaveProjectAs( fname ) )
		{
			if( getSession() == SessionState::Recover )
			{
				sessionCleanup();
			}
			return true;
		}
	}
	return false;
}




bool MainWindow::saveProjectAsNewVersion()
{
	QString fileName = Engine::getSong()->projectFileName();
	if( fileName == "" )
	{
		return saveProjectAs();
	}
	else
	{
		do 		VersionedSaveDialog::changeFileNameVersion( fileName, true );
		while 	( QFile( fileName ).exists() );

		return this->guiSaveProjectAs( fileName );
	}
}




void MainWindow::saveProjectAsDefaultTemplate()
{
	QString defaultTemplate = ConfigManager::inst()->userTemplateDir() + "default.mpt";

	QFileInfo fileInfo(defaultTemplate);
	if (fileInfo.exists())
	{
		if (QMessageBox::warning(this,
					 tr("Overwrite default template?"),
					 tr("This will overwrite your current default template."),
					 QMessageBox::Ok,
					 QMessageBox::Cancel) != QMessageBox::Ok)
		{
			return;
		}
	}

	Engine::getSong()->saveProjectFile( defaultTemplate );
}




void MainWindow::showSettingsDialog()
{
	// The dialog is application modal. Giving it the main window as its
	// parent makes it a transient window, which window managers (Wayland's
	// included) keep above the window it blocks.
	SetupDialog sd(this);
	sd.exec();
}




void MainWindow::aboutLMMS()
{
	AboutDialog(this).exec();
}




void MainWindow::help()
{
	QMessageBox::information( this, tr( "Help not available" ),
				  tr( "Currently there's no help "
						  "available in LMMS.\n"
						  "Please visit "
						  "http://lmms.sf.net/wiki "
						  "for documentation on LMMS." ),
				  QMessageBox::Ok );
}




void MainWindow::showModalShield()
{
	if (!isVisible()) { return; }

	if (!m_modalShield) { m_modalShield = new ModalShield(this); }
	m_modalShield->setGeometry(rect());
	m_modalShield->raise();
	m_modalShield->show();
}


void MainWindow::hideModalShield()
{
	if (m_modalShield) { m_modalShield->hide(); }
}


void MainWindow::toggleWindow( QWidget *window, bool forceShow )
{
	if (!window) { return; }

	// Attached editors live inside a SubWindow frame; a detached editor is the
	// top-level window itself.
	auto* parent = dynamic_cast<QMdiSubWindow*>(window->parentWidget());
	const bool visible = parent ? !parent->isHidden() : window->isVisible();

	// A click that re-activates LMMS from another application brings the editor
	// forward even if it was the front editor inside the workspace: the user
	// could not see it. Only a click while LMMS already has focus counts as the
	// second click that closes the window.
	const bool returning = m_appReactivation.isValid()
		&& m_appReactivation.elapsed() < AppReactivationWindowMs;
	const bool inFront = !returning && window == frontEditorWindow();

	// Taskbar model: a click on the editor that is already in front closes it.
	// A visible editor that another one covers is brought forward instead of
	// being destroyed, so the first click reveals what the user asked for.
	if (!forceShow && visible && inFront)
	{
		m_appReactivation.invalidate();
		if (parent) { parent->hide(); } else { window->hide(); }
		if (m_activeEditorWindow == window) { m_activeEditorWindow = nullptr; }
		refocus();
		updateWindowToggleStates();
		return;
	}

	m_appReactivation.invalidate();

	// Hidden editors open; covered ones come to the front.
	if (parent)
	{
		parent->show();
		window->show();
		m_workspace->setActiveSubWindow(parent);
		parent->raise();
	}
	else
	{
		window->show();
		window->raise();
		window->activateWindow();
	}
	if (window->isEnabled()) { window->setFocus(); }
	else if (parent) { m_workspace->setActiveSubWindow(parent); }
	m_activeEditorWindow = window;
	updateWindowToggleStates();
}




bool MainWindow::isWindowToggleWindow(const QWidget* widget) const
{
	for (const auto& toggle : m_windowToggles)
	{
		if (toggle.window == widget) { return true; }
	}
	return false;
}




QWidget* MainWindow::frontEditorWindow() const
{
	// The OS-active window decides between a detached editor and the main
	// window. Dialogs and other applications leave the last front editor in
	// place, so the toolbar does not flicker when the user alt-tabs away.
	if (auto* active = QApplication::activeWindow())
	{
		if (active == this)
		{
			if (m_workspace)
			{
				if (auto* sub = qobject_cast<SubWindow*>(m_workspace->activeSubWindow()))
				{
					if (auto* window = sub->widget(); window && window->isVisible()) { return window; }
				}
			}
		}
		else
		{
			for (const auto& toggle : m_windowToggles)
			{
				if (toggle.window == active || toggle.window->window() == active) { return toggle.window; }
			}
		}
	}
	return m_activeEditorWindow;
}




void MainWindow::updateWindowToggleStates()
{
	const auto* front = frontEditorWindow();
	for (const auto& toggle : m_windowToggles)
	{
		const bool active = toggle.window == front && toggle.window->isVisible();
		if (toggle.button->property("lmmsWindowActive").toBool() != active)
		{
			toggle.button->setProperty("lmmsWindowActive", active);
		}
		// Screen readers get the third state as text; the icon alone only
		// separates it by accent brightness and halo.
		toggle.button->setAccessibleDescription(active ? tr("Open and in front")
			: (toggle.window->isVisible() ? tr("Open behind another window") : tr("Closed")));
		toggle.button->update();
	}
}



void MainWindow::toggleFullscreen()
{
	if ( !isFullScreen() )
	{
		maximized = isMaximized();
		showFullScreen();
	}
	else
	{
		maximized ? showMaximized() : showNormal();
	}
}



/*
 * When an editor window with focus is toggled off, attempt to set focus
 * to the next visible editor window, or if none are visible, set focus
 * to the parent window.
 */
void MainWindow::refocus()
{
	// The window the user sees next is the top-most remaining editor in the
	// workspace, not a fixed list: the Mixer, Controller Rack and Project Notes
	// are editors too and may be the only ones left open.
	if (m_workspace)
	{
		const auto windows = m_workspace->subWindowList(QMdiArea::StackingOrder);
		for (auto it = windows.crbegin(); it != windows.crend(); ++it)
		{
			auto* sub = qobject_cast<SubWindow*>(*it);
			if (!sub || sub->isHidden() || !sub->widget()) { continue; }
			m_workspace->setActiveSubWindow(sub);
			m_activeEditorWindow = sub->widget();
			sub->setFocus();
			return;
		}
	}

	// ... otherwise set the focus on the main window.
	m_activeEditorWindow = nullptr;
	this->setFocus();
}




void MainWindow::togglePatternEditorWin( bool forceShow )
{
	toggleWindow( getGUI()->patternEditor(), forceShow );
}




void MainWindow::toggleSongEditorWin()
{
	toggleWindow( getGUI()->songEditor() );
}




void MainWindow::toggleProjectNotesWin()
{
	toggleWindow( getGUI()->getProjectNotes() );
}




void MainWindow::togglePianoRollWin()
{
	toggleWindow( getGUI()->pianoRoll() );
}




void MainWindow::toggleAutomationEditorWin()
{
	toggleWindow( getGUI()->automationEditor() );
}




void MainWindow::toggleMixerWin()
{
	toggleWindow( getGUI()->mixerView() );
}



void MainWindow::toggleMicrotunerWin()
{
	// The menu entry and the instrument's edit glyph both mean "open or bring
	// the editor forward", never "hide it".
	toggleWindow( getGUI()->getMicrotunerConfig(), true );
}




void MainWindow::updateViewMenu()
{
	const auto layoutShortcuts = windowLayoutShortcuts();
	const auto windowLabel = [this](const QString& text, const QString& id)
	{
		return withShortcutHint(text, m_windowShortcuts.value(id), true);
	};
	m_viewMenu->clear();
	// TODO: get current visibility for these and indicate in menu?
	// Not that it's straight visible <-> invisible, more like
	// not on top -> top <-> invisible
	auto* songEditorAction = m_viewMenu->addAction(embed::getIconPixmap( "songeditor" ),
				      windowLabel(tr("Song Editor"), QStringLiteral("window_song_editor")),
			      this, SLOT(toggleSongEditorWin())
		);
	songEditorAction->setStatusTip(tr("Show or hide the Song Editor"));
	auto* patternEditorAction = m_viewMenu->addAction(embed::getIconPixmap("pattern_track"),
						windowLabel(tr("Pattern Editor"), QStringLiteral("window_pattern_editor")),
					this, SLOT(togglePatternEditorWin())
		);
	patternEditorAction->setStatusTip(tr("Show or hide the Pattern Editor"));
	auto* pianoRollAction = m_viewMenu->addAction(embed::getIconPixmap( "piano" ),
				      windowLabel(tr("Piano Roll"), QStringLiteral("window_piano_roll")),
			      this, SLOT(togglePianoRollWin())
		);
	pianoRollAction->setStatusTip(tr("Show or hide the Piano Roll"));
	auto* automationEditorAction = m_viewMenu->addAction(embed::getIconPixmap( "automation" ),
				      windowLabel(tr("Automation Editor"), QStringLiteral("window_automation_editor")),
			      this,
			      SLOT(toggleAutomationEditorWin())
		);
	automationEditorAction->setStatusTip(tr("Show or hide the Automation Editor"));
	auto* mixerAction = m_viewMenu->addAction(embed::getIconPixmap( "mixer" ),
				      windowLabel(tr("Mixer"), QStringLiteral("window_mixer")),
			      this, SLOT(toggleMixerWin())
		);
	mixerAction->setStatusTip(tr("Show or hide the Mixer"));
	auto* controllerRackAction = m_viewMenu->addAction(embed::getIconPixmap( "controller" ),
				      windowLabel(tr("Controller Rack"), QStringLiteral("window_controller_rack")),
			      this, SLOT(toggleControllerRack())
		);
	controllerRackAction->setStatusTip(tr("Show or hide the Controller Rack"));
	auto* projectNotesAction = m_viewMenu->addAction(embed::getIconPixmap( "project_notes" ),
				      windowLabel(tr("Project Notes"), QStringLiteral("window_project_notes")),
			      this, SLOT(toggleProjectNotesWin())
		);
	projectNotesAction->setStatusTip(tr("Show or hide the Project Notes"));

	m_viewMenu->addSeparator();

	auto* fullscreenAction = m_viewMenu->addAction(embed::getIconPixmap( "fullscreen" ),
				withShortcutHint(tr("Fullscreen"), layoutShortcuts.value(QStringLiteral("layout_fullscreen")), true),
				this, SLOT(toggleFullscreen())
		);
	fullscreenAction->setStatusTip(tr("Toggle fullscreen mode"));

	m_viewMenu->addSeparator();

	auto detachAllAction = m_viewMenu->addAction(embed::getIconPixmap("detach"),
		tr("Detach all editor windows"),
		this, [this](){ setAllSubWindowsDetached(true); },
		layoutShortcuts.value(QStringLiteral("layout_detach_all"))
	);
	auto attachAllAction = m_viewMenu->addAction(embed::getIconPixmap("detach"),
		tr("Attach all editor windows"),
		this, [this](){ setAllSubWindowsDetached(false); },
		layoutShortcuts.value(QStringLiteral("layout_attach_all"))
	);

	detachAllAction->setStatusTip(tr("Detach all editor windows from the main window"));
	attachAllAction->setStatusTip(tr("Attach all editor windows to the main window"));
	detachAllAction->setShortcutContext(Qt::ApplicationShortcut);
	attachAllAction->setShortcutContext(Qt::ApplicationShortcut);

	m_viewMenu->addSeparator();

	// Here we should put all look&feel -stuff from configmanager
	// that is safe to change on the fly. There is probably some
	// more elegant way to do this.
	auto qa = new QAction(tr("Smooth scroll"), this);
	qa->setData("smoothscroll");
	qa->setCheckable( true );
	qa->setChecked( ConfigManager::inst()->value( "ui", "smoothscroll" ).toInt() );
	qa->setStatusTip(tr("Toggle smooth scrolling in the editors"));
	m_viewMenu->addAction(qa);

	// Not yet.
	/* qa = new QAction(tr( "One instrument track window" ), this);
	qa->setData("oneinstrument");
	qa->setCheckable( true );
	qa->setChecked( ConfigManager::inst()->value( "ui", "oneinstrumenttrackwindow" ).toInt() );
	m_viewMenu->addAction(qa);
	*/

	qa = new QAction(tr( "Enable note labels in Piano Roll" ), this);
	qa->setData("printnotelabels");
	qa->setCheckable( true );
	qa->setChecked( ConfigManager::inst()->value( "ui", "printnotelabels" ).toInt() );
	qa->setStatusTip(tr("Show note names on the Piano Roll notes"));
	m_viewMenu->addAction(qa);

}




void MainWindow::updateConfig( QAction * _who )
{
	QString tag = _who->data().toString();
	bool checked = _who->isChecked();

	if (tag == "tooltips")
	{
		ConfigManager::inst()->setValue( "tooltips", "disabled",
						 QString::number(!checked) );

		if (checked) { qApp->removeEventFilter(this); }
		else { qApp->installEventFilter(this); }

	}
	else if ( tag == "smoothscroll" )
	{
		ConfigManager::inst()->setValue( "ui", "smoothscroll",
						 QString::number(checked) );
	}
	else if ( tag == "oneinstrument" )
	{
		ConfigManager::inst()->setValue( "ui", "oneinstrumenttrackwindow",
						 QString::number(checked) );
	}
	else if ( tag == "printnotelabels" )
	{
		ConfigManager::inst()->setValue( "ui", "printnotelabels",
						 QString::number(checked) );
	}
}



void MainWindow::onToggleMetronome()
{
	Engine::getSong()->metronome().setActive(m_metronomeToggle->isChecked());
}




void MainWindow::toggleControllerRack()
{
	toggleWindow( getGUI()->getControllerRackView() );
}




void MainWindow::updatePlayPauseIcons()
{
	getGUI()->songEditor()->setPauseIcon( false );
	getGUI()->automationEditor()->setPauseIcon( false );
	getGUI()->patternEditor()->setPauseIcon( false );
	getGUI()->pianoRoll()->setPauseIcon( false );

	if( Engine::getSong()->isPlaying() )
	{
		switch( Engine::getSong()->playMode() )
		{
			case Song::PlayMode::Song:
				getGUI()->songEditor()->setPauseIcon( true );
				break;

			case Song::PlayMode::AutomationClip:
				getGUI()->automationEditor()->setPauseIcon( true );
				break;

			case Song::PlayMode::Pattern:
				getGUI()->patternEditor()->setPauseIcon( true );
				break;

			case Song::PlayMode::MidiClip:
				getGUI()->pianoRoll()->setPauseIcon( true );
				break;

			default:
				break;
		}
	}
}


void MainWindow::updateUndoRedoButtons()
{
	// when the edit menu is shown, grey out the undo/redo buttons if there's nothing to undo/redo
	// else, un-grey them
	m_undoAction->setEnabled(Engine::projectJournal()->canUndo());
	m_redoAction->setEnabled(Engine::projectJournal()->canRedo());
}



void MainWindow::undo()
{
	Engine::projectJournal()->undo();
}




void MainWindow::redo()
{
	Engine::projectJournal()->redo();
}




void MainWindow::closeEvent( QCloseEvent * _ce )
{
	if( mayChangeProject(true) )
	{
		// delete recovery file
		if( ConfigManager::inst()->
				value( "ui", "enableautosave" ).toInt() )
		{
			sessionCleanup();
			_ce->accept();
		}
	}
	else
	{
		_ce->ignore();
	}
}




void MainWindow::sessionCleanup()
{
	// delete recover session files
	QFile::remove( ConfigManager::inst()->recoveryFile() );
	setSession( SessionState::Normal );
}




bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
	// Keep the three-state window toggles in sync with detached editors (a
	// detached editor is a top-level window, so activation arrives here) and
	// with windows that open or close without a click on their toggle.
	if (auto* widget = qobject_cast<QWidget*>(watched);
		widget && widget != this && isWindowToggleWindow(widget))
	{
		switch (event->type())
		{
		case QEvent::WindowActivate:
			m_activeEditorWindow = widget;
			updateWindowToggleStates();
			break;
		case QEvent::Hide:
			if (m_activeEditorWindow == widget) { m_activeEditorWindow = nullptr; }
			updateWindowToggleStates();
			break;
		case QEvent::Show:
			updateWindowToggleStates();
			break;
		default:
			break;
		}
	}

	// On platforms without window masks the frame paints its own corners.
	if (m_translucentFrame && event->type() == QEvent::Paint
		&& (watched == m_windowTitleBar || watched == statusBar()))
	{
		paintTransparentFrame(static_cast<QWidget*>(watched));
		return true;
	}

	// A translucent window no longer gets Qt's automatic background fill, so
	// transparent gaps (for example the sidebar panel margins) would show the
	// window behind it. Paint the panel surface behind the children, leaving
	// only the four rounded corners transparent.
	if (m_translucentFrame && watched == this && event->type() == QEvent::Paint)
	{
		const bool rounded = !isMaximized() && !isFullScreen();
		const QColor surface = palette().color(QPalette::Window);
		QPainter painter(this);
		if (!rounded)
		{
			// Opaque, non-antialiased fill: the maximized window must cover
			// every device pixel, including fractional-scale edges.
			painter.setCompositionMode(QPainter::CompositionMode_Source);
			painter.fillRect(rect(), surface);
			return true;
		}
		painter.setRenderHint(QPainter::Antialiasing, true);
		QPainterPath shape;
		shape.addRoundedRect(deviceAlignedRect(*this), WindowCornerRadius, WindowCornerRadius);
		painter.fillPath(shape, surface);
		return true;
	}

	// The LMMS title bar asks the window manager for its move loop; a double
	// click toggles maximize like a native title bar.
	if (watched == m_windowTitleBar && m_ownWindowFrame)
	{
		if (event->type() == QEvent::MouseButtonPress)
		{
			if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
			{
				if (auto* handle = windowHandle()) { handle->startSystemMove(); }
				return true;
			}
		}
		else if (event->type() == QEvent::MouseButtonDblClick)
		{
			if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
			{
				toggleWindowMaximized();
				return true;
			}
		}
	}

	// Dim the window while an application-modal dialog blocks it, and keep the
	// shield sized with the window. Qt sends these events to every top-level
	// window that a modal dialog blocks.
	if (dynamic_cast<MainWindow*>(watched) != nullptr)
	{
		switch (event->type())
		{
		case QEvent::WindowBlocked:
			showModalShield();
			break;
		case QEvent::WindowUnblocked:
			hideModalShield();
			break;
		case QEvent::WindowStateChange:
			if (m_ownWindowFrame)
			{
				updateWindowMaximizeButton();
				updateWindowFrameMask();
				if (m_workspace) { m_workspace->updateCornerShape(); }
				if (m_windowTitleBar) { m_windowTitleBar->setVisible(!isFullScreen()); }
			}
			break;
		case QEvent::WindowActivate:
			// Some window managers (the Wayland ones in particular) raise a
			// blocked window when it is clicked. Asking for the modal dialog to
			// be activated again brings it back in front; raise() alone is a
			// no-op on Wayland.
			if (auto* modal = QApplication::activeModalWidget(); modal && modal != this)
			{
				modal->raise();
				modal->activateWindow();
			}
			break;
		case QEvent::Resize:
			if (m_modalShield && m_modalShield->isVisible()) { m_modalShield->setGeometry(rect()); }
			if (m_ownWindowFrame)
			{
				updateWindowFrameLayout();
				updateWindowFrameMask();
				updateWindowTitleLabel();
			}
			break;
		default:
			break;
		}
	}

	const auto isWinDeactivate = [](QEvent* event) -> bool
	{
		if (event->type() == QEvent::WindowDeactivate) { return true; }

		if (event->type() == QEvent::FocusOut)
		{
			auto* fe = static_cast<QFocusEvent*>(event);
			switch (fe->reason())
			{
			case Qt::ActiveWindowFocusReason: [[fallthrough]];
			case Qt::PopupFocusReason: [[fallthrough]];
			case Qt::OtherFocusReason:
				return true;
			default:
				break;
			}
		}

		return false;
	};

	// Clear modifiers when the window has been unfocused (install event filter on the window itself)
	if (dynamic_cast<MainWindow*>(watched) != nullptr && isWinDeactivate(event))
	{
		clearKeyModifiers();
		return QObject::eventFilter(watched, event);
	}

	// Block tooltips globally (install event filter on QApplication instance)
	if (event->type() == QEvent::ToolTip) { return true; }

	return QObject::eventFilter(watched, event);
}




void MainWindow::keyPressEvent( QKeyEvent * _ke )
{
	switch( _ke->key() )
	{
		case Qt::Key_Control: m_keyMods.m_ctrl = true; break;
		case Qt::Key_Shift: m_keyMods.m_shift = true; break;
		case Qt::Key_Alt: m_keyMods.m_alt = true; break;
		default:
		{
			if (Editor::handleTransportKey(_ke, Editor::lastPlayedEditor())) { return; }
			InstrumentTrackWindow * w =
						InstrumentTrackView::topLevelInstrumentTrackWindow();
			if( w )
			{
				w->pianoView()->keyPressEvent( _ke );
			}
			if( !_ke->isAccepted() )
			{
				QMainWindow::keyPressEvent( _ke );
			}
		}
	}
}




void MainWindow::keyReleaseEvent( QKeyEvent * _ke )
{
	switch( _ke->key() )
	{
		case Qt::Key_Control: m_keyMods.m_ctrl = false; break;
		case Qt::Key_Shift: m_keyMods.m_shift = false; break;
		case Qt::Key_Alt: m_keyMods.m_alt = false; break;
		default:
			if( InstrumentTrackView::topLevelInstrumentTrackWindow() )
			{
				InstrumentTrackView::topLevelInstrumentTrackWindow()->
					pianoView()->keyReleaseEvent( _ke );
			}
			if( !_ke->isAccepted() )
			{
				QMainWindow::keyReleaseEvent( _ke );
			}
	}
}




void MainWindow::timerEvent( QTimerEvent * _te)
{
	emit periodicUpdate();
}





void MainWindow::showTool( QAction * _idx )
{
	PluginView * p = m_tools[m_toolsMenu->actions().indexOf( _idx )];
	p->show();
	p->parentWidget()->show();
	p->setFocus();
}




void MainWindow::browseHelp()
{
	// file:// alternative for offline help
	QString url = "https://lmms.io/documentation/";
	QDesktopServices::openUrl( url );
	// TODO: Handle error
}




void MainWindow::autoSave()
{
	if( !Engine::getSong()->isExporting() &&
		!Engine::getSong()->isLoadingProject() &&
		!RemotePluginBase::isMainThreadWaiting() &&
		!QApplication::mouseButtons() &&
		( ConfigManager::inst()->value( "ui",
				"enablerunningautosave" ).toInt() ||
			! Engine::getSong()->isPlaying() ) )
	{
		const bool saved = Engine::getSong()->saveProjectFile(
			ConfigManager::inst()->recoveryFile());
		if (!saved)
		{
			qWarning() << "Automatic save failed";
			statusBar()->showMessage(tr("Automatic save failed"), 5000);
		}
		autoSaveTimerReset();  // Reset timer
	}
	else
	{
		// try again in 10 seconds
		if( getAutoSaveTimerInterval() != m_autoSaveShortTime )
		{
			autoSaveTimerReset( m_autoSaveShortTime );
		}
	}
}

void MainWindow::onExportProjectMidi()
{
	FileDialog efd( this );

	efd.setFileMode( FileDialog::AnyFile );

	QStringList types;
	types << tr("MIDI file (*.mid)");
	efd.setNameFilters( types );
	QString base_filename;
	QString const & projectFileName = Engine::getSong()->projectFileName();
	if( !projectFileName.isEmpty() )
	{
		efd.setDirectory( QFileInfo( projectFileName ).absolutePath() );
		base_filename = QFileInfo( projectFileName ).completeBaseName();
	}
	else
	{
		efd.setDirectory( ConfigManager::inst()->userProjectsDir() );
		base_filename = tr( "untitled" );
	}
	efd.selectFile( base_filename + ".mid" );
	efd.setDefaultSuffix( "mid");
	efd.setWindowTitle( tr( "Select file for project-export..." ) );

	efd.setAcceptMode( FileDialog::AcceptSave );


	if( efd.exec() == QDialog::Accepted && !efd.selectedFiles().isEmpty() && !efd.selectedFiles()[0].isEmpty() )
	{
		const QString suffix = ".mid";

		QString export_filename = efd.selectedFiles()[0];
		if (!export_filename.endsWith(suffix)) export_filename += suffix;

		statusBar()->showMessage(tr("Exporting MIDI..."));
		statusBar()->repaint();
		Engine::getSong()->exportProjectMidi(PathUtil::stringToPath(export_filename));
		statusBar()->showMessage(tr("Exported: %1").arg(export_filename), 4000);
	}
}

void MainWindow::exportProject(bool multiExport)
{
	QString const & projectFileName = Engine::getSong()->projectFileName();

	FileDialog efd( getGUI()->mainWindow() );

	if ( multiExport )
	{
		efd.setFileMode( FileDialog::Directory);
		efd.setWindowTitle( tr( "Select directory for writing exported tracks..." ) );
		if( !projectFileName.isEmpty() )
		{
			efd.setDirectory( QFileInfo( projectFileName ).absolutePath() );
		}
	}
	else
	{
		efd.setFileMode( FileDialog::AnyFile );
		int idx = 0;
		QStringList types;
		while( ProjectRenderer::fileEncodeDevices[idx].m_fileFormat != ProjectRenderer::ExportFileFormat::Count)
		{
			if(ProjectRenderer::fileEncodeDevices[idx].isAvailable()) {
				types << tr(ProjectRenderer::fileEncodeDevices[idx].m_description);
			}
			++idx;
		}
		efd.setNameFilters( types );
		QString baseFilename;
		if( !projectFileName.isEmpty() )
		{
			efd.setDirectory( QFileInfo( projectFileName ).absolutePath() );
			baseFilename = QFileInfo( projectFileName ).completeBaseName();
		}
		else
		{
			efd.setDirectory( ConfigManager::inst()->userProjectsDir() );
			baseFilename = tr( "untitled" );
		}
		efd.selectFile( baseFilename + ProjectRenderer::fileEncodeDevices[0].m_extension );
		efd.setWindowTitle( tr( "Select file for project-export..." ) );
	}

	QString suffix = "wav";
	efd.setDefaultSuffix( suffix );
	efd.setAcceptMode( FileDialog::AcceptSave );

	if( efd.exec() == QDialog::Accepted && !efd.selectedFiles().isEmpty() &&
					 !efd.selectedFiles()[0].isEmpty() )
	{

		QString exportFileName = efd.selectedFiles()[0];
		if ( !multiExport )
		{
			int stx = efd.selectedNameFilter().indexOf( "(*." );
			int etx = efd.selectedNameFilter().indexOf( ")" );

			if ( stx > 0 && etx > stx )
			{
				// Get first extension from selected dropdown.
				// i.e. ".wav" from "WAV-File (*.wav), Dummy-File (*.dum)"
				suffix = efd.selectedNameFilter().mid( stx + 2, etx - stx - 2 ).split( " " )[0].trimmed();

				Qt::CaseSensitivity cs = Qt::CaseSensitive;
#if defined(LMMS_BUILD_APPLE) || defined(LMMS_BUILD_WIN32)
				cs = Qt::CaseInsensitive;
#endif
				exportFileName.remove( "." + suffix, cs );
				if ( efd.selectedFiles()[0].endsWith( suffix ) )
				{
					if( VersionedSaveDialog::fileExistsQuery( exportFileName + suffix,
							tr( "Save project" ) ) )
					{
						exportFileName += suffix;
					}
				}
			}
		}

		ExportProjectDialog epd(exportFileName,
			multiExport ? ExportProjectDialog::Mode::ExportTracks : ExportProjectDialog::Mode::ExportProject,
			getGUI()->mainWindow());
		statusBar()->showMessage(tr("Exporting..."));
		statusBar()->repaint();
		if (epd.exec() == QDialog::Accepted)
		{
			statusBar()->showMessage(tr("Export finished"), 4000);
		}
		else
		{
			statusBar()->clearMessage();
		}
	}
}

void MainWindow::handleSaveResult(QString const & filename, bool songSavedSuccessfully)
{
	if (songSavedSuccessfully)
	{
		statusBar()->showMessage(tr("Saved: %1").arg(filename), 4000);
		TextFloat::displayMessage( tr( "Project saved" ), tr( "The project %1 is now saved.").arg( filename ),
				embed::getIconPixmap( "project_save", 24, 24 ), 2000 );
		ConfigManager::inst()->addRecentlyOpenedProject(filename);
		resetWindowTitle();
	}
	else
	{
		statusBar()->showMessage(tr("Not saved: %1").arg(filename), 4000);
		TextFloat::displayMessage( tr( "Project not saved." ), tr( "The project %1 was not saved!" ).arg(filename),
				embed::getIconPixmap( "error" ), 4000 );
	}
}

bool MainWindow::guiSaveProject()
{
	Song * song = Engine::getSong();
	bool const songSaveResult = song->guiSaveProject();
	handleSaveResult(song->projectFileName(), songSaveResult);

	return songSaveResult;
}

bool MainWindow::guiSaveProjectAs( const QString & filename )
{
	Song * song = Engine::getSong();
	bool const songSaveResult = song->guiSaveProjectAs(filename);
	handleSaveResult(filename, songSaveResult);

	return songSaveResult;
}

void MainWindow::findMissingMedia()
{
	auto* song = Engine::getSong();
	const QStringList initial = song->missingMediaFiles();
	if (initial.isEmpty())
	{
		QMessageBox::information(this, tr("Missing files"),
			tr("This project has no missing media files."));
		return;
	}

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Missing media files"));
	dialog.resize(700, 380);
	auto* layout = new QVBoxLayout(&dialog);
	auto* info = new QLabel(tr(
		"These media files could not be found. Select an entry and locate it, "
		"or search a folder for matching filenames."), &dialog);
	info->setWordWrap(true);
	layout->addWidget(info);

	auto* list = new QListWidget(&dialog);
	layout->addWidget(list, 1);
	const auto refresh = [&] {
		list->clear();
		for (const QString& path : Engine::getSong()->missingMediaFiles())
		{
			list->addItem(path);
		}
	};
	refresh();

	auto* buttons = new QHBoxLayout();
	auto* locate = new QPushButton(tr("Locate..."), &dialog);
	auto* search = new QPushButton(tr("Search folder..."), &dialog);
	auto* close = new QPushButton(tr("Close"), &dialog);
	buttons->addWidget(locate);
	buttons->addWidget(search);
	buttons->addStretch();
	buttons->addWidget(close);
	layout->addLayout(buttons);

	connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
	connect(locate, &QPushButton::clicked, &dialog, [&] {
		auto* item = list->currentItem();
		if (item == nullptr) { return; }
		const QString oldPath = item->text();
		const QString newPath = FileDialog::getOpenFileName(&dialog,
			tr("Locate missing file"),
			QFileInfo(PathUtil::toAbsolute(oldPath)).absolutePath());
		if (newPath.isEmpty()) { return; }
		if (!Engine::getSong()->relocateMediaFile(oldPath, newPath))
		{
			QMessageBox::warning(&dialog, tr("Missing files"),
				tr("The selected file could not be loaded."));
			return;
		}
		refresh();
	});
	connect(search, &QPushButton::clicked, &dialog, [&] {
		const QString start = QFileInfo(
			Engine::getSong()->projectFileName()).absolutePath();
		const QString directory = FileDialog::getExistingDirectory(&dialog,
			tr("Search folder for missing files"), start);
		if (directory.isEmpty()) { return; }
		const int before = Engine::getSong()->missingMediaFiles().size();
		const int relocated =
			Engine::getSong()->relocateMissingMediaFromDirectory(directory);
		refresh();
		QMessageBox::information(&dialog, tr("Missing files"),
			tr("Relocated %1 of %2 missing files.").arg(relocated).arg(before));
	});
	dialog.exec();
}

void MainWindow::onExportProject()
{
	this->exportProject();
}

void MainWindow::onExportProjectTracks()
{
	this->exportProject(true);
}

void MainWindow::onImportProject()
{
	Song * song = Engine::getSong();

	if (song)
	{
		FileDialog ofd( nullptr, tr( "Import file" ),
				ConfigManager::inst()->userProjectsDir(),
				tr("MIDI sequences") +
				" (*.mid *.midi *.rmi);;" +
				tr("Hydrogen projects") +
				" (*.h2song);;" +
				tr("All file types") +
				" (*.*)");

		ofd.setFileMode( FileDialog::ExistingFiles );
		if( ofd.exec () == QDialog::Accepted && !ofd.selectedFiles().isEmpty() )
		{
			ImportFilter::import( ofd.selectedFiles()[0], song );
		}

		song->setLoadOnLaunch(false);
	}
}

void MainWindow::onSongModified()
{
	// Only update the window title if the code is executed from the GUI main thread.
	// The assumption seems to be that the Song can also be set as modified from other
	// threads. This is not a good design! Copied from the original implementation of
	// Song::setModified.
	if(QThread::currentThread() == this->thread())
	{
		this->resetWindowTitle();
	}
}

void MainWindow::onProjectFileNameChanged()
{
	this->resetWindowTitle();
}


MainWindow::MovableQMdiArea::MovableQMdiArea(QWidget* parent) :
	QMdiArea(parent),
	m_isBeingMoved(false),
	m_lastX(0),
	m_lastY(0)
{}

void MainWindow::MovableQMdiArea::resizeEvent(QResizeEvent* event)
{
	QMdiArea::resizeEvent(event);
	updateCornerShape();
}

void MainWindow::MovableQMdiArea::updateCornerShape()
{
	setRoundedCorners(*this, WindowCornerRadius, viewport()->geometry());
}




void MainWindow::MovableQMdiArea::mousePressEvent(QMouseEvent* event)
{
	const auto pos = position(event);
	m_lastX = pos.x();
	m_lastY = pos.y();
	m_isBeingMoved = true;
	setCursor(Qt::ClosedHandCursor);
}

void MainWindow::MovableQMdiArea::mouseMoveEvent(QMouseEvent* event)
{
	if (m_isBeingMoved == false) { return; }

	int minXBoundary = window()->width() - 100;
	int maxXBoundary = 100;
	int minYBoundary = window()->height() - 100;
	int maxYBoundary = 100;

	int minX = minXBoundary;
	int maxX = maxXBoundary;
	int minY = minYBoundary;
	int maxY = maxYBoundary;

	auto subWindows = subWindowList();
	for (auto* curWindow : subWindows)
	{
		if (curWindow->isVisible())
		{
			minX = std::min(minX, curWindow->x());
			maxX = std::max(maxX, curWindow->x() + curWindow->width());
			minY = std::min(minY, curWindow->y());
			maxY = std::max(maxY, curWindow->y() + curWindow->height());
		}
	}

	const auto pos = position(event);
	int scrollX = m_lastX - pos.x();
	int scrollY = m_lastY - pos.y();

	scrollX = scrollX < 0 && minX >= minXBoundary ? 0 : scrollX;
	scrollX = scrollX > 0 && maxX <= maxXBoundary ? 0 : scrollX;
	scrollY = scrollY < 0 && minY >= minYBoundary ? 0 : scrollY;
	scrollY = scrollY > 0 && maxY <= maxYBoundary ? 0 : scrollY;

	for (auto* curWindow : subWindows)
	{
		// if widgets are maximized, then they shouldn't be moved
		// moving a maximized window's normalGeometry is not implemented because of difficulties
		const auto* subWindow = qobject_cast<const SubWindow*>(curWindow);
		if (!curWindow->isMaximized() && !(subWindow && subWindow->isWorkspaceMaximized()))
		{
			curWindow->move(curWindow->x() - scrollX, curWindow->y() - scrollY);
		}
	}

	m_lastX = pos.x();
	m_lastY = pos.y();
}

void MainWindow::MovableQMdiArea::mouseReleaseEvent(QMouseEvent* event)
{
	setCursor(Qt::ArrowCursor);
	m_isBeingMoved = false;
}

} // namespace lmms::gui
