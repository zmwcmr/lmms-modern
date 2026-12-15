/*
 * RemoteVstPlugin.cpp - LMMS VST Support Layer (RemotePlugin client)
 *
 * Copyright (c) 2005-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
 *
 * This file is part of LMMS - https://lmms.io
 *
 * Code partly taken from (X)FST:
 * 		Copyright (c) 2004 Paul Davis
 * 		Copyright (c) 2004 Torben Hohn
 *	 	Copyright (c) 2002 Kjetil S. Matheussen
 *
 * X11 code partly taken from https://github.com/ekenberg/vstminihost:
 *      Copyright (c) 2012 Johan Ekenberg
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

#include "lmmsconfig.h"

#include "RemotePluginClient.h"

#ifdef LMMS_HAVE_FCNTL_H
#include <fcntl.h>
#endif

#ifdef LMMS_BUILD_LINUX

#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif

#ifdef LMMS_HAVE_SCHED_H
#include <sched.h>
#endif

#ifndef NATIVE_LINUX_VST
#include <wine/exception.h>
#endif

#endif // LMMS_BUILD_LINUX

#ifndef NATIVE_LINUX_VST
#define USE_WS_PREFIX
#include <windows.h>
#else
#include <dlfcn.h>
#include <pthread.h>
#include <X11/X.h>
#include <X11/Xlib.h>
#include <X11/Xos.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <sstream>
#include <time.h>

// https://stackoverflow.com/questions/22476110/c-compiling-error-including-x11-x-h-x11-xlib-h
#undef Bool
#undef CursorShape
#undef Expose
#undef KeyPress
#undef KeyRelease
#undef FocusIn
#undef FocusOut
#undef FontChange
#undef None
#undef Status
#undef Unsorted
#endif

#include <mutex>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <queue>
#include <string>
#include <vector>
#include <cassert>

#include <aeffectx.h>

#if kVstVersion < 2400

#define OLD_VST_SDK

struct ERect
{
	std::int16_t top;
	std::int16_t left;
	std::int16_t bottom;
	std::int16_t right;
};

#endif


#include "LmmsTypes.h"
#include "Midi.h"
#include "communication.h"
#include "IoHelper.h"

#include "VstSyncData.h"

using namespace std;

static lmms::VstHostLanguage hlang = lmms::VstHostLanguage::English;

static bool EMBED = false;
static bool EMBED_X11 = false;
static bool EMBED_WIN32 = false;
static bool HEADLESS = false;

namespace lmms
{
class RemoteVstPlugin;
}

lmms::RemoteVstPlugin * __plugin = nullptr;

#ifndef NATIVE_LINUX_VST
HWND __MessageHwnd = nullptr;
DWORD __processingThreadId = 0;
#else
pthread_t __processingThreadId = 0;
#endif

namespace lmms
{


#ifdef _WIN32
//Returns the last Win32 error, in string format. Returns an empty string if there is no error.
std::string GetErrorAsString(DWORD errorMessageID)
{
	//Get the error message, if any.
	if(errorMessageID == 0)
		return std::string(); //No error message has been recorded

	LPSTR messageBuffer = nullptr;
	size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
								 nullptr, errorMessageID, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, nullptr);

	std::string message(messageBuffer, size);

	//Free the buffer.
	LocalFree(messageBuffer);

	return message;
}
#endif

class RemoteVstPlugin : public RemotePluginClient
{
public:
#ifdef SYNC_WITH_SHM_FIFO
	RemoteVstPlugin( const std::string& _shm_in, const std::string& _shm_out, bool skipInit = false );
#else
	RemoteVstPlugin( const char * socketPath, bool skipInit = false );
#endif
	virtual ~RemoteVstPlugin();

	virtual bool processMessage( const message & _m );

	void init( const std::string & _plugin_file, float ui_scale );
	void initEditor();
	void showEditor();
	void hideEditor();
	void destroyEditor();

	virtual void process( const SampleFrame* _in, SampleFrame* _out );


	virtual void processMidiEvent( const MidiEvent& event, const f_cnt_t offset );

	// set given sample-rate for plugin
	virtual void updateSampleRate()
	{
		SuspendPlugin suspend( this );
		pluginDispatch( effSetSampleRate, 0, 0,
						nullptr, (float) sampleRate() );
	}

	// set given buffer-size for plugin
	virtual void updateBufferSize()
	{
		SuspendPlugin suspend( this );
		pluginDispatch( effSetBlockSize, 0, bufferSize() );
	}

	void setResumed( bool resumed )
	{
		m_resumed = resumed;
		pluginDispatch( effMainsChanged, 0, resumed ? 1 : 0 );
	}

	inline bool isResumed() const
	{
		return m_resumed;
	}

	inline bool isInitialized() const
	{
		return m_initialized;
	}


	// set given tempo
	void setBPM( const bpm_t _bpm )
	{
		m_bpm = _bpm;
	}

	// determine VST-version the plugin uses
	inline int pluginVersion()
	{
		return pluginDispatch( effGetVendorVersion );
	}

	// determine name of plugin
	const char * pluginName();

	// determine vendor of plugin
	const char * pluginVendorString();

	// determine product-string of plugin
	const char * pluginProductString();

	// determine name of current program
	const char * programName();

	void loadAllParameterDisplays();

	void loadAllParameterLabels();

	void loadAllParameterNames();

	//! Updates a parameter display that has already been loaded
	void updateParameterDisplay(int index);

	//! Updates a parameter label that has already been loaded
	void updateParameterLabel(int index);

	// send name of current program back to host
	void sendCurrentProgramName();

	// do a complete parameter-dump and post it
	void getParameterDump();

	// read parameter-dump and set it for plugin
	void setParameterDump( const message & _m );

	// save settings chunk of plugin into file
	void saveChunkToFile( const std::string & _file );

	// restore settings chunk of plugin from file
	void loadChunkFromFile(const std::string& _file, std::size_t _len);

	// restore settings chunk of plugin from file
	VstPresetFileStatus loadPresetFile( const std::string & _file );

	// sets given program index
	void setProgram( int index );

	// rotate current program by given offset
	void rotateProgram( int offset );

	// Load names of presets/programs
	void getProgramNames();

	// Save presets/programs
	VstPresetFileStatus savePreset( const std::string & _file );

	// number of inputs
	virtual int inputCount() const
	{
		if( m_plugin )
		{
			return m_plugin->numInputs;
		}
		return 0;
	}

	// number of outputs
	virtual int outputCount() const
	{
		if( m_plugin )
		{
			return m_plugin->numOutputs;
		}
		return 0;
	}

	// has to be called as soon as input- or output-count changes
	int updateInOutCount();

	inline void lockShm()
	{
		m_shmLock.lock();
	}

	inline bool tryLockShm()
	{
		return m_shmLock.try_lock();
	}

	inline void unlockShm()
	{
		m_shmLock.unlock();
	}

	inline bool isShmValid()
	{
		return m_shmValid;
	}

	inline void setShmIsValid( bool valid )
	{
		m_shmValid = valid;
	}

	inline bool isProcessing() const
	{
		return m_processing;
	}

	inline void setProcessing( bool processing )
	{
		m_processing = processing;
	}

	inline void queueMessage( const message & m ) {
#ifdef NATIVE_LINUX_VST
		pthread_mutex_lock(&message_mutex);
#endif
		m_messageList.push( m );
#ifdef NATIVE_LINUX_VST
		pthread_mutex_unlock(&message_mutex);
#endif
	}

	inline bool shouldGiveIdle() const
	{
		return m_shouldGiveIdle;
	}

	inline void setShouldGiveIdle( bool shouldGiveIdle )
	{
		m_shouldGiveIdle = shouldGiveIdle;
	}

	void idle();
	void processUIThreadMessages();
	void flushMidiOutEvents();
#ifdef NATIVE_LINUX_VST
	void sendX11Idle();
#endif

#ifndef NATIVE_LINUX_VST
	static DWORD WINAPI processingThread( LPVOID _param );
#else
	static void * processingThread( void * _param );
#endif
	
	static bool setupMessageWindow();
	
#ifndef NATIVE_LINUX_VST
	static DWORD WINAPI guiEventLoop();
#else
	void guiEventLoop();
#endif
	
#ifndef NATIVE_LINUX_VST
	static LRESULT CALLBACK wndProc( HWND hwnd, UINT uMsg,
					WPARAM wParam, LPARAM lParam );
#endif

private:
	enum class GuiThreadMessage
	{
		None,
		ProcessPluginMessage,
		GiveIdle,
		ClosePlugin
	} ;

	struct SuspendPlugin {
		SuspendPlugin( RemoteVstPlugin * plugin ) :
			m_plugin( plugin ),
			m_resumed( plugin->isResumed() )
		{
			if( m_resumed ) { m_plugin->setResumed( false ); }
		}

		~SuspendPlugin()
		{
			if( m_resumed ) { m_plugin->setResumed( true ); }
		}

	private:
		RemoteVstPlugin * m_plugin;
		bool m_resumed;
	};

	// callback used by plugin for being able to communicate with it's host
	static intptr_t VST_CALL_CONV hostCallback( AEffect * _effect, int32_t _opcode,
					int32_t _index, intptr_t _value,
					void * _ptr, float _opt );


	bool load( const std::string & _plugin_file );

	int pluginDispatch( int cmd, int param1 = 0, int param2 = 0,
					void * p = nullptr, float f = 0 )
	{
		if( m_plugin )
		{
			return m_plugin->dispatcher( m_plugin, cmd, param1, param2, p, f );
		}
		return 0;
	}


	std::string m_shortName;
	std::string m_pluginDir;

#ifndef NATIVE_LINUX_VST
	HINSTANCE m_libInst;
#else
	void* m_libInst = nullptr;
#endif

	AEffect * m_plugin;
#ifndef NATIVE_LINUX_VST
	HWND m_window = nullptr;
#else
	Window m_window = 0;
	Display* m_display = nullptr;
	Atom m_wmDeleteMessage;
	bool m_x11WindowVisible = false;
#endif
	intptr_t m_windowID;
	float m_uiScale = 1.0f;
	int m_windowWidth;
	int m_windowHeight;

	bool m_initialized;
	bool m_resumed;

	bool m_processing;

#ifdef NATIVE_LINUX_VST
	pthread_mutex_t message_mutex = PTHREAD_MUTEX_INITIALIZER;
	bool m_shouldQuit = false;
#endif
	std::queue<message> m_messageList;
	bool m_shouldGiveIdle;


	float * * m_inputs;
	float * * m_outputs;

	std::mutex m_shmLock;
	bool m_shmValid;

	using VstMidiEventList = std::vector<VstMidiEvent>;
	VstMidiEventList m_midiEvents;
	VstMidiEventList m_midiOutEvents;

	//! System exclusive events; the payload must outlive the VST event struct
	struct QueuedSysexEvent
	{
		VstMidiSysexEvent event = {};
		std::vector<char> payload;
	};
	std::vector<QueuedSysexEvent> m_sysexEvents;

	bpm_t m_bpm;
	double m_currentSamplePos;
	int m_currentProgram;
	//! Set by audioMasterUpdateDisplay; refreshed on the next idle update.
	std::atomic<bool> m_programListDirty{false};
	//! Last latency value reported to the host, in samples
	int m_lastReportedLatency = -1;

	struct ParameterEvent
	{
		int frame;
		int index;
		float value;
	};
	//! Sample-offset parameter changes waiting for the next block
	std::vector<ParameterEvent> m_parameterEvents;

	//! Host to plugin synchronisation data structure
	struct Sync
	{
		double lastppqPos = 0;
		double timestamp = -1;
		std::int32_t lastFlags = 0;
	};

	Sync m_sync;
	int m_jumpGeneration = 0;
	std::atomic<bool> m_playbackJumped{false};
	bool m_skipInit;
	//! Directory with the plugin's UI data files (e.g. Zyn Fusion assets)
	std::string m_uiDataDir;
};




#ifdef SYNC_WITH_SHM_FIFO
RemoteVstPlugin::RemoteVstPlugin( const std::string& _shm_in, const std::string& _shm_out, bool skipInit ) :
	RemotePluginClient( _shm_in, _shm_out ),
#else
RemoteVstPlugin::RemoteVstPlugin( const char * socketPath, bool skipInit ) :
	RemotePluginClient( socketPath ),
#endif
	m_libInst( nullptr ),
	m_plugin( nullptr ),
	m_windowID( 0 ),
	m_windowWidth( 0 ),
	m_windowHeight( 0 ),
	m_initialized( false ),
	m_resumed( false ),
	m_processing( false ),
	m_messageList(),
	m_shouldGiveIdle( false ),
	m_inputs( nullptr ),
	m_outputs( nullptr ),
	m_shmValid( false ),
	m_midiEvents(),
	m_bpm( 0 ),
	m_currentSamplePos( 0 ),
	m_currentProgram(-1),
	m_skipInit(skipInit)
{
	__plugin = this;

	// process until we have loaded the plugin
	while( 1 )
	{
		message m = receiveMessage();
		processMessage( m );
		if( m.id == IdVstLoadPlugin || m.id == IdQuit )
		{
			break;
		}
	}
}




RemoteVstPlugin::~RemoteVstPlugin()
{
	destroyEditor();
	setResumed( false );
	pluginDispatch( effClose );

	if( m_libInst != nullptr )
	{
#ifndef NATIVE_LINUX_VST
		FreeLibrary( m_libInst );
#else
		dlclose(m_libInst);
#endif
		m_libInst = nullptr;
	}

	delete[] m_inputs;
	delete[] m_outputs;
}




bool RemoteVstPlugin::processMessage( const message & _m )
{
	if (_m.id == IdStartProcessing)
	{
		const int generation = _m.getInt();
		m_playbackJumped.store(generation != m_jumpGeneration, std::memory_order_relaxed);
		m_jumpGeneration = generation;
		const bool keepRunning = RemotePluginClient::processMessage(_m);
		m_playbackJumped.store(false, std::memory_order_relaxed);
		return keepRunning;
	}

	if (! EMBED)
	{
		switch( _m.id )
		{
		case IdShowUI:
			showEditor();
			return true;

		case IdHideUI:
			hideEditor();
			return true;

		case IdToggleUI:
#ifndef NATIVE_LINUX_VST
			if( m_window && IsWindowVisible( m_window ) )
#else
			if (m_window && m_x11WindowVisible)
#endif
			{
				hideEditor();
			}
			else
			{
				showEditor();
			}

			return true;

		case IdIsUIVisible:
#ifndef NATIVE_LINUX_VST
			bool visible = m_window && IsWindowVisible( m_window );
#else
			bool visible = m_window && m_x11WindowVisible;
#endif
			sendMessage( message( IdIsUIVisible )
						 .addInt( visible ? 1 : 0 ) );
			return true;
		}
	}
	else if (EMBED && _m.id == IdShowUI)
	{
#ifndef NATIVE_LINUX_VST
		ShowWindow( m_window, SW_SHOWNORMAL );
		UpdateWindow( m_window );
#endif
		return true;
	}

	switch( _m.id )
	{
		case IdVstLoadPlugin:
			init( _m.getString(), _m.getFloat( 1 ) );
			break;

		case IdVstSetTempo:
			setBPM( _m.getInt() );
			break;

		case IdVstSetLanguage:
			hlang = static_cast<VstHostLanguage>( _m.getInt() );
			break;

		case IdVstGetParameterDump:
			getParameterDump();
			break;

		case IdVstSetParameterDump:
			setParameterDump( _m );
			break;

		case IdSaveSettingsToFile:
			saveChunkToFile( _m.getString() );
			sendMessage( IdSaveSettingsToFile );
			break;

		case IdLoadSettingsFromFile:
			loadChunkFromFile( _m.getString( 0 ), _m.getInt( 1 ) );
			sendMessage( IdLoadSettingsFromFile );
			break;

		case IdLoadPresetFile:
		{
			const auto status = loadPresetFile( _m.getString( 0 ) );
			sendMessage( message( IdLoadPresetFile ).
				addInt( static_cast<int>( status ) ) );
		}
			break;

		case IdVstSetProgram:
			setProgram( _m.getInt( 0 ) );
			sendMessage( IdVstSetProgram );
			break;

		case IdVstCurrentProgram:
			sendMessage( message( IdVstCurrentProgram ).addInt( m_currentProgram ) );
			break;

		case IdVstRotateProgram:
			rotateProgram( _m.getInt( 0 ) );
			sendMessage( IdVstRotateProgram );
			break;

		case IdVstProgramNames:
			getProgramNames();
			break;

		case IdSavePresetFile:
		{
			const auto status = savePreset( _m.getString( 0 ) );
			sendMessage( message( IdSavePresetFile ).
				addInt( static_cast<int>( status ) ) );
		}
			break;

		case IdVstSetParameter:
			m_plugin->setParameter( m_plugin, _m.getInt( 0 ), _m.getFloat( 1 ) );
			//sendMessage( IdVstSetParameter );
			break;

		case IdVstParameterEvents:
		{
			const int index = _m.getInt( 0 );
			const int count = std::max( 0, _m.getInt( 1 ) );
			for( int i = 0; i < count; ++i )
			{
				m_parameterEvents.push_back( {
					_m.getInt( 2 + 2 * i ),
					index,
					_m.getFloat( 3 + 2 * i )
				} );
			}
			break;
		}

		case IdVstLoadAllParameterDisplays:
			loadAllParameterDisplays();
			break;

		case IdVstLoadAllParameterLabels:
			loadAllParameterLabels();
			break;

		case IdVstLoadAllParameterNames:
			loadAllParameterNames();
			break;

		case IdVstUpdateParameterDisplay:
			updateParameterDisplay(_m.getInt());
			break;

		case IdVstUpdateParameterLabel:
			updateParameterLabel(_m.getInt());
			break;

		case IdVstIdleUpdate:
		{
			int newCurrentProgram = pluginDispatch( effGetProgram );
			if( newCurrentProgram != m_currentProgram )
			{
				m_currentProgram = newCurrentProgram;
				sendMessage( message( IdVstProgramChanged ).
					addInt( m_currentProgram ) );
				sendCurrentProgramName();
			}
			if (m_programListDirty.exchange(false, std::memory_order_acq_rel))
			{
				getProgramNames();
			}

			break;
		}

		case IdIdle:
		{
#ifdef NATIVE_LINUX_VST
			idle();
#endif
			break;
		}
		
#ifdef NATIVE_LINUX_VST
		case IdQuit:
		{
			m_shouldQuit = true;
			break;
		}
#endif
		default:
			return RemotePluginClient::processMessage( _m );
	}
	return true;
}




void RemoteVstPlugin::init( const std::string & _plugin_file, float ui_scale )
{
	m_uiScale = ui_scale > 0.0f ? ui_scale : 1.0f;
	// Make the directory available before loading: some plugins query it from
	// their VSTPluginMain() or effOpen handler.
	const std::filesystem::path pluginPath( _plugin_file );
	m_pluginDir = pluginPath.parent_path().string();
	if( m_pluginDir.empty() )
	{
		m_pluginDir = ".";
	}

	if( load( _plugin_file ) == false )
	{
		sendMessage( IdVstFailedLoadingPlugin );
		return;
	}

	updateInOutCount();
	updateBufferSize();
	updateSampleRate();

	/* set program to zero */
	/* i comment this out because it breaks dfx Geometer
	 * looks like we cant set programs for it
	 *
	pluginDispatch( effSetProgram, 0, 0 ); */
	// request rate and blocksize

	setResumed( true );
	m_currentProgram = pluginDispatch( effGetProgram );
	sendCurrentProgramName();

	if( !m_skipInit )
	{
		debugMessage( "creating editor\n" );
		initEditor();
		debugMessage( "editor successfully created\n" );
	}


	// now post some information about our plugin
	sendMessage( message( IdVstPluginWindowID ).addInt( m_windowID ) );

	sendMessage( message( IdVstPluginEditorGeometry ).
						addInt( m_windowWidth ).
						addInt( m_windowHeight ) );
	sendMessage( message( IdVstPluginName ).addString( pluginName() ) );
	debugMessage( std::string("plugin name: ") + pluginName() + "\n" );
	sendMessage( message( IdVstPluginVersion ).addInt( pluginVersion() ) );
	sendMessage( message( IdVstPluginVendorString ).
					addString( pluginVendorString() ) );
	sendMessage( message( IdVstPluginProductString ).
					addString( pluginProductString() ) );
	sendMessage( message( IdVstParameterCount ).
					addInt( m_plugin->numParams ) );

	if( m_plugin->flags & effFlagsIsSynth )
	{
		sendMessage( message( IdVstIsSynth ) );
	}

	sendMessage(message(IdInitDone).addInt(m_plugin->numParams));

	debugMessage( "initialization done\n" );
	m_initialized = true;
}




static void close_check( FILE* fp )
{
	if (!fp) {return;}
	if( fclose( fp ) )
	{
		perror( "fclose" );
	}
}




void RemoteVstPlugin::initEditor()
{
	if( HEADLESS || m_window || !( m_plugin->flags & effFlagsHasEditor ) )
	{
		return;
	}

	// PreSonus VST2 UI scale extension, used by Studio One and compatible
	// plugins. VST2 has no standard content-scale API.
	pluginDispatch(effVendorSpecific,
		CCONST('P','r','e','S'), CCONST('A','e','C','s'),
		nullptr, m_uiScale);

#ifndef NATIVE_LINUX_VST
	HMODULE hInst = GetModuleHandle( nullptr );
	if( hInst == nullptr )
	{
		debugMessage( "initEditor(): can't get module handle\n" );
		return;
	}


	DWORD dwStyle;
	if (EMBED) {
		dwStyle = WS_POPUP | WS_SYSMENU | WS_BORDER;
	} else {
		dwStyle = WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX;
	}

	m_window = CreateWindowEx( WS_EX_APPWINDOW, "LVSL", pluginName(),
		dwStyle,
		0, 0, 10, 10, nullptr, nullptr, hInst, nullptr );
	if( m_window == nullptr )
	{
		debugMessage( "initEditor(): cannot create editor window\n" );
		return;
	}


	pluginDispatch( effEditOpen, 0, 0, m_window );

	ERect* er = nullptr;
	pluginDispatch(effEditGetRect, 0, 0, &er);

	if (er)
	{
		assert(er->right > er->left);
		m_windowWidth = er->right - er->left;
		assert(er->bottom > er->top);
		m_windowHeight = er->bottom - er->top;

		RECT windowSize = { 0, 0, m_windowWidth, m_windowHeight };
		AdjustWindowRect(&windowSize, dwStyle, false);
		SetWindowPos(m_window, 0, 0, 0,
			windowSize.right - windowSize.left,
			windowSize.bottom - windowSize.top,
			SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER
		);
	}

	pluginDispatch( effEditTop );

#ifdef LMMS_BUILD_LINUX
	m_windowID = (intptr_t) GetProp( m_window, "__wine_x11_whole_window" );
#else
	// 64-bit versions of Windows use 32-bit handles for interoperability
	m_windowID = (intptr_t) m_window;
#endif

#else
	Atom prop_atom, val_atom;

	if (m_display == nullptr)
	{
		m_display = XOpenDisplay(nullptr);
	}
	m_window = XCreateSimpleWindow(m_display, DefaultRootWindow(m_display), 0, 0, 400, 400, 0, 0, 0);

	m_wmDeleteMessage = XInternAtom(m_display, "WM_DELETE_WINDOW", false);
	XSetWMProtocols(m_display, m_window, &m_wmDeleteMessage, 1);

	// make tool window
	prop_atom = XInternAtom(m_display, "_NET_WM_WINDOW_TYPE", False);
	val_atom = XInternAtom(m_display, "_NET_WM_WINDOW_TYPE_DIALOG", False);
	XChangeProperty(m_display, m_window, prop_atom, XA_ATOM, 32, PropModeReplace, (unsigned char *)&val_atom, 1);

	// change name
	XStoreName(m_display, m_window, pluginName());

	ERect* er = nullptr;
	pluginDispatch(effEditGetRect, 0, 0, &er);

	if (er)
	{
		assert(er->right > er->left);
		m_windowWidth = er->right - er->left;
		assert(er->bottom > er->top);
		m_windowHeight = er->bottom - er->top;
		XResizeWindow(m_display, m_window,
			static_cast<unsigned int>(m_windowWidth), static_cast<unsigned int>(m_windowHeight));
	}

	// Detached editors start hidden. The host maps them on the first Show UI
	// request, so importing a track can open the window without a flash and
	// project loading keeps it hidden. Embedded (legacy) editors still need
	// their window mapped for XEmbed/Win32 reparenting.
	if (EMBED)
	{
		XMapWindow(m_display, m_window);
		m_x11WindowVisible = true;
	}
	else
	{
		XFlush(m_display);
		m_x11WindowVisible = false;
	}

	// Plugins such as Zyn Fusion resolve UI assets relative to the current
	// working directory. The remote process only hosts this one editor.
	if (!m_uiDataDir.empty() && chdir(m_uiDataDir.c_str()) != 0)
	{
		debugMessage("Could not change to plugin data directory: "
			+ m_uiDataDir + "\n");
	}

	pluginDispatch(effEditOpen, 0, (intptr_t) m_display, (void*) m_window);

	// Some plugins only report their real editor size after the editor has
	// been opened. Re-read the rectangle so the window is not stuck at the
	// pre-open default.
	ERect* openedRect = nullptr;
	pluginDispatch(effEditGetRect, 0, 0, &openedRect);
	if (openedRect)
	{
		const int width = openedRect->right - openedRect->left;
		const int height = openedRect->bottom - openedRect->top;
		if (width > 0 && height > 0
			&& (width != m_windowWidth || height != m_windowHeight))
		{
			m_windowWidth = width;
			m_windowHeight = height;
			XResizeWindow(m_display, m_window,
				static_cast<unsigned int>(width),
				static_cast<unsigned int>(height));
			XFlush(m_display);
		}
	}

	XSelectInput(m_display, m_window, SubstructureNotifyMask | ButtonPressMask | ButtonReleaseMask
			| ButtonMotionMask | ExposureMask | KeyPressMask);
	
	pluginDispatch(effEditTop);
#endif // NATIVE_LINUX_VST
}




void RemoteVstPlugin::showEditor() {
	if( !EMBED && !HEADLESS && m_window )
	{
#ifndef NATIVE_LINUX_VST
		ShowWindow( m_window, SW_SHOWNORMAL );
#else
		if (!m_x11WindowVisible)
		{
			XMapWindow(m_display, m_window);
			m_x11WindowVisible = true;
		}
		// A second Show GUI request must bring an already mapped window to
		// the front instead of doing nothing.
		XRaiseWindow(m_display, m_window);
		XFlush(m_display);
#endif
	}
}




void RemoteVstPlugin::hideEditor() {
	if( !EMBED && !HEADLESS && m_window )
	{
#ifndef NATIVE_LINUX_VST
		ShowWindow( m_window, SW_HIDE );
#else
		if (m_x11WindowVisible)
		{
			XUnmapWindow(m_display, m_window);
			XFlush(m_display);
			m_x11WindowVisible = false;
		}
#endif
	}
}




void RemoteVstPlugin::destroyEditor()
{
	if( !m_window )
	{
		return;
	}

	pluginDispatch( effEditClose );
#ifndef NATIVE_LINUX_VST
	// Destroying the window takes some time in Wine 1.8.5
	DestroyWindow( m_window );
	m_window = nullptr;
#else
	if (m_display)
	{
		XCloseDisplay(m_display);
	}
	m_display = nullptr;
	m_window = 0;
#endif
}




bool RemoteVstPlugin::load( const std::string & _plugin_file )
{
#ifdef NATIVE_LINUX_VST
	// Zyn Fusion and similar plugins load their UI assets relative to the
	// working directory. Prefer the install root that contains qml/, font/
	// and schema/; otherwise stay in the plugin's own directory.
	{
		std::error_code ec;
		std::filesystem::path pluginPath =
			std::filesystem::weakly_canonical(_plugin_file, ec);
		if (ec) { pluginPath = _plugin_file; }
		std::filesystem::path dir = pluginPath.parent_path();
		m_uiDataDir = dir.string();
		for (int depth = 0; depth < 4 && !dir.empty(); ++depth)
		{
			if (std::filesystem::exists(dir / "qml" / "MainWindow.qml"))
			{
				m_uiDataDir = dir.string();
				break;
			}
			dir = dir.parent_path();
		}
	}
#endif
#ifndef NATIVE_LINUX_VST
	if ((m_libInst = LoadLibraryW(toWString(_plugin_file).get())) == nullptr)
	{
		DWORD error = GetLastError();
		debugMessage( "LoadLibrary failed: " + GetErrorAsString(error) );
		return false;
	}
#else
	m_libInst = dlopen(_plugin_file.c_str(), RTLD_LAZY);
	if ( m_libInst == nullptr) {
		debugMessage( std::string("LoadLibrary failed: ") + dlerror() );
		return false;
	}
#endif

	using mainEntryPointer = AEffect* (VST_CALL_CONV*) (audioMasterCallback);
#ifndef NATIVE_LINUX_VST
	mainEntryPointer mainEntry = (mainEntryPointer)
				GetProcAddress( m_libInst, "VSTPluginMain" );
	if( mainEntry == nullptr )
	{
		mainEntry = (mainEntryPointer)
				GetProcAddress( m_libInst, "VstPluginMain" );
	}
	if( mainEntry == nullptr )
	{
		mainEntry = (mainEntryPointer)
				GetProcAddress( m_libInst, "main" );
	}
#else
	mainEntryPointer mainEntry = (mainEntryPointer) dlsym(m_libInst, "VSTPluginMain");
	if( mainEntry == nullptr )
		mainEntry = (mainEntryPointer) dlsym(m_libInst, "VstPluginMain");
	if( mainEntry == nullptr )
		mainEntry = (mainEntryPointer) dlsym(m_libInst, "main");
#endif

	if( mainEntry == nullptr )
	{
		debugMessage( "could not find entry point\n" );
		return false;
	}

	m_plugin = mainEntry( hostCallback );
	if( m_plugin == nullptr )
	{
		debugMessage( "mainEntry procedure returned nullptr\n" );
		return false;
	}

	if( m_plugin->magic != kEffectMagic )
	{
		debugMessage( "File is not a VST plugin\n" );
		return false;
	}

	const char id[5] = {
		static_cast<char>(m_plugin->uniqueID >> 24),
		static_cast<char>(m_plugin->uniqueID >> 16),
		static_cast<char>(m_plugin->uniqueID >>  8),
		static_cast<char>(m_plugin->uniqueID      ),
		0
	};

	sendMessage( message( IdVstPluginUniqueID ).addString( id ) );
	m_lastReportedLatency = std::max( 0, static_cast<int>( m_plugin->initialDelay ) );
	sendMessage( message( IdVstLatency ).addInt( m_lastReportedLatency ) );

	if( !m_skipInit )
	{
		pluginDispatch( effOpen );
	}

	return true;
}




void RemoteVstPlugin::process( const SampleFrame* _in, SampleFrame* _out )
{
	const int blockSize = bufferSize();

	// Some plugins (e.g. Sinnah) can hang if MIDI events are not ordered
	// chronologically.
	std::stable_sort( m_midiEvents.begin(), m_midiEvents.end(),
		[]( const VstMidiEvent &a, const VstMidiEvent &b )
		{
			return a.deltaFrames < b.deltaFrames;
		} );
	std::stable_sort( m_sysexEvents.begin(), m_sysexEvents.end(),
		[]( const QueuedSysexEvent &a, const QueuedSysexEvent &b )
		{
			return a.event.deltaFrames < b.event.deltaFrames;
		} );

	if( !tryLockShm() )
	{
		// The shared audio buffer is busy. Keep the final parameter values
		// rather than dropping automation, and retry MIDI next period.
		for( const auto & event : m_parameterEvents )
		{
			m_plugin->setParameter( m_plugin, event.index, event.value );
		}
		m_parameterEvents.clear();
		return;
	}

	if( !isShmValid() )
	{
		unlockShm();
		return;
	}

	// Split the block at every parameter event so changes land on the exact
	// frame. Without events this reduces to one processReplacing() call.
	std::vector<int> splitFrames;
	splitFrames.reserve( m_parameterEvents.size() + 2 );
	splitFrames.push_back( 0 );
	for( const auto & event : m_parameterEvents )
	{
		const int frame = std::clamp( event.frame, 0, blockSize - 1 );
		if( frame > 0 )
		{
			splitFrames.push_back( frame );
		}
	}
	std::sort( splitFrames.begin(), splitFrames.end() );
	splitFrames.erase(
		std::unique( splitFrames.begin(), splitFrames.end() ),
		splitFrames.end() );
	splitFrames.push_back( blockSize );

	std::sort( m_parameterEvents.begin(), m_parameterEvents.end(),
		[]( const auto & a, const auto & b )
		{
			return a.frame < b.frame;
		} );

	std::size_t nextEvent = 0;
	auto applyEventsUntil = [&]( int frame )
	{
		while( nextEvent < m_parameterEvents.size() )
		{
			const auto & event = m_parameterEvents[nextEvent];
			const int eventFrame = std::clamp( event.frame, 0, blockSize - 1 );
			if( eventFrame > frame )
			{
				break;
			}
			m_plugin->setParameter( m_plugin, event.index, event.value );
			++nextEvent;
		}
	};

	std::size_t nextMidi = 0;
	std::size_t nextSysex = 0;
	auto processMidiRange = [&]( int startFrame, int endFrame )
	{
		if( nextMidi >= m_midiEvents.size()
			&& nextSysex >= m_sysexEvents.size() )
		{
			return;
		}

#define MIDI_EVENT_BUFFER_COUNT		1024
		static char eventsBuffer[sizeof( VstEvents ) + sizeof( VstEvent * ) * MIDI_EVENT_BUFFER_COUNT];
		union EventSlot
		{
			VstMidiEvent midi;
			VstMidiSysexEvent sysex;
		};
		static EventSlot slots[MIDI_EVENT_BUFFER_COUNT];

		auto events = (VstEvents*)eventsBuffer;
		events->reserved = 0;
		events->numEvents = 0;

		while( events->numEvents < MIDI_EVENT_BUFFER_COUNT )
		{
			const bool midiReady = nextMidi < m_midiEvents.size()
				&& m_midiEvents[nextMidi].deltaFrames < endFrame;
			const bool sysexReady = nextSysex < m_sysexEvents.size()
				&& m_sysexEvents[nextSysex].event.deltaFrames < endFrame;
			if( !midiReady && !sysexReady )
			{
				break;
			}

			const bool takeMidi = midiReady && ( !sysexReady
				|| m_midiEvents[nextMidi].deltaFrames
					<= m_sysexEvents[nextSysex].event.deltaFrames );
			auto & slot = slots[events->numEvents];
			if( takeMidi )
			{
				memcpy( &slot.midi, &m_midiEvents[nextMidi],
					sizeof( VstMidiEvent ) );
				slot.midi.deltaFrames = std::max(
					0, std::min( m_midiEvents[nextMidi].deltaFrames,
						blockSize - 1 ) - startFrame );
				events->events[events->numEvents] = (VstEvent *) &slot.midi;
				++nextMidi;
			}
			else
			{
				slot.sysex = m_sysexEvents[nextSysex].event;
				slot.sysex.sysexDump = m_sysexEvents[nextSysex].payload.data();
				slot.sysex.deltaFrames = std::max(
					0, std::min( m_sysexEvents[nextSysex].event.deltaFrames,
						blockSize - 1 ) - startFrame );
				events->events[events->numEvents] = (VstEvent *) &slot.sysex;
				++nextSysex;
			}
			++events->numEvents;
		}

		if( events->numEvents > 0 )
		{
			pluginDispatch( effProcessEvents, 0, 0, events );
		}
	};

	auto processRange = [&]( int startFrame, int frames )
	{
		if( frames <= 0 )
		{
			return;
		}

		for( int i = 0; i < inputCount(); ++i )
		{
			m_inputs[i] = &((float *) _in)[i * blockSize + startFrame];
		}

		for( int i = 0; i < outputCount(); ++i )
		{
			m_outputs[i] = &((float *) _out)[i * blockSize + startFrame];
			memset( m_outputs[i], 0, frames * sizeof( float ) );
		}

#ifdef OLD_VST_SDK
		if( m_plugin->flags & effFlagsCanReplacing )
		{
			m_plugin->processReplacing( m_plugin, m_inputs, m_outputs, frames );
		}
		else
		{
			m_plugin->process( m_plugin, m_inputs, m_outputs, frames );
		}
#else
		m_plugin->processReplacing( m_plugin, m_inputs, m_outputs, frames );
#endif
	};

	applyEventsUntil( 0 );

	int position = 0;
	for( std::size_t i = 1; i < splitFrames.size(); ++i )
	{
		const int next = splitFrames[i];
		processMidiRange( position, next );
		processRange( position, next - position );
		position = next;
		applyEventsUntil( position );
	}

	m_parameterEvents.clear();
	m_midiEvents.clear();
	m_sysexEvents.clear();

	unlockShm();

	// A plugin may change initialDelay while it runs, for example when a
	// look-ahead control is automated. Report the new value once per change so
	// the host can rebuild its latency graph without polling the plugin.
	const int latency =
		std::max( 0, static_cast<int>( m_plugin->initialDelay ) );
	if( latency != m_lastReportedLatency )
	{
		m_lastReportedLatency = latency;
		sendMessage( message( IdVstLatency ).addInt( latency ) );
	}

	flushMidiOutEvents();

	m_currentSamplePos += blockSize;
}




void RemoteVstPlugin::flushMidiOutEvents()
{
	if (m_midiOutEvents.empty())
	{
		return;
	}

	// TODO: move the IPC send off the audio thread. The queue is bounded,
	// but sendMessage() still takes the transport mutex here.
	for (const VstMidiEvent& event : m_midiOutEvents)
	{
		const uint8_t status = static_cast<uint8_t>(event.midiData[0]);
		int size = 3;
		switch (status & 0xF0)
		{
		case 0x80: case 0x90: case 0xA0: case 0xB0: case 0xE0:
			size = 3;
			break;
		case 0xC0: case 0xD0:
			size = 2;
			break;
		default:
			// SysEx and system messages are not forwarded yet.
			size = 0;
			break;
		}
		if (size == 0)
		{
			continue;
		}

		message m(IdVstMidiOut);
		m.addInt(event.deltaFrames);
		m.addInt(size);
		for (int i = 0; i < size; ++i)
		{
			m.addInt(static_cast<int>(static_cast<uint8_t>(event.midiData[i])));
		}
		sendMessage(m);
	}
	m_midiOutEvents.clear();
}


void RemoteVstPlugin::processMidiEvent( const MidiEvent& event, const f_cnt_t offset )
{
	if( event.type() == MidiSysEx )
	{
		QueuedSysexEvent queued;
		queued.payload.assign( event.sysExData(), event.sysExData()
			+ event.sysExDataLen() );
		queued.event.type = kVstSysExType;
		queued.event.byteSize = sizeof( VstMidiSysexEvent );
		queued.event.deltaFrames = offset;
		queued.event.flags = 0;
		queued.event.dumpBytes = static_cast<int32_t>(
			queued.payload.size() );
		queued.event.sysexDump = nullptr;
		m_sysexEvents.push_back( std::move( queued ) );
		return;
	}

	VstMidiEvent vme;

	vme.type = kVstMidiType;
	vme.byteSize = 24;
	vme.deltaFrames = offset;
	vme.flags = 0;
	vme.detune = 0;
	vme.noteLength = 0;
	vme.noteOffset = 0;
	vme.noteOffVelocity = 0;
	vme.reserved1 = 0;
	vme.reserved2 = 0;
	vme.midiData[0] = event.type() + event.channel();

	switch( event.type() )
	{
		case MidiPitchBend:
			vme.midiData[1] = event.pitchBend() & 0x7f;
			vme.midiData[2] = event.pitchBend() >> 7;
			break;
		// TODO: handle more special cases
		default:
			vme.midiData[1] = event.key();
			vme.midiData[2] = event.velocity();
			break;
	}
	vme.midiData[3] = 0;

	// TODO: Would this cause a data race with the process method? The two methods must not be called concurrently
	m_midiEvents.push_back( vme );
}




const char * RemoteVstPlugin::pluginName()
{
	static char buf[32];
	buf[0] = 0;
	pluginDispatch( effGetEffectName, 0, 0, buf );
	buf[31] = 0;
	return buf;
}




const char * RemoteVstPlugin::pluginVendorString()
{
	static char buf[64];
	buf[0] = 0;
	pluginDispatch( effGetVendorString, 0, 0, buf );
	buf[63] = 0;
	return buf;
}




const char * RemoteVstPlugin::pluginProductString()
{
	static char buf[64];
	buf[0] = 0;
	pluginDispatch( effGetProductString, 0, 0, buf );
	buf[63] = 0;
	return buf;
}




const char * RemoteVstPlugin::programName()
{
	static char buf[24];

	memset( buf, 0, sizeof( buf ) );

	pluginDispatch( effGetProgramName, 0, 0, buf );

	buf[23] = 0;

	return buf;
}



// join the ParameterDisplays (stringified values without units) and send them to host
void RemoteVstPlugin::loadAllParameterDisplays()
{
	std::string paramDisplays;
	static char buf[9]; // buffer for getting string
	for (int i=0; i< m_plugin->numParams; ++i)
	{
		memset( buf, 0, sizeof( buf ) ); // fill with '\0' because got string may not to be ended with '\0'
		pluginDispatch( effGetParamDisplay, i, 0, buf );
		buf[8] = 0;

		// each field shaped like: [length:number][content:string]
		paramDisplays += '0' + strlen(buf); // add length descriptor (length is up to 8)
		paramDisplays += buf;
	}

	sendMessage(message(IdVstLoadAllParameterDisplays).addString(std::move(paramDisplays)));
}



// join the ParameterLabels (units) and send them to host
void RemoteVstPlugin::loadAllParameterNames()
{
	std::string paramNames;
	static char buf[9]; // VST2 parameter names are at most 8 characters
	for (int i = 0; i < m_plugin->numParams; ++i)
	{
		memset(buf, 0, sizeof(buf));
		pluginDispatch(effGetParamName, i, 0, buf);
		buf[8] = 0;

		// each field shaped like: [length:number][content:string]
		paramNames += '0' + strlen(buf);
		paramNames += buf;
	}

	sendMessage(message(IdVstLoadAllParameterNames)
		.addString(std::move(paramNames)));
}




void RemoteVstPlugin::loadAllParameterLabels()
{
	std::string paramLabels;
	static char buf[9]; // buffer for getting string
	for (int i=0; i< m_plugin->numParams; ++i)
	{
		memset( buf, 0, sizeof( buf ) ); // fill with '\0' because got string may not to be ended with '\0'
		pluginDispatch( effGetParamLabel, i, 0, buf );
		buf[8] = 0;

		// each field shaped like: [length:number][content:string]
		paramLabels += '0' + strlen(buf); // add length descriptor (length is up to 8)
		paramLabels += buf;
	}

	sendMessage(message(IdVstLoadAllParameterLabels).addString(std::move(paramLabels)));
}




void RemoteVstPlugin::updateParameterDisplay(int index)
{
	assert(index < m_plugin->numParams);

	static char display[9] = {};
	pluginDispatch(effGetParamDisplay, index, 0, display);
	display[8] = '\0';

	sendMessage(message(IdVstUpdateParameterDisplay).addInt(index).addString(display));
}




void RemoteVstPlugin::updateParameterLabel(int index)
{
	assert(index < m_plugin->numParams);

	static char label[9] = {};
	pluginDispatch(effGetParamLabel, index, 0, label);
	label[8] = '\0';

	sendMessage(message(IdVstUpdateParameterLabel).addInt(index).addString(label));
}




void RemoteVstPlugin::sendCurrentProgramName()
{
	char presName[64] = {};
	std::snprintf(presName, sizeof(presName),
		"%d/%d: %s",
		pluginDispatch(effGetProgram) + 1,
		m_plugin->numPrograms,
		programName()
	);
	sendMessage(message(IdVstCurrentProgramName).addString(presName));
}



void RemoteVstPlugin::getParameterDump()
{
	message m( IdVstParameterDump );
	m.addInt( m_plugin->numParams );

	for( int i = 0; i < m_plugin->numParams; ++i )
	{
		char paramName[256];
		memset( paramName, 0, sizeof( paramName ) );
		pluginDispatch( effGetParamName, i, 0, paramName );
		paramName[sizeof(paramName)-1] = 0;

		m.addInt( i );
		m.addString( paramName );
		m.addFloat( m_plugin->getParameter( m_plugin, i ) );
	}

	sendMessage( m );
}




void RemoteVstPlugin::setParameterDump( const message & _m )
{
	const int n = _m.getInt( 0 );
	const int params = ( n > m_plugin->numParams ) ?
					m_plugin->numParams : n;
	int p = 0;
	for( int i = 0; i < params; ++i )
	{
		VstParameterDumpItem item;
		item.index = _m.getInt( ++p );
		item.shortLabel = _m.getString( ++p );
		item.value = _m.getFloat( ++p );
		m_plugin->setParameter( m_plugin, item.index, item.value );
	}
}




void RemoteVstPlugin::saveChunkToFile( const std::string & _file )
{
	if( m_plugin->flags & 32 )
	{
		void * chunk = nullptr;
		const int len = pluginDispatch(effGetChunk, 0, 0, &chunk);
		if( len > 0 )
		{
			FILE* fp = fopenUtf8(_file, "wb");
			if (!fp)
			{
				fprintf( stderr,
					"Error opening file for saving chunk.\n" );
				return;
			}
			if (fwrite(chunk, 1, len, fp) != static_cast<std::size_t>(len))
			{
				fprintf( stderr,
					"Error saving chunk to file.\n" );
			}
			close_check( fp );
		}
	}
}




void RemoteVstPlugin::setProgram( int program )
{
	if( isInitialized() == false )
	{
		return;
	}

	if( program < 0 )
	{
		program = 0;
	}
	else if( program >= m_plugin->numPrograms )
	{
		program = m_plugin->numPrograms - 1;
	}
	pluginDispatch( effSetProgram, 0, program );
	m_currentProgram = pluginDispatch( effGetProgram );
	sendMessage( message( IdVstProgramChanged ).addInt( m_currentProgram ) );

	sendCurrentProgramName();
}




void RemoteVstPlugin::rotateProgram( int offset )
{
	if( isInitialized() == false )
	{
		return;
	}

	int newProgram = pluginDispatch( effGetProgram ) + offset;

	if( newProgram < 0 )
	{
		newProgram = 0;
	}
	else if( newProgram >= m_plugin->numPrograms )
	{
		newProgram = m_plugin->numPrograms - 1;
	}
	pluginDispatch( effSetProgram, 0, newProgram );
	m_currentProgram = pluginDispatch( effGetProgram );
	sendMessage( message( IdVstProgramChanged ).addInt( m_currentProgram ) );

	sendCurrentProgramName();
}




void RemoteVstPlugin::getProgramNames()
{
	char presName[1024 + 256 * 30] = {};
	char curProgName[30] = {};
	if (!isInitialized()) { return; }
	const bool progNameIndexed = pluginDispatch(effGetProgramNameIndexed, 0, -1, curProgName) == 1;

	if (m_plugin->numPrograms > 1)
	{
		const auto maxPrograms = std::min(m_plugin->numPrograms, 256);
		if (progNameIndexed)
		{
			for (int i = 0; i < maxPrograms; i++)
			{
				pluginDispatch(effGetProgramNameIndexed, i, -1, curProgName);
				if (i == 0) { std::snprintf(presName, sizeof(presName), "%s", curProgName); }
				else
				{
					const auto len = std::strlen(presName);
					std::snprintf(presName + len, sizeof(presName) - len, "|%s", curProgName);
				}
			}
		}
		else
		{
			const int currProgram = pluginDispatch(effGetProgram);
			for (int i = 0; i < maxPrograms; i++)
			{
				pluginDispatch(effSetProgram, 0, i);
				if (i == 0) { std::snprintf(presName, sizeof(presName), "%s", programName()); }
				else
				{
					const auto len = std::strlen(presName);
					std::snprintf(presName + len, sizeof(presName) - len, "|%s", programName());
				}
			}
			pluginDispatch(effSetProgram, 0, currProgram);
		}
	}
	else { std::snprintf(presName, sizeof(presName), "%s", programName()); }

	sendMessage(message(IdVstProgramNames).addString(presName));
}




inline unsigned int endian_swap(unsigned int& x)
{
    return (x>>24) | ((x<<8) & 0x00FF0000) | ((x>>8) & 0x0000FF00) | (x<<24);
}

struct Bank
{
	unsigned int chunkMagic;
	unsigned int byteSize;
	unsigned int fxMagic;
	unsigned int version;
	unsigned int fxID;
	unsigned int fxVersion;
	unsigned int numPrograms;
	char prgName[28];
};

namespace
{

//! Case-insensitive check of a preset file's extension.
bool hasPresetSuffix(const std::string& file, const char* suffix)
{
	const auto dot = file.find_last_of('.');
	if (dot == std::string::npos) { return false; }
	std::string actual = file.substr(dot + 1);
	std::transform(actual.begin(), actual.end(), actual.begin(),
		[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return actual == suffix;
}

//! Replace `to` with `from`, overwriting an existing destination.
bool renamePresetFile(const std::string& from, const std::string& to)
{
#if defined(_WIN32) && !defined(__WINE__)
	try
	{
		return ::MoveFileExW(toWString(from).get(), toWString(to).get(),
			MOVEFILE_REPLACE_EXISTING) != 0;
	}
	catch (...)
	{
		return false;
	}
#else
	return std::rename(from.c_str(), to.c_str()) == 0;
#endif
}

void removePresetFile(const std::string& path)
{
#if defined(_WIN32) && !defined(__WINE__)
	try
	{
		::DeleteFileW(toWString(path).get());
	}
	catch (...) {}
#else
	std::remove(path.c_str());
#endif
}

/*! VST2 reports chunk errors as negative dispatcher results. Some plugins
 *  return non-zero values even on success, so only negatives are fatal.
 */
bool applyChunkResult(int result)
{
	if (result < 0)
	{
		fprintf(stderr, "The plugin rejected the preset chunk.\n");
		return false;
	}
	if (result > 0)
	{
		fprintf(stderr,
			"The plugin returned %d while applying a preset chunk.\n", result);
	}
	return true;
}

} // namespace


VstPresetFileStatus RemoteVstPlugin::savePreset( const std::string & _file )
{
	unsigned int chunk_size = 0;
	auto bank = Bank{};
	char progName[ 128 ] = { 0 };
	// chunky plugins own `data`; otherwise it is allocated below and freed
	// before returning.
	char* data = nullptr;
	const bool chunky = ( m_plugin->flags & ( 1 << 5 ) ) != 0;
	const bool isPreset = hasPresetSuffix(_file, "fxp");

	if (isPreset)
	{
		// The file's base name (without extension) becomes the program name.
		// Use a single separator search; mixing '/' and '\\' must not walk
		// past the end of the string.
		const auto separator = _file.find_last_of("/\\");
		std::string base = separator == std::string::npos
			? _file : _file.substr(separator + 1);
		const auto dot = base.find_last_of('.');
		if (dot != std::string::npos) { base.resize(dot); }
		std::strncpy(progName, base.c_str(), 23);
		progName[23] = '\0';
		pluginDispatch(effSetProgramName, 0, 0, progName);
	}

	if (chunky)
	{
		const int size = pluginDispatch(effGetChunk, isPreset, 0, &data);
		if (size < 0 || (size > 0 && data == nullptr))
		{
			fprintf( stderr,
				"The plugin returned an invalid preset chunk.\n" );
			return VstPresetFileStatus::WriteFailed;
		}
		chunk_size = static_cast<unsigned int>(size);
	}
	else
	{
		if (isPreset)
		{
			chunk_size = m_plugin->numParams * sizeof( float );
			data = new char[ chunk_size ];
			auto toUIntArray = reinterpret_cast<unsigned int*>(data);
			for ( int i = 0; i < m_plugin->numParams; i++ )
			{
				float value = m_plugin->getParameter( m_plugin, i );
				auto pValue = reinterpret_cast<unsigned int*>(&value);
				toUIntArray[ i ] = endian_swap( *pValue );
			}
		}
		else
		{
			chunk_size = (((m_plugin->numParams * sizeof(float)) + 56) * m_plugin->numPrograms);
		}
	}

	bank.chunkMagic = 0x4B6E6343;
	bank.byteSize = chunk_size + (chunky ? sizeof(int) : 0) + 48;
	if (!isPreset) { bank.byteSize += 100; }
	bank.byteSize = endian_swap(bank.byteSize);
	bank.fxMagic = chunky ? 0x68435046 : 0x6B437846;
	if (!isPreset &&  chunky) { bank.fxMagic = 0x68434246; }
	if (!isPreset && !chunky) { bank.fxMagic = 0x6B427846; }

	bank.version = 0x01000000;
	auto uIntToFile = (unsigned int)m_plugin->uniqueID;
	bank.fxID = endian_swap(uIntToFile);
	uIntToFile = (unsigned int) pluginVersion();
	bank.fxVersion = endian_swap(uIntToFile);
	uIntToFile = (unsigned int) chunky ? m_plugin->numPrograms : m_plugin->numParams;
	if (!isPreset &&!chunky) uIntToFile = (unsigned int) m_plugin->numPrograms;
	bank.numPrograms = endian_swap(uIntToFile);

	// Write next to the destination and replace it only when everything
	// succeeded, so a failed save cannot destroy the previous preset.
	const std::string tempFile = _file + ".tmp";
	FILE* stream = fopenUtf8(tempFile, "wb");
	if (!stream)
	{
		fprintf( stderr,
			"Error opening file for saving preset.\n" );
		if (!chunky) { delete[] data; }
		return VstPresetFileStatus::WriteFailed;
	}
	fwrite(&bank, 1, 28, stream);
	fwrite ( progName, 1, isPreset ? 28 : 128, stream );
	if ( chunky ) {
		uIntToFile = endian_swap( chunk_size );
		fwrite ( &uIntToFile, 1, 4, stream );
	}

	if (bank.fxMagic != 0x6B427846)
	{
		fwrite ( data, 1, chunk_size, stream );
	}
	else
	{
		int numPrograms = m_plugin->numPrograms;
		int currProgram = pluginDispatch( effGetProgram );
		chunk_size = (m_plugin->numParams * sizeof( float ));
		bank.byteSize = chunk_size + 48;
		bank.byteSize = endian_swap(bank.byteSize);
		bank.fxMagic = 0x6B437846;
		uIntToFile = (unsigned int) m_plugin->numParams;
		bank.numPrograms = endian_swap(uIntToFile);
		data = new char[ chunk_size ];
		unsigned int* pValue;
		unsigned int* toUIntArray = reinterpret_cast<unsigned int*>(data);
		float value;
		for (int j = 0; j < numPrograms; j++)
		{
			pluginDispatch( effSetProgram, 0, j );
			pluginDispatch(effGetProgramName, 0, 0, bank.prgName);
			fwrite(&bank, 1, 56, stream);
			for ( int i = 0; i < m_plugin->numParams; i++ )
			{
				value = m_plugin->getParameter( m_plugin, i );
				pValue = ( unsigned int * ) &value;
				toUIntArray[ i ] = endian_swap( *pValue );
			}
			fwrite ( data, 1, chunk_size, stream );
		}
		pluginDispatch( effSetProgram, 0, currProgram );
	}
	bool writeFailed = ferror( stream ) != 0;
	if (std::fclose( stream ) != 0) { writeFailed = true; }

	if (!chunky)
	{
		delete[] data;
	}
	if (writeFailed)
	{
		removePresetFile(tempFile);
		return VstPresetFileStatus::WriteFailed;
	}
	if (!renamePresetFile(tempFile, _file))
	{
		removePresetFile(tempFile);
		return VstPresetFileStatus::WriteFailed;
	}
	return VstPresetFileStatus::Ok;
}




VstPresetFileStatus RemoteVstPlugin::loadPresetFile( const std::string & _file )
{
	std::unique_ptr<char[]> chunk;
	unsigned int pLen = 0;
	unsigned int len = 0;
	auto bank = Bank{};
	FILE* stream = fopenUtf8(_file, "rb");
	if (!stream)
	{
		fprintf( stderr,
			"Error opening file for loading preset.\n" );
		return VstPresetFileStatus::OpenFailed;
	}

	if (fread(&bank, 1, 56, stream) != 56)
	{
		fprintf( stderr, "Error loading preset file: header too short.\n" );
		fclose( stream );
		return VstPresetFileStatus::InvalidFile;
	}
	bank.fxID = endian_swap(bank.fxID);
	bank.numPrograms = endian_swap(bank.numPrograms);
	unsigned int toUInt;
	float * pFloat;

	if (static_cast<std::uint_fast32_t>(m_plugin->uniqueID) != bank.fxID)
	{
		fclose( stream );
		return VstPresetFileStatus::ForeignPlugin;
	}

	const bool isPreset = hasPresetSuffix(_file, "fxp");
	if (!isPreset)
	{
		fseek(stream, 156, SEEK_SET);
	}

	if (bank.fxMagic != 0x6B427846)
	{
		if (bank.fxMagic != 0x6B437846)
		{
			if ( fread (&pLen, 1, 4, stream) != 4 )
			{
				fprintf( stderr,
					"Error loading preset file: truncated chunk size.\n" );
				fclose( stream );
				return VstPresetFileStatus::InvalidFile;
			}
			len = endian_swap(pLen);
		}
		else
		{
			len = static_cast<unsigned int>(sizeof(float) * bank.numPrograms);
		}

		// Refuse absurd chunk sizes instead of attempting a huge allocation
		// in the plugin process.
		constexpr unsigned int maxChunkSize = 512u * 1024u * 1024u;
		if (len > maxChunkSize)
		{
			fclose( stream );
			return VstPresetFileStatus::InvalidFile;
		}
		chunk = std::make_unique_for_overwrite<char[]>(len);
		if (len > 0 && fread(chunk.get(), len, 1, stream) != 1)
		{
			fprintf( stderr, "Error loading preset file: truncated chunk.\n" );
			fclose( stream );
			return VstPresetFileStatus::InvalidFile;
		}
	}

	if (isPreset)
	{
		bank.prgName[23] = '\0';
		pluginDispatch(effSetProgramName, 0, 0, bank.prgName);
		if (bank.fxMagic != 0x6B437846)
		{
			if (!applyChunkResult(
				pluginDispatch(effSetChunk, 1, len, chunk.get())))
			{
				fclose( stream );
				return VstPresetFileStatus::InvalidFile;
			}
		}
		else
		{
			auto toUIntArray = reinterpret_cast<unsigned int*>(chunk.get());
			const unsigned int count = std::min(bank.numPrograms,
				static_cast<unsigned int>(m_plugin->numParams));
			for (auto i = 0u; i < count; i++)
			{
				toUInt = endian_swap( toUIntArray[ i ] );
				pFloat = reinterpret_cast<float*>(&toUInt);
				m_plugin->setParameter( m_plugin, static_cast<int>(i), *pFloat );
			}
		}
	}
	else if (bank.fxMagic != 0x6B427846)
	{
		if (!applyChunkResult(
			pluginDispatch(effSetChunk, 0, len, chunk.get())))
		{
			fclose( stream );
			return VstPresetFileStatus::InvalidFile;
		}
	}
	else
	{
		const int numPrograms = static_cast<int>(bank.numPrograms);
		const int currProgram = pluginDispatch( effGetProgram );

		len = static_cast<unsigned int>(sizeof(float) * m_plugin->numParams);
		chunk = std::make_unique_for_overwrite<char[]>(len);
		auto toUIntArray = reinterpret_cast<unsigned int*>(chunk.get());

		for (int i = 0; i < numPrograms; i++)
		{
			if (fread(&bank, 1, 56, stream) != 56
				|| (len > 0 && fread(chunk.get(), len, 1, stream) != 1))
			{
				pluginDispatch( effSetProgram, 0, currProgram );
				fclose( stream );
				return VstPresetFileStatus::InvalidFile;
			}
			pluginDispatch( effSetProgram, 0, i );
			bank.prgName[23] = '\0';
			pluginDispatch(effSetProgramName, 0, 0, bank.prgName);
			for (int j = 0; j < m_plugin->numParams; j++)
			{
				toUInt = endian_swap( toUIntArray[ j ] );
				pFloat = reinterpret_cast<float*>(&toUInt);
				m_plugin->setParameter( m_plugin, j, *pFloat );
			}
		}
		pluginDispatch( effSetProgram, 0, currProgram );
	}

	fclose( stream );
	sendCurrentProgramName();
	return VstPresetFileStatus::Ok;
}

void RemoteVstPlugin::loadChunkFromFile(const std::string& _file, std::size_t _len)
{
	FILE* fp = fopenUtf8(_file, "rb");
	if (!fp)
	{
		fprintf( stderr,
			"Error opening file for loading chunk.\n" );
		return;
	}

	auto chunk = std::make_unique_for_overwrite<char[]>(_len);
	if (fread(chunk.get(), 1, _len, fp) != _len)
	{
		fprintf( stderr, "Error loading chunk from file.\n" );
	}
	close_check( fp );

	pluginDispatch(effSetChunk, 0, _len, chunk.get());
}




int RemoteVstPlugin::updateInOutCount()
{
	if( inputCount() == RemotePluginClient::inputCount() &&
		outputCount() == RemotePluginClient::outputCount() )
	{
		return 1;
	}
	
#ifndef NATIVE_LINUX_VST
	if( GetCurrentThreadId() == __processingThreadId )
#else
	if( pthread_equal(pthread_self(), __processingThreadId) )
#endif
	{
		debugMessage( "Plugin requested I/O change from processing "
			"thread. Request denied; stability may suffer.\n" );
		return 0;
	}

	lockShm();

	setShmIsValid( false );

	unlockShm();

	delete[] m_inputs;
	delete[] m_outputs;

	m_inputs = nullptr;
	m_outputs = nullptr;

	setInputOutputCount( inputCount(), outputCount() );

	char buf[64] = {};
	std::snprintf(buf, sizeof(buf), "inputs: %d; outputs: %d\n", inputCount(), outputCount());
	debugMessage(buf);

	if (inputCount() > 0) { m_inputs = new float*[inputCount()]; }
	if (outputCount() > 0) { m_outputs = new float*[outputCount()]; }

	return 1;
}



//#define DEBUG_CALLBACKS
#ifdef DEBUG_CALLBACKS
#define SHOW_CALLBACK __plugin->debugMessage
#else
#define SHOW_CALLBACK(...)
#endif


/* TODO:
 * - audioMasterGetVendorVersion: return LMMS-version (config.h!)
 * - audioMasterOpenFileSelector: forward the request to the host so it can
 *   show a QFileDialog and fill in VstFileSelect
 */
intptr_t RemoteVstPlugin::hostCallback( AEffect * _effect, int32_t _opcode,
					int32_t _index, intptr_t _value,
						void * _ptr, float _opt )
{
	static VstTimeInfo _timeInfo;
#ifdef DEBUG_CALLBACKS
	char buf[64] = {};
	std::snprintf(buf, sizeof(buf), "host-callback, opcode = %d\n", static_cast<int>(_opcode));
	SHOW_CALLBACK(buf);
#endif

	// workaround for early callbacks by some plugins
	if( __plugin && __plugin->m_plugin == nullptr )
	{
		__plugin->m_plugin = _effect;
	}

	const auto p = static_cast<char*>(_ptr);
	switch( _opcode )
	{
		case audioMasterAutomate:
			SHOW_CALLBACK( "amc: audioMasterAutomate\n" );
			// index, value
			// TODO: queue parameter changes and flush them from the
			// processing thread so plugins that automate from their DSP do
			// not block on IPC.
			if (__plugin)
			{
				__plugin->sendMessage(message(IdVstParameterAutomated)
					.addInt(_index).addFloat(_opt));
			}
			return 0;

		case audioMasterVersion:
			SHOW_CALLBACK( "amc: audioMasterVersion\n" );
			return 2300;

		case audioMasterCurrentId:
			SHOW_CALLBACK( "amc: audioMasterCurrentId\n" );
			// returns the unique id of a plug that's currently
			// loading
			return 0;

		case audioMasterIdle:
			SHOW_CALLBACK ("amc: audioMasterIdle\n" );
			// call application idle routine (this will
			// call effEditIdle for all open editors too)
#ifndef NATIVE_LINUX_VST
			PostMessage( __MessageHwnd, WM_USER, static_cast<WPARAM>(GuiThreadMessage::GiveIdle), 0 );
#else
			__plugin->sendX11Idle();
#endif
			return 0;

		case audioMasterPinConnected:
			SHOW_CALLBACK( "amc: audioMasterPinConnected\n" );
			// inquire if an input or output is beeing connected;
			// index enumerates input or output counting from zero:
			// value is 0 for input and != 0 otherwise. note: the
			// return value is 0 for <true> such that older versions
			// will always return true.
			return 0;

		case audioMasterGetTime:
		{
			SHOW_CALLBACK( "amc: audioMasterGetTime\n" );
			// returns const VstTimeInfo* (or 0 if not supported)
			// <value> should contain a mask indicating which
			// fields are required (see valid masks above), as some
			// items may require extensive conversions

			const auto syncData = __plugin->getVstSyncData();
			assert(syncData != nullptr);

			memset( &_timeInfo, 0, sizeof( _timeInfo ) );
			// Song position, so seeking and looping are visible
			_timeInfo.samplePos = static_cast<double>(
				std::llround( syncData->samplePos ) );
			_timeInfo.sampleRate = syncData->sampleRate;
			_timeInfo.flags = 0;
			_timeInfo.tempo = syncData->bpm;
			_timeInfo.timeSigNumerator = syncData->timeSigNumer;
			_timeInfo.timeSigDenominator = syncData->timeSigDenom;
			_timeInfo.flags |= kVstTempoValid;
			_timeInfo.flags |= kVstTimeSigValid;

			if (syncData->isCycle)
			{
				_timeInfo.cycleStartPos = syncData->cycleStart;
				_timeInfo.cycleEndPos = syncData->cycleEnd;
				_timeInfo.flags |= kVstCyclePosValid;
				_timeInfo.flags |= kVstTransportCycleActive;
			}

			if (syncData->ppqPos != __plugin->m_sync.timestamp)
			{
				_timeInfo.ppqPos = syncData->ppqPos;
				__plugin->m_sync.lastppqPos = syncData->ppqPos;
				__plugin->m_sync.timestamp = syncData->ppqPos;
			}
			else if (syncData->isPlaying)
			{
				__plugin->m_sync.lastppqPos +=
					syncData->bpm / 60.0
					* syncData->bufferSize
					/ syncData->sampleRate;
				_timeInfo.ppqPos = __plugin->m_sync.lastppqPos;
			}
//			_timeInfo.ppqPos = syncData->ppqPos;
			_timeInfo.flags |= kVstPpqPosValid;

			if (syncData->isPlaying)
			{
				_timeInfo.flags |= kVstTransportPlaying;
			}
			_timeInfo.barStartPos = ((int) (_timeInfo.ppqPos
				/ (4 * syncData->timeSigNumer / (float) syncData->timeSigDenom)))
				* (4 * syncData->timeSigNumer / (float) syncData->timeSigDenom);

			_timeInfo.flags |= kVstBarsValid;

			if ((_timeInfo.flags & (kVstTransportPlaying | kVstTransportCycleActive))
				!= (__plugin->m_sync.lastFlags & (kVstTransportPlaying | kVstTransportCycleActive))
				|| __plugin->m_playbackJumped.load(std::memory_order_relaxed))
			{
				_timeInfo.flags |= kVstTransportChanged;
			}
			__plugin->m_sync.lastFlags = _timeInfo.flags;

			return (intptr_t) &_timeInfo;
		}

		case audioMasterProcessEvents:
			SHOW_CALLBACK( "amc: audioMasterProcessEvents\n" );
			if (__plugin && _ptr)
			{
				const auto* events = static_cast<const VstEvents*>(_ptr);
				const int count = std::min<int>(events->numEvents, 1024);
				for (int i = 0; i < count; ++i)
				{
					const auto* event = reinterpret_cast<const VstMidiEvent*>(
						events->events[i]);
					if (event && event->type == kVstMidiType
						&& __plugin->m_midiOutEvents.size() < 4096)
					{
						__plugin->m_midiOutEvents.push_back(*event);
					}
				}
			}
			return 0;

		case audioMasterIOChanged:
			SHOW_CALLBACK( "amc: audioMasterIOChanged\n" );
			// numInputs, numOutputs, and/or latency has changed
			return __plugin->updateInOutCount();

#ifdef OLD_VST_SDK
		case audioMasterWantMidi:
			SHOW_CALLBACK( "amc: audioMasterWantMidi\n" );
			// <value> is a filter which is currently ignored
			return 1;

		case audioMasterSetTime:
			SHOW_CALLBACK( "amc: audioMasterSetTime\n" );
			// VstTimenfo* in <ptr>, filter in <value>, not
			// supported
			return 0;

		case audioMasterTempoAt:
			SHOW_CALLBACK( "amc: audioMasterTempoAt\n" );
			return __plugin->m_bpm * 10000;

		case audioMasterGetNumAutomatableParameters:
			SHOW_CALLBACK( "amc: audioMasterGetNumAutomatable"
							"Parameters\n" );
			return 5000;

		case audioMasterGetParameterQuantization:
			SHOW_CALLBACK( "amc: audioMasterGetParameter\n"
							"Quantization\n" );
			// returns the integer value for +1.0 representation,
			// or 1 if full single float precision is maintained
			// in automation. parameter index in <value> (-1: all,
			// any)
			return 1;

		case audioMasterNeedIdle:
			SHOW_CALLBACK( "amc: audioMasterNeedIdle\n" );
			// plug needs idle calls (outside its editor window)
			return 1;

		case audioMasterGetPreviousPlug:
			SHOW_CALLBACK( "amc: audioMasterGetPreviousPlug\n" );
			// input pin in <value> (-1: first to come), returns
			// cEffect*
			return 0;

		case audioMasterGetNextPlug:
			SHOW_CALLBACK( "amc: audioMasterGetNextPlug\n" );
			// output pin in <value> (-1: first to come), returns
			// cEffect*
			return 0;

		case audioMasterWillReplaceOrAccumulate:
			SHOW_CALLBACK( "amc: audioMasterWillReplaceOr"
							"Accumulate\n" );
			// returns: 0: not supported, 1: replace, 2: accumulate
			return 1;

		case audioMasterGetSpeakerArrangement:
			SHOW_CALLBACK( "amc: audioMasterGetSpeaker"
							"Arrangement\n" );
			// (long)input in <value>, output in <ptr>
			return 0;

		case audioMasterSetOutputSampleRate:
			SHOW_CALLBACK( "amc: audioMasterSetOutputSample"
								"Rate\n" );
			// for variable i/o, sample rate in <opt>
			return 0;

		case audioMasterSetIcon:
			SHOW_CALLBACK( "amc: audioMasterSetIcon\n" );
			// TODO
			// void* in <ptr>, format not defined yet
			return 0;

		case audioMasterOpenWindow:
			SHOW_CALLBACK( "amc: audioMasterOpenWindow\n" );
			// TODO
			// returns platform specific ptr
			return 0;

		case audioMasterCloseWindow:
			SHOW_CALLBACK( "amc: audioMasterCloseWindow\n" );
			// TODO
			// close window, platform specific handle in <ptr>
			return 0;
#endif // OLD_VST_SDK

		case audioMasterSizeWindow:
		{
			SHOW_CALLBACK( "amc: audioMasterSizeWindow\n" );
			if( __plugin->m_window == 0 )
			{
				return 0;
			}
			__plugin->m_windowWidth = _index;
			__plugin->m_windowHeight = _value;
#ifndef NATIVE_LINUX_VST
			HWND window = __plugin->m_window;
			DWORD dwStyle = GetWindowLongPtr( window, GWL_STYLE );
			RECT windowSize = { 0, 0, (int) _index, (int) _value };
			AdjustWindowRect( &windowSize, dwStyle, false );
			SetWindowPos( window, 0, 0, 0,
					windowSize.right - windowSize.left,
					windowSize.bottom - windowSize.top,
					SWP_NOACTIVATE | SWP_NOMOVE |
					SWP_NOOWNERZORDER | SWP_NOZORDER );
#else
			XResizeWindow(__plugin->m_display, __plugin->m_window, (int) _index, (int) _value);
			XFlush(__plugin->m_display);
#endif
			__plugin->sendMessage(
				message( IdVstPluginEditorGeometry ).
					addInt( __plugin->m_windowWidth ).
					addInt( __plugin->m_windowHeight ) );
			return 1;
		}

		case audioMasterGetSampleRate:
			SHOW_CALLBACK( "amc: audioMasterGetSampleRate\n" );
			return __plugin->sampleRate();

		case audioMasterGetBlockSize:
			SHOW_CALLBACK( "amc: audioMasterGetBlockSize\n" );

			return __plugin->bufferSize();

		case audioMasterGetInputLatency:
			SHOW_CALLBACK( "amc: audioMasterGetInputLatency\n" );
			return __plugin->bufferSize();

		case audioMasterGetOutputLatency:
			SHOW_CALLBACK( "amc: audioMasterGetOutputLatency\n" );
			return __plugin->bufferSize();

		case audioMasterGetCurrentProcessLevel:
			SHOW_CALLBACK( "amc: audioMasterGetCurrentProcess"
								"Level\n" );
			// returns: 0: not supported,
			// 1: currently in user thread (gui)
			// 2: currently in audio thread (where process is
			//    called)
			// 3: currently in 'sequencer' thread (midi, timer etc)
			// 4: currently offline processing and thus in user
			//    thread
			// other: not defined, but probably pre-empting user
			//        thread.
			if (auto* syncData = __plugin->getVstSyncData();
				syncData != nullptr && syncData->isOffline)
			{
				// Offline rendering runs on the audio thread but plugins
				// should know it is not realtime
				return 4;
			}
#ifdef NATIVE_LINUX_VST
			return pthread_equal(pthread_self(), __processingThreadId) ? 2 : 1;
#else
			return GetCurrentThreadId() == __processingThreadId ? 2 : 1;
#endif

		case audioMasterGetAutomationState:
			SHOW_CALLBACK( "amc: audioMasterGetAutomationState\n" );
			// returns 0: not supported, 1: off, 2:read, 3:write,
			// 4:read/write offline
			return 0;

		case audioMasterOfflineStart:
			SHOW_CALLBACK( "amc: audioMasterOfflineStart\n" );
			return 0;

		case audioMasterOfflineRead:
			SHOW_CALLBACK( "amc: audioMasterOfflineRead\n" );
			// ptr points to offline structure, see below.
			// return 0: error, 1 ok
			return 0;

		case audioMasterOfflineWrite:
			SHOW_CALLBACK( "amc: audioMasterOfflineWrite\n" );
			// same as read
			return 0;

		case audioMasterOfflineGetCurrentPass:
			SHOW_CALLBACK( "amc: audioMasterOfflineGetCurrent"
								"Pass\n" );
			return 0;

		case audioMasterOfflineGetCurrentMetaPass:
			SHOW_CALLBACK( "amc: audioMasterOfflineGetCurrentMeta"
								"Pass\n");
			return 0;

		case audioMasterGetVendorString:
			SHOW_CALLBACK( "amc: audioMasterGetVendorString\n" );
			// fills <ptr> with a string identifying the vendor
			// (max 64 char)
			std::strcpy(p, "Tobias Doerffel");
			return 1;

		case audioMasterGetProductString:
			SHOW_CALLBACK( "amc: audioMasterGetProductString\n" );
			// fills <ptr> with a string with product name
			// (max 64 char)
			std::strcpy(p, "LMMS VST Support Layer (LVSL)");
			return 1;

		case audioMasterGetVendorVersion:
			SHOW_CALLBACK( "amc: audioMasterGetVendorVersion\n" );
			// returns vendor-specific version
			return 1000;

		case audioMasterVendorSpecific:
			SHOW_CALLBACK( "amc: audioMasterVendorSpecific\n" );
			// no definition, vendor specific handling
			return 0;

		case audioMasterCanDo:
			SHOW_CALLBACK("amc: audioMasterCanDo\n");
			if (!p) { return 0; }
			return !(std::strcmp(p, "sendVstEvents")
				&& std::strcmp(p, "sendVstMidiEvent")
				&& std::strcmp(p, "sendVstTimeInfo")
				&& std::strcmp(p, "receiveVstEvents")
				&& std::strcmp(p, "receiveVstMidiEvent")
				&& std::strcmp(p, "receiveVstTimeInfo")
				&& std::strcmp(p, "sizeWindow")
				&& std::strcmp(p, "supplyIdle"));

		case audioMasterGetLanguage:
			SHOW_CALLBACK( "amc: audioMasterGetLanguage\n" );
			return static_cast<std::intptr_t>(hlang);

		case audioMasterGetDirectory:
			SHOW_CALLBACK( "amc: audioMasterGetDirectory\n" );
			// get plug directory, FSSpec on MAC, else char*
			return __plugin && !__plugin->m_pluginDir.empty()
				? reinterpret_cast<intptr_t>(
					const_cast<char*>(__plugin->m_pluginDir.c_str()))
				: 0;

		case audioMasterUpdateDisplay:
			SHOW_CALLBACK( "amc: audioMasterUpdateDisplay\n" );
			if (__plugin)
			{
				__plugin->m_programListDirty.store(true,
					std::memory_order_release);
			}
			// something has changed, update 'multi-fx' display
#ifndef NATIVE_LINUX_VST
			PostMessage( __MessageHwnd, WM_USER, static_cast<WPARAM>(GuiThreadMessage::GiveIdle), 0 );
#else
			__plugin->sendX11Idle();
#endif
			return 0;

		case audioMasterBeginEdit:
			SHOW_CALLBACK( "amc: audioMasterBeginEdit\n" );
			// begin of automation session (when mouse down),
			// parameter index in <index>
			if (__plugin)
			{
				__plugin->sendMessage(message(IdVstParameterGestureBegin)
					.addInt(_index));
			}
			return 0;

		case audioMasterEndEdit:
			SHOW_CALLBACK( "amc: audioMasterEndEdit\n" );
			// end of automation session (when mouse up),
			// parameter index in <index>
			if (__plugin)
			{
				__plugin->sendMessage(message(IdVstParameterGestureEnd)
					.addInt(_index));
			}
			return 0;

		case audioMasterOpenFileSelector:
			SHOW_CALLBACK( "amc: audioMasterOpenFileSelector\n" );
			// Not supported yet. Returning 0 makes plugins fall back to their
			// own file dialog instead of receiving an incomplete VstFileSelect.
			return 0;
		default:
			SHOW_CALLBACK( "amd: not handled" );
			break;
	}

	return 0;
}




void RemoteVstPlugin::idle()
{
	if( isProcessing() )
	{
		setShouldGiveIdle( true );
		return;
	}
	setProcessing( true );
	if (!HEADLESS && m_window)
	{
		pluginDispatch( effEditIdle );
	}
	setShouldGiveIdle( false );
	setProcessing( false );
	// We might have received a message whilst idling
	processUIThreadMessages();
}




void RemoteVstPlugin::processUIThreadMessages()
{
	setProcessing( true );
#ifdef NATIVE_LINUX_VST
	pthread_mutex_lock(&message_mutex);
#endif
	
	size_t size = m_messageList.size();
	
#ifdef NATIVE_LINUX_VST
	pthread_mutex_unlock(&message_mutex);
#endif

	while( size )
	{
		
#ifdef NATIVE_LINUX_VST
		pthread_mutex_lock(&message_mutex);
#endif

		message m = m_messageList.front();

#ifdef NATIVE_LINUX_VST
		pthread_mutex_unlock(&message_mutex);
#endif
		
		processMessage( m );
		
#ifdef NATIVE_LINUX_VST
		pthread_mutex_lock(&message_mutex);
#endif

		m_messageList.pop();
#ifdef NATIVE_LINUX_VST
		pthread_mutex_unlock(&message_mutex);
#endif
		if( shouldGiveIdle() )
		{
			if (!HEADLESS && m_window)
			{
				pluginDispatch( effEditIdle );
			}
			setShouldGiveIdle( false );
		}
#ifdef NATIVE_LINUX_VST
		pthread_mutex_lock(&message_mutex);
#endif

		size = m_messageList.size();
#ifdef NATIVE_LINUX_VST
		pthread_mutex_unlock(&message_mutex);
#endif
	}

	setProcessing( false );
}

#ifdef NATIVE_LINUX_VST
void RemoteVstPlugin::sendX11Idle()
{
	queueMessage(message( IdIdle ));
}
#endif


#ifndef NATIVE_LINUX_VST
DWORD WINAPI RemoteVstPlugin::processingThread( LPVOID _param )
#else
void * RemoteVstPlugin::processingThread(void * _param)
#endif
{
#ifndef NATIVE_LINUX_VST
	__processingThreadId = GetCurrentThreadId();
#else
	__processingThreadId = pthread_self();
#endif

	RemoteVstPlugin * _this = static_cast<RemoteVstPlugin *>( _param );

	RemotePluginClient::message m;
	while( ( m = _this->receiveMessage() ).id != IdQuit )
	{
		
		if( m.id == IdStartProcessing
			|| m.id == IdMidiEvent
			|| m.id == IdVstSetParameter
			|| m.id == IdVstParameterEvents
			|| m.id == IdVstSetTempo)
		{
			_this->processMessage( m );
		}
		else if( m.id == IdChangeSharedMemoryKey )
		{
			_this->processMessage( m );
			_this->setShmIsValid( true );
		}
		else
		{
#ifndef NATIVE_LINUX_VST
			PostMessage( __MessageHwnd,
					WM_USER,
					static_cast<WPARAM>(GuiThreadMessage::ProcessPluginMessage),
					reinterpret_cast<LPARAM>(new message(m)));
#else
		_this->queueMessage( m );
#endif
		}
	}

	// notify GUI thread about shutdown
#ifndef NATIVE_LINUX_VST
	PostMessage( __MessageHwnd, WM_USER, static_cast<WPARAM>(GuiThreadMessage::ClosePlugin), 0 );

	return 0;
#else
	if (m.id == IdQuit)
	{
		_this->queueMessage( m );
	}

	return nullptr;
#endif
}


bool RemoteVstPlugin::setupMessageWindow()
{
#ifndef NATIVE_LINUX_VST
	HMODULE hInst = GetModuleHandle( nullptr );
	if( hInst == nullptr )
	{
		__plugin->debugMessage( "setupMessageWindow(): can't get "
							"module handle\n" );
		return false;
	}

	__MessageHwnd = CreateWindowEx( 0, "LVSL", "dummy",
						0, 0, 0, 0, 0, nullptr, nullptr,
								hInst, nullptr );
	// install GUI update timer
	SetTimer( __MessageHwnd, 1000, 50, nullptr );
#endif

	return true;
}



#ifndef NATIVE_LINUX_VST
DWORD WINAPI RemoteVstPlugin::guiEventLoop()
{
	MSG msg;
	while( GetMessage( &msg, nullptr, 0, 0 ) > 0 )
	{
		TranslateMessage( &msg );
		DispatchMessage( &msg );
	}

	return 0;
}
#else
void RemoteVstPlugin::guiEventLoop()
{
	struct timespec tim, tim2;
	tim.tv_sec = 0;
	tim.tv_nsec = 5000000;

	XEvent e;
	while(true)
	{
		//if (XQLength(m_display) > 0)
		if (m_display && XPending(m_display) > 0)
		{
			XNextEvent(m_display, &e);
		
			if (e.type == ClientMessage && static_cast<Atom>(e.xclient.data.l[0]) == m_wmDeleteMessage)
			{
				hideEditor();
			}
		}

		// needed by ZynAddSubFX UI
		if (__plugin->isInitialized())
		{
			__plugin->idle();
		}
		
		if(__plugin->isInitialized() && !__plugin->isProcessing() )
		{
			__plugin->processUIThreadMessages();
		}
		
		nanosleep(&tim, &tim2);
		
		if (m_shouldQuit) 
		{
			__plugin->hideEditor();
			break;
		}
	}
}
#endif // NATIVE_LINUX_VST


#ifndef NATIVE_LINUX_VST
LRESULT CALLBACK RemoteVstPlugin::wndProc( HWND hwnd, UINT uMsg,
						WPARAM wParam, LPARAM lParam )
{
	if( uMsg == WM_TIMER && __plugin->isInitialized() )
	{
		// give plugin some idle-time for GUI-update
		__plugin->idle();
		return 0;
	}
	else if( uMsg == WM_USER )
	{
		switch( static_cast<GuiThreadMessage>(wParam) )
		{
			case GuiThreadMessage::ProcessPluginMessage:
			{
				message * m = (message *) lParam;
				__plugin->queueMessage( *m );
				delete m;
				if( !__plugin->isProcessing() )
				{
					__plugin->processUIThreadMessages();
				}
				return 0;
			}

			case GuiThreadMessage::GiveIdle:
				__plugin->idle();
				return 0;

			case GuiThreadMessage::ClosePlugin:
				PostQuitMessage(0);
				return 0;

			default:
				break;
		}
	}
	else if( uMsg == WM_SYSCOMMAND && (wParam & 0xfff0) == SC_CLOSE )
	{
		__plugin->hideEditor();
		return 0;
	}

	return DefWindowProc( hwnd, uMsg, wParam, lParam );
}


#endif // NATIVE_LINUX_VST

} // namespace lmms


int main( int _argc, char * * _argv )
{
#ifndef LMMS_BUILD_WIN32
	// LMMS owns SIGINT: a terminal Ctrl-C must not kill this helper before
	// the parent can shut it down cleanly (that stalled the GUI shutdown).
	std::signal(SIGINT, SIG_IGN);
#endif
#ifdef LMMS_BUILD_LINUX
	// The remote plugin owns its own X11 window. If LMMS is killed with
	// SIGKILL, make sure the kernel terminates this process as well instead
	// of leaving an orphaned plugin window behind.
	prctl(PR_SET_PDEATHSIG, SIGTERM);
	if (getppid() == 1)
	{
		return 1;
	}
#endif

	using lmms::RemoteVstPlugin;

#ifdef SYNC_WITH_SHM_FIFO
	if( _argc < 4 )
#else
	if( _argc < 3 )
#endif
	{
		fprintf( stderr, "not enough arguments\n" );
		return -1;
	}

#ifndef LMMS_BUILD_WIN32
	const auto pollParentThread = lmms::PollParentThread{};
#endif

#ifndef NATIVE_LINUX_VST
	OleInitialize(nullptr);
#else
	XInitThreads();
#endif
#ifdef LMMS_BUILD_LINUX
#ifdef LMMS_HAVE_SCHED_H
	// try to set realtime-priority
	struct sched_param sparam;
	sparam.sched_priority = ( sched_get_priority_max( SCHED_FIFO ) +
				sched_get_priority_min( SCHED_FIFO ) ) / 2;
	sched_setscheduler( 0, SCHED_FIFO, &sparam );
#endif
#endif // LMMS_BUILD_LINUX

#ifdef LMMS_BUILD_WIN32
	if( !SetPriorityClass( GetCurrentProcess(), HIGH_PRIORITY_CLASS ) )
	{
		printf( "Notice: could not set high priority.\n" );
	}
#endif

#ifndef NATIVE_LINUX_VST
	HMODULE hInst = GetModuleHandle( nullptr );
	if( hInst == nullptr )
	{
		return -1;
	}

	WNDCLASS wc;
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = RemoteVstPlugin::wndProc;
	wc.cbClsExtra = 0;
	wc.cbWndExtra = 0;
	wc.hInstance = hInst;
	wc.hIcon = LoadIcon( nullptr, IDI_APPLICATION );
	wc.hCursor = LoadCursor( nullptr, IDC_ARROW );
	wc.hbrBackground = nullptr;
	wc.lpszMenuName = nullptr;
	wc.lpszClassName = "LVSL";

	if( !RegisterClass( &wc ) )
	{
		return -1;
	}

#endif
	bool skipInit = false;
	{
	#ifdef SYNC_WITH_SHM_FIFO
		int embedMethodIndex = 3;
	#else
		int embedMethodIndex = 2;
	#endif
		std::string embedMethod = _argv[embedMethodIndex];
		if( embedMethodIndex + 1 < _argc )
		{
			skipInit = _argv[embedMethodIndex+1][0] != '0';
		}

		if ( embedMethod == "none" )
		{
			std::cerr << "Starting detached." << std::endl;
			EMBED = EMBED_X11 = EMBED_WIN32 = HEADLESS = false;
		}
		else if ( embedMethod == "win32" )
		{
			std::cerr << "Starting using Win32-native embedding." << std::endl;
			EMBED = EMBED_WIN32 = true; EMBED_X11 = HEADLESS = false;
		}
		else if ( embedMethod == "qt" )
		{
			std::cerr << "Starting using Qt-native embedding." << std::endl;
			EMBED = true; EMBED_X11 = EMBED_WIN32 = HEADLESS = false;
		}
		else if ( embedMethod == "xembed" )
		{
			std::cerr << "Starting using X11Embed protocol." << std::endl;
			EMBED = EMBED_X11 = true; EMBED_WIN32 = HEADLESS = false;
		}
		else if ( embedMethod == "headless" )
		{
			std::cerr << "Starting without UI." << std::endl;
			HEADLESS = true; EMBED = EMBED_X11 = EMBED_WIN32 = false;
		}
		else
		{
			std::cerr << "Unknown embed method " << embedMethod << ". Starting detached instead." << std::endl;
			EMBED = EMBED_X11 = EMBED_WIN32 = HEADLESS = false;
		}
	}

#ifdef NATIVE_LINUX_VST
	if (EMBED)
	{
		std::cerr << "Native linux VST works only without embedding." << std::endl;
	}
#endif
	
	// constructor automatically will process messages until it receives
	// a IdVstLoadPlugin message and processes it
#ifdef SYNC_WITH_SHM_FIFO
	__plugin = new RemoteVstPlugin( _argv[1], _argv[2], skipInit );
#else
	__plugin = new RemoteVstPlugin( _argv[1], skipInit );
#endif

	if( __plugin->isInitialized() )
	{
		if( RemoteVstPlugin::setupMessageWindow() == false )
		{
			return -1;
		}
#ifndef NATIVE_LINUX_VST
		if( CreateThread( nullptr, 0, RemoteVstPlugin::processingThread,
						__plugin, 0, nullptr ) == nullptr )
#else
		int err = 0;
		err = pthread_create(&__processingThreadId, nullptr, &RemoteVstPlugin::processingThread, __plugin);
		if (err != 0)
#endif
		{
			__plugin->debugMessage( "could not create "
							"processingThread\n" );
			return -1;
		}

		__plugin->guiEventLoop();
#ifdef NATIVE_LINUX_VST
		pthread_join(__processingThreadId, nullptr);
#endif
	}

	delete __plugin;
#ifndef NATIVE_LINUX_VST
	OleUninitialize();
#endif
	return 0;
}
