/*
 * ClapEffect.cpp - CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapEffect.h"

#include <QDomElement>

#include "AudioEngine.h"
#include "ClapPluginHost.h"
#include "ClapSubPluginFeatures.h"
#include "Engine.h"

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
		std::make_unique<ClapPluginHost>())
{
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
	return host()->load(request);
}

void ClapEffect::saveSettings(QDomDocument& doc, QDomElement& parent)
{
	parent.setAttribute(QStringLiteral("file"), m_path);
	parent.setAttribute(QStringLiteral("id"), m_classId);
	HostedEffect::saveSettings(doc, parent);
}

void ClapEffect::loadSettings(const QDomElement& parent)
{
	m_path = parent.attribute(QStringLiteral("file"));
	m_classId = parent.attribute(QStringLiteral("id"));
	const bool loaded = openPlugin();
	if (loaded) { initializeModels(); }
	HostedEffect::loadSettings(parent);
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
