/*
 * ClapInstrument.cpp - CLAP instrument host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapInstrument.h"

#include <QDomElement>
#include <QTimer>

#include "AudioEngine.h"
#include "ClapPluginHost.h"
#include "ClapPresetFile.h"
#include "ClapRemoteHostClient.h"
#include "ClapInstrumentView.h"
#include "ClapSubPluginFeatures.h"
#include "Engine.h"
#include "Song.h"
#include "InstrumentPlayHandle.h"
#include "InstrumentTrack.h"
#include "PluginScanResult.h"
#include "Track.h"

#include "embed.h"
#include "plugin_export.h"

namespace lmms
{

extern "C"
{

Plugin::Descriptor PLUGIN_EXPORT clapinstrument_plugin_descriptor =
{
	LMMS_STRINGIFY(PLUGIN_NAME),
	"CLAP",
	QT_TRANSLATE_NOOP("PluginBrowser", "CLAP instrument host"),
	"LMMS developers",
	0x0100,
	Plugin::Type::Instrument,
	new PixmapLoader("lmms-plugin-logo"),
	nullptr,
	new ClapSubPluginFeatures(Plugin::Type::Instrument),
};

}

ClapInstrument::ClapInstrument(InstrumentTrack* instrumentTrack,
	const Plugin::Descriptor::SubPluginFeatures::Key* key) :
	HostedInstrument(instrumentTrack, &clapinstrument_plugin_descriptor, key,
		makeClapPluginHost(remoteAudioBufferPeriods(
			Engine::audioEngine()->framesPerAudioBuffer(), Engine::audioEngine()->framesPerPeriod())),
		Flag::IsSingleStreamed | Flag::IsMidiBased)
{
	if (key != nullptr)
	{
		m_path = key->attributes.value(QStringLiteral("file"));
		m_classId = key->attributes.value(QStringLiteral("id"));
		setDisplayName(key->name);
	}
	const bool loaded = openPlugin();
	if (loaded) { initializeModels(); }
	Engine::audioEngine()->addPlayHandle(
		new InstrumentPlayHandle(this, instrumentTrack));
	if (!loaded)
	{
		collectErrorForUI(tr("The CLAP instrument %1 could not be loaded.")
			.arg(m_path));
	}
}

ClapInstrument::~ClapInstrument() = default;




bool ClapInstrument::openPlugin()
{
	if (m_path.isEmpty() || m_classId.isEmpty()) { return false; }
	PluginLoadRequest request;
	request.path = m_path;
	request.classId = m_classId;
	request.sampleRate = Engine::audioEngine() != nullptr
		? Engine::audioEngine()->outputSampleRate() : 44100.0;
	request.maxBlockSize = Engine::audioEngine() != nullptr
		? std::max<int>(Engine::audioEngine()->framesPerPeriod(), 4096) : 4096;
	const bool loaded = host()->load(request);
	if (loaded) { connectHostFeedback(); }
	return loaded;
}




void ClapInstrument::connectHostFeedback()
{
	auto connectCallbacks = [this](auto* clapHost) {
		if (clapHost == nullptr) { return; }
		clapHost->setParameterChangeCallback(
			[this](uint32_t id, double value) {
				parameterModels().setValueFromHost(id, value);
				if (Engine::getSong() != nullptr)
				{
					Engine::getSong()->setModified();
				}
			});
		clapHost->setParameterGestureCallback(
			[this](uint32_t id, bool begin) {
				parameterModels().applyParameterGesture(id, begin);
			});
		clapHost->setDirtyCallback([] {
			if (Engine::getSong() != nullptr)
			{
				Engine::getSong()->setModified();
			}
		});
	};
	connectCallbacks(dynamic_cast<ClapPluginHost*>(host()));
	connectCallbacks(dynamic_cast<ClapRemoteHostClient*>(host()));

	if (m_feedbackTimer == nullptr)
	{
		m_feedbackTimer = new QTimer(this);
		m_feedbackTimer->setInterval(16);
		connect(m_feedbackTimer, &QTimer::timeout,
			this, &ClapInstrument::pumpHost);
	}
	m_feedbackTimer->start();
}




void ClapInstrument::pumpHost()
{
	if (auto* local = dynamic_cast<ClapPluginHost*>(host()))
	{
		local->onMainThread();
	}
	else if (auto* remote = dynamic_cast<ClapRemoteHostClient*>(host()))
	{
		remote->dispatchFeedback();
	}
}

bool ClapInstrument::reloadPlugin()
{
	const bool loaded = openPlugin();
	if (loaded) { initializeModels(); }
	return loaded;
}




void ClapInstrument::saveSettings(QDomDocument& doc, QDomElement& parent)
{
	parent.setAttribute(QStringLiteral("file"), m_path);
	parent.setAttribute(QStringLiteral("id"), m_classId);
	HostedInstrument::saveSettings(doc, parent);
}

void ClapInstrument::loadSettings(const QDomElement& parent)
{
	const QString path = parent.attribute(QStringLiteral("file"));
	const QString id = parent.attribute(QStringLiteral("id"));
	const bool changed = (!path.isEmpty() && path != m_path)
		|| (!id.isEmpty() && id != m_classId);
	if (!path.isEmpty()) { m_path = path; }
	if (!id.isEmpty()) { m_classId = id; }
	if (changed || !host()->isLoaded())
	{
		if (openPlugin()) { initializeModels(); }
	}
	HostedInstrument::loadSettings(parent);
}

gui::PluginView* ClapInstrument::instantiateView(QWidget* parent)
{
	return new gui::ClapInstrumentView(this, parent);
}




bool ClapInstrument::canUsePresetFiles() const
{
	return host() != nullptr && host()->isLoaded();
}




bool ClapInstrument::savePresetFile(const QString& path, QString* error)
{
	return clapPreset::save(host(), m_classId, path, error);
}




bool ClapInstrument::loadPresetFile(const QString& path, QString* error)
{
	if (!clapPreset::load(host(), m_classId, path, error))
	{
		return false;
	}
	// The plugin changed its parameters behind the models' back.
	parameterModels().refreshFromHost();
	return true;
}




QString ClapInstrument::nodeName() const
{
	return QStringLiteral("clapinstrument");
}

extern "C"
{

PLUGIN_EXPORT Plugin* lmms_plugin_main(Model* parent, void* data)
{
	return new ClapInstrument(static_cast<InstrumentTrack*>(parent),
		static_cast<const Plugin::Descriptor::SubPluginFeatures::Key*>(data));
}

}

} // namespace lmms
