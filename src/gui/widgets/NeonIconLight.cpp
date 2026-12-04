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
#include <QEvent>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QStyleOptionButton>

#include "ConfigManager.h"
#include "LmmsStyle.h"
#include "NeonGlow.h"
#include "embed.h"

namespace lmms::gui
{

NeonIconLight::NeonIconLight(QAbstractButton* button, int iconSize, const QColor& litColor) :
	QObject(button), m_button(button), m_iconSize(iconSize), m_litColor(litColor)
{
	m_button->installEventFilter(this);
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
		m_animation.setDuration(neon::AttackMs);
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
	const int duration = animationsEnabled() ? qRound(neon::FadeMs * current) : 0;
	m_animation.stop();
	if (duration <= 0)
	{
		m_level = 0.0;
		rebuild();
		return;
	}
	m_animation.setDuration(duration);
	m_animation.setStartValue(current);
	if (current >= 0.999) { m_animation.setKeyValueAt(neon::FadeHoldFraction, 1.0); }
	m_animation.setEndValue(0.0);
	m_animation.start();
}

void NeonIconLight::rebuild()
{
	m_paintedIcon = {};
	const bool neonTheme = isNeonTheme();
	QPixmap base;
	if (!m_baseIcon.isNull())
	{
		if (!neonTheme || m_level <= 0.0 || !m_button->isEnabled())
		{
			m_button->update();
			return;
		}
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		base = m_baseIcon.pixmap(QSize(m_iconSize, m_iconSize), m_button->devicePixelRatioF());
#else
		base = m_baseIcon.pixmap(QSize(m_iconSize, m_iconSize));
#endif
	}
	else
	{
		const bool on = !m_onGlyph.isEmpty() && m_button->isChecked();
		const QString& glyph = on ? m_onGlyph : m_offGlyph;
		if (glyph.isEmpty()) { return; }
		const auto ink = embed::iconColor(m_button->isEnabled()
			? embed::IconRole::Normal : embed::IconRole::Disabled);
		base = neonTheme ? embed::getIconPixmap(glyph.toStdString(), m_iconSize, m_iconSize, ink)
			: embed::getIconPixmap(glyph.toStdString(), m_iconSize, m_iconSize);
		if (base.cacheKey() != m_sourceKey)
		{
			// Replace only the source glyph, not the animated light on each frame.
			m_sourceKey = base.cacheKey();
			m_button->setIcon(QIcon(base));
		}
	}
	if (neonTheme && m_button->isEnabled() && m_level > 0.0 && !base.isNull())
	{
		const auto lit = neon::buttonIcon(base, neon::CompactRadius - 1, m_litColor, m_level);
		m_paintedIcon = QIcon(lit);
		m_paintedSize = embed::logicalSize(lit);
	}
	m_button->update();
}

void NeonIconLight::applyTo(QIcon& icon, QSize& iconSize) const
{
	if (m_paintedIcon.isNull()) { return; }
	icon = m_paintedIcon;
	iconSize = m_paintedSize;
}

bool NeonIconLight::eventFilter(QObject* object, QEvent* event)
{
	if (object != m_button) { return false; }
	if (event->type() == QEvent::EnabledChange) { rebuild(); }
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
	if (event->type() == QEvent::DevicePixelRatioChange && m_level > 0.0) { rebuild(); }
#endif
	if (event->type() != QEvent::Paint || m_paintedIcon.isNull()) { return false; }

	// Sidebar buttons supply their own style option because their labels can
	// be rotated. Plain icon buttons use the normal push-button style.
	const auto* button = qobject_cast<const QPushButton*>(m_button);
	if (!button) { return false; }

	QStyleOptionButton option;
	option.initFrom(button);
	option.text = button->text();
	option.icon = button->icon();
	option.iconSize = button->iconSize();
	if (button->isFlat()) { option.features |= QStyleOptionButton::Flat; }
	if (button->menu()) { option.features |= QStyleOptionButton::HasMenu; }
	if (button->autoDefault()) { option.features |= QStyleOptionButton::AutoDefaultButton; }
	if (button->isDefault()) { option.features |= QStyleOptionButton::DefaultButton; }
	if (button->isDown()) { option.state |= QStyle::State_Sunken; }
	if (button->isChecked()) { option.state |= QStyle::State_On; }
	if (!button->isFlat() && !button->isDown()) { option.state |= QStyle::State_Raised; }

	// Large icon-only buttons (the settings page tabs) must not inflate their
	// icon box to the padded glow size: the style then centres a pixmap taller
	// than the contents rect and clips the top of the glyph. Draw the style
	// background without an icon and centre the lit pixmap ourselves.
	const bool centredIcon = option.text.isEmpty() && button->iconSize().height() >= 32;
	if (centredIcon) { option.icon = QIcon(); }
	else { applyTo(option.icon, option.iconSize); }

	QPainter painter(m_button);
	button->style()->drawControl(QStyle::CE_PushButton, &option, &painter, button);

	if (centredIcon && !m_paintedIcon.isNull())
	{
		QRect target(QPoint(), m_paintedSize);
		target.moveCenter(button->rect().center());
		m_paintedIcon.paint(&painter, target, Qt::AlignCenter,
			button->isEnabled() ? QIcon::Normal : QIcon::Disabled,
			button->isChecked() ? QIcon::On : QIcon::Off);
	}
	return true;
}

} // namespace lmms::gui
