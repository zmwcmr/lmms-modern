#include "WindowChrome.h"

#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QWindow>

#include "ConfigManager.h"
#include "RoundedCorners.h"
#include "embed.h"

namespace lmms::gui
{

namespace
{

constexpr int BarHeight = 30;
constexpr int ButtonSize = 26;

//! Edge grip for a frameless dialog; the window manager runs the resize loop.
class DialogResizeHandle : public QWidget
{
public:
	DialogResizeHandle(QWidget* parent, Qt::Edges edges, Qt::CursorShape cursor) :
		QWidget(parent),
		m_edges(edges)
	{
		setCursor(cursor);
		setAttribute(Qt::WA_NoSystemBackground);
	}

protected:
	void mousePressEvent(QMouseEvent* event) override
	{
		if (event->button() == Qt::LeftButton)
		{
			if (auto* handle = window()->windowHandle())
			{
				handle->startSystemResize(m_edges);
				return;
			}
		}
		QWidget::mousePressEvent(event);
	}

private:
	Qt::Edges m_edges;
};

//! The dark strip above a dialog's content, matching the main window frame.
class DialogTitleBar : public QWidget
{
public:
	DialogTitleBar(QWidget* window, QWidget* parent) :
		QWidget(parent),
		m_window(window)
	{
		setProperty("lmmsWindowTitle", true);
		setFixedHeight(BarHeight);

		m_icon = new QLabel(this);
		m_icon->setAttribute(Qt::WA_TransparentForMouseEvents);

		m_title = new QLabel(this);
		m_title->setAttribute(Qt::WA_TransparentForMouseEvents);
		m_title->setAlignment(Qt::AlignCenter);

		m_close = new QPushButton(this);
		m_close->setObjectName("mainWindowCloseButton");
		m_close->setFixedSize(ButtonSize, ButtonSize);
		m_close->setFocusPolicy(Qt::NoFocus);
		m_close->setToolTip(tr("Close"));
		const auto pixmap = embed::getIconPixmap("close", 14, 14);
		const auto iconSize = embed::logicalSize(pixmap);
		auto* icon = new QLabel(m_close);
		icon->setPixmap(pixmap);
		icon->setAttribute(Qt::WA_TransparentForMouseEvents);
		icon->setGeometry((ButtonSize - iconSize.width()) / 2, (ButtonSize - iconSize.height()) / 2,
			iconSize.width(), iconSize.height());
		connect(m_close, &QPushButton::clicked, window, &QWidget::close);

		setBarIcon(window->windowIcon());
		updateTitle(window->windowTitle());
	}

	void updateTitle(const QString& title)
	{
		m_fullTitle = title;
		layoutChildren();
	}

	void setBarIcon(const QIcon& icon)
	{
		m_iconPixmap = icon.pixmap(16, 16);
		m_icon->setPixmap(m_iconPixmap);
		m_icon->setVisible(!m_iconPixmap.isNull());
		layoutChildren();
	}

protected:
	void resizeEvent(QResizeEvent*) override { layoutChildren(); }

	void paintEvent(QPaintEvent*) override
	{
		if (!supportsTranslucentCorners())
		{
			QWidget::paintEvent(nullptr);
			return;
		}

		QPainter painter(this);
		painter.setCompositionMode(QPainter::CompositionMode_Source);
		painter.fillRect(rect(), Qt::transparent);
		painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.setPen(Qt::NoPen);

		const qreal r = 8.0;
		const qreal w = width();
		const qreal h = height();
		QPainterPath path;
		path.moveTo(0, h);
		path.lineTo(0, r);
		path.quadTo(0, 0, r, 0);
		path.lineTo(w - r, 0);
		path.quadTo(w, 0, w, r);
		path.lineTo(w, h);
		path.closeSubpath();
		painter.fillPath(path, QColor("#2b3035"));
	}

	void mousePressEvent(QMouseEvent* event) override
	{
		if (event->button() == Qt::LeftButton)
		{
			if (auto* handle = window()->windowHandle()) { handle->startSystemMove(); }
			event->accept();
			return;
		}
		QWidget::mousePressEvent(event);
	}

	void mouseDoubleClickEvent(QMouseEvent* event) override
	{
		// A dialog has no maximize state to toggle.
		event->accept();
	}

private:
	void layoutChildren()
	{
		const int margin = 8;
		const int iconWidth = m_iconPixmap.isNull() ? 0 : 16 + margin;
		m_icon->setGeometry(margin, (height() - 16) / 2, 16, 16);
		m_close->move(width() - margin / 2 - ButtonSize, (height() - ButtonSize) / 2);

		const int left = margin + iconWidth;
		const int right = width() - margin / 2 - ButtonSize - margin;
		const int centre = width() / 2;
		const int half = qMax(0, qMin(centre - left, right - centre));
		const QRect area(centre - half, 0, 2 * half, height());
		m_title->setGeometry(area);
		m_title->setText(m_title->fontMetrics().elidedText(m_fullTitle, Qt::ElideRight,
			qMax(0, area.width() - 8)));
	}

	QWidget* m_window;
	QLabel* m_icon = nullptr;
	QLabel* m_title = nullptr;
	QPushButton* m_close = nullptr;
	QPixmap m_iconPixmap;
	QString m_fullTitle;
};

} // namespace


WindowChrome::WindowChrome(QObject* parent) :
	QObject(parent)
{
}

void WindowChrome::install()
{
	static bool installed = false;
	if (installed) { return; }
	installed = true;
	qApp->installEventFilter(new WindowChrome(qApp));
}

bool WindowChrome::shouldFrame(QWidget* window) const
{
	if (!window || !window->isWindow() || m_bars.contains(window)) { return false; }
	if (!ConfigManager::inst()->value("ui", "ownwindowframe", "1").toInt()) { return false; }
	if (!qobject_cast<QDialog*>(window)) { return false; }
	switch (window->windowType())
	{
	case Qt::Popup:
	case Qt::ToolTip:
	case Qt::SplashScreen:
	case Qt::Desktop:
		return false;
	default:
		break;
	}
	if (window->windowFlags() & Qt::FramelessWindowHint) { return false; }
	if (window->property("lmmsWindowChrome").toBool()) { return false; }
	// Windows that paint their own canvas without a layout cannot spare the
	// strip; leave those to the window manager.
	return window->layout() != nullptr;
}

void WindowChrome::attach(QWidget* window)
{
	if (!shouldFrame(window)) { return; }
	window->setProperty("lmmsWindowChrome", true);

	const bool wasVisible = window->isVisible();
	window->setWindowFlag(Qt::FramelessWindowHint, true);

	if (auto* layout = window->layout())
	{
		m_baseMargins.insert(window, layout->contentsMargins());
		applyLayoutMargin(window);
	}

	// Keep the content area the same size as before the bar was added.
	const bool fixedSize = window->minimumSize() == window->maximumSize()
		&& !window->minimumSize().isEmpty();
	if (fixedSize)
	{
		window->setFixedSize(window->size() + QSize(0, BarHeight));
	}
	else
	{
		window->resize(window->width(), window->height() + BarHeight);
	}

	applyCorners(window);

	auto* bar = new DialogTitleBar(window, window);
	m_bars.insert(window, bar);

	// The manager outlives the dialog; drop every entry when the window goes
	// away, otherwise a later dialog reusing the address would find a stale
	// bar and crash.
	connect(window, &QObject::destroyed, this, [this, window] {
		m_bars.remove(window);
		m_handles.remove(window);
		m_baseMargins.remove(window);
	});

	// Frameless windows lose the window manager's resize border; add one back
	// for dialogs that can actually be resized.
	if (window->minimumSize() != window->maximumSize())
	{
		const auto addHandle = [window, this](Qt::Edges edges, Qt::CursorShape cursor) {
			auto* handle = new DialogResizeHandle(window, edges, cursor);
			handle->show();
			m_handles[window].append(handle);
		};
		addHandle(Qt::TopEdge, Qt::SizeVerCursor);
		addHandle(Qt::BottomEdge, Qt::SizeVerCursor);
		addHandle(Qt::LeftEdge, Qt::SizeHorCursor);
		addHandle(Qt::RightEdge, Qt::SizeHorCursor);
		addHandle(Qt::TopEdge | Qt::LeftEdge, Qt::SizeFDiagCursor);
		addHandle(Qt::TopEdge | Qt::RightEdge, Qt::SizeBDiagCursor);
		addHandle(Qt::BottomEdge | Qt::LeftEdge, Qt::SizeBDiagCursor);
		addHandle(Qt::BottomEdge | Qt::RightEdge, Qt::SizeFDiagCursor);
	}

	layoutWindow(window);
	if (wasVisible) { window->show(); }
}

void WindowChrome::applyLayoutMargin(QWidget* window)
{
	auto* layout = window->layout();
	// A dialog layout may legitimately have zero margins; that is a recorded
	// base like any other and still needs the title-bar inset. Testing
	// QMargins::isNull() would treat it as "no layout" and leave the content
	// under the bar (the Settings tab strip lost the top of its first plate).
	if (!layout || !m_baseMargins.contains(window)) { return; }
	const auto base = m_baseMargins.value(window);

	const auto current = layout->contentsMargins();
	const QMargins wanted(base.left(), base.top() + BarHeight, base.right(), base.bottom());
	if (current == wanted) { return; }
	layout->setContentsMargins(wanted);
	layout->activate();

	// QMessageBox rebuilds its layout when it is shown, which can reset the
	// margin; let it recompute its size from the new hint.
	if (qobject_cast<QMessageBox*>(window)) { window->adjustSize(); }
}

void WindowChrome::applyCorners(QWidget* window)
{
	if (supportsTranslucentCorners())
	{
		// The dialog paints its own rounded background; the graphics effect
		// used for menus is not stable on a top-level window with children.
		window->setAttribute(Qt::WA_TranslucentBackground, true);
		return;
	}

	QPainterPath shape;
	shape.addRoundedRect(QRectF(window->rect()), 8, 8);
	window->setMask(QRegion(shape.toFillPolygon().toPolygon()));
}

void WindowChrome::layoutWindow(QWidget* window)
{
	auto* bar = m_bars.value(window, nullptr);
	if (!bar) { return; }
	bar->setGeometry(0, 0, window->width(), BarHeight);
	bar->raise();

	const auto handles = m_handles.value(window);
	if (handles.size() != 8) { return; }
	const int w = window->width();
	const int h = window->height();
	const int edge = 4;
	const int corner = 8;
	const QRect rects[8] = {
		{corner, 0, w - 2 * corner, edge},
		{corner, h - edge, w - 2 * corner, edge},
		{0, corner, edge, h - 2 * corner},
		{w - edge, corner, edge, h - 2 * corner},
		{0, 0, corner, corner},
		{w - corner, 0, corner, corner},
		{0, h - corner, corner, corner},
		{w - corner, h - corner, corner, corner},
	};
	for (int i = 0; i < 8; ++i)
	{
		handles[i]->setGeometry(rects[i]);
		handles[i]->raise();
	}
}

bool WindowChrome::eventFilter(QObject* watched, QEvent* event)
{
	auto* window = qobject_cast<QWidget*>(watched);
	if (!window || !window->isWindow()) { return QObject::eventFilter(watched, event); }

	if (event->type() == QEvent::Polish)
	{
		attach(window);
		return QObject::eventFilter(watched, event);
	}

	// QMessageBox rebuilds its layout during show and can reset the margin
	// after the Show event; make sure it is in place before the dialog paints.
	if (m_bars.contains(window) && event->type() == QEvent::Paint)
	{
		applyLayoutMargin(window);
	}

	if (supportsTranslucentCorners() && m_bars.contains(window)
		&& watched == window && event->type() == QEvent::Paint)
	{
		QPainter painter(window);
		painter.setRenderHint(QPainter::Antialiasing, true);
		QPainterPath shape;
		shape.addRoundedRect(QRectF(window->rect()), 8, 8);
		painter.fillPath(shape, window->palette().color(QPalette::Window));
		return true;
	}

	auto* bar = m_bars.value(window, nullptr);
	if (!bar) { return QObject::eventFilter(watched, event); }

	switch (event->type())
	{
	case QEvent::Resize:
		layoutWindow(window);
		if (!supportsTranslucentCorners()) { applyCorners(window); }
		break;
	case QEvent::Show:
		bar->show();
		applyLayoutMargin(window);
		layoutWindow(window);
		// QMessageBox rebuilds its layout inside its own showEvent, after this
		// filter has already run, which drops the bar inset again. Re-apply it
		// once the dialog has finished showing.
		QMetaObject::invokeMethod(window, [this, window] {
			applyLayoutMargin(window);
			layoutWindow(window);
		}, Qt::QueuedConnection);
		break;
	case QEvent::WindowTitleChange:
		static_cast<DialogTitleBar*>(bar)->updateTitle(window->windowTitle());
		static_cast<DialogTitleBar*>(bar)->setBarIcon(window->windowIcon());
		break;
	default:
		break;
	}
	return QObject::eventFilter(watched, event);
}

} // namespace lmms::gui
