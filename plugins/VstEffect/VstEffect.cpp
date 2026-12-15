/*
 * VstEffect.cpp - class for handling VST effect plugins
 *
 * Copyright (c) 2006-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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


#include "VstEffect.h"

#include <QPointer>

#include "AudioEngine.h"
#include "Engine.h"
#include "GuiApplication.h"
#include "Song.h"
#include "TextFloat.h"
#include "VstPlugin.h"
#include "VstSubPluginFeatures.h"

#include "embed.h"
#include "plugin_export.h"

namespace lmms
{


extern "C"
{

Plugin::Descriptor PLUGIN_EXPORT vsteffect_plugin_descriptor =
{
	LMMS_STRINGIFY( PLUGIN_NAME ),
	"VST",
	QT_TRANSLATE_NOOP( "PluginBrowser",
				"Plugin for using arbitrary VST effects inside LMMS." ),
	"Tobias Doerffel <tobydox/at/users.sf.net>",
	0x0200,
	Plugin::Type::Effect,
	new PluginPixmapLoader("logo"),
	nullptr,
	new VstSubPluginFeatures( Plugin::Type::Effect )
} ;

}


VstEffect::VstEffect( Model * _parent,
			const Descriptor::SubPluginFeatures::Key * _key ) :
	Effect( &vsteffect_plugin_descriptor, _parent, _key ),
	m_pluginMutex(),
	m_key( *_key ),
	m_vstControls( this )
{
	bool loaded = false;
	if( !m_key.attributes["file"].isEmpty() )
	{
		loaded = openPlugin(m_key.attributes["file"]);
	}
	setDisplayName( m_key.displayName() );

	setDontRun(!loaded);
}




Effect::ProcessStatus VstEffect::processImpl(SampleFrame* buf, const f_cnt_t frames)
{
	assert(m_plugin != nullptr);
	static thread_local auto tempBuf = std::array<SampleFrame, MAXIMUM_BUFFER_SIZE>();

	std::memcpy(tempBuf.data(), buf, sizeof(SampleFrame) * frames);
	bool processed = false;
	if (m_pluginMutex.tryLock(Engine::getSong()->isExporting() ? -1 : 0))
	{
		processed = m_plugin->process(tempBuf.data(), tempBuf.data());
		m_pluginMutex.unlock();
	}

	// The remote plugin is asynchronous: on the first block (or when the
	// host is late) there is no previous result yet. Leave the dry signal
	// untouched instead of treating the input copy as plugin output.
	if (!processed)
	{
		return ProcessStatus::ContinueIfNotQuiet;
	}

	const float w = wetLevel();
	const float d = dryLevel();
	for (f_cnt_t f = 0; f < frames; ++f)
	{
		buf[f][0] = w * tempBuf[f][0] + d * buf[f][0];
		buf[f][1] = w * tempBuf[f][1] + d * buf[f][1];
	}

	return ProcessStatus::ContinueIfNotQuiet;
}




f_cnt_t VstEffect::latency() const
{
	// Do not block if the plugin is currently being opened on the GUI thread.
	if( !m_pluginMutex.tryLock() )
	{
		return 0;
	}
	const f_cnt_t value = m_plugin != nullptr ? m_plugin->latency() : 0;
	const auto* engine = Engine::audioEngine();
	const f_cnt_t block = m_plugin != nullptr && engine != nullptr
		? engine->framesPerPeriod() : 0;
	m_pluginMutex.unlock();
	return value + block;
}




bool VstEffect::hasPluginCrashed() const
{
	if (!m_pluginMutex.tryLock()) { return false; }
	const bool crashed = m_plugin != nullptr && m_plugin->crashed();
	m_pluginMutex.unlock();
	return crashed;
}




QString VstEffect::pluginCrashDetails() const
{
	QMutexLocker locker(&m_crashMutex);
	if (!m_crashReport.crashed)
	{
		return {};
	}
	return formatPluginCrashReport(m_crashReport);
}




QString VstEffect::pluginCrashMessage() const
{
	{
		QMutexLocker locker(&m_crashMutex);
		if (m_crashReport.crashed)
		{
			return m_crashReport.message;
		}
	}
	if (!m_pluginMutex.tryLock()) { return {}; }
	QString message;
	if (m_plugin != nullptr && m_plugin->crashed())
	{
		const int exitCode = m_plugin->crashExitCode();
		if (exitCode != 0)
		{
			message = tr("The VST2 host process stopped unexpectedly "
				"(exit code %1). The plugin is silent until it is reloaded.")
				.arg(exitCode);
		}
		else
		{
			message = tr("The VST2 host process crashed. "
				"The plugin is silent until it is reloaded.");
		}
	}
	m_pluginMutex.unlock();
	return message;
}




bool VstEffect::reloadPlugin()
{
	const QString file = m_key.attributes.value(QStringLiteral("file"));
	if (file.isEmpty())
	{
		return false;
	}
	{
		QMutexLocker locker(&m_pluginMutex);
		m_plugin.clear();
	}
	return openPlugin(file);
}




bool VstEffect::openPlugin(const QString& plugin)
{
	gui::TextFloat* tf = nullptr;
	if( gui::getGUI() != nullptr )
	{
		tf = gui::TextFloat::displayMessage(
			VstPlugin::tr( "Loading plugin" ),
			VstPlugin::tr( "Please wait while loading VST plugin..." ),
				PLUGIN_NAME::getIconPixmap( "logo", 24, 24 ), 0 );
	}

	// Construct the plugin without holding m_pluginMutex: plugin startup
	// runs the Qt event loop and other handlers may take the mutex.
	auto newPlugin = QSharedPointer<VstPlugin>(new VstPlugin(plugin));
	if( newPlugin->failed() )
	{
		delete tf;
		collectErrorForUI(VstPlugin::tr("The VST plugin %1 could not be loaded.").arg(plugin));
		return false;
	}

	{
		QMutexLocker ml( &m_pluginMutex );
		m_plugin = newPlugin;
	}
	{
		QMutexLocker locker(&m_crashMutex);
		m_crashReport = PluginCrashReport{};
	}
	QPointer<VstEffect> self(this);
	const QString ownerName = parentModel() != nullptr
		? parentModel()->displayName() : QString();
	connect(newPlugin.data(), QOverload<int>::of(&RemotePlugin::crashed), this,
		[this, self, newPlugin, plugin, ownerName](int exitCode) {
			if (self == nullptr) { return; }
			if (exitCode == 0 && newPlugin->crashExitCode() == 0)
			{
				return;
			}
			PluginCrashReport report;
			report.crashed = true;
			report.format = PluginFormat::Vst2;
			report.phase = PluginCrashPhase::Processing;
			report.pluginName = newPlugin->name();
			report.pluginPath = plugin;
			report.ownerName = ownerName;
			report.hostExecutable = newPlugin->hostExecutable();
			report.hostPid = newPlugin->hostProcessId();
			if (newPlugin->exitStatus() == QProcess::CrashExit)
			{
				report.signalNumber = exitCode;
			}
			else
			{
				report.exitCode = exitCode;
			}
			report.message = tr("The VST2 host process stopped unexpectedly. "
				"The plugin is silent until it is reloaded.");
			QString error;
			report.logPath = writePluginCrashLog(report, {}, &error);
			QMutexLocker locker(&m_crashMutex);
			if (!m_crashReport.crashed)
			{
				report.timestamp = QDateTime::currentDateTime();
				m_crashReport = report;
			}
		}, Qt::QueuedConnection);

	delete tf;

	m_vstControls.connectToPlugin(newPlugin.data());

	m_key.attributes["file"] = plugin;
	return true;
}




extern "C"
{

// necessary for getting instance out of shared lib
PLUGIN_EXPORT Plugin * lmms_plugin_main( Model * _parent, void * _data )
{
	return new VstEffect( _parent,
		static_cast<const Plugin::Descriptor::SubPluginFeatures::Key *>(
								_data ) );
}

}


} // namespace lmms
