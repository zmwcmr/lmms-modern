/*
 * Vst3EffectControls.cpp - controls for the VST3 effect host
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

#include "Vst3EffectControls.h"

#include <QDomElement>
#include <QMutexLocker>

#include "Vst3Effect.h"
#include "Vst3EffectControlDialog.h"
#include "Vst3Host.h"

namespace lmms
{

Vst3EffectControls::Vst3EffectControls(Vst3Effect* effect) :
	EffectControls(effect),
	m_effect(effect)
{
}

void Vst3EffectControls::saveSettings(QDomDocument& doc, QDomElement& parent)
{
	m_parameterModels.saveSettings(doc, parent);
	parent.setAttribute(QStringLiteral("bypassed"),
		isBypassed() ? QStringLiteral("1") : QStringLiteral("0"));
	parent.setAttribute(QStringLiteral("sidechainbus"),
		QString::number(sidechainBus()));
}

void Vst3EffectControls::loadSettings(const QDomElement& parent)
{
	m_parameterModels.loadSettings(parent);
	m_parameterModels.refreshFromHost();
	setBypassed(parent.attribute(QStringLiteral("bypassed"))
		== QLatin1String("1"));
	if (parent.hasAttribute(QStringLiteral("sidechainbus")))
	{
		setSidechainBus(parent.attribute(
			QStringLiteral("sidechainbus")).toInt());
	}
}

gui::EffectControlDialog* Vst3EffectControls::createView()
{
	return new gui::Vst3EffectControlDialog(this);
}

int Vst3EffectControls::controlCount()
{
	return m_parameterModels.count();
}

void Vst3EffectControls::setPluginInfo(const QString& name, const QString& vendor,
	const QStringList& parameterNames)
{
	m_pluginName = name;
	m_pluginVendor = vendor;
	m_parameterNames = parameterNames;
}

void Vst3EffectControls::initializeParameters()
{
	m_parameterModels.initialize(this, m_effect != nullptr ? m_effect->host() : nullptr);
}

void Vst3EffectControls::queueParameterChanges(int frames)
{
	m_parameterModels.queueChanges(frames);
}

void Vst3EffectControls::refreshParameters()
{
	m_parameterModels.refreshFromHost();
}

bool Vst3EffectControls::isBypassed() const
{
	return m_effect != nullptr && m_effect->isBypassed();
}




int Vst3EffectControls::sidechainBus() const
{
	return m_effect != nullptr ? m_effect->sidechainBus() : 1;
}




void Vst3EffectControls::setSidechainBus(int bus)
{
	if (m_effect != nullptr) { m_effect->setSidechainBus(bus); }
}




void Vst3EffectControls::setBypassed(bool bypassed)
{
	if (m_effect != nullptr)
	{
		m_effect->setBypassed(bypassed);
	}
}




Vst3HostBase* Vst3EffectControls::host() const
{
	return m_effect != nullptr ? m_effect->host() : nullptr;
}

bool Vst3EffectControls::setProgram(int index)
{
	if (m_effect == nullptr || m_effect->host() == nullptr)
	{
		return false;
	}
	return m_effect->setProgram(index);
}

bool Vst3EffectControls::setUnit(int unitId)
{
	if (m_effect == nullptr || m_effect->host() == nullptr)
	{
		return false;
	}
	return m_effect->setUnit(unitId);
}

void Vst3EffectControls::setParameterValue(uint32_t id, double value)
{
	if (m_effect != nullptr)
	{
		m_effect->setParameterValue(id, value);
	}
}

void Vst3EffectControls::setQueueCallback(
	std::function<void(uint32_t, double, int)> callback)
{
	m_parameterModels.setQueueCallback(std::move(callback));
}

} // namespace lmms
