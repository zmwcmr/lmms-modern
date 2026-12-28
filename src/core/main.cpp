/*
 * main.cpp - just main.cpp which is starting up app...
 *
 * Copyright (c) 2004-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
 * Copyright (c) 2012-2013 Paul Giblock    <p/at/pgiblock.net>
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

#include "lmmsconfig.h"
#include "lmmsversion.h"
#include "versioninfo.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QLocale>
#include <QScreen>
#include <QTimer>
#include <QTranslator>
#include <QApplication>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QFile>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>

#ifdef LMMS_BUILD_WIN32
#include <windows.h>
#endif

#ifdef LMMS_HAVE_PROCESS_H
#include <process.h>
#endif

#ifdef LMMS_HAVE_UNISTD_H
#include <unistd.h>
#endif

#ifdef LMMS_HAVE_SYS_PRCTL_H
#include <sys/prctl.h>
#endif

#include <csignal>  // To register the signal handler
#include <cmath>
#include <cstdio>   // For snprintf in the crash handler

#if defined(__has_include)
#	if __has_include(<execinfo.h>) && __has_include(<unistd.h>)
#		define LMMS_HAVE_EXECINFO 1
#		include <execinfo.h>
#		include <unistd.h>
#	endif
#endif

#include "MainApplication.h"
#include "ConfigManager.h"
#include "DataFile.h"
#include "NotePlayHandle.h"
#include "embed.h"
#include "Engine.h"
#include "HeadlessXServer.h"
#include "GuiApplication.h"
#include "Hardware.h"
#include "ImportFilter.h"
#include "MainWindow.h"
#include "MixHelpers.h"
#include "OutputSettings.h"
#include "PluginScanNotifier.h"
#include "ProjectRenderer.h"
#include "RenderManager.h"
#include "Song.h"
#include "UiScale.h"

#ifdef LMMS_DEBUG_FPE
#include <fenv.h> // For feenableexcept
#include <execinfo.h> // For backtrace and backtrace_symbols_fd
#include <unistd.h> // For STDERR_FILENO
#endif


#ifdef LMMS_DEBUG_FPE
void sigfpeHandler(int signum)
{

	// Get a back trace
	void *array[10];
	size_t size;

	// get void*'s for all entries on the stack
	size = backtrace(array, 10);

	backtrace_symbols_fd(array, size, STDERR_FILENO);

	// cleanup and close up stuff here
	// terminate program

	exit(signum);
}
#endif


#ifdef LMMS_HAVE_EXECINFO
// Print a backtrace for fatal signals (assertions call abort(), which raises
// SIGABRT). This makes crashes visible in the journal even when LMMS was not
// started from a debugger.
static volatile std::sig_atomic_t inCrashHandler = 0;

// write() is marked warn_unused_result in newer glibc versions and may write
// fewer bytes than requested; keep the crash handler's output reliable without
// tripping -Werror=unused-result.
static void writeToStderr( const char * text, size_t length )
{
	while( length > 0 )
	{
		const ssize_t written = write( STDERR_FILENO, text, length );
		if( written <= 0 )
		{
			return;
		}
		text += written;
		length -= static_cast<size_t>( written );
	}
}

static const char * signalName( int sig )
{
	switch( sig )
	{
		case SIGABRT: return "SIGABRT";
		case SIGSEGV: return "SIGSEGV";
#ifdef SIGBUS
		case SIGBUS:  return "SIGBUS";
#endif
		case SIGILL:  return "SIGILL";
		case SIGFPE:  return "SIGFPE";
		default:      return "signal";
	}
}

static void crashHandler( int sig )
{
	// Avoid recursing if another fatal signal arrives while handling this one
	if( inCrashHandler )
	{
		_exit( 128 + sig );
	}
	inCrashHandler = 1;

	char header[128];
	const int headerLength = std::snprintf( header, sizeof( header ),
		"\n*** LMMS received %s (%d) - backtrace:\n", signalName( sig ), sig );
	if( headerLength > 0 )
	{
		const size_t n = static_cast<size_t>( headerLength ) < sizeof( header )
			? static_cast<size_t>( headerLength )
			: sizeof( header ) - 1;
		writeToStderr( header, n );
	}

	void * frames[64];
	const int frameCount = backtrace( frames, 64 );
	backtrace_symbols_fd( frames, frameCount, STDERR_FILENO );

	static const char tip[] =
		"*** tip: resolve <lmms>(+0x...) frames with: "
		"addr2line -f -C -e <lmms-binary> 0x<offset>\n";
	writeToStderr( tip, sizeof( tip ) - 1 );
	writeToStderr( "*** end of backtrace\n", sizeof( "*** end of backtrace\n" ) - 1 );

	// Restore the default handler and re-raise so the exit status and core
	// dump behaviour stay the same as without the handler.
	std::signal( sig, SIG_DFL );
	std::raise( sig );
}

static void installCrashHandler()
{
	std::signal( SIGABRT, crashHandler );
	std::signal( SIGSEGV, crashHandler );
#ifdef SIGBUS
	std::signal( SIGBUS, crashHandler );
#endif
	std::signal( SIGILL, crashHandler );
	std::signal( SIGFPE, crashHandler );
}
#endif // LMMS_HAVE_EXECINFO

static inline QString baseName( const QString & file )
{
	return QFileInfo( file ).absolutePath() + "/" +
			QFileInfo( file ).completeBaseName();
}


#ifdef LMMS_BUILD_WIN32
// Workaround for old MinGW
#ifdef __MINGW32__
extern "C" _CRTIMP errno_t __cdecl freopen_s(FILE** _File,
	const char *_Filename, const char *_Mode, FILE *_Stream);
#endif

// For qInstallMessageHandler
void consoleMessageHandler(QtMsgType type,
	const QMessageLogContext &context, const QString &msg)
{
    QByteArray localMsg = msg.toLocal8Bit();
    fprintf(stderr, "%s\n", localMsg.constData());
}
#endif // LMMS_BUILD_WIN32


inline void loadTranslation( const QString & tname,
	const QString & dir = lmms::ConfigManager::inst()->localeDir() )
{
	auto t = new QTranslator(QCoreApplication::instance());
	QString name = tname + ".qm";

	if (t->load(name, dir))
	{
		QCoreApplication::instance()->installTranslator(t);
	}
}




void printVersion( char *executableName )
{
	printf("LMMS %s\n(%s %s, Qt %s, %s)\n\n"
		"Build options:\n%s\n\n"
		"Copyright (c) %s\n\n"
		"This program is free software; you can redistribute it and/or\n"
		"modify it under the terms of the GNU General Public\n"
		"License as published by the Free Software Foundation; either\n"
		"version 2 of the License, or (at your option) any later version.\n\n"
		"Try \"%s --help\" for more information.\n\n", LMMS_VERSION,
		LMMS_BUILDCONF_PLATFORM, LMMS_BUILDCONF_MACHINE, QT_VERSION_STR, LMMS_BUILDCONF_COMPILER_VERSION, LMMS_BUILD_OPTIONS,
		LMMS_PROJECT_COPYRIGHT, executableName);
}




void printHelp()
{
	printf( "LMMS %s\n"
		"Copyright (c) %s\n\n"
		"Usage: lmms [global options...] [<action> [action parameters...]]\n\n"
		"Actions:\n"
		"  <no action> [options...] [<project>]  Start LMMS in normal GUI mode\n"
		"  dump <in>                             Dump XML of compressed file <in>\n"
		"  compress <in>                         Compress file <in>\n"
		"  render <project> [options...]         Render given project file\n"
		"  rendertracks <project> [options...]   Render each track to a different file\n"
		"  upgrade <in> [out]                    Upgrade file <in> and save as <out>\n"
		"                                        Standard out is used if no output file\n"
		"                                        is specified\n"
		"  makebundle <in> [out]                 Make a project bundle from the project\n"
		"                                        file <in> saving the resulting bundle\n"
		"                                        as <out>\n"
		"\nGlobal options:\n"
		"      --allowroot                Bypass root user startup check (use with\n"
		"          caution).\n"
		"  -c, --config <configfile>      Get the configuration from <configfile>\n"
		"  -h, --help                     Show this usage information and exit.\n"
		"  -v, --version                  Show version information and exit.\n"
		"\nOptions if no action is given:\n"
		"      --geometry <geometry>      Specify the size and position of\n"
		"          the main window\n"
		"          geometry is <xsizexysize+xoffset+yoffsety>.\n"
		"      --import <in> [-e]         Import MIDI or Hydrogen file <in>.\n"
		"          If -e is specified lmms exits after importing the file.\n"
		"\nOptions for \"render\" and \"rendertracks\":\n"
		"  -a, --float                    Use 32bit float bit depth\n"
		"  -b, --bitrate <bitrate>        Specify output bitrate in KBit/s\n"
		"          Default: 160.\n"
		"  -f, --format <format>         Specify format of render-output where\n"
		"          Format is either 'wav', 'flac', 'ogg' or 'mp3'.\n"
		"  -l, --loop                     Render as a loop\n"
		"  -m, --mode                     Stereo mode used for MP3 export\n"
		"          Possible values: s, j, m\n"
		"            s: Stereo\n"
		"            j: Joint Stereo\n"
		"            m: Mono\n"
		"          Default: j\n"
		"  -o, --output <path>            Render into <path>\n"
		"          For \"render\", provide a file path\n"
		"          For \"rendertracks\", provide a directory path\n"
		"          If not specified, render will overwrite the input file\n"
		"          For \"rendertracks\", this might be required\n"
		"  -p, --profile <out>            Dump profiling information to file <out>\n"
		"  -s, --samplerate <samplerate>  Specify output samplerate in Hz\n"
		"          Range: 44100 (default) to 192000\n"
		"          Possible values: 1, 2, 4, 8\n"
		"          Default: 2\n\n",
		LMMS_VERSION, LMMS_PROJECT_COPYRIGHT );
}




void fileCheck( QString &file )
{
	QFileInfo fileToCheck( file );

	if( !fileToCheck.size() )
	{
		printf( "The file %s does not have any content.\n",
				file.toUtf8().constData() );
		exit( EXIT_FAILURE );
	}
	else if( fileToCheck.isDir() )
	{
		printf( "%s is a directory.\n",
				file.toUtf8().constData() );
		exit( EXIT_FAILURE );
	}
}

int usageError(const QString& message)
{
	qCritical().noquote() << QString("\n%1.\n\nTry \"%2 --help\" for more information.\n\n")
				   .arg( message ).arg( qApp->arguments()[0] );
	return EXIT_FAILURE;
}

int noInputFileError()
{
	return usageError( "No input file specified" );
}


namespace
{

// A desktop's default font size is not a text scaling preference: GNOME's
// default, for example, is 11 pt rather than LMMS's 9 pt design baseline.
// Read the explicit accessibility multiplier where it is available.
double desktopTextScale()
{
#if defined(Q_OS_WIN)
	// Win32 controls do not generally follow the Windows accessibility text
	// size. Read the current user setting; missing keys mean the default 100%.
	QSettings accessibility("HKEY_CURRENT_USER\\Software\\Microsoft\\Accessibility", QSettings::NativeFormat);
	bool valid = false;
	const int percent = accessibility.value("TextScaleFactor", 100).toInt(&valid);
	return valid && percent > 0 ? qBound(1.0, percent / 100.0, 2.0) : 1.0;
#elif defined(Q_OS_LINUX)
	const auto desktops = qgetenv("XDG_CURRENT_DESKTOP").toUpper().split(':');
	const bool cinnamon = desktops.contains("X-CINNAMON") || desktops.contains("CINNAMON");
	if (desktops.contains("GNOME") || cinnamon)
	{
		const auto gsettings = QStandardPaths::findExecutable("gsettings");
		if (gsettings.isEmpty()) { return 1.0; }
		QProcess settings;
		const QString schema = cinnamon ? "org.cinnamon.desktop.interface" : "org.gnome.desktop.interface";
		settings.start(gsettings, {"get", schema, "text-scaling-factor"});
		if (!settings.waitForStarted(1000)) { return 1.0; }
		if (!settings.waitForFinished(2000))
		{
			settings.kill();
			settings.waitForFinished();
			return 1.0;
		}
		if (settings.exitStatus() != QProcess::NormalExit || settings.exitCode() != 0) { return 1.0; }
		bool valid = false;
		const double scale = settings.readAllStandardOutput().trimmed().toDouble(&valid);
		if (valid && std::isfinite(scale) && scale > 0.0) { return qBound(0.5, scale, 2.0); }
	}
#endif
	return 1.0;
}

bool runningOnWayland()
{
	const auto platform = qgetenv("QT_QPA_PLATFORM");
	if (!platform.isEmpty()) { return platform.contains("wayland"); }
	return !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
}

bool prepareFontUiScale(int uiScalePercent, bool& scaleWasSet, QByteArray& originalScale)
{
	scaleWasSet = qEnvironmentVariableIsSet("QT_SCALE_FACTOR");
	originalScale = qgetenv("QT_SCALE_FACTOR");

	// A Wayland compositor presents every window at its own buffer scale; an
	// extra factor on the device pixel ratio leaves half-pixel seams (trails
	// behind moved windows, dark lines around menus and frames). Native Wayland
	// therefore keeps the interface at 100 % and relies on the desktop scale.
	if (runningOnWayland()) { return true; }

	double existingScale = 1.0;
	if (scaleWasSet && !originalScale.isEmpty())
	{
		bool valid = false;
		existingScale = originalScale.toDouble(&valid);
		if (!valid || !std::isfinite(existingScale) || existingScale <= 0.0) { return false; }
	}
	const double requested = uiScalePercent > 0 ? uiScalePercent / 100.0 : desktopTextScale();
	return qputenv("QT_SCALE_FACTOR", QByteArray::number(existingScale * requested, 'g', 12));
}

} // namespace

int main( int argc, char * * argv )
{
	using namespace lmms;

#ifdef LMMS_HAVE_EXECINFO
	installCrashHandler();
#endif

	bool coreOnly = false;
	bool fullscreen = true;
	bool exitAfterImport = false;
	bool allowRoot = false;
	bool renderLoop = false;
	bool renderTracks = false;
	QString fileToLoad, fileToImport, renderOut, profilerOutputFile, configFile;
	QString startupConfigOverride;

	// first of two command-line parsing stages
	for (int i = 1; i < argc; ++i)
	{
		QString arg = argv[i];

		if (arg == "--help" || arg == "-h")
		{
			printHelp();
			return EXIT_SUCCESS;
		}
		else if (arg == "--version" || arg == "-v")
		{
			printVersion(argv[0]);
			return EXIT_SUCCESS;
		}
		else if (arg == "render" || arg == "--render" || arg == "-r" )
		{
			coreOnly = true;
		}
		else if (arg == "rendertracks" || arg == "--rendertracks")
		{
			coreOnly = true;
			renderTracks = true;
		}
		else if (arg == "--allowroot")
		{
			allowRoot = true;
		}
		else if ((arg == "--config" || arg == "-c") && i + 1 < argc)
		{
			startupConfigOverride = QString::fromLocal8Bit(argv[++i]);
		}
		else if (arg == "--geometry" || arg == "-geometry")
		{
			if (arg == "--geometry") { argv[i]++; } // Delete the first "-" so Qt recognize the option
			// option -geometry is filtered by Qt later,
			// so we need to check its presence now to
			// determine, if the application should run in
			// fullscreen mode (default, no -geometry given).
			fullscreen = false;
		}
	}

#ifdef LMMS_DEBUG_FPE
	// Enable exceptions for certain floating point results
	// FE_UNDERFLOW is disabled for the time being
	feenableexcept( FE_INVALID   |
			FE_DIVBYZERO |
			FE_OVERFLOW  /*|
			FE_UNDERFLOW*/);

	// Install the trap handler
	// register signal SIGFPE and signal handler
	signal(SIGFPE, sigfpeHandler);
#endif
	signal(SIGINT, gui::GuiApplication::sigintHandler);

#ifdef LMMS_BUILD_WIN32
	// Don't touch redirected streams here
	// GetStdHandle should be called before AttachConsole
	HANDLE hStdIn = GetStdHandle(STD_INPUT_HANDLE);
	HANDLE hStdOut = GetStdHandle(STD_OUTPUT_HANDLE);
	HANDLE hStdErr = GetStdHandle(STD_ERROR_HANDLE);
	FILE *fIn, *fOut, *fErr;
	// Enable console output if available
	if (AttachConsole(ATTACH_PARENT_PROCESS))
	{
		if (!hStdIn)
		{
			freopen_s(&fIn, "CONIN$", "r", stdin);
		}
		if (!hStdOut)
		{
			freopen_s(&fOut, "CONOUT$", "w", stdout);
		}
		if (!hStdErr)
		{
			freopen_s(&fErr, "CONOUT$", "w", stderr);
		}
	}
	// Make Qt's debug message handlers work
	qInstallMessageHandler(consoleMessageHandler);
#endif

#if defined(LMMS_HAVE_SYS_PRCTL_H) && defined(PR_SET_CHILD_SUBREAPER)
	// Set the "child subreaper" attribute so that plugin child processes remain as lmms'
	// children even when some wrapper process exits, as it may happen with wine
	if (prctl(PR_SET_CHILD_SUBREAPER, 1))
	{
		perror("prctl(PR_SET_CHILD_SUBREAPER)");
	}
#endif

	// initialize memory managers
	NotePlayHandleManager::init();

	// initialize RNG
	srand( getpid() + time( 0 ) );

	disableDenormals();

#if !defined(LMMS_BUILD_WIN32) && !defined(LMMS_BUILD_HAIKU)
	if ( ( getuid() == 0 || geteuid() == 0 ) && !allowRoot )
	{
		printf( "LMMS cannot be run as root.\nUse \"--allowroot\" to override.\n\n" );
		return EXIT_FAILURE;
	}
#endif

#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
	// High-DPI scaling is always enabled in Qt >= 6.0
	QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	// Qt 5 renders QIcon pixmaps at 1x unless this is set, and the window
	// compositor then upscales them on HiDPI screens, which makes all icons
	// look blurry even when they are SVGs. In Qt >= 6.0 this is always on.
	QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
	bool scaleWasSet = false;
	QByteArray originalScale;
	QString executable = QString::fromLocal8Bit(argv[0]);
	#ifdef LMMS_BUILD_WIN32
	wchar_t executableBuffer[32768];
	const auto executableLength = GetModuleFileNameW(nullptr, executableBuffer, 32768);
	if (executableLength > 0 && executableLength < 32768)
	{
		executable = QString::fromWCharArray(executableBuffer, static_cast<int>(executableLength));
	}
	#endif
	if (!executable.contains('/') && !executable.contains('\\'))
	{
		executable = QStandardPaths::findExecutable(executable);
	}
	const auto canonicalExecutable = QFileInfo(executable).canonicalFilePath();
	if (!canonicalExecutable.isEmpty()) { executable = canonicalExecutable; }
	const QString startupConfig =
		gui::startupConfigPath(executable, startupConfigOverride);
	int uiScalePercent = gui::readUiScalePercent(startupConfig);
	bool validScaleOverride = false;
	const int scaleOverride = qgetenv("LMMS_UI_SCALE_PERCENT").toInt(&validScaleOverride);
	if (validScaleOverride && (scaleOverride == 0 || (scaleOverride >= 50 && scaleOverride <= 200)))
	{
		uiScalePercent = scaleOverride;
	}
	// Plugin GUIs read this at startup (and child plugin processes inherit it).
	if (!qEnvironmentVariableIsSet("LMMS_PLUGIN_UI_SCALE"))
	{
		const int pluginScalePercent =
			gui::readPluginUiScalePercent(startupConfig);
		if (pluginScalePercent > 0)
		{
			qputenv("LMMS_PLUGIN_UI_SCALE",
				QByteArray::number(pluginScalePercent / 100.0));
		}
	}
	const bool fontScaleHandledByUi = !coreOnly
		&& prepareFontUiScale(uiScalePercent, scaleWasSet, originalScale);

	QCoreApplication * app = coreOnly ?
			new QCoreApplication( argc, argv ) :
					new gui::MainApplication(argc, argv);
	if (fontScaleHandledByUi)
	{
		// Qt has cached the scale. Do not impose it again on external plugins
		// or other child processes launched by LMMS.
		if (scaleWasSet) { qputenv("QT_SCALE_FACTOR", originalScale); }
		else { qunsetenv("QT_SCALE_FACTOR"); }
	}

	OutputSettings os(44100, 160, OutputSettings::BitDepth::Depth16Bit, OutputSettings::StereoMode::JointStereo);
	ProjectRenderer::ExportFileFormat eff = ProjectRenderer::ExportFileFormat::Wave;

	// second of two command-line parsing stages
	for( int i = 1; i < argc; ++i )
	{
		QString arg = argv[i];

		if (arg == "upgrade" || arg == "--upgrade" || arg  == "-u")
		{
			++i;

			if( i == argc )
			{
				return noInputFileError();
			}


			DataFile dataFile( QString::fromLocal8Bit( argv[i] ) );
			if (dataFile.type() == DataFile::Type::Unknown || dataFile.content().isNull())
			{
				qWarning("Cannot upgrade an invalid input file.");
				return EXIT_FAILURE;
			}

			if( argc > i+1 ) // output file specified
			{
				return dataFile.writeFile(QString::fromLocal8Bit(argv[i+1])) ? EXIT_SUCCESS : EXIT_FAILURE;
			}
			else // no output file specified; use stdout
			{
				QTextStream ts( stdout );
				dataFile.write( ts );
				fflush( stdout );
			}

			return EXIT_SUCCESS;
		}
		else if (arg == "makebundle")
		{
			++i;

			if (i == argc)
			{
				return noInputFileError();
			}

			DataFile dataFile(QString::fromLocal8Bit(argv[i]));
			if (dataFile.type() == DataFile::Type::Unknown || dataFile.content().isNull())
			{
				qWarning("Cannot bundle an invalid input file.");
				return EXIT_FAILURE;
			}

			if (argc > i+1) // Project bundle file name given
			{
				printf("Making bundle\n");
				return dataFile.writeFile(QString::fromLocal8Bit(argv[i+1]), true) ? EXIT_SUCCESS : EXIT_FAILURE;
			}
			else
			{
				return usageError("No project bundle name given");
			}
		}
		else if( arg == "--allowroot" )
		{
			// Ignore, processed earlier
#ifdef LMMS_BUILD_WIN32
			if( allowRoot )
			{
				printf( "\nOption \"--allowroot\" will be ignored on this platform.\n\n" );
			}
#endif

		}
		else if( arg == "dump" || arg == "--dump" || arg  == "-d" )
		{
			++i;

			if( i == argc )
			{
				return noInputFileError();
			}


			QFile f( QString::fromLocal8Bit( argv[i] ) );
			f.open( QIODevice::ReadOnly );
			const auto d = uncompressProject(f.readAll());
			if (d.isEmpty()) { return EXIT_FAILURE; }
			printf("%s\n", d.constData());

			return EXIT_SUCCESS;
		}
		else if( arg == "compress" || arg == "--compress" )
		{
			++i;

			if( i == argc )
			{
				return noInputFileError();
			}

			QFile f( QString::fromLocal8Bit( argv[i] ) );
			f.open( QIODevice::ReadOnly );
			QByteArray d = qCompress( f.readAll() ) ;
			fwrite( d.constData(), sizeof(char), d.size(), stdout );

			return EXIT_SUCCESS;
		}
		else if( arg == "render" || arg == "--render" || arg == "-r" ||
			arg == "rendertracks" || arg == "--rendertracks" )
		{
			++i;

			if( i == argc )
			{
				return noInputFileError();
			}


			fileToLoad = QString::fromLocal8Bit( argv[i] );
			renderOut = fileToLoad;
		}
		else if( arg == "--loop" || arg == "-l" )
		{
			renderLoop = true;
		}
		else if( arg == "--output" || arg == "-o" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No output file specified" );
			}


			renderOut = QString::fromLocal8Bit( argv[i] );
		}
		else if( arg == "--format" || arg == "-f" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No output format specified" );
			}


			const QString ext = QString( argv[i] );

			if( ext == "wav" )
			{
				eff = ProjectRenderer::ExportFileFormat::Wave;
			}
#ifdef LMMS_HAVE_OGGVORBIS
			else if( ext == "ogg" )
			{
				eff = ProjectRenderer::ExportFileFormat::Ogg;
			}
#endif
#ifdef LMMS_HAVE_MP3LAME
			else if( ext == "mp3" )
			{
				eff = ProjectRenderer::ExportFileFormat::MP3;
			}
#endif
			else if (ext == "flac")
			{
				eff = ProjectRenderer::ExportFileFormat::Flac;
			}
			else
			{
				return usageError( QString( "Invalid output format %1" ).arg( argv[i] ) );
			}
		}
		else if( arg == "--samplerate" || arg == "-s" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No samplerate specified" );
			}


			sample_rate_t sr = QString( argv[i] ).toUInt();
			if( sr >= 44100 && sr <= 192000 )
			{
				os.setSampleRate(sr);
			}
			else
			{
				return usageError( QString( "Invalid samplerate %1" ).arg( argv[i] ) );
			}
		}
		else if( arg == "--bitrate" || arg == "-b" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No bitrate specified" );
			}


			int br = QString( argv[i] ).toUInt();

			if( br >= 64 && br <= 384 )
			{
				os.setBitrate(br);
			}
			else
			{
				return usageError( QString( "Invalid bitrate %1" ).arg( argv[i] ) );
			}
		}
		else if( arg == "--mode" || arg == "-m" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No stereo mode specified" );
			}

			QString const mode( argv[i] );

			if( mode == "s" )
			{
				os.setStereoMode(OutputSettings::StereoMode::Stereo);
			}
			else if( mode == "j" )
			{
				os.setStereoMode(OutputSettings::StereoMode::JointStereo);
			}
			else if( mode == "m" )
			{
				os.setStereoMode(OutputSettings::StereoMode::Mono);
			}
			else
			{
				return usageError( QString( "Invalid stereo mode %1" ).arg( argv[i] ) );
			}
		}
		else if( arg =="--float" || arg == "-a" )
		{
			os.setBitDepth(OutputSettings::BitDepth::Depth32Bit);
		}
		else if( arg == "--import" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No file specified for importing" );
			}

			fileToImport = QString::fromLocal8Bit( argv[i] );

			// exit after import? (only for debugging)
			if( QString( argv[i + 1] ) == "-e" )
			{
				exitAfterImport = true;
				++i;
			}
		}
		else if( arg == "--profile" || arg == "-p" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No profile specified" );
			}


			profilerOutputFile = QString::fromLocal8Bit( argv[i] );
		}
		else if( arg == "--config" || arg == "-c" )
		{
			++i;

			if( i == argc )
			{
				return usageError( "No configuration file specified" );
			}

			configFile = QString::fromLocal8Bit( argv[i] );
		}
		else
		{
			if( argv[i][0] == '-' )
			{
				return usageError( QString( "Invalid option %1" ).arg( argv[i] ) );
			}
			fileToLoad = QString::fromLocal8Bit( argv[i] );
		}
	}

	// Test file argument before continuing
	if( !fileToLoad.isEmpty() )
	{
		fileCheck( fileToLoad );
	}
	else if( !fileToImport.isEmpty() )
	{
		fileCheck( fileToImport );
	}

	ConfigManager::inst()->loadConfigFile(configFile);

	// set language
	QString pos = ConfigManager::inst()->value( "app", "language" );
	if( pos.isEmpty() )
	{
		pos = QLocale::system().name().left( 2 );
	}

	// load actual translation for LMMS
	loadTranslation( pos );

	// load translation for Qt-widgets/-dialogs
#ifdef QT_TRANSLATIONS_DIR
	// load from the original path first
	loadTranslation(QString("qt_") + pos, QT_TRANSLATIONS_DIR);
#endif
	// override it with bundled/custom one, if exists
	loadTranslation(QString("qt_") + pos, ConfigManager::inst()->localeDir());

#if _POSIX_C_SOURCE >= 1 || _XOPEN_SOURCE || _POSIX_SOURCE
	struct sigaction sa;
	sa.sa_handler = SIG_IGN;
	sa.sa_flags = SA_SIGINFO;
	if ( sigemptyset( &sa.sa_mask ) )
	{
		fprintf( stderr, "Signal initialization failed.\n" );
	}
	if ( sigaction( SIGPIPE, &sa, nullptr ) )
	{
		fprintf( stderr, "Signal initialization failed.\n" );
	}
#endif

	// The render runs asynchronously and the plugins keep their X connection until teardown.
	std::unique_ptr<HeadlessXServer> headlessXServer;
	bool destroyEngine = false;
	RenderManager* renderManager = nullptr;

	// if we have an output file for rendering, just render the song
	// without starting the GUI
	if( !renderOut.isEmpty() )
	{
		// VST2/JUCE plugins open an X display even for headless rendering.
		headlessXServer = std::make_unique<HeadlessXServer>();
		QString headlessXError;
		if( !headlessXServer->ensureForProject( fileToLoad, &headlessXError ) )
		{
			fprintf( stderr, "%s\n", qPrintable( headlessXError ) );
			exit( EXIT_FAILURE );
		}

		Engine::init( true );
		destroyEngine = true;

		printf( "Loading project...\n" );
		Engine::getSong()->loadProject( fileToLoad );
		if( Engine::getSong()->isEmpty() )
		{
			printf("The project %s is empty, aborting!\n", fileToLoad.toUtf8().constData() );
			exit( EXIT_FAILURE );
		}
		printf( "Done\n" );

		Engine::getSong()->setExportLoop( renderLoop );

		// when rendering multiple tracks, renderOut is a directory
		// otherwise, it is a file, so we need to append the file extension
		if ( !renderTracks )
		{
			renderOut = baseName( renderOut ) +
				ProjectRenderer::getFileExtensionFromFormat(eff);
		}

		// create renderer
		renderManager = new RenderManager(os, eff, renderOut);
		QCoreApplication::instance()->connect( renderManager,
				SIGNAL(finished()), SLOT(quit()));

		// timer for progress-updates
		auto t = new QTimer(renderManager);
		renderManager->connect( t, SIGNAL(timeout()),
				SLOT(updateConsoleProgress()));
		t->start( 200 );

		if( profilerOutputFile.isEmpty() == false )
		{
			Engine::audioEngine()->profiler().setOutputFile( profilerOutputFile );
		}

		// start now!
		if ( renderTracks )
		{
			renderManager->renderTracks();
		}
		else
		{
			renderManager->renderProject();
		}
	}
	else // otherwise, start the GUI
	{
		using namespace lmms::gui;

		new GuiApplication(fontScaleHandledByUi);
		if (qEnvironmentVariableIsSet("LMMS_UI_SCALE_DIAGNOSTICS"))
		{
			const auto* screen = QGuiApplication::primaryScreen();
			const auto dpr = QByteArray::number(screen ? screen->devicePixelRatio() : 0.0, 'g', 6);
			const auto scaleEnv = qEnvironmentVariableIsSet("QT_SCALE_FACTOR")
				? qgetenv("QT_SCALE_FACTOR") : QByteArray("<unset>");
			std::fprintf(stderr, "LMMS UI scale: unified=%d dpr=%s font_px=%d env=%s\n",
				fontScaleHandledByUi, dpr.constData(),
				QApplication::font().pixelSize(), scaleEnv.constData());
			std::fflush(stderr);
		}

		// re-intialize RNG - shared libraries might have srand() or
		// srandom() calls in their init procedure
		srand( getpid() + time( 0 ) );

		// recover a file?
		QString recoveryFile = ConfigManager::inst()->recoveryFile();

		bool recoveryFilePresent = QFileInfo( recoveryFile ).exists() &&
				QFileInfo( recoveryFile ).isFile();
		bool autoSaveEnabled =
			ConfigManager::inst()->value( "ui", "enableautosave" ).toInt();
		if( recoveryFilePresent )
		{
			QMessageBox mb;
			mb.setWindowTitle( MainWindow::tr( "Project recovery" ) );
			mb.setText( QString(
				"<html>"
				"<p style=\"margin-left:6\">%1</p>"
				"<table cellpadding=\"3\">"
				"  <tr>"
				"    <td><b>%2</b></td>"
				"    <td>%3</td>"
				"  </tr>"
				"  <tr>"
				"    <td><b>%4</b></td>"
				"    <td>%5</td>"
				"  </tr>"
				"</table>"
				"</html>" ).arg(
				MainWindow::tr( "There is a recovery file present. "
					"It looks like the last session did not end "
					"properly or another instance of LMMS is "
					"already running. Do you want to recover the "
					"project of this session?" ),
				MainWindow::tr( "Recover" ),
				MainWindow::tr( "Recover the file. Please don't run "
					"multiple instances of LMMS when you do this." ),
				MainWindow::tr( "Discard" ),
				MainWindow::tr( "Launch a default session and delete "
					"the restored files. This is not reversible." )
							) );

			mb.setIcon( QMessageBox::Warning );
			mb.setWindowIcon( embed::getIconPixmap( "icon_small" ) );
			mb.setWindowFlags( Qt::WindowCloseButtonHint );

			// setting all buttons to the same roles allows us
			// to have a custom layout
			auto discard = mb.addButton(MainWindow::tr("Discard"), QMessageBox::AcceptRole);
			auto recover = mb.addButton(MainWindow::tr("Recover"), QMessageBox::AcceptRole);

			// have a hidden exit button
			auto exit = mb.addButton("", QMessageBox::RejectRole);
			exit->setVisible(false);

			// set icons
			recover->setIcon( embed::getIconPixmap( "recover" ) );
			discard->setIcon( embed::getIconPixmap( "discard" ) );

			mb.setDefaultButton( recover );
			mb.setEscapeButton( exit );

			mb.exec();
			if( mb.clickedButton() == discard )
			{
				getGUI()->mainWindow()->sessionCleanup();
			}
			else if( mb.clickedButton() == recover ) // Recover
			{
				fileToLoad = recoveryFile;
				getGUI()->mainWindow()->setSession( MainWindow::SessionState::Recover );
			}
			else // Exit
			{
				return EXIT_SUCCESS;
			}
		}

		// first show the Main Window and then try to load given file

		// [Settel] workaround: showMaximized() doesn't work with
		// FVWM2 unless the window is already visible -> show() first.
		auto* mainWindow = getGUI()->mainWindow();
		mainWindow->show();
		if( fullscreen )
		{
			// Let the window manager map the window before requesting the
			// maximized state. Then wait until the compositor has actually
			// applied the new geometry. Without this, Qt may report the
			// window as maximized while it still has its pre-maximize size,
			// and the project below would restore its sub-window layout
			// against the wrong workspace size.
			QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
			mainWindow->showMaximized();

			const auto available = mainWindow->screen()->availableGeometry();
			const auto minWidth = available.width() * 4 / 5;
			const auto minHeight = available.height() * 4 / 5;

			QElapsedTimer timer;
			timer.start();
			while (timer.elapsed() < 1000
				&& (!mainWindow->isMaximized()
					|| mainWindow->width() < minWidth
					|| mainWindow->height() < minHeight))
			{
				QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
			}

			// If the window manager still did not apply the maximized
			// geometry, retry once. This is equivalent to the manual
			// "restore, then maximize again" workaround and only runs when
			// the first attempt did not take effect.
			if (!mainWindow->isMaximized()
				|| mainWindow->width() < minWidth
				|| mainWindow->height() < minHeight)
			{
				mainWindow->showNormal();
				mainWindow->showMaximized();
				QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
			}
		}

		// Handle macOS-style FileOpen QEvents, unless the user chose to recover
		QString queuedFile = static_cast<MainApplication *>( app )->queuedFile();
		if (!queuedFile.isEmpty() && fileToLoad != recoveryFile) {
			fileToLoad = queuedFile;
		}

		if( !fileToLoad.isEmpty() )
		{
			if( fileToLoad == recoveryFile )
			{
				Engine::getSong()->createNewProjectFromTemplate( fileToLoad );
			}
			else
			{
				Engine::getSong()->loadProject( fileToLoad );
			}
		}
		else if( !fileToImport.isEmpty() )
		{
			ImportFilter::import( fileToImport, Engine::getSong() );
			if( exitAfterImport )
			{
				return EXIT_SUCCESS;
			}
		}
		// If enabled, open last project if there is one. Else, create
		// a new one.
		else if( ConfigManager::inst()->
				value( "app", "openlastproject" ).toInt() &&
			!ConfigManager::inst()->
				recentlyOpenedProjects().isEmpty() &&
				!recoveryFilePresent )
		{
			QString f = ConfigManager::inst()->
					recentlyOpenedProjects().first();
			QFileInfo recentFile( f );

			if ( recentFile.exists() &&
				recentFile.suffix().toLower() != "mpt" )
			{
				Engine::getSong()->loadProject( f );
			}
			else
			{
				Engine::getSong()->createNewProject();
			}
		}
		else
		{
			Engine::getSong()->createNewProject();
		}

		// Finally we start the auto save timer and also trigger the
		// autosave one time as recover.mmp is a signal to possible other
		// instances of LMMS.
		if( autoSaveEnabled )
		{
			gui::getGUI()->mainWindow()->autoSaveTimerReset();
		}
	}

	const int ret = app->exec();

	// Scanner workers use the application object and the engine. Join them
	// while both are still alive; Engine::destroy() is called later (and, for
	// renders, after the QApplication has already been deleted).
	PluginScanNotifier::shutdownScans();

	// Stop the audio device before the GUI is torn down. Controllers are
	// still alive during QApplication destruction and emit valueChanged()
	// to widgets; rendering at the same time calls into destroyed objects.
	if (Engine::audioEngine() != nullptr
		&& Engine::audioEngine()->audioDev() != nullptr)
	{
		Engine::audioEngine()->audioDev()->stopProcessing();
	}

	// Destroy the renderer before the application object and the engine:
	// restoring the original audio device emits sampleRateChanged and some
	// plugin slots need a live QCoreApplication while doing so.
	delete renderManager;
	delete app;

	if( destroyEngine )
	{
		Engine::destroy();
		headlessXServer.reset();
	}

	// ProjectRenderer::updateConsoleProgress() doesn't return line after render
	if( coreOnly )
	{
		printf( "\n" );
	}

#ifdef LMMS_BUILD_WIN32
	// Cleanup console
	HWND hConsole = GetConsoleWindow();
	if (hConsole)
	{
		SendMessage(hConsole, WM_CHAR, (WPARAM)VK_RETURN, (LPARAM)0);
		FreeConsole();
	}
#endif


	NotePlayHandleManager::free();

	return ret;
}
