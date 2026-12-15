/*
 * VstPlugin.cpp - implementation of VstPlugin class
 *
 * Copyright (c) 2005-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#include "VstPlugin.h"

#include "communication.h"

#include <QtEndian>
#include <QDebug>
#include <QDir>
#include <QDomElement>
#include <QFileInfo>
#include <QLocale>
#include <QMessageBox>
#include <QTemporaryFile>
#include <QTimerEvent>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(LMMS_BUILD_LINUX) && (QT_VERSION < QT_VERSION_CHECK(6,0,0))
#	include <QX11Info>
#	include <X11EmbedContainer.h>
#endif

#include <QScopeGuard>
#include <QWindow>


#ifdef LMMS_BUILD_WIN32
#	include <windows.h>
#	include <QLayout>
#endif

#include "AudioEngine.h"
#include "ConfigManager.h"
#include "FileDialog.h"
#include "FontHelper.h"
#include "EditorPlatform.h"
#include "GuiApplication.h"
#include "LocaleHelper.h"
#include "MainWindow.h"
#include "PathUtil.h"
#include "SimpleTextFloat.h"
#include "Song.h"

#ifdef LMMS_BUILD_LINUX
#	include <X11/Xlib.h>
#endif

namespace PE
{
// Utilities for reading PE file machine type
// See specification at https://msdn.microsoft.com/library/windows/desktop/ms680547(v=vs.85).aspx

// Work around name conflict
#ifdef i386
#	undef i386
#endif

enum class MachineType : uint16_t
{
	unknown = 0x0,
	amd64 = 0x8664,
	i386 = 0x14c,
};

class FileInfo
{
public:
	FileInfo(QString filePath)
		: m_file(filePath)
	{
		m_file.open(QFile::ReadOnly);
		m_map = m_file.map(0, m_file.size());
		if (m_map == nullptr) {
			throw std::runtime_error("Cannot map file");
		}
	}
	~FileInfo()
	{
		m_file.unmap(m_map);
	}

	MachineType machineType()
	{
		const auto fileSize = m_file.size();
		if (m_map == nullptr || fileSize < 0x40)
		{
			throw std::runtime_error("Invalid PE file");
		}

		int32_t peOffset = 0;
		std::memcpy(&peOffset, m_map + 0x3C, sizeof(peOffset));
		peOffset = qFromLittleEndian(peOffset);

		// The signature and the COFF header following it must both fit in
		// the mapped file.
		if (peOffset < 0 || static_cast<qint64>(peOffset) + 6 > fileSize)
		{
			throw std::runtime_error("Invalid PE file");
		}

		uchar* peSignature = m_map + peOffset;
		if (memcmp(peSignature, "PE\0\0", 4)) {
			throw std::runtime_error("Invalid PE file");
		}
		uchar * coffHeader = peSignature + 4;
		uint16_t machineType = 0;
		std::memcpy(&machineType, coffHeader, sizeof(machineType));
		machineType = qFromLittleEndian(machineType);
		return static_cast<MachineType>(machineType);
	}

private:
	QFile m_file;
	uchar* m_map;
};

} // namespace PE

namespace lmms
{

enum class ExecutableType
{
	Unknown, Win32, Win64, Linux64,
};

VstPlugin::VstPlugin( const QString & _plugin, bool skipInit,
	const QString& embedMethodOverride ) :
	m_plugin( PathUtil::toAbsolute(_plugin) ),
	m_pluginWindowID( 0 ),
	m_embedMethod( !embedMethodOverride.isEmpty()
			? embedMethodOverride
			: ( skipInit
				? QStringLiteral("headless")
				: ( (gui::getGUI() != nullptr)
					? (EditorPlatform::isWayland()
						? QStringLiteral("none")
						: ConfigManager::inst()->vstEmbedMethod())
					: QStringLiteral("headless") ) ) ),
	m_version( 0 ),
	m_isSynth( false ),
	m_currentProgram(-1)
{
	setSplittedChannels( true );

	auto pluginType = ExecutableType::Unknown;
#ifdef LMMS_BUILD_LINUX
	QFileInfo fi(m_plugin);
	if (fi.suffix() == "so")
	{
		pluginType = ExecutableType::Linux64;
	}
	else
#endif
	{
		try {
			PE::FileInfo peInfo(m_plugin);
			switch (peInfo.machineType())
			{
			case PE::MachineType::amd64:
				pluginType = ExecutableType::Win64;
				break;
			case PE::MachineType::i386:
				pluginType = ExecutableType::Win32;
				break;
			default:
				qWarning() << "Unknown PE machine type"
					<< QString::number(static_cast<uint16_t>(peInfo.machineType()), 16);
				break;
			}
		} catch (std::runtime_error& e) {
			qCritical() << "Error while determining PE file's machine type: " << e.what();
		}
	}

	switch(pluginType)
	{
	case ExecutableType::Win64:
		tryLoad( REMOTE_VST_PLUGIN_FILEPATH_64, skipInit ); // Default: RemoteVstPlugin64
		break;
	case ExecutableType::Win32:
		tryLoad( REMOTE_VST_PLUGIN_FILEPATH_32, skipInit ); // Default: 32/RemoteVstPlugin32
		break;
#ifdef LMMS_BUILD_LINUX
	case ExecutableType::Linux64:
		tryLoad( NATIVE_LINUX_REMOTE_VST_PLUGIN_FILEPATH_64, skipInit ); // Default: NativeLinuxRemoteVstPlugin32
		break;
#endif
	default:
		m_failed = true;
		return;
	}

	if (!skipInit && !failed())
	{
		const auto count = m_parameterCount >= 0
			? static_cast<std::size_t>(m_parameterCount)
			: static_cast<std::size_t>(parameterDump().size());
		m_pendingParameters = std::vector<std::atomic<float>>(count);
		for (auto& pending : m_pendingParameters)
		{
			pending.store(std::numeric_limits<float>::quiet_NaN(), std::memory_order_relaxed);
		}
		setTempo( Engine::getSong()->getTempo() );

		connect( Engine::getSong(), SIGNAL( tempoChanged( lmms::bpm_t ) ),
				this, SLOT( setTempo( lmms::bpm_t ) ), Qt::DirectConnection );
		connect( Engine::audioEngine(), SIGNAL( sampleRateChanged() ),
					this, SLOT( updateSampleRate() ) );

		// update once per second
		m_idleTimer.start( 1000 );
		connect( &m_idleTimer, SIGNAL( timeout() ),
					this, SLOT( idleUpdate() ) );
	}
}




VstPlugin::~VstPlugin()
{
	delete m_pluginWidget;
}




void VstPlugin::tryLoad( const QString &remoteVstPluginExecutable, bool skipInit )
{
	init( remoteVstPluginExecutable, false,
		{m_embedMethod, QString::number(skipInit ? 1 : 0)} );

	waitForHostInfoGotten();
	if( failed() )
	{
		return;
	}

	lock();

	VstHostLanguage hlang = VstHostLanguage::English;
	switch( QLocale::system().language() )
	{
		case QLocale::French: hlang = VstHostLanguage::French; break;
		case QLocale::German: hlang = VstHostLanguage::German; break;
		case QLocale::Italian: hlang = VstHostLanguage::Italian; break;
		case QLocale::Japanese: hlang = VstHostLanguage::Japanese; break;
		case QLocale::Korean: hlang = VstHostLanguage::Korean; break;
		case QLocale::Spanish: hlang = VstHostLanguage::Spanish; break;
		default: break;
	}
	sendMessage( message( IdVstSetLanguage ).addInt( static_cast<int>(hlang) ) );
	sendMessage( message( IdVstLoadPlugin ).addString( QSTR_TO_STDSTR( m_plugin ) )
		.addFloat( static_cast<float>( gui::pluginUiScale() ) ) );

	waitForInitDone();

	unlock();
}




void VstPlugin::loadSettings( const QDomElement & _this )
{
	if( _this.hasAttribute( "program" ) )
	{
		setProgram( _this.attribute( "program" ).toInt() );
	}

	const int num_params = _this.attribute( "numparams" ).toInt();
	// if it exists try to load settings chunk
	if( _this.hasAttribute( "chunk" ) )
	{
		loadChunk( QByteArray::fromBase64(
				_this.attribute( "chunk" ).toUtf8() ) );
	}
	else if( num_params > 0 )
	{
		// no chunk, restore individual parameters
		QMap<QString, QString> dump;
		for( int i = 0; i < num_params; ++i )
		{
			const QString key = "param" +
						QString::number( i );
			dump[key] = _this.attribute( key );
		}
		setParameterDump( dump );
	}
}




void VstPlugin::saveSettings( QDomDocument & _doc, QDomElement & _this )
{
	if ( m_embedMethod != "none" )
	{
		if( pluginWidget() != nullptr )
		{
			_this.setAttribute( "guivisible", pluginWidget()->isVisible() );
		}
	}
	else
	{
		int visible = isUIVisible();
		if ( visible != -1 )
		{
			_this.setAttribute( "guivisible", visible );
		}
	}

	// try to save all settings in a chunk
	QByteArray chunk = saveChunk();
	if( !chunk.isEmpty() )
	{
		_this.setAttribute( "chunk", QString( chunk.toBase64() ) );
	}
	else
	{
		// plugin doesn't seem to support chunks, therefore save
		// individual parameters
		const QMap<QString, QString> & dump = parameterDump();
		_this.setAttribute( "numparams", dump.size() );
		for( QMap<QString, QString>::const_iterator it = dump.begin();
							it != dump.end(); ++it )
		{
			_this.setAttribute( it.key(), it.value() );
		}
	}

	_this.setAttribute( "program", currentProgram() );
}

void VstPlugin::toggleUI()
{
	if ( m_embedMethod == "none" )
	{
		RemotePlugin::toggleUI();
	}
	else if (pluginWidget())
	{
		toggleEditorVisibility();
	}
}




void VstPlugin::setTempo( bpm_t _bpm )
{
	m_pendingTempo.store(_bpm, std::memory_order_release);
}




void VstPlugin::updateSampleRate()
{
	lock();
	sendMessage( message( IdSampleRateInformation ).
			addInt( Engine::audioEngine()->outputSampleRate() ) );
	waitForMessage( IdInformationUpdated, true );
	unlock();
}




int VstPlugin::currentProgram()
{
	lock();
	sendMessage( message( IdVstCurrentProgram ) );
	waitForMessage( IdVstCurrentProgram, true );
	unlock();

	return m_currentProgram.load(std::memory_order_relaxed);
}



const QMap<QString, QString> & VstPlugin::parameterDump()
{
	lock();
	sendMessage( IdVstGetParameterDump );
	waitForMessage( IdVstParameterDump, true );
	unlock();

	return m_parameterDump;
}




void VstPlugin::setParameterDump( const QMap<QString, QString> & _pdump )
{
	message m( IdVstSetParameterDump );
	m.addInt( _pdump.size() );
	for (const auto& str : _pdump)
	{
		const VstParameterDumpItem item =
		{
			str.section(':', 0, 0).toInt(), "", LocaleHelper::toFloat(str.section(':', 2, -1))
		};
		m.addInt( item.index );
		m.addString( item.shortLabel );
		m.addFloat( item.value );
	}
	lock();
	sendMessage( m );
	unlock();
}

QWidget *VstPlugin::pluginWidget()
{
	return m_pluginWidget;
}




bool VstPlugin::processMessage( const message & _m )
{
	switch( _m.id )
	{
	case IdInitDone:
		if (!_m.getString().empty())
		{
			m_parameterCount = std::clamp(_m.getInt(), 0, 1024 * 1024);
		}
		return RemotePlugin::processMessage(_m);

	case IdVstPluginWindowID:
		m_pluginWindowID = _m.getInt();
		if (m_embedMethod == "none" && !EditorPlatform::isWayland()
			&& ConfigManager::inst()->value("ui", "vstalwaysontop").toInt())
		{
#ifdef LMMS_BUILD_WIN32
			// We're changing the owner, not the parent,
			// so this is legal despite MSDN's warning
			SetWindowLongPtr( (HWND)(intptr_t) m_pluginWindowID,
					GWLP_HWNDPARENT,
					(LONG_PTR) gui::getGUI()->mainWindow()->winId() );
#endif

#if defined(LMMS_BUILD_LINUX) && (QT_VERSION < QT_VERSION_CHECK(6,0,0))
			XSetTransientForHint( QX11Info::display(),
					m_pluginWindowID,
					gui::getGUI()->mainWindow()->winId() );
#endif
		}
		break;

	case IdVstPluginEditorGeometry:
		m_pluginGeometry = QSize( _m.getInt( 0 ),
								  _m.getInt( 1 ) );
		// A plugin may resize its editor after opening (audioMasterSizeWindow).
		// The remote process resizes the floating window itself, but an
		// embedded container has to follow, otherwise the plugin paints a
		// larger canvas than the widget and the UI is clipped.
		if ( m_pluginWidget )
		{
			m_pluginWidget->setFixedSize( m_pluginGeometry );
		}
			break;

		case IdVstPluginName:
			m_name = _m.getQString();
			break;

		case IdVstPluginVersion:
			m_version = _m.getInt();
			break;

		case IdVstPluginVendorString:
			m_vendorString = _m.getQString();
			break;

		case IdVstPluginProductString:
			m_productString = _m.getQString();
			break;

		case IdVstCurrentProgram:
		case IdVstProgramChanged:
			m_currentProgram.store(_m.getInt(), std::memory_order_relaxed);
			break;

		case IdVstCurrentProgramName:
			m_currentProgramName = _m.getQString();
			break;

		case IdVstProgramNames:
			m_allProgramNames = _m.getQString();
			break;

		case IdVstLoadAllParameterLabels:
		{
			const auto labels = _m.getQString();
			m_allParameterLabels.clear();
			for (int i = 0; i < labels.size();)
			{
				const int length = labels[i].digitValue();
				m_allParameterLabels.push_back(labels.mid(i + 1, length));
				i += length + 1;
			}
			break;
		}

		case IdVstLoadAllParameterNames:
		{
			const auto names = _m.getQString();
			m_allParameterNames.clear();
			for (int i = 0; i < names.size();)
			{
				const int length = names[i].digitValue();
				m_allParameterNames.push_back(names.mid(i + 1, length));
				i += length + 1;
			}
			break;
		}

		case IdVstLoadAllParameterDisplays:
		{
			const auto displays = _m.getQString();
			m_allParameterDisplays.clear();
			for (int i = 0; i < displays.size();)
			{
				const int length = displays[i].digitValue();
				m_allParameterDisplays.push_back(displays.mid(i + 1, length));
				i += length + 1;
			}
			break;
		}

		case IdVstUpdateParameterLabel:
			m_allParameterLabels.at(static_cast<std::size_t>(_m.getInt(0))) = _m.getQString(1);
			break;

		case IdVstUpdateParameterDisplay:
			m_allParameterDisplays.at(static_cast<std::size_t>(_m.getInt(0))) = _m.getQString(1);
			break;

		case IdVstPluginUniqueID:
			m_uniqueID = _m.getQString();
			break;

		case IdVstIsSynth:
			m_isSynth = true;
			break;

		case IdVstLatency:
			m_latency = std::max(0, _m.getInt(0));
			break;

		case IdVstMidiOut:
		{
			const int deltaFrames = _m.getInt(0);
			const int size = std::clamp(_m.getInt(1), 0, 4);
			QByteArray data;
			data.reserve(size);
			for (int i = 0; i < size; ++i)
			{
				data.append(static_cast<char>(_m.getInt(2 + i) & 0xFF));
			}
			emit midiOutEvent(deltaFrames, data);
			break;
		}

		case IdVstParameterAutomated:
			emit parameterAutomated(_m.getInt(0), _m.getFloat(1));
			break;

		case IdVstParameterGestureBegin:
			emit parameterGestureBegin(_m.getInt(0));
			break;

		case IdVstParameterGestureEnd:
			emit parameterGestureEnd(_m.getInt(0));
			break;

		case IdVstParameterDump:
		{
			m_parameterDump.clear();
			const int num_params = _m.getInt();
			int p = 0;
			for( int i = 0; i < num_params; ++i )
			{
				VstParameterDumpItem item;
				item.index = _m.getInt( ++p );
				item.shortLabel = _m.getString( ++p );
				item.value = _m.getFloat( ++p );
	m_parameterDump["param" + QString::number( item.index )] =
				QString::number( item.index ) + ":" +
/*uncomented*/				/*QString( item.shortLabel )*/ QString::fromStdString(item.shortLabel) + ":" +
					QString::number( item.value );
			}
			break;
		}
		default:
			return RemotePlugin::processMessage( _m );
	}
	return true;

}


QWidget *VstPlugin::editor()
{
	return m_pluginWidget;
}


void VstPlugin::openPreset()
{
	gui::FileDialog ofd(nullptr, tr("Open preset"), "", tr("VST plugin preset (*.fxp *.fxb)"));
	ofd.setFileMode(gui::FileDialog::ExistingFiles);
	if (ofd.exec() == QDialog::Accepted && !ofd.selectedFiles().isEmpty())
	{
		QString error;
		if (!loadPresetFile(ofd.selectedFiles()[0], &error))
		{
			QMessageBox::warning(nullptr, tr("VST preset"),
				error.isEmpty() ? tr("The preset could not be loaded.") : error);
		}
	}
}




bool VstPlugin::loadPresetFile(const QString& path, QString* error)
{
	if (path.isEmpty())
	{
		if (error != nullptr) { *error = tr("No preset file selected."); }
		return false;
	}

	lock();
	sendMessage(message(IdLoadPresetFile).addString(QSTR_TO_STDSTR(
		QDir::toNativeSeparators(path))));
	const auto reply = waitForMessage(IdLoadPresetFile, true);
	unlock();

	const auto status = static_cast<VstPresetFileStatus>(reply.getInt(0));
	if (status == VstPresetFileStatus::Ok)
	{
		return true;
	}
	if (error != nullptr)
	{
		switch (status)
		{
		case VstPresetFileStatus::OpenFailed:
			*error = tr("The preset file could not be opened.");
			break;
		case VstPresetFileStatus::InvalidFile:
			*error = tr("\"%1\" is not a valid VST preset.")
				.arg(QFileInfo(path).fileName());
			break;
		case VstPresetFileStatus::ForeignPlugin:
			*error = tr("\"%1\" belongs to another plugin.")
				.arg(QFileInfo(path).fileName());
			break;
		case VstPresetFileStatus::ReadFailed:
		case VstPresetFileStatus::WriteFailed:
			*error = tr("The preset file could not be read or written.");
			break;
		default:
			*error = tr("The plugin did not confirm loading the preset.");
			break;
		}
	}
	return false;
}




void VstPlugin::setProgram( int index )
{
	lock();
	sendMessage( message( IdVstSetProgram ).addInt( index ) );
	waitForMessage( IdVstSetProgram, true );
	m_currentProgram.store(index, std::memory_order_relaxed);
	unlock();
}




void VstPlugin::rotateProgram( int offset )
{
	lock();
	sendMessage( message( IdVstRotateProgram ).addInt( offset ) );
	waitForMessage( IdVstRotateProgram, true );
	unlock();
}




void VstPlugin::loadProgramNames()
{
	lock();
	sendMessage( message( IdVstProgramNames ) );
	waitForMessage( IdVstProgramNames, true );
	unlock();
}




void VstPlugin::loadParameterLabels()
{
	lock();
	sendMessage(message(IdVstLoadAllParameterLabels));
	waitForMessage(IdVstLoadAllParameterLabels, true);
	unlock();
}




void VstPlugin::loadParameterNames()
{
	lock();
	sendMessage(message(IdVstLoadAllParameterNames));
	waitForMessage(IdVstLoadAllParameterNames, true);
	unlock();
}




void VstPlugin::loadParameterDisplays()
{
	lock();
	sendMessage(message(IdVstLoadAllParameterDisplays));
	waitForMessage(IdVstLoadAllParameterDisplays, true);
	unlock();
}




void VstPlugin::updateParameterLabel(int index)
{
	lock();
	sendMessage(message(IdVstUpdateParameterLabel).addInt(index));
	waitForMessage(IdVstUpdateParameterLabel, true);
	unlock();
}




void VstPlugin::updateParameterDisplay(int index)
{
	lock();
	sendMessage(message(IdVstUpdateParameterDisplay).addInt(index));
	waitForMessage(IdVstUpdateParameterDisplay, true);
	unlock();
}




void VstPlugin::savePreset()
{
	QString presName = currentProgramName().isEmpty() ? tr(": default") : currentProgramName();
	presName.replace("\"", "'"); // QFileDialog unable to handle double quotes properly

	gui::FileDialog sfd(nullptr, tr("Save preset"), presName.section(": ", 1, 1) + tr(".fxp"),
		tr("VST plugin preset (*.fxp *.fxb)"));

	if (p_name != "") // remember last directory
	{
		sfd.setDirectory(QFileInfo(p_name).absolutePath());
	}

	sfd.setAcceptMode(gui::FileDialog::AcceptSave);
	sfd.setFileMode(gui::FileDialog::AnyFile);
	if (sfd.exec() == QDialog::Accepted && !sfd.selectedFiles().isEmpty() && sfd.selectedFiles()[0] != "")
	{
		QString fns = sfd.selectedFiles()[0];
		p_name = fns;

		if ((fns.toUpper().indexOf(tr(".FXP")) == -1) && (fns.toUpper().indexOf(tr(".FXB")) == -1))
		{
			fns = fns + tr(".fxb");
		}
		else
		{
			fns = fns.left(fns.length() - 4) + (fns.right(4)).toLower();
		}
		QString error;
		if (!savePresetFile(fns, &error))
		{
			QMessageBox::warning(nullptr, tr("VST preset"),
				error.isEmpty() ? tr("The preset could not be saved.") : error);
		}
	}
}




bool VstPlugin::savePresetFile(const QString& path, QString* error)
{
	if (path.isEmpty())
	{
		if (error != nullptr) { *error = tr("No preset file selected."); }
		return false;
	}

	lock();
	sendMessage(message(IdSavePresetFile).addString(QSTR_TO_STDSTR(
		QDir::toNativeSeparators(path))));
	const auto reply = waitForMessage(IdSavePresetFile, true);
	unlock();

	const auto status = static_cast<VstPresetFileStatus>(reply.getInt(0));
	if (status == VstPresetFileStatus::Ok)
	{
		return true;
	}
	if (error != nullptr)
	{
		*error = status == VstPresetFileStatus::WriteFailed
			? tr("The preset file could not be written.")
			: tr("The plugin did not confirm saving the preset.");
	}
	return false;
}




void VstPlugin::setParam( int i, float f )
{
	sendParameterChange(i, f, message(IdVstSetParameter).addInt(i).addFloat(f));
}




void VstPlugin::setParamEvents( int i, const std::vector<ParameterEvent> & events )
{
	if (events.empty()) { return; }

	message request(IdVstParameterEvents);
	request.addInt(i).addInt(static_cast<int>(events.size()));
	for (const auto& event : events)
	{
		request.addInt(event.frame).addFloat(event.value);
	}
	sendParameterChange(i, events.back().value, request);
}




void VstPlugin::sendParameterChange(int index, float value, const message& request)
{
	if (index < 0 || static_cast<std::size_t>(index) >= m_pendingParameters.size()
		|| !std::isfinite(value))
	{
		return;
	}

	auto& pending = m_pendingParameters[static_cast<std::size_t>(index)];
	if (!tryLock())
	{
		pending.store(value, std::memory_order_relaxed);
		m_hasPendingParameters.exchange(true, std::memory_order_release);
		return;
	}
	const auto releaseTransport = qScopeGuard([this] { unlock(); });

	// A new value supersedes any older value deferred for this parameter.
	constexpr float empty = std::numeric_limits<float>::quiet_NaN();
	pending.exchange(empty, std::memory_order_relaxed);
	if (!trySendMessage(request))
	{
		float expected = empty;
		pending.compare_exchange_strong(expected, value, std::memory_order_relaxed);
		m_hasPendingParameters.exchange(true, std::memory_order_release);
	}
}




bool VstPlugin::sendPendingControls()
{
	const auto tempo = m_pendingTempo.exchange(0, std::memory_order_acquire);
	if (tempo != 0 && !trySendMessage(message(IdVstSetTempo).addInt(tempo)))
	{
		bpm_t expected = 0;
		m_pendingTempo.compare_exchange_strong(expected, tempo, std::memory_order_relaxed);
		return false;
	}
	if (!m_hasPendingParameters.exchange(false, std::memory_order_acquire))
	{
		return true;
	}

	constexpr float empty = std::numeric_limits<float>::quiet_NaN();
	for (std::size_t index = 0; index < m_pendingParameters.size(); ++index)
	{
		auto& pending = m_pendingParameters[index];
		const float value = pending.exchange(empty, std::memory_order_relaxed);
		if (std::isnan(value)) { continue; }
		if (!trySendMessage(message(IdVstSetParameter).addInt(static_cast<int>(index)).addFloat(value)))
		{
			float expected = empty;
			pending.compare_exchange_strong(expected, value, std::memory_order_relaxed);
			m_hasPendingParameters.exchange(true, std::memory_order_release);
			return false;
		}
	}
	return true;
}




void VstPlugin::idleUpdate()
{
	lock();
	fetchAndProcessAllMessages();
	sendMessage( message( IdVstIdleUpdate ) );
	unlock();
}

void VstPlugin::showUI()
{
	if ( m_embedMethod == "none" )
	{
		RemotePlugin::showUI();
	}
	else if ( m_embedMethod != "headless" )
	{
		if (! editor()) {
			qWarning() << "VstPlugin::showUI called before VstPlugin::createUI";
		}
		toggleEditorVisibility( true );
	}
}

void VstPlugin::hideUI()
{
	if ( m_embedMethod == "none" )
	{
		RemotePlugin::hideUI();
	}
	else if ( pluginWidget() != nullptr )
	{
		toggleEditorVisibility( false );
	}
}

// X11Embed only
void VstPlugin::handleClientEmbed()
{
	lock();
	sendMessage( IdShowUI );
	unlock();
}



void VstPlugin::loadChunk( const QByteArray & _chunk )
{
	QTemporaryFile tf;
	if( tf.open() )
	{
		tf.write( _chunk );
		tf.flush();

		lock();
		sendMessage( message( IdLoadSettingsFromFile ).
				addString(
					QSTR_TO_STDSTR(
						QDir::toNativeSeparators( tf.fileName() ) ) ).
				addInt( _chunk.size() ) );
		waitForMessage( IdLoadSettingsFromFile, true );
		unlock();
	}
}




QByteArray VstPlugin::saveChunk()
{
	QByteArray a;
	QTemporaryFile tf;
	if( tf.open() )
	{
		lock();
		sendMessage( message( IdSaveSettingsToFile ).
				addString(
					QSTR_TO_STDSTR(
						QDir::toNativeSeparators( tf.fileName() ) ) ) );
		waitForMessage( IdSaveSettingsToFile, true );
		unlock();
		a = tf.readAll();
	}

	return a;
}

void VstPlugin::toggleEditorVisibility( int visible )
{
	QWidget* w = editor();
	if ( ! w ) {
		return;
	}

	if ( visible < 0 ) {
		visible = ! w->isVisible();
	}
	w->setVisible( visible );
}

void VstPlugin::createUI( QWidget * parent )
{
	if ( m_pluginWidget ) {
		qWarning() << "VstPlugin::createUI called twice";
		m_pluginWidget->setParent( parent );
		return;
	}

	// "none" means the plugin child owns a top-level window. There is no host
	// widget to create; showUI()/hideUI() talk to the child directly.
	if ( m_embedMethod == "none" )
	{
		return;
	}

	if( m_pluginWindowID == 0 )
	{
		return;
	}

	QWidget* container = nullptr;

	if (m_embedMethod == "qt" )
	{
		QWindow* vw = QWindow::fromWinId(m_pluginWindowID);
		container = QWidget::createWindowContainer(vw, parent );
		container->installEventFilter(this);
	} else

#ifdef LMMS_BUILD_WIN32
	if (m_embedMethod == "win32" )
	{
		QWidget * helper = new QWidget;
		QHBoxLayout * l = new QHBoxLayout( helper );
		QWidget * target = new QWidget( helper );
		l->setSpacing( 0 );
		l->setContentsMargins(0, 0, 0, 0);
		l->addWidget( target );

		// we've to call that for making sure, Qt created the windows
		helper->winId();
		HWND targetHandle = (HWND)target->winId();
		HWND pluginHandle = (HWND)(intptr_t)m_pluginWindowID;

		DWORD style = GetWindowLong(pluginHandle, GWL_STYLE);
		style = style & ~(WS_POPUP);
		style = style | WS_CHILD;
		SetWindowLong(pluginHandle, GWL_STYLE, style);
		SetParent(pluginHandle, targetHandle);

		DWORD threadId = GetWindowThreadProcessId(pluginHandle, nullptr);
		DWORD currentThreadId = GetCurrentThreadId();
		AttachThreadInput(currentThreadId, threadId, true);

		container = helper;
		RemotePlugin::showUI();

	} else
#endif

#if defined(LMMS_BUILD_LINUX) && (QT_VERSION < QT_VERSION_CHECK(6,0,0))
	if (m_embedMethod == "xembed" )
	{
		if (parent)
		{
			parent->setAttribute(Qt::WA_NativeWindow);
		}
		auto embedContainer = new QX11EmbedContainer(parent);
		connect(embedContainer, SIGNAL(clientIsEmbedded()), this, SLOT(handleClientEmbed()));
		embedContainer->embedClient( m_pluginWindowID );
		container = embedContainer;
	} else
#endif
	{
		qCritical() << "Unknown embed method" << m_embedMethod;
		return;
	}

	container->setFixedSize( m_pluginGeometry );
	container->setWindowTitle( name() );

	m_pluginWidget = container;
}

bool VstPlugin::eventFilter(QObject *obj, QEvent *event)
{
	if (embedMethod() == "qt" && obj == m_pluginWidget)
	{
		if (event->type() == QEvent::Show) {
			RemotePlugin::showUI();
		}
		qDebug() << obj << event;
	}
	return false;
}

QString VstPlugin::embedMethod() const
{
	return m_embedMethod;
}

namespace gui {

VstPluginKnob::VstPluginKnob(VstPlugin* plugin, int paramIndex, const QString& name, QWidget* parent)
	: gui::Knob{gui::KnobType::Bright26, name.left(15), SMALL_FONT_SIZE, parent, name}
	, m_plugin{plugin}
	, m_paramIndex{paramIndex}
{
	assert(m_plugin != nullptr);
	setDescription(name + ":");
}

void VstPluginKnob::timerEvent(QTimerEvent* event)
{
	if (event->timerId() != m_rateLimitTimerId) { return; }

	if (textFloat().source() != static_cast<FloatModelEditorBase*>(this))
	{
		// This knob is no longer controlling the text float,
		// so we don't need the timer to continue running.
		killTimer(m_rateLimitTimerId);
		m_rateLimitTimerId = 0;
		return;
	}

	// Enough time has passed, so time for an update
	m_updateNow = true;
}

auto VstPluginKnob::currentValueToText() -> QString
{
	constexpr auto updatesPerSecond = 15;

	if (m_rateLimitTimerId == 0)
	{
		// Use a timer to control the rate of text float updates.
		// Otherwise the CPU will spike when the parameter emits a bunch of dataChanged()
		// events in a short period of time - i.e. when the parameter's value changes rapidly.
		m_rateLimitTimerId = startTimer(std::chrono::milliseconds{1000} / updatesPerSecond);
	}

	return getParameterText();
}

auto VstPluginKnob::currentValueToTextUpdate() -> std::optional<QString>
{
	if (!m_updateNow) { return std::nullopt; }
	m_updateNow = false;

	return getParameterText();
}

auto VstPluginKnob::getParameterText() const -> QString
{
	m_plugin->updateParameterLabel(m_paramIndex);
	m_plugin->updateParameterDisplay(m_paramIndex);

	const auto& paramLabels = m_plugin->allParameterLabels();
	const auto& paramDisplays = m_plugin->allParameterDisplays();
	assert(paramLabels.size() == paramDisplays.size());

	assert(static_cast<std::size_t>(m_paramIndex) < paramLabels.size());
	return paramDisplays[m_paramIndex] + ' ' + paramLabels[m_paramIndex];
}

} // namespace gui
} // namespace lmms
