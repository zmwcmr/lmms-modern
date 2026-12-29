/*
 * Vst3Effect.cpp - VST3 effect host
 *
 * Copyright (c) 2026 LMMS developers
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

#include "Vst3Effect.h"

#include "Vst3PluginHost.h"

#include <algorithm>

#include <QDomElement>
#include <QFileInfo>
#include <QStringList>

#include "AudioEngine.h"
#include "Engine.h"
#include "Song.h"
#include "PluginHostPolicy.h"
#include "Vst3Host.h"
#include "Vst3Preset.h"
#include "Vst3RemoteHostClient.h"
#include "Vst3SubPluginFeatures.h"

#include "embed.h"
#include "plugin_export.h"

namespace lmms
{

extern "C"
{

Plugin::Descriptor PLUGIN_EXPORT vst3effect_plugin_descriptor =
{
	LMMS_STRINGIFY(PLUGIN_NAME),
	"VST3",
	QT_TRANSLATE_NOOP("PluginBrowser", "Native VST3 effect host"),
	"LMMS developers",
	0x0100,
	Plugin::Type::Effect,
	new PixmapLoader("lmms-plugin-logo"),
	nullptr,
	new Vst3SubPluginFeatures(Plugin::Type::Effect),
};

}

Vst3Effect::Vst3Effect(Model* parent, const Descriptor::SubPluginFeatures::Key* key) :
	HostedEffect(&vst3effect_plugin_descriptor, parent, key,
		std::make_unique<Vst3PluginHost>()),
	m_key(key != nullptr ? *key : EffectKey()),
	m_controls(this)
{
	const bool loaded = openPlugin();
	setDisplayName(m_key.displayName());
	if (!loaded)
	{
		setDontRun(true);
		collectErrorForUI(tr("The VST3 effect %1 could not be loaded.")
			.arg(m_key.attributes.value(QStringLiteral("file"))));
	}
}

Vst3Effect::~Vst3Effect()
{
	static_cast<Vst3PluginHost*>(HostedEffect::host())->adopt(nullptr);
}

QString Vst3Effect::crashDetails() const
{
	auto* pluginHost = HostedEffect::host();
	return pluginHost != nullptr
		? pluginHost->hostCrashDetails() : QString();
}




bool Vst3Effect::openPlugin()
{
	const auto file = m_key.attributes.value(QStringLiteral("file"));
	const auto classId = m_key.attributes.value(QStringLiteral("class"));
	if (file.isEmpty() || classId.isEmpty())
	{
		return false;
	}

	double sampleRate = 44100.0;
	int blockSize = 4096;
	int bufferedPeriods = 1;
	if (auto* engine = Engine::audioEngine())
	{
		sampleRate = engine->outputSampleRate();
		blockSize = std::max<int>(engine->framesPerPeriod(), 4096);
		bufferedPeriods = remoteAudioBufferPeriods(engine->framesPerAudioBuffer(), engine->framesPerPeriod());
	}

	const PluginHostPolicyDecision hostPolicy =
		PluginHostPolicy::resolve(PluginFormat::Vst3);
	if (hostPolicy.mode == PluginHostMode::Isolated)
	{
		// Isolation is the default and is never silently replaced by an
		// in-process load when the helper is missing or fails.
		auto remote = std::make_unique<Vst3RemoteHostClient>(bufferedPeriods);
		QString error;
		if (remote->load(file, classId, sampleRate, blockSize, &error))
		{
			m_host = std::move(remote);
		}
		else
		{
			qWarning("VST3 isolated host failed: %s",
				error.toUtf8().constData());
		}
	}
	else
	{
		auto local = std::make_unique<Vst3Host>();
		QString error;
		if (local->load(file, classId, sampleRate, blockSize, &error))
		{
			m_host = std::move(local);
		}
		else
		{
			qWarning("VST3 in-process host failed: %s",
				error.toUtf8().constData());
		}
	}
	if (m_host == nullptr)
	{
		m_controls.initializeParameters();
		static_cast<Vst3PluginHost*>(HostedEffect::host())->adopt(nullptr);
		return false;
	}
	static_cast<Vst3PluginHost*>(HostedEffect::host())->adopt(m_host.get());
	m_controls.initializeParameters();
	if (applyDefaultState())
	{
		refreshParametersFromHost();
	}

	QStringList parameterNames;
	for (const auto& parameter : m_host->parameters())
	{
		if (!parameter.hidden)
		{
			parameterNames.push_back(parameter.name);
		}
	}
	m_controls.setPluginInfo(m_host->name(), m_host->vendor(), parameterNames);
	return true;
}

bool Vst3Effect::setProgram(int index)
{
	QMutexLocker locker(&m_mutex);
	const bool ok = m_host != nullptr && m_host->setProgram(index);
	if (ok) { setCustomPresetState(false); }
	return ok;
}

bool Vst3Effect::setUnit(int unitId)
{
	QMutexLocker locker(&m_mutex);
	const bool ok = m_host != nullptr && m_host->selectUnit(unitId);
	if (ok) { setCustomPresetState(false); }
	return ok;
}

void Vst3Effect::setParameterValue(uint32_t id, double value)
{
	QMutexLocker locker(&m_mutex);
	if (m_host != nullptr)
	{
		m_host->setParameterNormalised(id, value);
	}
}

Effect::ProcessStatus Vst3Effect::processImpl(SampleFrame* buf, const f_cnt_t frames)
{
	if (m_host == nullptr)
	{
		return ProcessStatus::ContinueIfNotQuiet;
	}
	if (!m_mutex.tryLock())
	{
		return ProcessStatus::ContinueIfNotQuiet;
	}

	const auto frameCount = static_cast<int>(frames);
	m_controls.queueParameterChanges(frameCount);
	HostedEffect::processImpl(buf, frames);
	m_mutex.unlock();
	return ProcessStatus::ContinueIfNotQuiet;
}

void Vst3Effect::saveSettings(QDomDocument& doc, QDomElement& parent)
{
	Effect::saveSettings(doc, parent);
	parent.setAttribute(QStringLiteral("file"),
		m_key.attributes.value(QStringLiteral("file")));
	parent.setAttribute(QStringLiteral("class"),
		m_key.attributes.value(QStringLiteral("class")));

	if (m_host != nullptr && m_host->isLoaded())
	{
		if (hasCustomPresetState())
		{
			parent.setAttribute(QStringLiteral("custompreset"),
				QStringLiteral("1"));
		}
		if (m_host->currentProgram() >= 0)
		{
			parent.setAttribute(QStringLiteral("program"), m_host->currentProgram());
		}
		if (m_host->currentUnit() >= 0)
		{
			parent.setAttribute(QStringLiteral("unit"), m_host->currentUnit());
		}
		const auto component = m_host->componentState();
		const auto controller = m_host->controllerState();
		if (component.isEmpty() && controller.isEmpty())
		{
			if (auto* song = Engine::getSong())
			{
				song->reportPluginSaveFailure();
			}
			qWarning() << "Could not save VST3 effect state for"
				<< m_key.attributes.value(QStringLiteral("file"));
		}
		else
		{
			if (!component.isEmpty())
			{
				parent.setAttribute(QStringLiteral("componentstate"),
					QString::fromLatin1(component.toBase64()));
			}
			if (!controller.isEmpty())
			{
				parent.setAttribute(QStringLiteral("controllerstate"),
					QString::fromLatin1(controller.toBase64()));
			}
		}
	}
	else
	{
		if (auto* song = Engine::getSong())
		{
			song->reportPluginSaveFailure();
		}
		qWarning() << "VST3 effect is not loaded while saving its state:"
			<< m_key.attributes.value(QStringLiteral("file"));
	}
}

void Vst3Effect::loadSettings(const QDomElement& parent)
{
	Effect::loadSettings(parent);
	if (m_host == nullptr)
	{
		const auto file = parent.attribute(QStringLiteral("file"));
		const auto classId = parent.attribute(QStringLiteral("class"));
		if (!file.isEmpty() && !classId.isEmpty())
		{
			m_key.attributes[QStringLiteral("file")] = file;
			m_key.attributes[QStringLiteral("class")] = classId;
			openPlugin();
		}
	}
	if (m_host == nullptr)
	{
		return;
	}

	// Select the program/unit before restoring the state: plugins can reset
	// their loaded sound when a program or unit is selected.
	if (parent.hasAttribute(QStringLiteral("program")))
	{
		m_controls.setProgram(parent.attribute(QStringLiteral("program")).toInt());
	}
	if (parent.hasAttribute(QStringLiteral("unit")))
	{
		m_controls.setUnit(parent.attribute(QStringLiteral("unit")).toInt());
	}
	const auto component = QByteArray::fromBase64(
		parent.attribute(QStringLiteral("componentstate")).toLatin1());
	const auto controller = QByteArray::fromBase64(
		parent.attribute(QStringLiteral("controllerstate")).toLatin1());
	if (!component.isEmpty() || !controller.isEmpty())
	{
		m_host->setState(component, controller);
	}
	m_controls.refreshParameters();
	m_controls.loadSettings(parent);
	// A saved program attribute alone means the state matches the program
	// list; an explicitly marked custom state must survive a reload.
	setCustomPresetState(
		parent.attribute(QStringLiteral("custompreset")) == QLatin1String("1")
		|| !parent.hasAttribute(QStringLiteral("program")));
}

void Vst3Effect::refreshParametersFromHost()
{
	m_controls.refreshParameters();
}




bool Vst3Effect::canUsePresetFiles() const
{
	return host() != nullptr && host()->isLoaded() && !classId().isEmpty();
}




bool Vst3Effect::reloadPlugin()
{
	if (m_host == nullptr)
	{
		return openPlugin();
	}
	// A dead host cannot answer a state request; do not block the reload.
	QByteArray component;
	QByteArray controller;
	if (!m_host->hasHostCrashed())
	{
		component = m_host->componentState();
		controller = m_host->controllerState();
	}
	m_host.reset();
	static_cast<Vst3PluginHost*>(HostedEffect::host())->adopt(nullptr);
	if (!openPlugin())
	{
		return false;
	}
	if (!component.isEmpty() || !controller.isEmpty())
	{
		m_host->setState(component, controller);
	}
	m_controls.refreshParameters();
	return true;
}




bool Vst3Effect::loadPresetFile(const QString& path, QString* error)
{
	auto* pluginHost = host();
	if (pluginHost == nullptr || classId().isEmpty())
	{
		if (error != nullptr) { *error = tr("No VST3 plugin is loaded."); }
		return false;
	}

	Vst3PresetData preset;
	if (!readVst3Preset(path, preset, error))
	{
		return false;
	}
	// A preset of another plugin would be applied as garbage state.
	if (!preset.classId.isEmpty()
		&& preset.classId.compare(classId(), Qt::CaseInsensitive) != 0)
	{
		if (error != nullptr)
		{
			*error = tr("\"%1\" belongs to another VST3 plugin.")
				.arg(QFileInfo(path).fileName());
		}
		return false;
	}

	{
		QMutexLocker locker(&m_mutex);
		if (!pluginHost->setState(preset.componentState,
			preset.controllerState))
		{
			if (error != nullptr)
			{
				*error = tr("The plugin rejected the preset.");
			}
			return false;
		}
	}
	m_controls.refreshParameters();
	// The loaded file no longer corresponds to the listed program.
	setCustomPresetState(true);
	return true;
}




bool Vst3Effect::savePresetFile(const QString& path, QString* error)
{
	auto* pluginHost = host();
	if (pluginHost == nullptr || classId().isEmpty())
	{
		if (error != nullptr) { *error = tr("No VST3 plugin is loaded."); }
		return false;
	}

	Vst3PresetData preset;
	preset.classId = classId();
	{
		QMutexLocker locker(&m_mutex);
		preset.componentState = pluginHost->componentState();
		preset.controllerState = pluginHost->controllerState();
	}
	if (preset.componentState.isEmpty())
	{
		if (error != nullptr)
		{
			*error = tr("The plugin did not provide any state to save.");
		}
		return false;
	}
	return writeVst3Preset(path, preset, error);
}




extern "C"
{

PLUGIN_EXPORT Plugin* lmms_plugin_main(Model* parent, void* data)
{
	return new Vst3Effect(parent,
		static_cast<const Plugin::Descriptor::SubPluginFeatures::Key*>(data));
}

}

} // namespace lmms
