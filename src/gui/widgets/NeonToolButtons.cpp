/*
 * NeonToolButtons.cpp - neon icon light for toolbars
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

#include "NeonToolButtons.h"

#include <QAbstractButton>
#include <QMenu>
#include <QEvent>
#include <QImage>
#include <QPalette>
#include <QPainter>
#include <QStyleOptionToolButton>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVariantAnimation>

#include "ConfigManager.h"
#include "LmmsStyle.h"
#include "ToolButton.h"
#include "embed.h"

namespace lmms::gui
{

namespace
{

// The toolbar light always attacks to full brightness; a tap shorter than the
// attack only delays the fade instead of shortening the glow.
constexpr int LightAttackMs = 140;
constexpr int LightFadeMs = 500;

// Tint just the icon, leaving the toolbar's button and menu handling to Qt.
class NeonToolButtonFilter : public QObject
{
public:
	explicit NeonToolButtonFilter(QToolButton* button)
		: QObject(button), m_button(button), m_record(isRecordButton(button)), m_lit(isLit()),
			m_lightLevel(m_lit ? 1.0 : 0.0)
	{
		m_lightAnimation.setEasingCurve(QEasingCurve::OutCubic);
		connect(&m_lightAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
			m_lightLevel = value.toReal();
			m_button->update();
		});
		connect(&m_lightAnimation, &QVariantAnimation::finished, this, [this] { finishPendingFade(); });
		// A tap can be shorter than a frame, so the press must start the light
		// even when no paint happens while the button is down.
		connect(m_button, &QAbstractButton::pressed, this, [this] { updateLight(); });
		connect(m_button, &QAbstractButton::clicked, this, [this] { updateLight(); });
		// Split buttons keep the light on while their menu is open, so the
		// square arrow segment reads as part of the same control.
		if (auto* menu = m_button->menu())
		{
			// aboutToShow fires before the popup is visible, so track the state
			// ourselves instead of asking isVisible().
			connect(menu, &QMenu::aboutToShow, this, [this] {
				m_menuOpen = true;
				updateLight();
			});
			connect(menu, &QMenu::aboutToHide, this, [this] {
				m_menuOpen = false;
				updateLight();
			});
		}
	}

protected:
	bool eventFilter(QObject* object, QEvent* event) override
	{
		if (object != m_button || event->type() != QEvent::Paint) return false;
		if (!m_button->isEnabled()
			|| ConfigManager::inst()->themeDir() != ConfigManager::inst()->defaultThemeDir())
		{
			m_lightAnimation.stop();
			m_lit = false;
			m_lightLevel = 0.0;
			return false;
		}

		updateLight();
		if (!m_record && m_lightLevel == 0.0) return false;

		// Reuse the button's own style option. Building one by hand resolves the
		// icon size differently from QToolButton::paintEvent, which made the icon
		// shrink while the light was visible.
		QStyleOptionToolButton option;
		if (const auto* toolButton = qobject_cast<ToolButton*>(m_button))
		{
			option = toolButton->styleOption();
		}
		else
		{
			option.initFrom(m_button);
			option.icon = m_button->icon();
			const auto* toolbar = qobject_cast<QToolBar*>(m_button->parentWidget());
			option.iconSize = !m_record && toolbar ? toolbar->iconSize() : m_button->iconSize();
			option.text = m_button->text();
			option.toolButtonStyle = m_button->toolButtonStyle();
			option.arrowType = m_button->arrowType();
			if (m_button->isChecked()) option.state |= QStyle::State_On;
			if (m_button->isDown()) option.state |= QStyle::State_Sunken;
			if (m_button->autoRaise()) option.state |= QStyle::State_AutoRaise;
			if (m_button->menu())
			{
				option.features |= QStyleOptionToolButton::HasMenu;
				// Split buttons keep their arrow segment; it has to be painted
				// with the lit icon instead of falling back to the widget.
				if (m_button->popupMode() == QToolButton::MenuButtonPopup)
				{
					option.features |= QStyleOptionToolButton::MenuButtonPopup;
				}
			}
		}
		// Pressing either half presses the whole control: the icon segment and
		// the arrow segment share the sunken plate while the light is held
		// (mouse down, or the menu the arrow opened).
		if (isPressed())
		{
			option.state |= QStyle::State_Sunken | QStyle::State_MouseOver;
		}
		option.icon = m_button->icon();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const auto source = option.icon.pixmap(option.iconSize, m_button->devicePixelRatioF());
#else
		const auto source = option.icon.pixmap(m_button->window()->windowHandle(), option.iconSize);
#endif
		if (source.isNull()) return false;

		// Composite in raster pixels and restore the icon's scale for Qt's label painter.
		QImage icon = source.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
		icon.setDevicePixelRatio(1.0);
		const auto tint = [](QImage& image, const QColor& color, qreal opacity = 1.0) {
			QPainter painter(&image);
			painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);
			painter.setOpacity(opacity);
			painter.fillRect(image.rect(), color);
		};
		// The recording light reuses the position line's recording colour so the
		// button and the timeline never disagree.
		const QColor lightColor(m_record ? "#e5484d" : "#18ed72");
		QImage result(icon.size(), QImage::Format_ARGB32_Premultiplied);
		result.fill(Qt::transparent);
		QPainter iconPainter(&result);
		if (m_lightLevel > 0.0)
		{
			auto glow = icon;
			tint(glow, lightColor);
			iconPainter.setOpacity(0.13 * m_lightLevel);
			const int offset = qMax(1, qRound(source.devicePixelRatioF()));
			for (const QPoint delta : {QPoint(-offset, 0), QPoint(offset, 0), QPoint(0, -offset), QPoint(0, offset)})
				iconPainter.drawImage(delta, glow);
			iconPainter.setOpacity(1.0);
		}
		// The record glyphs are semantic red in the artwork. Paint them in the
		// ordinary ink while idle so only an active recording looks lit.
		if (m_record) { tint(icon, embed::iconColor(embed::IconRole::Normal)); }
		if (m_lightLevel > 0.0) { tint(icon, lightColor, m_lightLevel); }
		iconPainter.drawImage(0, 0, icon);
		iconPainter.end();
		result.setDevicePixelRatio(source.devicePixelRatioF());
		option.icon = QIcon(QPixmap::fromImage(result));
		QPainter painter(m_button);
		m_button->style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, m_button);
		// The arrow is part of the same control, so it lights up together with
		// the icon instead of staying ink coloured.
		if (m_lightLevel > 0.0 && m_button->menu()
			&& m_button->popupMode() == QToolButton::MenuButtonPopup)
		{
			const QRect menuRect = m_button->style()->subControlRect(
				QStyle::CC_ToolButton, &option, QStyle::SC_ToolButtonMenu, m_button);
			const qreal size = qMax<qreal>(6.0, menuRect.height() / 4.5);
			const QPointF centre = QRectF(menuRect).center();
			QPolygonF arrow;
			arrow << QPointF(centre.x() - size / 2.0, centre.y() - size / 4.0)
				<< QPointF(centre.x() + size / 2.0, centre.y() - size / 4.0)
				<< QPointF(centre.x(), centre.y() + size / 3.0);
			QColor lit(lightColor);
			lit.setAlphaF(qBound<qreal>(0.0, m_lightLevel, 1.0));
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setPen(Qt::NoPen);
			painter.setBrush(lit);
			painter.drawPolygon(arrow);
		}
		return true;
	}

private:
	static bool isRecordButton(const QToolButton* button)
	{
		return button->objectName() == "recordButton"
			|| button->objectName() == "recordAccompanyButton"
			|| button->objectName() == "stepRecordButton";
	}

	bool isPressed() const
	{
		return m_button->isDown() || m_menuOpen;
	}

	bool isLit() const
	{
		// Real-time record buttons follow the recording state. Step recording
		// also lights on press, but uses the same red as its active state.
		if (m_record)
		{
			return m_button->property("lmmsRecordingActive").toBool()
				|| (m_button->objectName() == "stepRecordButton" && m_button->isDown());
		}
		// The loop button is a two-state cycler, so follow the timeline instead
		// of the button's down state.
		const auto loop = m_button->property("lmmsLoopActive");
		if (loop.isValid()) { return loop.toBool(); }
		return m_button->isChecked() || m_button->isDown()
			|| m_button->property("lmmsPlaybackActive").toBool()
			|| m_menuOpen;
	}

	void updateLight()
	{
		const bool lit = isLit();
		if (lit == m_lit) return;

		m_lit = lit;
		if (lit) { rise(); }
		else if (isAttacking()) { m_fadePending = true; }
		else { fadeOut(); }
	}

	//! True while the light is running towards full brightness.
	bool isAttacking() const
	{
		return m_lightAnimation.state() == QAbstractAnimation::Running
			&& m_lightAnimation.endValue().toReal() > 0.0;
	}

	//! A release during the attack only schedules the fade, so every click
	//! reaches peak brightness before dimming.
	void finishPendingFade()
	{
		if (!m_fadePending) return;
		m_fadePending = false;
		if (!isLit()) { fadeOut(); }
	}

	bool animationsEnabled() const
	{
		return LmmsStyle::uiAnimationDuration(m_button, 1) > 0;
	}

	//! The attack always runs for a short, fixed time regardless of how much
	//! the press already advanced it, so quick taps are still clearly visible.
	void rise()
	{
		m_fadePending = false;
		m_lightAnimation.stop();
		if (!animationsEnabled() || m_lightLevel >= 1.0)
		{
			m_lightLevel = 1.0;
			m_button->update();
			return;
		}
		m_lightAnimation.setDuration(LightAttackMs);
		m_lightAnimation.setStartValue(m_lightLevel);
		m_lightAnimation.setEndValue(1.0);
		m_lightAnimation.start();
	}

	void fadeOut()
	{
		const qreal current = m_lightLevel;
		const int duration = animationsEnabled() ? qRound(LightFadeMs * current) : 0;
		m_lightAnimation.stop();
		if (duration <= 0)
		{
			m_lightLevel = 0.0;
			m_button->update();
			return;
		}
		m_lightAnimation.setDuration(duration);
		m_lightAnimation.setStartValue(current);
		// Hold the peak briefly so a frame at full brightness is always painted.
		if (current >= 0.999) { m_lightAnimation.setKeyValueAt(0.08, 1.0); }
		m_lightAnimation.setEndValue(0.0);
		m_lightAnimation.start();
	}

	QToolButton* const m_button;
	const bool m_record;
	bool m_lit;
	qreal m_lightLevel;
	bool m_fadePending = false;
	bool m_menuOpen = false;
	QVariantAnimation m_lightAnimation;
};

// QToolBar's built-in overflow button paints a style arrow that is nearly
// invisible with this theme, so draw a three-dot ellipsis instead.
class ToolBarOverflowFilter : public QObject
{
public:
	explicit ToolBarOverflowFilter(QToolButton* button) : QObject(button), m_button(button) {}

protected:
	bool eventFilter(QObject* object, QEvent* event) override
	{
		if (object == m_button && event->type() == QEvent::Paint)
		{
			QPainter painter(m_button);
			painter.setRenderHint(QPainter::Antialiasing, true);

			QStyleOptionToolButton option;
			option.initFrom(m_button);
			if (m_button->isDown()) { option.state |= QStyle::State_Sunken; }
			m_button->style()->drawPrimitive(QStyle::PE_PanelButtonTool, &option, &painter, m_button);

			const qreal y = m_button->height() / 2.0 + (m_button->isDown() ? 1 : 0);
			const qreal x = m_button->width() / 2.0;
			painter.setPen(Qt::NoPen);
			painter.setBrush(m_button->palette().color(QPalette::WindowText));
			painter.drawEllipse(QPointF(x - 4.0, y), 1.5, 1.5);
			painter.drawEllipse(QPointF(x, y), 1.5, 1.5);
			painter.drawEllipse(QPointF(x + 4.0, y), 1.5, 1.5);
			return true;
		}
		return QObject::eventFilter(object, event);
	}

private:
	QToolButton* const m_button;
};

void attachLight(QToolBar* bar);

class ToolBarWatcher : public QObject
{
public:
	explicit ToolBarWatcher(QToolBar* bar) : QObject(bar), m_bar(bar) {}

protected:
	bool eventFilter(QObject* object, QEvent* event) override
	{
		if (object == m_bar
			&& (event->type() == QEvent::ChildAdded || event->type() == QEvent::Show
				|| event->type() == QEvent::Polish))
		{
			schedule();
		}
		return false;
	}

private:
	//! Defer the scan so partially constructed children are skipped.
	void schedule()
	{
		if (m_scheduled) { return; }
		m_scheduled = true;
		QTimer::singleShot(0, m_bar, [this] {
			m_scheduled = false;
			attachLight(m_bar);
		});
	}

	QToolBar* const m_bar;
	bool m_scheduled = false;
};

void attachLightToButton(QToolButton* button)
{
	const bool overflow = button->objectName() == QLatin1String("qt_toolbar_ext_button");
	// ui-spec §2.4: every toolbar button is an action unless its owner tagged it
	// as a toggle, mode, menu or transport button. The overflow button is a menu
	// button but keeps its custom ellipsis painting.
	if (!button->property("lmmsRole").isValid())
	{
		button->setProperty("lmmsRole", overflow ? "menu" : "action");
	}
	if (!button->property("lmmsSize").isValid()) { button->setProperty("lmmsSize", "regular"); }

	if (overflow)
	{
		if (!button->property("lmmsOverflowFilter").toBool())
		{
			button->installEventFilter(new ToolBarOverflowFilter(button));
			button->setProperty("lmmsOverflowFilter", true);
		}
		return;
	}
	if (button->property("lmmsNeonLight").toBool()) { return; }
	button->setProperty("lmmsNeonLight", true);
	button->installEventFilter(new NeonToolButtonFilter(button));
}

void attachLight(QToolBar* bar)
{
	for (auto* button : bar->findChildren<QToolButton*>())
	{
		attachLightToButton(button);
	}
}

} // namespace

void installNeonToolButtons(QToolBar* bar)
{
	if (!bar || bar->property("lmmsNeonToolButtons").toBool()) { return; }
	bar->setProperty("lmmsNeonToolButtons", true);
	bar->installEventFilter(new ToolBarWatcher(bar));
	attachLight(bar);
}

void installNeonToolButton(QToolButton* button)
{
	if (button) { attachLightToButton(button); }
}

} // namespace lmms::gui
