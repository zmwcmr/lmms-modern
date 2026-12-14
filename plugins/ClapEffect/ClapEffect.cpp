/*
 * ClapEffect.cpp - CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapEffect.h"

#include <QDomElement>
#include <QTimer>

#include "AudioEngine.h"
#include "ClapEffectControlDialog.h"
#include "ClapPluginHost.h"
#include "ClapPresetFile.h"
#include "ClapRemoteHostClient.h"
#include "ClapSubPluginFeatures.h"
#include "Engine.h"
#include "Song.h"

#include "embed.h"
#include "plugin_export.h"

namespace lmms
{

extern "C"
{

Plugin::Descriptor PLUGIN_EXPORT clapeffect_plugin_descriptor =
{
	LMMS_STRINGIFY(PLUGIN_NAME),
	"CLAP",
	QT_TRANSLATE_NOOP("PluginBrowser", "CLAP effect host"),
	"LMMS developers",
	0x0100,
	Plugin::Type::Effect,
	new PixmapLoader("lmms-plugin-logo"),
	nullptr,
	new ClapSubPluginFeatures(Plugin::Type::Effect),
};

}

ClapEffect::ClapEffect(Model* parent,
	const Descriptor::SubPluginFeatures::Key* key) :
	HostedEffect(&clapeffect_plugin_descriptor, parent, key,
		makeClapPluginHost(remoteAudioBufferPeriods(
			Engine::audioEngine()->framesPerAudioBuffer(), Engine::audioEngine()->framesPerPeriod())))
{
	hostedControls().setCreateViewCallback([this] {
		return new gui::ClapEffectControlDialog(this);
	});
	if (key != nullptr)
	{
		m_path = key->attributes.value(QStringLiteral("file"));
		m_classId = key->attributes.value(QStringLiteral("id"));
		setDisplayName(key->name);
	}
	const bool loaded = openPlugin();
	if (loaded) { initializeModels(); }
	if (!loaded)
	{
		setDontRun(true);
		collectErrorForUI(tr("The CLAP effect %1 could not be loaded.")
			.arg(m_path));
	}
}

bool ClapEffect::openPlugin()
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




void ClapEffect::connectHostFeedback()
{
	auto connectCallbacks = [this](auto* clapHost) {
		if (clapHost == nullptr) { return; }
		clapHost->setParameterChangeCallback(
			[this](uint32_t id, double value) {
				hostedControls().parameterModels().setValueFromHost(id, value);
				if (Engine::getSong() != nullptr)
				{
					Engine::getSong()->setModified();
				}
			});
		clapHost->setParameterGestureCallback(
			[this](uint32_t id, bool begin) {
				hostedControls().parameterModels().applyParameterGesture(id, begin);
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
			this, &ClapEffect::pumpHost);
	}
	m_feedbackTimer->start();
}




void ClapEffect::pumpHost()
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

void ClapEffect::saveSettings(QDomDocument& doc, QDomElement& parent)
{
	parent.setAttribute(QStringLiteral("file"), m_path);
	parent.setAttribute(QStringLiteral("id"), m_classId);
	HostedEffect::saveSettings(doc, parent);
}

void ClapEffect::loadSettings(const QDomElement& parent)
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
	HostedEffect::loadSettings(parent);
}




bool ClapEffect::canUsePresetFiles() const
{
	return host() != nullptr && host()->isLoaded();
}




bool ClapEffect::reloadPlugin()
{
	PluginStateBlob state;
	if (host() != nullptr && host()->isLoaded())
	{
		state = host()->saveState();
	}
	if (!openPlugin())
	{
		return false;
	}
	initializeModels();
	if (!state.primary.isEmpty() || !state.secondary.isEmpty())
	{
		host()->loadState(state);
	}
	return true;
}




bool ClapEffect::savePresetFile(const QString& path, QString* error)
{
	return clapPreset::save(host(), m_classId, path, error);
}




bool ClapEffect::loadPresetFile(const QString& path, QString* error)
{
	if (!clapPreset::load(host(), m_classId, path, error))
	{
		return false;
	}
	// The plugin changed its parameters behind the models' back.
	hostedControls().parameterModels().refreshFromHost();
	return true;
}




extern "C"
{

PLUGIN_EXPORT Plugin* lmms_plugin_main(Model* parent, void* data)
{
	return new ClapEffect(parent,
		static_cast<const Plugin::Descriptor::SubPluginFeatures::Key*>(data));
}

}

} // namespace lmms
