/*
 * MainWindow.h - declaration of class MainWindow, the main window of LMMS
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

#ifndef LMMS_GUI_MAIN_WINDOW_H
#define LMMS_GUI_MAIN_WINDOW_H

#include <QBasicTimer>
#include <QElapsedTimer>
#include <QTimer>
#include <QList>
#include <QKeySequence>
#include <QMap>
#include <QMainWindow>
#include <QMdiArea>

#include "ConfigManager.h"

class QAction;
class QDomElement;
class QHBoxLayout;
class QLabel;
class QPushButton;

namespace lmms
{

namespace gui
{

class PluginView;
class SubWindow;
class ToolButton;


class MainWindow : public QMainWindow
{
	Q_OBJECT
public:
	QMdiArea* workspace()
	{
		return static_cast<QMdiArea*>(m_workspace);
	}

	QWidget* toolBar()
	{
		return m_toolBar;
	}

	void addWidgetToToolBar(QWidget* widget);
	void addSpacingToToolBar( int _size );

	// wrap the widget with a window decoration and add it to the workspace
	LMMS_EXPORT SubWindow* addWindowedWidget(QWidget *w, Qt::WindowFlags windowFlags = QFlag(0));


	void refocus();

	///
	/// \brief	Asks whether changes made to the project are to be saved.
	///
	/// Opens a dialog giving the user the choice to (a) confirm his choice
	/// (such as opening a new file), (b) save the current project before
	/// proceeding or (c) cancel the process.
	///
	/// Every function that replaces the current file (e.g. creates new file,
	/// opens another file...) must call this before and may only proceed if
	/// this function returns true.
	///
	/// \param	stopPlayback whether playback should be stopped upon prompting.  If set to false, the caller should ensure that Engine::getSong()->stop() is called before unloading/loading a song.
	///
	/// \return	true if the user allows the software to proceed, false if they
	///         cancel the action.
	///
	bool mayChangeProject(bool stopPlayback);

	// Auto save timer intervals. The slider in SetupDialog.cpp wants
	// minutes and the rest milliseconds.
	static const int DEFAULT_SAVE_INTERVAL_MINUTES = 2;
	static const int DEFAULT_AUTO_SAVE_INTERVAL = DEFAULT_SAVE_INTERVAL_MINUTES * 60 * 1000;

	static const int m_autoSaveShortTime = 10 * 1000; // 10s short loop

	void autoSaveTimerReset( int msec = ConfigManager::inst()->
					value( "ui", "saveinterval" ).toInt()
						* 60 * 1000 )
	{
		if( msec < m_autoSaveShortTime ) // No 'saveinterval' in .lmmsrc.xml
		{
			msec = DEFAULT_AUTO_SAVE_INTERVAL;
		}
		m_autoSaveTimer.start( msec );
	}

	int getAutoSaveTimerInterval()
	{
		return m_autoSaveTimer.interval();
	}

	enum class SessionState
	{
		Normal,
		Recover
	};

	void setSession( SessionState session )
	{
		m_session = session;
	}

	SessionState getSession()
	{
		return m_session;
	}

	void sessionCleanup();

	void clearKeyModifiers();

	bool isShiftPressed() const { return m_keyMods.m_shift; }

	static void saveWidgetState( QWidget * _w, QDomElement & _de );
	static void restoreWidgetState( QWidget * _w, const QDomElement & _de );
	void setAllSubWindowsDetached(bool detached);
	bool isTimelineEditorButton(const QWidget* widget) const;

	bool eventFilter(QObject* watched, QEvent* event) override;

signals:
	void detachAllSubWindows(bool detached);

public slots:
	void resetWindowTitle();

	//! Shows a hint (e.g. the gestures of a control) in the status bar.
	void showStatusHint(const QString& text);
	//! Removes the hint again, but only if it is still the current one.
	void clearStatusHint(const QString& text);

	void emptySlot();
	void createNewProject();
	void openProject();
	//! Loads \a filename and reports progress in the status bar.
	void loadProjectFile(const QString& filename);
	void findMissingMedia();
	bool saveProject();
	bool saveProjectAs();
	bool saveProjectAsNewVersion();
	void saveProjectAsDefaultTemplate();
	void showSettingsDialog();
	void aboutLMMS();
	void help();
	void toggleAutomationEditorWin();
	void togglePatternEditorWin(bool forceShow = false);
	void toggleSongEditorWin();
	void toggleProjectNotesWin();
	void toggleMicrotunerWin();
	void toggleMixerWin();
	void togglePianoRollWin();
	void toggleControllerRack();
	void toggleFullscreen();

	void updatePlayPauseIcons();

	void updateUndoRedoButtons();
	void undo();
	void redo();

	void autoSave();

private slots:
	void onExportProjectMidi();

protected:
	void closeEvent( QCloseEvent * _ce ) override;
	void keyPressEvent( QKeyEvent * _ke ) override;
	void keyReleaseEvent( QKeyEvent * _ke ) override;
	void timerEvent( QTimerEvent * _ev ) override;


private:
	MainWindow();
	MainWindow( const MainWindow & );
	~MainWindow() override;

	void finalize();

	void toggleWindow( QWidget *window, bool forceShow = false );

	//! Update the three-state window toggle icons (closed / open behind /
	//! open in front) after the front editor or a window's visibility changes.
	void updateWindowToggleStates();
	//! The editor that is in front within LMMS. Detached editors count while
	//! their top-level window is active; otherwise the workspace's active
	//! sub-window does. Dialogs and other applications leave it unchanged.
	QWidget* frontEditorWindow() const;
	//! True when @p widget is one of the editor windows owned by a toolbar toggle.
	bool isWindowToggleWindow(const QWidget* widget) const;

	//! Replace the window manager title bar with an LMMS-drawn one when the
	//! ui/ownwindowframe setting is enabled (default).
	void applyOwnWindowFrame();
	void updateWindowFrameLayout();
	void updateWindowFrameMask();
	void updateWindowTitleLabel();
	void updateWindowMaximizeButton();
	void toggleWindowMaximized();
	//! Paint the title bar / status bar chrome with transparent corners when
	//! the platform supports composited window transparency.
	void paintTransparentFrame(QWidget* widget);

	//! Dims the blocked main window while an application-modal dialog is open.
	void showModalShield();
	void hideModalShield();

	void exportProject(bool multiExport = false);
	void handleSaveResult(QString const & filename, bool songSavedSuccessfully);
	bool guiSaveProject();
	bool guiSaveProjectAs( const QString & filename );

	class MovableQMdiArea : public QMdiArea
	{
	public:
		MovableQMdiArea(QWidget* parent = nullptr);
		~MovableQMdiArea() {}
		//! Keep the workspace corners rounded (it is an interior surface) and
		//! fill the cut-away corners with the panel behind it.
		void updateCornerShape();
	protected:
		void mousePressEvent(QMouseEvent* event) override;
		void mouseMoveEvent(QMouseEvent* event) override;
		void mouseReleaseEvent(QMouseEvent* event) override;
		void resizeEvent(QResizeEvent* event) override;
	private:
		bool m_isBeingMoved;
		int m_lastX;
		int m_lastY;
	};

	MovableQMdiArea * m_workspace;

	QWidget * m_modalShield = nullptr;

	// LMMS-drawn main window title bar (ui/ownwindowframe).
	bool m_ownWindowFrame = false;
	// Composited desktops can blend the painted frame into the desktop.
	bool m_translucentFrame = false;
	QWidget* m_windowHeader = nullptr;
	QWidget* m_windowTitleBar = nullptr;
	QLabel* m_windowTitleLabel = nullptr;
	QLabel* m_windowIconLabel = nullptr;
	QPushButton* m_windowMinimizeButton = nullptr;
	QPushButton* m_windowMaximizeButton = nullptr;
	QPushButton* m_windowCloseButton = nullptr;
	QList<QWidget*> m_windowResizeHandles;

	QWidget * m_toolBar;
	QHBoxLayout* m_toolBarLayout;

	struct keyModifiers
	{
		keyModifiers() :
			m_ctrl( false ),
			m_shift( false ),
			m_alt( false )
		{
		}
		bool m_ctrl;
		bool m_shift;
		bool m_alt;
	} m_keyMods;

	QMenu * m_toolsMenu;
	QAction * m_undoAction;
	QAction * m_redoAction;
	QList<PluginView *> m_tools;

	QBasicTimer m_updateTimer;
	QTimer m_autoSaveTimer;
	int m_autoSaveInterval;

	friend class GuiApplication;

	QMenu * m_viewMenu;
	QMap<QString, QKeySequence> m_windowShortcuts;

	ToolButton * m_metronomeToggle;
	ToolButton* m_songEditorButton;
	ToolButton* m_patternEditorButton;

	//! Each editor window paired with the toolbar button that toggles it.
	struct WindowToggle
	{
		QWidget* window;
		ToolButton* button;
	};
	QList<WindowToggle> m_windowToggles;
	//! The editor last brought to the front, attached or detached.
	QWidget* m_activeEditorWindow = nullptr;
	//! Set when LMMS was just re-activated; a toolbar click that returns from
	//! another application brings the editor forward instead of closing it.
	QElapsedTimer m_appReactivation;
	Qt::ApplicationState m_applicationState = Qt::ApplicationInactive;

	//! The hint currently shown in the status bar, used to avoid clearing a
	//! hint that another control has set in the meantime.
	QString m_statusHint;

	SessionState m_session;
	
	bool maximized;

private slots:
	void browseHelp();
	void showTool( QAction * _idx );
	void updateViewMenu();
	void updateConfig( QAction * _who );
	void onToggleMetronome();
	void onExportProject();
	void onExportProjectTracks();
	void onImportProject();
	void onSongModified();
	void onProjectFileNameChanged();

signals:
	void periodicUpdate();
	void initProgress(const QString &msg);

} ;

} // namespace gui

} // namespace lmms

#endif // LMMS_GUI_MAIN_WINDOW_H
