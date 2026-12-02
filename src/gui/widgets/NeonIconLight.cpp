/*
 * NeonIconLight.cpp - animated neon light for a button icon
 *
 * Copyright (c) 2026 LMMS contributors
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

#include "NeonIconLight.h"

#include <QAbstractButton>
#include <QIcon>
#include <QPainter>
#include <QPixmap>

#include "ConfigManager.h"
#include "LmmsStyle.h"
#include "embed.h"

namespace lmms::gui
{

namespace
{
constexpr int AttackMs = 140;
constexpr int FadeMs = 500;
constexpr qreal HaloOpacity = 0.25;
}

NeonIconLight::NeonIconLight(QAbstractButton* button, int iconSize, const QColor& litColor) :
	QObject(button), m_button(button), m_iconSize(iconSize), m_litColor(litColor)
{
	m_animation.setEasingCurve(QEasingCurve::OutCubic);
	connect(&m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
		m_level = value.toReal();
		rebuild();
	});
	connect(&m_animation, &QVariantAnimation::finished, this, [this] {
		if (!m_pendingFade) { return; }
		m_pendingFade = false;
		if (!m_button->isChecked()) { fadeOut(); }
	});
}

void NeonIconLight::setGlyphs(std::string_view offGlyph, std::string_view onGlyph)
{
	m_offGlyph = QString::fromUtf8(offGlyph.data(), offGlyph.size());
	m_onGlyph = QString::fromUtf8(onGlyph.data(), onGlyph.size());

	connect(m_button, &QAbstractButton::toggled, this, [this] {
		rebuild();
		animateTo(m_button->isChecked());
	});

	m_level = m_button->isChecked() ? 1.0 : 0.0;
	rebuild();
}

void NeonIconLight::setGlyph(std::string_view glyph)
{
	m_offGlyph = QString::fromUtf8(glyph.data(), glyph.size());
	m_onGlyph = m_offGlyph;
	rebuild();
}

void NeonIconLight::setIcon(const QIcon& icon)
{
	m_baseIcon = icon;
	connect(m_button, &QAbstractButton::toggled, this, [this] {
		rebuild();
		animateTo(m_button->isChecked());
	});

	m_level = m_button->isChecked() ? 1.0 : 0.0;
	rebuild();
}

void NeonIconLight::setLit(bool lit)
{
	animateTo(lit);
}

bool NeonIconLight::isNeonTheme() const
{
	return ConfigManager::inst()->themeDir() == ConfigManager::inst()->defaultThemeDir();
}

bool NeonIconLight::animationsEnabled() const
{
	return LmmsStyle::uiAnimationDuration(m_button, 1) > 0;
}

bool NeonIconLight::isAttacking() const
{
	return m_animation.state() == QAbstractAnimation::Running
		&& m_animation.endValue().toReal() > 0.0;
}

void NeonIconLight::animateTo(bool lit)
{
	if (lit)
	{
		m_pendingFade = false;
		m_animation.stop();
		if (!animationsEnabled() || m_level >= 1.0)
		{
			m_level = 1.0;
			rebuild();
			return;
		}
		m_animation.setDuration(AttackMs);
		m_animation.setStartValue(m_level);
		m_animation.setEndValue(1.0);
		m_animation.start();
	}
	else
	{
		// Let a running attack reach full brightness before fading.
		if (isAttacking()) { m_pendingFade = true; return; }
		fadeOut();
	}
}

void NeonIconLight::fadeOut()
{
	const qreal current = m_level;
	const int duration = animationsEnabled() ? qRound(FadeMs * current) : 0;
	m_animation.stop();
	if (duration <= 0)
	{
		m_level = 0.0;
		rebuild();
		return;
	}
	m_animation.setDuration(duration);
	m_animation.setStartValue(current);
	if (current >= 0.999) { m_animation.setKeyValueAt(0.08, 1.0); }
	m_animation.setEndValue(0.0);
	m_animation.start();
}

void NeonIconLight::rebuild()
{
	// Buttons that hand in their own artwork (the sidebar pages) keep that
	// pixmap; only the light is added on top of it.
	if (!m_baseIcon.isNull())
	{
		if (!isNeonTheme()) { return; }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const QPixmap base = m_baseIcon.pixmap(QSize(m_iconSize, m_iconSize), m_button->devicePixelRatioF());
#else
		const QPixmap base = m_baseIcon.pixmap(QSize(m_iconSize, m_iconSize));
#endif
		if (base.isNull()) { return; }
		if (m_level <= 0.0) { m_button->setIcon(m_baseIcon); }
		else { m_button->setIcon(QIcon(litPixmap(base))); }
		return;
	}

	const bool on = !m_onGlyph.isEmpty() && m_button->isChecked();
	const QString& glyph = on ? m_onGlyph : m_offGlyph;
	if (glyph.isEmpty()) { return; }

	if (!isNeonTheme())
	{
		m_button->setIcon(QIcon(embed::getIconPixmap(glyph.toStdString(), m_iconSize, m_iconSize)));
		return;
	}

	const auto ink = embed::iconColor(m_button->isEnabled()
		? embed::IconRole::Normal
		: embed::IconRole::Disabled);
	const QPixmap base = embed::getIconPixmap(glyph.toStdString(), m_iconSize, m_iconSize, ink);
	if (base.isNull()) { return; }

	if (m_level <= 0.0)
	{
		m_button->setIcon(QIcon(base));
		return;
	}

	m_button->setIcon(QIcon(litPixmap(base)));
}

QPixmap NeonIconLight::litPixmap(const QPixmap& base) const
{
	const qreal dpr = base.devicePixelRatioF();
	const QRectF logicalRect(QPointF(0, 0), QSizeF(base.size()) / dpr);

	QPixmap tinted = base;
	{
		QPainter tint(&tinted);
		tint.setCompositionMode(QPainter::CompositionMode_SourceAtop);
		tint.setOpacity(m_level);
		tint.fillRect(logicalRect, m_litColor);
	}

	QPixmap result(base.size());
	result.setDevicePixelRatio(dpr);
	result.fill(Qt::transparent);
	QPainter paint(&result);
	if (const qreal halo = HaloOpacity * m_level; halo > 0.0)
	{
		paint.setOpacity(halo);
		for (const auto& offset : {QPoint{-1, 0}, QPoint{1, 0}, QPoint{0, -1}, QPoint{0, 1}})
		{
			paint.drawPixmap(offset, tinted);
		}
	}
	paint.setOpacity(1.0);
	paint.drawPixmap(0, 0, tinted);
	return result;
}

} // namespace lmms::gui
