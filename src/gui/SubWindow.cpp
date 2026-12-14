/*
 * SubWindow.cpp - Implementation of QMdiSubWindow that correctly tracks
 *   the geometry that windows should be restored to.
 *   Workaround for https://bugreports.qt.io/browse/QTBUG-256
 *   This implementation adds a custom themed title bar to
 *   the subwindow.
 *
 * Copyright (c) 2015 Colin Wallace <wallace.colin.a@gmail.com>
 * Copyright (c) 2016 Steffen Baranowsky <baramgb@freenet.de>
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

#include "SubWindow.h"

#include <algorithm>

#include <QAction>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QLabel>
#include <QLayout>
#include <QMdiArea>
#include <QMenu>
#include <QMetaMethod>
#include <QMoveEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QStyleOption>
#include <QStyleOptionTitleBar>
#include <QTimer>
#include <QVariantAnimation>
#include <QWindow>

#include "ConfigManager.h"
#include "DeprecationHelper.h"
#include "LmmsStyle.h"
#include "NeonGlow.h"
#include "RoundedCorners.h"
#include "embed.h"

namespace lmms::gui
{

namespace
{
constexpr auto ActiveTitleMarkerColor = "_lmms_activeTitleMarkerColor";

//! Plugin logos are artwork, not theme ink: they must not be tinted with the
//! state colour. A tile with opaque corners or any saturated pixel is a logo;
//! the monochrome editor glyphs keep their transparent corners and ink colour.
bool isArtworkIcon(const QPixmap& pixmap)
{
	const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
	if (image.isNull()) { return false; }
	const int w = image.width();
	const int h = image.height();
	if (w < 4 || h < 4) { return false; }

	const auto opaque = [&](int x, int y) { return qAlpha(image.pixel(x, y)) > 160; };
	if (opaque(0, 0) || opaque(w - 1, 0) || opaque(0, h - 1) || opaque(w - 1, h - 1))
	{
		return true;
	}

	for (int y = 0; y < h; ++y)
	{
		for (int x = 0; x < w; ++x)
		{
			if (qAlpha(image.pixel(x, y)) <= 160) { continue; }
			if (QColor::fromRgba(image.pixel(x, y)).hsvSaturation() > 40) { return true; }
		}
	}
	return false;
}
}


SubWindow::SubWindow(QWidget* parent, Qt::WindowFlags windowFlags)
	: QMdiSubWindow{parent, windowFlags}
	, m_buttonSize{20, 20}
	, m_titleBarHeight{titleBarHeight()}
	, m_hasFocus{false}
	, m_isDetachable{true}
	, m_activation{0.0}
	, m_activationAnimation{nullptr}
{
	// initialize the tracked geometry to whatever Qt thinks the normal geometry currently is.
	// this should always work, since QMdiSubWindows will not start as maximized
	m_trackedNormalGeom = normalGeometry();

	// inits the colors
	m_activeColor = Qt::SolidPattern;
	m_borderColor = Qt::black;

	// close, maximize, restore, and detach buttons
	auto createButton = [this](std::string_view iconName, const QString& tooltip) -> QPushButton* {
		auto button = new QPushButton{this};
		button->resize(m_buttonSize);
		button->setFocusPolicy(Qt::NoFocus);
		button->setCursor(Qt::ArrowCursor);
		button->setAttribute(Qt::WA_NoMousePropagation);
		button->setToolTip(tooltip);

		// Draw the pixmap with a QLabel so its devicePixelRatio is preserved.
		// QPushButton/QIcon downscales HiDPI pixmaps to the logical icon size.
		// ui-spec §2.4.2: the compact role pairs a 20 px box with a 14 px glyph.
		constexpr int glyphSize = 14;
		const QPixmap pixmap = embed::getIconPixmap(iconName, glyphSize, glyphSize);
		const QSize iconSize = embed::logicalSize(pixmap);
		auto icon = new QLabel{button};
		icon->setPixmap(pixmap);
		icon->setAttribute(Qt::WA_TransparentForMouseEvents);
		icon->setGeometry(QRect(QPoint((m_buttonSize.width() - iconSize.width()) / 2,
		                               (m_buttonSize.height() - iconSize.height()) / 2),
		                        iconSize));
		return button;
	};
	m_closeBtn = createButton("close", tr("Close"));
	m_closeBtn->setObjectName("subWindowCloseButton");
	m_closeBtn->installEventFilter(this);
	connect(m_closeBtn, &QPushButton::clicked, this, &QWidget::close);

	m_maximizeBtn = createButton("maximize", tr("Maximize"));
	m_maximizeBtn->installEventFilter(this);
	connect(m_maximizeBtn, &QPushButton::clicked, this, [this] { setWorkspaceMaximized(true); });

	m_restoreBtn = createButton("restore", tr("Restore"));
	m_restoreBtn->installEventFilter(this);
	connect(m_restoreBtn, &QPushButton::clicked, this, [this] { setWorkspaceMaximized(false); });

	m_detachBtn = createButton("detach", tr("Detach"));
	m_detachBtn->installEventFilter(this);
	connect(m_detachBtn, &QPushButton::clicked, this, &SubWindow::detach);

	// QLabel for the window title
	m_windowTitle = new QLabel( this );
	m_windowTitle->setFocusPolicy( Qt::NoFocus );
	m_windowTitle->setAttribute( Qt::WA_TransparentForMouseEvents, true );

	layout()->setSizeConstraint(QLayout::SetMinAndMaxSize);

	// Disable the minimize button and make sure that the custom window hint is set
	setWindowFlags((this->windowFlags() & ~Qt::WindowMinimizeButtonHint) | Qt::CustomizeWindowHint);
}




void SubWindow::paintEvent( QPaintEvent * )
{
	// Don't paint any of the other stuff if the sub window is maximized by Qt
	// so that only its child content is painted. The workspace-maximized state
	// keeps LMMS' own title bar.
	if (isMaximized()) { return; }

	QPainter p( this );
	QRect rect( 0, 0, width(), m_titleBarHeight );

	const bool isActive = windowState() & Qt::WindowActive;

	if (!m_activationAnimation) { m_activation = isActive ? 1.0 : 0.0; }
	const QBrush inactiveColor = p.pen().brush();
	p.fillRect(rect, inactiveColor);
	if (m_activation > 0.0)
	{
		p.save();
		p.setOpacity(m_activation);
		p.fillRect(rect, activeColor());
		p.restore();
	}

	// Optional separator is controlled by the theme; older themes leave it transparent.
	if (m_titleSeparatorColor.alpha() > 0)
	{
		p.setPen(m_titleSeparatorColor);
		p.drawLine(0, m_titleBarHeight - 1, width() - 1, m_titleBarHeight - 1);
	}

	// Window border. Follow the rounded shape so the mask edge and the drawn
	// frame agree; the side lines still start under the title bar.
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setPen(borderColor());
	p.setBrush(Qt::NoBrush);
	const auto radius = cornerRadius();
	p.drawRoundedRect(QRectF(0, 0, width(), height()).adjusted(0.5, 0.5, -0.5, -0.5),
		radius, radius);

	if (!widget()) { return; }

	const QRect iconRect = windowIconRect();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	const auto icon = widget()->windowIcon().pixmap(m_buttonSize, devicePixelRatioF());
#else
	const auto icon = widget()->windowIcon().pixmap(m_buttonSize);
#endif
	if (icon.isNull()) { return; }

	const auto glowColor = qGuiApp->property(ActiveTitleMarkerColor).value<QColor>();

	// Artwork must keep its own colours; mark the active window with a lit bar
	// beside the icon instead of tinting the logo.
	if (isArtworkIcon(icon))
	{
		p.drawPixmap(iconRect, icon);
		if (m_activation > 0.0 && glowColor.isValid())
		{
			p.save();
			p.setRenderHint(QPainter::Antialiasing, true);
			p.setPen(Qt::NoPen);
			const qreal barHeight = m_titleBarHeight / 2.0;
			const QRectF bar(1.0, (m_titleBarHeight - barHeight) / 2.0, 2.0, barHeight);
			QColor halo = glowColor;
			halo.setAlphaF(m_activation * 0.18);
			p.setBrush(halo);
			p.drawRoundedRect(bar.adjusted(-2.0, -3.0, 2.0, 3.0), 3.0, 3.0);
			QColor lit = glowColor;
			lit.setAlphaF(m_activation * 0.95);
			p.setBrush(lit);
			p.drawRoundedRect(bar, 1.0, 1.0);
			p.restore();
		}
		return;
	}

	if (m_activation <= 0.0 || !glowColor.isValid())
	{
		p.drawPixmap(iconRect, icon);
		return;
	}

	// Match the icon's resting size and centre the added light around it.
	const auto source = icon.scaled(m_buttonSize * icon.devicePixelRatioF(), Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	const auto lit = neon::buttonIcon(source, neon::CompactRadius - 1, glowColor, m_activation);
	const QSizeF litSize = QSizeF(lit.size()) / lit.devicePixelRatioF();
	p.setClipRect(rect);
	p.drawPixmap(QRectF(iconRect).center() - QPointF(litSize.width() / 2, litSize.height() / 2), lit);
}




void SubWindow::animateActivation(bool active)
{
	const qreal target = active ? 1.0 : 0.0;
	const bool neonTitle = qGuiApp->property(ActiveTitleMarkerColor).value<QColor>().isValid();
	const bool animateNeon = neonTitle && LmmsStyle::uiAnimationDuration(this, 1) > 0;

	if (animateNeon && m_activationAnimation)
	{
		// Brief activation still reaches full brightness before starting to fade.
		const bool lighting = m_activationAnimation->endValue().toReal() > 0.0;
		m_fadeAfterActivation = lighting && !active;
		if (lighting || !active) { return; }
	}
	m_fadeAfterActivation = false;

	if (m_activationAnimation)
	{
		QObject::disconnect(m_activationAnimation, nullptr, this, nullptr);
		m_activationAnimation->stop();
		m_activationAnimation->deleteLater();
		m_activationAnimation = nullptr;
	}

	int duration = LmmsStyle::uiAnimationDuration(this, 160);
	if (neonTitle)
	{
		duration = animateNeon ? (active ? neon::AttackMs : qRound(neon::FadeMs * m_activation)) : 0;
	}
	if (duration <= 0 || qFuzzyCompare(m_activation, target))
	{
		m_activation = target;
		update(0, 0, width(), m_titleBarHeight);
		return;
	}

	auto* animation = new QVariantAnimation(this);
	animation->setDuration(duration);
	animation->setStartValue(m_activation);
	animation->setEndValue(target);
	animation->setEasingCurve(QEasingCurve::OutCubic);
	if (neonTitle && !active && m_activation >= 0.999)
	{
		// Qt places keyframes on the eased timeline. Keep the hold at 8% of elapsed time.
		animation->setKeyValueAt(animation->easingCurve().valueForProgress(neon::FadeHoldFraction), 1.0);
	}
	m_activationAnimation = animation;

	connect(animation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
		m_activation = value.toReal();
		update(0, 0, width(), m_titleBarHeight);
	});
	connect(animation, &QVariantAnimation::finished, this, [this, animation, target] {
		m_activation = target;
		if (m_activationAnimation == animation) { m_activationAnimation = nullptr; }
		animation->deleteLater();
		update(0, 0, width(), m_titleBarHeight);
		if (m_fadeAfterActivation) { animateActivation(false); }
	});
	animation->start();
}




void SubWindow::updateRoundedCorners()
{
	const auto radius = cornerRadius();
	// The workspace canvas sits behind the window corners; fill them with that
	// surface colour so a translucent main window does not show the desktop.
	setRoundedCorners(*this, radius, {},
		radius > 0 ? palette().color(QPalette::Base) : QColor{});
}




int SubWindow::cornerRadius() const
{
	// A detached window is drawn by the window manager, and a maximized one
	// fills the workspace; both keep square corners.
	const bool rounded = !isDetached() && !isMaximized() && !isFullScreen() && !m_workspaceMaximized;
	return rounded ? WindowCornerRadius : 0;
}




void SubWindow::changeEvent( QEvent *event )
{
	QMdiSubWindow::changeEvent( event );

	if (event->type() == QEvent::WindowTitleChange || event->type() == QEvent::WindowStateChange)
	{
		adjustTitleBar();
		if ((isMaximized() || isFullScreen()) && widget()) { widget()->setGeometry(rect()); }
		updateRoundedCorners();
	}

	// Nothing may leave this window in Qt's own MDI maximize state: that puts
	// the system icon and the restore/close buttons into the menu bar. Convert
	// it right away, no matter who asked for it (window manager, project file,
	// double click on the title bar, Qt's own event filter on the child).
	if (event->type() == QEvent::WindowStateChange && isMaximized() && !m_convertingQtMaximize)
	{
		QTimer::singleShot(0, this, &SubWindow::convertQtMaximize);
	}
}




void SubWindow::setVisible(bool visible)
{
	if (isDetached() || visible)
	{
		// When detached, top-level window is the child widget itself. (This is janky and is best changed at some point.)
		// For that reason we forward show/hide to the child widget, and don't touch the hidden attached window frame.
		widget()->setVisible(visible);
	}
	if (!isDetached())
	{
		// When attached, visibility of the actual window is controlled by SubWindow.
		// Nevertheless, the subwindow contents still need to be visible, which is addressed above.
		QMdiSubWindow::setVisible(visible);
	}
	updateWorkspaceScrolling();
}




void SubWindow::showEvent(QShowEvent* e)
{
	if (ConfigManager::inst()->value("ui", "detachbehavior", "show") == "detached") { detach(); }
	if (isDetached())
	{
		widget()->setWindowState((widget()->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
	}
	if (auto* area = mdiArea())
	{
		connect(area, &QMdiArea::subWindowActivated, this, &SubWindow::activationChanged,
			Qt::UniqueConnection);
		animateActivation(area->activeSubWindow() == this);
	}
	updateRoundedCorners();
	hideStockTitleButtons();
}


void SubWindow::mousePressEvent(QMouseEvent* event)
{
	// The title icon opens LMMS' window menu. Handle it here so Qt does not
	// fall back to its stock MDI system menu for the same click.
	m_iconPressed = event->button() == Qt::LeftButton && windowIconRect().contains(event->pos());
	if (m_iconPressed)
	{
		event->accept();
		return;
	}

	// A maximized window is a fixed part of the workspace: without this the
	// user could drag its title bar and reveal the windows behind it.
	if (m_workspaceMaximized || isMaximized())
	{
		event->accept();
		return;
	}

	QMdiSubWindow::mousePressEvent(event);
}




void SubWindow::mouseReleaseEvent(QMouseEvent* event)
{
	if (m_iconPressed)
	{
		m_iconPressed = false;
		if (windowIconRect().contains(event->pos())) { showWindowMenu(globalPosition(event)); }
		event->accept();
		return;
	}

	QMdiSubWindow::mouseReleaseEvent(event);
}


void SubWindow::mouseDoubleClickEvent(QMouseEvent* event)
{
	// Double clicking the title bar toggles between filling the workspace and
	// the window's normal geometry, like Qt's own MDI maximize toggle. Qt only
	// handles this after a move operation started on the press, and a maximized
	// window doesn't start one, so both directions are handled here.
	if (event->button() == Qt::LeftButton && windowIconRect().contains(event->pos()))
	{
		// The first press already opened the window menu.
		event->accept();
		return;
	}

	const bool onTitleBar = lmms::position(event).y() < m_titleBarHeight;
	if (onTitleBar && event->button() == Qt::LeftButton)
	{
		if (m_workspaceMaximized)
		{
			setWorkspaceMaximized(false);
			event->accept();
			return;
		}
		if (isMaximized())
		{
			showNormal();
			event->accept();
			return;
		}
	}

	QMdiSubWindow::mouseDoubleClickEvent(event);
}


QRect SubWindow::windowIconRect() const
{
	return QRect(QPoint(3, (m_titleBarHeight - m_buttonSize.height()) / 2), m_buttonSize);
}




void SubWindow::showWindowMenu(const QPoint& globalPos)
{
	// LMMS' own window menu, replacing Qt's stock MDI system menu whose icons
	// came from QStyle::standardIcon() and never matched the theme.
	QMenu menu{this};

	const bool expanded = m_workspaceMaximized;
	QAction* expandAction = menu.addAction(embed::getIconPixmap(expanded ? "restore" : "maximize"),
		expanded ? tr("Restore") : tr("Maximize"));
	expandAction->setEnabled(expanded || (windowFlags() & Qt::WindowMaximizeButtonHint));

	QAction* stayOnTopAction = menu.addAction(embed::getIconPixmap("stay_on_top"), tr("Stay on Top"));
	stayOnTopAction->setCheckable(true);
	stayOnTopAction->setChecked(staysOnTop());

	menu.addSeparator();
	if (isDetachable())
	{
		menu.addAction(embed::getIconPixmap("detach"), tr("Detach"), this, &SubWindow::detach);
	}
	QAction* closeAction = menu.addAction(embed::getIconPixmap("close"), tr("Close"), this, &SubWindow::close);
	closeAction->setShortcuts(QKeySequence::Close);

	QAction* selected = menu.exec(globalPos);
	if (selected == expandAction) { setWorkspaceMaximized(!m_workspaceMaximized); }
	else if (selected == stayOnTopAction) { setStaysOnTop(stayOnTopAction->isChecked()); }
}




void SubWindow::contextMenuEvent(QContextMenuEvent* event)
{
	// Only the title bar belongs to the window chrome; right clicks inside the
	// content area are for the editor, not for us.
	if (event->pos().y() >= m_titleBarHeight)
	{
		event->ignore();
		return;
	}

	showWindowMenu(event->globalPos());
	event->accept();
}


bool SubWindow::staysOnTop() const
{
	return windowFlags().testFlag(Qt::WindowStaysOnTopHint);
}


void SubWindow::setStaysOnTop(bool on)
{
	if (on == staysOnTop()) { return; }

	setWindowFlag(Qt::WindowStaysOnTopHint, on);

	// Keep the stacking order coherent with the new hint, like Qt's own MDI
	// "Stay on Top" action does.
	if (on) { raise(); }
	else { lower(); }
}


void SubWindow::snapToWorkspace()
{
	if (!m_workspaceMaximized || m_snappingToWorkspace) { return; }

	auto* area = mdiArea();
	if (!area) { return; }

	const QRect workspace = area->viewport()->rect();
	if (geometry() == workspace) { return; }

	m_snappingToWorkspace = true;
	setGeometry(workspace);
	m_snappingToWorkspace = false;
}




bool SubWindow::isDetachable() const
{
	return m_isDetachable;
}




void SubWindow::setDetachable(bool on)
{
	m_isDetachable = on;
}




bool SubWindow::isDetached() const
{
	return widget()->windowFlags().testFlag(Qt::Window);
}




void SubWindow::setDetached(bool on)
{
	if (on) { detach(); }
	else { attach(); }
}




void SubWindow::elideText( QLabel *label, QString text )
{
	QFontMetrics metrix( label->font() );
	int width = label->width() - 2;
	QString clippedText = metrix.elidedText( text, Qt::ElideRight, width );
	label->setText( clippedText );
}




/**
 * @brief SubWindow::getTrueNormalGeometry
 * 
 *  same as QWidet::normalGeometry, but works properly under X11
 *  see https://bugreports.qt.io/browse/QTBUG-256
 */
QRect SubWindow::getTrueNormalGeometry() const
{
	return m_trackedNormalGeom;
}




QBrush SubWindow::activeColor() const
{
	return m_activeColor;
}




QColor SubWindow::borderColor() const
{
	return m_borderColor;
}




void SubWindow::setActiveColor( const QBrush & b )
{
	m_activeColor = b;
}




void SubWindow::setBorderColor( const QColor &c )
{
	m_borderColor = c;
}




void SubWindow::detach()
{
	if (!isDetachable() || isDetached()) { return; }

	const auto pos = mapToGlobal(widget()->pos());
	const bool shown = isVisible();

	auto flags = windowFlags();
	flags |= Qt::Window;
	flags &= ~Qt::SubWindow;
	flags |= Qt::WindowMinimizeButtonHint;

	hide();
	widget()->setWindowFlags(flags);

	if (shown) { widget()->show(); }

	widget()->move(pos);
}

void SubWindow::attach()
{
	if (!isDetached()) { return; }

	// The window manager may have maximized the detached top-level window, and
	// QMdiSubWindow mirrors the child's window state onto this frame. Neither
	// may come back into the workspace: LMMS only ever fills the workspace
	// itself, so drop the Qt states instead of restoring an MDI maximize.
	if (widget()->windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen))
	{
		widget()->setWindowState(widget()->windowState() & ~(Qt::WindowMaximized | Qt::WindowFullScreen));
	}
	if (isMaximized())
	{
		m_convertingQtMaximize = true;
		showNormal();
		m_convertingQtMaximize = false;
	}

	const bool shown = widget()->isVisible();

	auto frame = widget()->geometry();
	frame.moveTo(mdiArea()->mapFromGlobal(frame.topLeft()));
	frame += decorationMargins();

	// Make sure the window fully fits on screen
	frame.setSize({
		std::min(frame.width(), mdiArea()->width()),
		std::min(frame.height(), mdiArea()->height())
	});

	frame.moveTo(
		std::clamp(frame.left(), 0, mdiArea()->rect().width() - frame.width()),
		std::clamp(frame.top(), 0, mdiArea()->rect().height() - frame.height())
	);

	auto flags = windowFlags();
	flags &= ~Qt::Window;
	flags |= Qt::SubWindow;
	flags &= ~Qt::WindowMinimizeButtonHint;
	widget()->setWindowFlags(flags);

	if (shown)
	{
		widget()->show();
		show();
	}

	if (QGuiApplication::platformName() == "wayland")
	{
		// Workaround for wayland reporting position as 0-0
		// See https://doc.qt.io/qt-6.9/application-windows.html#wayland-peculiarities
		resize(frame.size());
	}
	else
	{
		setGeometry(frame);
	}

	// A window that filled the workspace before it was detached keeps doing so
	// after it is attached again.
	if (m_workspaceMaximized && mdiArea())
	{
		mdiArea()->viewport()->installEventFilter(this);
		setGeometry(mdiArea()->viewport()->rect());
		updateWorkspaceScrolling();
	}

	updateRoundedCorners();
}



int SubWindow::titleBarHeight() const
{
	QStyleOptionTitleBar so;
	so.titleBarState = Qt::WindowActive; // kThemeStateActiv
	so.titleBarFlags = Qt::Window;
	return style()->pixelMetric(QStyle::PM_TitleBarHeight, &so, this);
}




int SubWindow::frameWidth() const
{
	QStyleOptionFrame so;
	return style()->pixelMetric(QStyle::PM_MdiSubWindowFrameWidth, &so, this);
}




QMargins SubWindow::decorationMargins() const
{
	return {
		frameWidth(),     // left
		titleBarHeight(), // top
		frameWidth(),     // right
		frameWidth()      // bottom
	};
}




void SubWindow::updateTitleBar()
{
	adjustTitleBar();
}


void SubWindow::moveEvent( QMoveEvent * event )
{
	QMdiSubWindow::moveEvent( event );

	if (m_workspaceMaximized)
	{
		snapToWorkspace();
		return;
	}

	// if the window was moved and ISN'T minimized/maximized/fullscreen,
	// then save the current position
	if (!isExpanded() && !isMinimized())
	{
		m_trackedNormalGeom.moveTopLeft( event->pos() );
	}
}




void SubWindow::convertQtMaximize()
{
	if (!isMaximized()) { return; }

	// Keep the geometry the window restores to: setWorkspaceMaximized() would
	// otherwise store the geometry the window had while Qt had it maximized.
	const QRect normalGeometry = m_trackedNormalGeom;
	const bool wasWorkspaceMaximized = m_workspaceMaximized;

	m_convertingQtMaximize = true;
	showNormal();
	m_convertingQtMaximize = false;

	// While detached the frame is hidden; only record the intent. attach()
	// fills the workspace as soon as the window comes back.
	if (isDetached())
	{
		m_workspaceMaximized = true;
		return;
	}

	m_workspaceMaximized = false;
	setWorkspaceMaximized(true);

	if (wasWorkspaceMaximized) { m_trackedNormalGeom = normalGeometry; }
}


void SubWindow::setWorkspaceMaximized(bool on)
{
	if (on == m_workspaceMaximized) { return; }

	if (on) { m_trackedNormalGeom = geometry(); }
	m_workspaceMaximized = on;

	if (auto* area = mdiArea())
	{
		if (on)
		{
			area->viewport()->installEventFilter(this);
			setGeometry(area->viewport()->rect());
			area->setActiveSubWindow(this);
		}
		else
		{
			area->viewport()->removeEventFilter(this);
			setGeometry(m_trackedNormalGeom);
		}
	}

	updateWorkspaceScrolling();
	adjustTitleBar();
	updateRoundedCorners();
	update();
}


void SubWindow::updateWorkspaceScrolling()
{
	// Sub-windows that stick out of the workspace keep Qt's scroll bars alive.
	// While a window fills the workspace nothing outside it may be reachable by
	// scrolling, so the scroll bars go away, exactly like Qt's own MDI maximize.
	// Other windows reappear when the window is restored.
	auto* area = mdiArea();
	if (!area) { return; }

	bool blocked = false;
	for (auto* sub : area->subWindowList())
	{
		const auto* window = qobject_cast<SubWindow*>(sub);
		if (window && window->isWorkspaceMaximized() && window->isVisible())
		{
			blocked = true;
			break;
		}
	}

	if (blocked)
	{
		area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		area->horizontalScrollBar()->setRange(0, 0);
		area->verticalScrollBar()->setRange(0, 0);
	}
	else
	{
		area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		area->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	}
}


void SubWindow::hideStockTitleButtons()
{
	// QMdiSubWindow creates its own stock title buttons (qt_mdi_close_button and
	// friends) as direct children with system icons. LMMS paints a custom title
	// bar, so those must never show up - they used to appear as unstyled icons
	// when maximized.
	//
	// Only the direct children are relevant, and the scan must stay shallow:
	// changeEvent() runs this, and focus changes can deliver it while the
	// content tree is being destroyed (clearing a project deletes clip views,
	// whose destructor moves focus to the track container). Qt's
	// QObjectPrivate::deleteChildren() stores a null in each child slot before
	// deleting the child, so a recursive findChildren() walk would dereference
	// that null inside the content tree and crash.
	const QObjectList children = QObject::children();
	for (QObject* child : children)
	{
		if (auto* button = qobject_cast<QAbstractButton*>(child);
			button && button->objectName().startsWith(QLatin1String("qt_mdi_")))
		{
			button->hide();
		}
	}
}


void SubWindow::adjustTitleBar()
{
	hideStockTitleButtons();

	// Don't show the title or any button if the sub window is maximized. Otherwise they
	// might show up behind the actual maximized content of the child widget.
	if (isMaximized())
	{
		m_closeBtn->hide();
		m_maximizeBtn->hide();
		m_restoreBtn->hide();
		m_detachBtn->hide();
		m_windowTitle->hide();

		return;
	}

	// The sub window is not maximized, i.e. the title must be shown
	// as well as some buttons.

	// Title adjustments
	m_windowTitle->show();

	// button adjustments
	m_maximizeBtn->hide();
	m_restoreBtn->hide();
	m_detachBtn->hide();

	const int rightSpace = 3;
	const int buttonGap = 1;
	const int menuButtonSpace = 24;

	auto buttonPos = QPoint{width() - rightSpace - m_buttonSize.width(),
		(m_titleBarHeight - m_buttonSize.height()) / 2};
	const auto buttonStep = QPoint{m_buttonSize.width() + buttonGap, 0};

	// Lay out the visible buttons in order from the right edge.
	int buttonBarWidth = rightSpace - buttonGap;
	const auto placeButton = [&](QPushButton* button) {
		button->move(buttonPos);
		button->show();
		buttonPos -= buttonStep;
		buttonBarWidth += buttonStep.x();
	};
	placeButton(m_closeBtn);

	// we're keeping the restore button around if we open projects
	// from older versions that have saved minimized windows
	if (isMinimized() || m_workspaceMaximized)
	{
		placeButton(m_restoreBtn);
	}
	else if (windowFlags() & Qt::WindowMaximizeButtonHint)
	{
		placeButton(m_maximizeBtn);
	}

	if (isDetachable())
	{
		placeButton(m_detachBtn);
	}

	if( widget() )
	{
		// title QLabel adjustments
		m_windowTitle->setAlignment( Qt::AlignHCenter );
		m_windowTitle->setFixedWidth( widget()->width() - ( menuButtonSpace + buttonBarWidth ) );
		m_windowTitle->move( menuButtonSpace,
			( m_titleBarHeight / 2 ) - ( m_windowTitle->sizeHint().height() / 2 ) - 1 );

		// if minimized we can't use widget()->width(). We have to hard code the width,
		// as the width of all minimized windows is the same.
		if( isMinimized() )
		{
			m_windowTitle->setFixedWidth( 120 );
		}

		// truncate the label string if the window is to small. Adds "..."
		elideText( m_windowTitle, widget()->windowTitle() );
		m_windowTitle->setTextInteractionFlags( Qt::NoTextInteraction );
		m_windowTitle->adjustSize();
	}
}



void SubWindow::focusChanged( QMdiSubWindow *subWindow )
{
	if( m_hasFocus && subWindow != this )
	{
		m_hasFocus = false;
		animateActivation(false);
		emit focusLost();
	}
	else if( subWindow == this )
	{
		m_hasFocus = true;
		animateActivation(true);
	}
}




void SubWindow::activationChanged(QMdiSubWindow* subWindow)
{
	animateActivation(subWindow == this);
}




void SubWindow::resizeEvent( QResizeEvent * event )
{
	// When the parent QMdiArea gets resized, maximized subwindows also gets resized, if any.
	// In that case, we should call QMdiSubWindow::resizeEvent first
	// to ensure we get the correct window state.
	QMdiSubWindow::resizeEvent( event );
	adjustTitleBar();

	// A workspace-maximized window always covers the whole workspace; it can
	// not be resized away from it either.
	if (m_workspaceMaximized) { snapToWorkspace(); }

	// Qt keeps reserving the title-bar strip for a maximized sub-window and
	// paints its own frame there. LMMS has no title bar in that state, so let
	// the child fill the whole window instead of being pushed down by it.
	if ((isMaximized() || isFullScreen()) && widget())
	{
		widget()->setGeometry(rect());
	}

	// if the window was resized and ISN'T minimized/maximized/fullscreen,
	// then save the current size
	if (!isExpanded() && !isMinimized())
	{
		m_trackedNormalGeom.setSize( event->size() );
	}

	updateRoundedCorners();
}




bool SubWindow::eventFilter(QObject* obj, QEvent* event)
{
	if (m_workspaceMaximized && mdiArea() && obj == mdiArea()->viewport()
		&& event->type() == QEvent::Resize)
	{
		setGeometry(mdiArea()->viewport()->rect());
		return false;
	}

	// The title buttons are handled on press instead of on release. Activating
	// the sub-window steals Qt's mouse grab before the press reaches the button,
	// so the matching release never arrives and QPushButton::clicked would not
	// fire. Acting on the press makes the first click always count, whether the
	// window was active or not.
	if (event->type() == QEvent::MouseButtonPress
		&& static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
	{
		const bool isTitleButton = obj == m_closeBtn || obj == m_maximizeBtn
			|| obj == m_restoreBtn || obj == m_detachBtn;
		if (!isTitleButton) { return QMdiSubWindow::eventFilter(obj, event); }

		if (auto* area = mdiArea()) { area->setActiveSubWindow(this); }
		raise();

		if (obj == m_closeBtn) { close(); }
		else if (obj == m_maximizeBtn) { setWorkspaceMaximized(true); }
		else if (obj == m_restoreBtn) { setWorkspaceMaximized(false); }
		else { detach(); }

		// Swallow the press so the button does not also fire on release.
		return true;
	}

	if (obj != static_cast<QObject*>(widget()))
	{
		return QMdiSubWindow::eventFilter(obj, event);
	}

	switch (event->type())
	{
		case QEvent::Close:
			if (isDetached())
			{
				QString detachBehavior = ConfigManager::inst()->value("ui", "detachbehavior", "show");
				if (detachBehavior == "show")
				{
					attach();
					event->ignore();
					return true;
				}
				else if (detachBehavior == "hide")
				{
					attach();
					hide();
					event->ignore();
					return QMdiSubWindow::eventFilter(obj, event);
				}
				else if (detachBehavior == "detached")
				{
					event->accept();
					return QMdiSubWindow::eventFilter(obj, event);
				}
			}
			else
			{
				hide();
			}
			return QMdiSubWindow::eventFilter(obj, event);
			
		case QEvent::Hide:
			layout()->setSizeConstraint(QLayout::SetNoConstraint);
			return QMdiSubWindow::eventFilter(obj, event);

		case QEvent::Show:
			layout()->setSizeConstraint(QLayout::SetMinAndMaxSize);
			return QMdiSubWindow::eventFilter(obj, event);

		default:
			return QMdiSubWindow::eventFilter(obj, event);
	}
}


} // namespace lmms::gui
