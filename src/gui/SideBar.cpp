/*
 * SideBar.cpp - side-bar in LMMS' MainWindow
 *
 * Copyright (c) 2004-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QSplitter>
#include <QEvent>
#include <QGuiApplication>
#include <QMdiArea>
#include <QPaintEvent>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QToolButton>
#include <QWindow>
#include <algorithm>

#include "embed.h"
#include "LmmsStyle.h"
#include "NeonIconLight.h"
#include "SideBar.h"
#include "SideBarWidget.h"

namespace lmms::gui
{

namespace
{
constexpr int PreviewQuietTime = 24;

int slideDuration(const QWidget* widget)
{
	return LmmsStyle::uiAnimationDuration(widget, 240);
}

QEasingCurve::Type slideEasing(bool opening)
{
	return opening ? QEasingCurve::OutQuart : QEasingCurve::OutCubic;
}

QBrush workspaceBackground(const QMdiArea* workspace)
{
	const auto background = workspace->background();
	return background.style() == Qt::NoBrush ? workspace->palette().brush(QPalette::Window) : background;
}

class WorkspacePreview : public QWidget
{
public:
	WorkspacePreview(QWidget* parent, QPixmap snapshot, QBrush background, const QMdiArea* workspace)
		: QWidget(parent), m_snapshot(std::move(snapshot)), m_background(std::move(background))
	{
		setAttribute(Qt::WA_OpaquePaintEvent);
		setAttribute(Qt::WA_StaticContents);
		setAttribute(Qt::WA_TransparentForMouseEvents);

		// The scroll bars live in QAbstractScrollArea's internal containers, so
		// map them into the workspace's coordinates.
		const auto rectInWorkspace = [workspace](const QWidget* widget) {
			return QRect(widget->mapTo(workspace, QPoint(0, 0)), widget->size());
		};
		m_contentRect = rectInWorkspace(workspace->viewport());
		const auto* verticalBar = workspace->verticalScrollBar();
		const auto* horizontalBar = workspace->horizontalScrollBar();
		m_verticalBarRect = verticalBar->isVisible() ? rectInWorkspace(verticalBar) : QRect{};
		m_horizontalBarRect = horizontalBar->isVisible() ? rectInWorkspace(horizontalBar) : QRect{};
		m_snapshotSize = QSize(qRound(m_snapshot.width() / m_snapshot.devicePixelRatio()),
			qRound(m_snapshot.height() / m_snapshot.devicePixelRatio()));
	}

protected:
	void paintEvent(QPaintEvent* event) override
	{
		QPainter painter(this);
		painter.fillRect(event->rect(), m_background);

		const qreal ratio = m_snapshot.devicePixelRatio();
		const auto sourceRect = [ratio](const QRect& rect) {
			return QRect(qRound(rect.x() * ratio), qRound(rect.y() * ratio),
				qRound(rect.width() * ratio), qRound(rect.height() * ratio));
		};

		// The page travels with the workspace's moving left edge.
		if (!m_contentRect.isEmpty())
		{
			painter.drawPixmap(m_contentRect, m_snapshot, sourceRect(m_contentRect));
		}

		// The scroll bars are pinned to the workspace's fixed right/bottom edge,
		// so they must not travel with the snapshot.
		const int barGap = m_verticalBarRect.isEmpty() ? 0
			: m_snapshotSize.width() - (m_verticalBarRect.x() + m_verticalBarRect.width());
		const int verticalBarLeft = m_verticalBarRect.isEmpty() ? width()
			: width() - barGap - m_verticalBarRect.width();
		if (!m_horizontalBarRect.isEmpty())
		{
			const int bottomGap = m_snapshotSize.height()
				- (m_horizontalBarRect.y() + m_horizontalBarRect.height());
			const int barWidth = verticalBarLeft - m_horizontalBarRect.x();
			if (barWidth > 0)
			{
				painter.drawPixmap(QRect(m_horizontalBarRect.x(),
					height() - bottomGap - m_horizontalBarRect.height(),
					barWidth, m_horizontalBarRect.height()),
					m_snapshot, sourceRect(m_horizontalBarRect));
			}
		}
		if (!m_verticalBarRect.isEmpty())
		{
			painter.drawPixmap(QRect(verticalBarLeft, m_verticalBarRect.y(),
				m_verticalBarRect.width(), m_verticalBarRect.height()),
				m_snapshot, sourceRect(m_verticalBarRect));
		}
	}

private:
	QPixmap m_snapshot;
	QBrush m_background;
	QRect m_contentRect;
	QRect m_verticalBarRect;
	QRect m_horizontalBarRect;
	QSize m_snapshotSize;
};
}

SideBarWorkspace::SideBarWorkspace(QSplitter* splitter, QMdiArea* workspace)
	: QWidget(splitter), m_workspace(workspace)
{
	setSizePolicy(workspace->sizePolicy());
	setAttribute(Qt::WA_StaticContents);
	setAutoFillBackground(true);
	setAttribute(Qt::WA_StyledBackground);
	m_workspace->setParent(this);
	m_workspace->show();
}

QSize SideBarWorkspace::sizeHint() const { return m_workspace->sizeHint(); }
QSize SideBarWorkspace::minimumSizeHint() const { return m_workspace->minimumSizeHint(); }

bool SideBarWorkspace::canClipWorkspace() const
{
	if (m_workspace->internalWinId()) { return false; }
	for (const auto* child : m_workspace->findChildren<QWidget*>())
	{
		if (child->isVisible() && (child->internalWinId() || child->testAttribute(Qt::WA_NativeWindow))) { return false; }
	}
	return true;
}

void SideBarWorkspace::preparePreview()
{
	if (!m_preparedSnapshot.isNull()) { return; }
	// The capture sends paint events itself. Observe the workspace again once it is ready.
	QCoreApplication::instance()->removeEventFilter(this);
	if (m_layoutDeferred || !m_workspace->isVisible() || !m_workspace->updatesEnabled()
		|| !canClipWorkspace()) { return; }
	m_preparedSnapshot = m_workspace->grab();
	if (m_preparedSnapshot.isNull()) { return; }
	QCoreApplication::instance()->installEventFilter(this);
}

void SideBarWorkspace::discardPreparedPreview()
{
	QCoreApplication::instance()->removeEventFilter(this);
	m_preparedSnapshot = QPixmap{};
}

bool SideBarWorkspace::eventFilter(QObject* watched, QEvent* event)
{
	switch (event->type())
	{
	case QEvent::Paint:
	case QEvent::Move:
	case QEvent::Resize:
	case QEvent::Show:
	case QEvent::Hide:
	case QEvent::StyleChange:
	case QEvent::PaletteChange:
	case QEvent::WinIdChange:
		if (auto* widget = qobject_cast<QWidget*>(watched);
			widget && (widget == m_workspace || m_workspace->isAncestorOf(widget)))
		{
			// Keep observing while a refresh is pending so it waits for a quiet workspace.
			m_preparedSnapshot = QPixmap{};
			emit previewInvalidated();
		}
		break;
	default: break;
	}
	return QWidget::eventFilter(watched, event);
}

void SideBarWorkspace::freeze()
{
	if (m_layoutDeferred || !m_workspace->isVisible() || !m_workspace->updatesEnabled()) { return; }
	if (m_preparedSnapshot.isNull()
		|| m_preparedSnapshot.devicePixelRatio() != m_workspace->devicePixelRatioF())
	{
		discardPreparedPreview();
		if (!canClipWorkspace()) { return; }
		// No preview was prepared while hovering, so take the snapshot now:
		// freezing without one leaves the workspace anchored to the panel's
		// moving edge, which drags its content and scroll bars along.
		m_preparedSnapshot = m_workspace->grab();
		if (m_preparedSnapshot.isNull()) { return; }
	}
	m_layoutDeferred = true;
	auto snapshot = m_preparedSnapshot;
	discardPreparedPreview();
	m_preview = new WorkspacePreview(this, std::move(snapshot), workspaceBackground(m_workspace), m_workspace);
	m_preview->setGeometry(rect());
	m_workspace->setUpdatesEnabled(false);
	m_preview->show();
	m_preview->raise();
}

void SideBarWorkspace::thaw()
{
	if (!m_layoutDeferred) { return; }
	m_layoutDeferred = false;
	m_workspace->setGeometry(rect());
	if (!m_preview) { return; }
	m_workspace->setUpdatesEnabled(true);
	delete m_preview;
	m_preview = nullptr;
}

void SideBarWorkspace::paintEvent(QPaintEvent* event)
{
	if (!m_layoutDeferred || m_preview) { return; }
	const auto exposed = event->region().subtracted(m_workspace->geometry());
	if (exposed.isEmpty()) { return; }
	QPainter painter(this);
	const auto background = workspaceBackground(m_workspace);
	for (const auto& rect : exposed) { painter.fillRect(rect, background); }
}

void SideBarWorkspace::resizeEvent(QResizeEvent*)
{
	if (m_preview) { m_preview->setGeometry(rect()); }
	else if (!m_layoutDeferred) { m_workspace->setGeometry(rect()); }
}

SideBarFrameClock::SideBarFrameClock()
{
	setTimerType(Qt::PreciseTimer);
	setSingleShot(true);
	connect(this, &QTimer::timeout, this, &SideBarFrameClock::advanceFrame);
}

void SideBarFrameClock::acquire(const QWidget* widget)
{
	if (++m_animationCount != 1) { return; }
	auto* window = widget->window()->windowHandle();
	const auto* screen = window ? window->screen() : QGuiApplication::primaryScreen();
	const qreal rate = screen && screen->refreshRate() > 0 ? screen->refreshRate() : 60.0;
	m_interval = qMax(1, static_cast<int>(1000.0 / rate));
	if (window && QGuiApplication::platformName().startsWith("wayland")
		&& qEnvironmentVariableIntValue("LMMS_SIDEBAR_FRAME_SYNC") > 0)
	{
		m_window = window;
		window->installEventFilter(this);
	}
	m_lastFrame.start();
	requestFrame();
}

void SideBarFrameClock::release()
{
	if (--m_animationCount != 0) { return; }
	stop();
	if (m_window) { m_window->removeEventFilter(this); }
	m_window.clear();
}

void SideBarFrameClock::requestFrame()
{
	if (!m_animationCount || isActive()) { return; }
	if (m_window && m_window->isExposed())
	{
		start(2 * m_interval);
		m_window->requestUpdate();
	}
	else { start(m_interval); }
}

bool SideBarFrameClock::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == m_window && event->type() == QEvent::UpdateRequest && isActive())
	{
		const auto remaining = m_interval - m_lastFrame.elapsed();
		if (remaining > 1) { start(static_cast<int>(remaining)); }
		else { advanceFrame(); }
	}
	return QTimer::eventFilter(watched, event);
}

void SideBarFrameClock::advanceFrame()
{
	stop();
	if (!m_animationCount) { return; }
	m_lastFrame.restart();
	emit frame();
	if (m_window) { QTimer::singleShot(0, this, &SideBarFrameClock::requestFrame); }
	else { requestFrame(); }
}

SideBarAnimation::SideBarAnimation(SideBarFrameClock& clock) : m_clock(clock)
{
	connect(&m_clock, &SideBarFrameClock::frame, this, [this] {
		if (!m_updating) { return; }
		const int time = static_cast<int>(std::min<qint64>(m_elapsed.elapsed(), duration()));
		setCurrentTime(time);
		if (time == duration())
		{
			stopUpdates();
			emit finished();
		}
	});
}

void SideBarAnimation::stopUpdates()
{
	if (!m_updating) { return; }
	m_updating = false;
	m_clock.release();
}

void SideBarAnimation::animate(const QWidget* widget, int from, int to, int duration,
	QEasingCurve::Type easing)
{
	stopUpdates();
	{
		const QSignalBlocker blocker(this);
		setDuration(duration);
		setEasingCurve(easing);
		setStartValue(from);
		setEndValue(to);
		setCurrentTime(0);
	}
	if (duration == 0 || from == to)
	{
		emit valueChanged(to);
		emit finished();
		return;
	}

	m_elapsed.start();
	m_updating = true;
	m_clock.acquire(widget);
}

class SlidingSideBarPanel : public QWidget
{
public:
	static constexpr int MinimumWidth = 200;

	explicit SlidingSideBarPanel(QWidget* parent) : QWidget(parent) {}

	void addPage(SideBarWidget* page)
	{
		page->setParent(this);
		page->hide();
	}

	void showPage(SideBarWidget* page)
	{
		if (page == m_content) { return; }
		if (m_content) { m_content->hide(); }
		m_content = page;
		positionContent();
		m_content->show();
	}

	void setSlideWidth(int visibleWidth, int contentWidth)
	{
		if (m_contentWidth != contentWidth)
		{
			m_contentWidth = contentWidth;
			positionContent();
		}
		if (width() == visibleWidth) { return; }
		auto* splitter = static_cast<SideBarSplitter*>(parentWidget());
		const int panelIndex = splitter->indexOf(this);
		const bool left = panelIndex < splitter->count() - 1;
		const int handleIndex = left ? splitter->count() - 1 : panelIndex;
		const int position = left ? visibleWidth
			: splitter->contentsRect().width() - splitter->handle(handleIndex)->width() - visibleWidth;
		splitter->moveSplitter(position, handleIndex);
	}

	void beginSlide() { setMinimumWidth(0); }

	void finishSlide()
	{
		m_contentWidth = 0;
		setMinimumWidth(MinimumWidth);
		positionContent();
	}

	void closeSlide()
	{
		hide();
		static_cast<SideBarSplitter*>(parentWidget())->refresh();
	}

protected:
	void resizeEvent(QResizeEvent*) override { positionContent(); }

private:
	void positionContent()
	{
		if (!m_content) { return; }
		const int contentWidth = std::max(width(), m_contentWidth);
		const auto* splitter = qobject_cast<QSplitter*>(parentWidget());
		const bool left = !splitter || splitter->indexOf(this) < splitter->count() - 1;
		m_content->setGeometry(left ? width() - contentWidth : 0, 0, contentWidth, height());
	}

	SideBarWidget* m_content = nullptr;
	int m_contentWidth = 0;
};

// internal helper class allowing to create QToolButtons with
// vertical orientation
class SideBarButton : public QToolButton
{
public:
	SideBarButton( Qt::Orientation _orientation, QWidget * _parent, SideBarFrameClock& clock ) :
		QToolButton( _parent ),
		m_orientation( _orientation ),
		m_labelAnimation(clock)
	{
		// Sidebar pages use the selected tab plate and a lit icon.
		setProperty("lmmsRole", "nav");
		setProperty("lmmsSize", "nav");
		// ui-spec §2.4.2: the nav box carries a 24 px icon.
		setIconSize(QSize(icon::Medium, icon::Medium));
		connect(&m_labelAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
			if (m_orientation == Qt::Vertical) { setMaximumHeight(value.toInt()); }
			else { setMaximumWidth(value.toInt()); }
		});
		connect(&m_labelAnimation, &QVariantAnimation::finished, this, [this] {
			setToolButtonStyle(m_expanded ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
			if (m_orientation == Qt::Vertical)
			{
				setMaximumHeight(QWIDGETSIZE_MAX);
			}
			else
			{
				setMaximumWidth(QWIDGETSIZE_MAX);
			}
		});
	}

	~SideBarButton() override = default;

	void setPageIcon(const QIcon& pageIcon)
	{
		setIcon(pageIcon);
		m_iconLight = new NeonIconLight(this, icon::Medium, QColor("#18ed72"));
		m_iconLight->setIcon(pageIcon);
	}

	void stopAnimation() { m_labelAnimation.stopUpdates(); }

	void setExpanded(bool expanded)
	{
		if (m_expanded == expanded) { return; }
		m_expanded = expanded;
		m_labelAnimation.stopUpdates();
		const bool vertical = m_orientation == Qt::Vertical;
		const int start = vertical ? height() : width();
		if (vertical) { setMaximumHeight(start); }
		else { setMaximumWidth(start); }
		const auto finalStyle = expanded ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly;
		setToolButtonStyle(finalStyle);
		const int end = vertical ? sizeHint().height() : sizeHint().width();
		if (start != end)
		{
			setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		}
		m_animationIconWidth = iconSlotSize().width();
		m_animationLabelExtent = vertical ? sizeHint().height() : sizeHint().width();
		m_labelAnimation.animate(this, start, end, slideDuration(this), slideEasing(expanded));
	}

	Qt::Orientation orientation() const
	{
		return m_orientation;
	}

	QSize sizeHint() const override
	{
		if( orientation() == Qt::Horizontal )
		{
			QSize s = QToolButton::sizeHint();
			s.rwidth() += ButtonPadding;
			return s;
		}
		// Rotated for the vertical strip: the box is one nav square when the
		// label is hidden, and the label extends it downwards when expanded.
		if( toolButtonStyle() == Qt::ToolButtonIconOnly )
		{
			return QSize( NavBox, NavBox );
		}
		return QSize( NavBox, qMax( NavBox, QToolButton::sizeHint().width() ) );
	}


protected:
	void paintEvent( QPaintEvent * ) override
	{
		QStylePainter p( this );
		QStyleOptionToolButton opt;
		initStyleOption( &opt );
		if( orientation() == Qt::Vertical )
		{
			// Paint the plate before turning the painter: the rotation below is
			// only there for the vertical label, and it would also turn the
			// plate's 1px top highlight into a left-edge one.
			auto background = opt;
			background.icon = QIcon();
			background.text.clear();
			p.drawComplexControl( QStyle::CC_ToolButton, background );

			p.rotate( 270 );
			p.translate( -height(), 0 );
			opt.rect = QRect( 0, 0, height(), width() );

			// Reserve the same icon slot at the top whether or not the title is visible.
			auto icon = opt;
			icon.toolButtonStyle = Qt::ToolButtonIconOnly;
			icon.text.clear();
			icon.state &= ~(QStyle::State_Sunken | QStyle::State_On);
			const bool animating = m_labelAnimation.isUpdating();
			const int iconWidth = qMin(height(), animating ? m_animationIconWidth : iconSlotSize().width());
			p.save();
			p.translate( height() - iconWidth, 0 );
			icon.rect = QRect( 0, 0, iconWidth, width() );
			if (m_iconLight) { m_iconLight->applyTo(icon.icon, icon.iconSize); }
			p.drawControl( QStyle::CE_ToolButtonLabel, icon );
			p.restore();

			if( opt.toolButtonStyle == Qt::ToolButtonTextBesideIcon )
			{
				opt.toolButtonStyle = Qt::ToolButtonTextOnly;
				opt.icon = QIcon();
				const int labelExtent = animating ? m_animationLabelExtent : height();
				const int textWidth = qMax(0, labelExtent - iconWidth);
				opt.rect.setRect(height() - iconWidth - textWidth, 0, textWidth, width());
				p.drawControl( QStyle::CE_ToolButtonLabel, opt );
			}
			return;
		}
		if (m_iconLight) { m_iconLight->applyTo(opt.icon, opt.iconSize); }
		p.drawComplexControl( QStyle::CC_ToolButton, opt );
	}


private:
	QSize iconSlotSize() const
	{
		// ui-spec §2.4.2: the nav box is one 30 px square; the icon slot keeps
		// that square even when the label is shown.
		return QSize( NavBox, NavBox );
	}

	// ui-spec §2.4.2: the nav box is a 30 px square. The stylesheet adds a 2 px
	// margin around every page, which the size hint has to include.
	static constexpr int NavPlate = 30;
	static constexpr int NavMargin = 2;
	static constexpr int NavBox = NavPlate + 2 * NavMargin;
	static constexpr int ButtonPadding = 8;
	Qt::Orientation m_orientation;
	SideBarAnimation m_labelAnimation;
	NeonIconLight* m_iconLight = nullptr;
	bool m_expanded = false;
	int m_animationIconWidth = 0;
	int m_animationLabelExtent = 0;

} ;


SideBar::SideBar( Qt::Orientation _orientation, QWidget * _parent ) :
	QToolBar( _parent ),
	m_btnGroup( this ),
	m_slideAnimation(m_frameClock)
{
	setOrientation( _orientation );
	setIconSize( QSize( icon::Medium, icon::Medium ) );

	m_btnGroup.setExclusive( false );
	connect( &m_btnGroup, SIGNAL(buttonClicked(QAbstractButton*)),
				this, SLOT(toggleButton(QAbstractButton*)));

	installEventFilter(this);
	m_previewTimer.setSingleShot(true);
	m_previewTimer.setTimerType(Qt::PreciseTimer);
	connect(&m_previewTimer, &QTimer::timeout, this, [this] {
		if (!m_panel || m_slideAnimation.isUpdating() || (!underMouse() && !m_panel->underMouse())
			|| QGuiApplication::mouseButtons() != Qt::NoButton || slideDuration(this) == 0) { return; }
		auto* splitter = static_cast<SideBarSplitter*>(m_panel->parentWidget());
		if (auto* workspace = splitter->workspace())
		{
			connect(workspace, &SideBarWorkspace::previewInvalidated, this,
				&SideBar::schedulePreviewRefresh, Qt::UniqueConnection);
			workspace->preparePreview();
		}
	});

	connect(&m_slideAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
		m_panel->setSlideWidth(value.toInt(), m_openWidth);
	});
	connect(&m_slideAnimation, &QVariantAnimation::finished, this, [this] {
		auto* splitter = static_cast<SideBarSplitter*>(m_panel->parentWidget());
		if (m_opening) { m_panel->finishSlide(); }
		else { m_panel->closeSlide(); }
		splitter->workspace()->thaw();
		schedulePreview(90);
	});
}

SideBar::~SideBar()
{
	for (auto* tab : m_widgets.keys()) { static_cast<SideBarButton*>(tab)->stopAnimation(); }
}

bool SideBar::eventFilter(QObject* watched, QEvent* event)
{
	if (event->type() == QEvent::Enter && !m_previewTimer.isActive()) { schedulePreview(0); }
	else if (event->type() == QEvent::Leave && (watched == this || watched == m_panel))
	{
		QTimer::singleShot(0, this, [this] {
			if (!m_panel || underMouse() || m_panel->underMouse()) { return; }
			m_previewTimer.stop();
			auto* splitter = static_cast<SideBarSplitter*>(m_panel->parentWidget());
			if (auto* workspace = splitter->workspace()) { workspace->discardPreparedPreview(); }
		});
	}
	return QToolBar::eventFilter(watched, event);
}

void SideBar::schedulePreview(int delay)
{
	if (!m_panel || (!underMouse() && !m_panel->underMouse()) || slideDuration(this) <= 0) { return; }
	m_previewTimer.start(delay);
}

void SideBar::schedulePreviewRefresh()
{
	schedulePreview(PreviewQuietTime);
}



void SideBar::appendTab( SideBarWidget *widget )
{
	auto button = new SideBarButton(orientation(), this, m_frameClock);
	button->setText( " " + widget->title() );
	button->setPageIcon(widget->icon());
	button->setLayoutDirection( Qt::RightToLeft );
	button->setCheckable( true );
	if (!m_panel)
	{
		m_panel = new SlidingSideBarPanel(widget->parentWidget());
		m_panel->hide();
		m_panel->installEventFilter(this);
	}
	m_panel->addPage(widget);
	m_widgets[button] = widget;
	m_btnGroup.addButton( button );
	addWidget( button );
	button->installEventFilter(this);
	widget->closeButton()->installEventFilter(this);

	button->setToolTip(widget->title());

	connect(widget, &SideBarWidget::closeButtonClicked,
		[=]() { button->click(); });
}




void SideBar::toggleButton( QAbstractButton * button )
{
	auto* selected = m_widgets.value(qobject_cast<QToolButton*>(button));
	if (!selected) { return; }
	m_previewTimer.stop();
	const bool wasAnimating = m_slideAnimation.isUpdating();
	m_slideAnimation.stopUpdates();
	const bool panelVisible = !m_panel->isHidden();
	const int currentWidth = panelVisible ? m_panel->width() : 0;
	if (panelVisible && !wasAnimating)
	{
		m_openWidth = std::max(currentWidth, SlidingSideBarPanel::MinimumWidth);
	}

	m_opening = button->isChecked();
	const int targetWidth = m_opening ? m_openWidth : 0;
	const int duration = slideDuration(this);
	auto* workspace = static_cast<SideBarSplitter*>(m_panel->parentWidget())->workspace();
	const bool animate = duration > 0 && currentWidth != targetWidth;
	// A snapshot taken at the open width cannot show workspace content that
	// becomes visible as the sidebar closes. Keep the workspace live while it
	// grows, including when a closing slide reverses an opening slide.
	if (animate && m_opening) { workspace->freeze(); }
	else { workspace->thaw(); }

	for (auto* tab : m_widgets.keys())
	{
		const bool checked = tab == button && m_opening;
		tab->setChecked(checked);
		static_cast<SideBarButton*>(tab)->setExpanded(checked);
	}

	if (m_opening) { m_panel->showPage(selected); }
	if (!animate)
	{
		if (m_opening)
		{
			if (!panelVisible || currentWidth != targetWidth)
			{
				m_panel->show();
				m_panel->setSlideWidth(targetWidth, m_openWidth);
			}
			m_panel->finishSlide();
		}
		else
		{
			m_panel->closeSlide();
		}
		workspace->thaw();
		schedulePreview(90);
		return;
	}
	m_panel->beginSlide();
	m_panel->show();
	m_panel->setSlideWidth(currentWidth, m_openWidth);
	m_slideAnimation.animate(this, currentWidth, targetWidth, duration, slideEasing(m_opening));
}


} // namespace lmms::gui
