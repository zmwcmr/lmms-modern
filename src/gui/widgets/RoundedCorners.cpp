#include "RoundedCorners.h"

#include <algorithm>

#include <QGraphicsEffect>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QRegion>
#include <QWidget>

#ifdef LMMS_HAVE_X11_WINDOW_ALPHA
#include <X11/Xlib.h>
#endif

namespace lmms::gui
{
namespace
{

QPainterPath roundedOutline(const QRect& bounds, int radius)
{
	radius = std::min({radius, bounds.width() / 2, bounds.height() / 2});
	QPainterPath outline;
	outline.addRoundedRect(QRectF(bounds), radius, radius);
	return outline;
}

QPainterPath surfaceOutline(const QRect& bounds, int radius, const QRect& viewport)
{
	auto outline = roundedOutline(bounds, radius);
	if (viewport.isValid() && viewport != bounds)
	{
		QPainterPath viewportArea;
		viewportArea.addRect(QRectF(viewport));
		outline = outline.subtracted(viewportArea.subtracted(roundedOutline(viewport, radius)));
	}
	return outline;
}

// A graphics effect on an MDI frame or workspace composites the entire subtree
// whenever a track scrolls. On opaque surfaces we can instead cover just the
// cut-away corners, leaving Qt free to repaint the changed children directly.
class CornerOverlay final : public QWidget
{
public:
	explicit CornerOverlay(QWidget& parent) : QWidget(&parent)
	{
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
	}

	void configure(int radius, const QRect& viewport, const QColor& color)
	{
		setGeometry(parentWidget()->rect());
		m_color = color;
		// The odd-even fill rule leaves the interior untouched.
		m_corners = {};
		m_corners.addRect(QRectF(rect()));
		m_corners.addPath(surfaceOutline(rect(), radius, viewport));

		const auto patches = [radius](const QRect& bounds) {
			const QSize size(radius, radius);
			const int right = bounds.right() - radius + 1;
			const int bottom = bounds.bottom() - radius + 1;
			return QRegion(QRect(bounds.topLeft(), size)) + QRect(QPoint(right, bounds.top()), size)
				+ QRect(QPoint(bounds.left(), bottom), size) + QRect(QPoint(right, bottom), size);
		};
		auto mask = patches(rect());
		if (viewport.isValid() && viewport != rect()) { mask += patches(viewport); }
		setMask(mask);
		raise();
		show();
		update();
	}

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.fillPath(m_corners, m_color);
	}

private:
	QColor m_color;
	QPainterPath m_corners;
};

class RoundedCornersEffect : public QGraphicsEffect
{
public:
	explicit RoundedCornersEffect(QWidget& widget) : QGraphicsEffect(&widget), m_widget(widget) {}

	void configure(int radius, const QRect& viewport, const QColor& cornerColor)
	{
		const auto bounds = m_widget.rect();
		if (m_radius == radius && m_bounds == bounds && m_viewport == viewport
			&& m_cornerColor == cornerColor)
		{
			return;
		}
		m_radius = radius;
		m_bounds = bounds;
		m_viewport = viewport;
		m_cornerColor = cornerColor;
		m_outline = surfaceOutline(bounds, radius, viewport);
		if (!m_widget.isWindow())
		{
			// Keep the input mask outside the antialiased edge. The extra margin
			// leaves room for both coverage pixels and integer region rounding.
			QPainterPathStroker margin;
			margin.setWidth(4);
			const auto inputOutline = m_outline.united(margin.createStroke(m_outline));
			m_widget.setMask(QRegion(inputOutline.toFillPolygon().toPolygon()).intersected(bounds));
		}
		update();
	}

protected:
	QRectF boundingRectFor(const QRectF& rect) const override
	{
		// Include the edge coverage and the surface fill's one-device-pixel
		// extension in Qt's invalidation when the rounded widget moves.
		const qreal margin = std::max(qreal(1), 1 / m_widget.devicePixelRatioF());
		return rect.adjusted(-margin, -margin, margin, margin);
	}

	void draw(QPainter* painter) override
	{
		if (!painter->isActive()) { return; }
		QPoint offset;
		const auto source = sourcePixmap(Qt::LogicalCoordinates, &offset, NoPad);
		if (source.isNull()) { return; }
		// Let Qt composite the widget subtree with a single origin before clipping it.
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing);
		// Lay the surface colour behind the whole widget first. The pixels the
		// rounded outline takes away -- and any transparent pixel the widget
		// itself paints -- must show that surface, never the desktop behind a
		// translucent window. Grow the rect by one device pixel so fractional
		// scaling cannot leave a hairline at the right and bottom edge.
		if (m_cornerColor.isValid() && m_cornerColor.alpha() > 0)
		{
			const qreal edge = 1.0 / m_widget.devicePixelRatioF();
			painter->fillRect(QRectF(m_bounds).adjusted(-edge, -edge, edge, edge), m_cornerColor);
		}
		painter->setClipPath(m_outline, Qt::IntersectClip);
		painter->drawPixmap(offset, source);
		painter->restore();
	}

private:
	QWidget& m_widget;
	int m_radius = 0;
	QRect m_bounds;
	QRect m_viewport;
	QColor m_cornerColor;
	QPainterPath m_outline;
};

} // namespace

bool supportsTranslucentCorners()
{
	const auto platform = QGuiApplication::platformName();
	if (platform.startsWith(QLatin1String("wayland"))) { return true; }
#ifdef LMMS_HAVE_X11_WINDOW_ALPHA
	if (platform == QLatin1String("xcb"))
	{
		static const bool composited = [] {
			auto* display = XOpenDisplay(nullptr);
			if (!display) { return false; }
			const auto selection = QByteArrayLiteral("_NET_WM_CM_S") + QByteArray::number(DefaultScreen(display));
			const auto atom = XInternAtom(display, selection.constData(), True);
			const bool hasCompositor = atom && XGetSelectionOwner(display, atom);
			XCloseDisplay(display);
			return hasCompositor;
		}();
		return composited;
	}
#endif
	return false;
}

void setRoundedCorners(QWidget& widget, int radius, const QRect& viewport,
	const QColor& cornerColor)
{
	auto* effect = dynamic_cast<RoundedCornersEffect*>(widget.graphicsEffect());
	CornerOverlay* overlay = nullptr;
	for (auto* child : widget.children())
	{
		overlay = dynamic_cast<CornerOverlay*>(child);
		if (overlay) { break; }
	}
	const bool useOverlay = radius > 0 && !widget.isWindow() && cornerColor.isValid() && cornerColor.alpha() == 255;
	if (effect && (radius <= 0 || useOverlay))
	{
		widget.setGraphicsEffect(nullptr);
		widget.clearMask();
	}
	if (useOverlay)
	{
		if (!overlay) { overlay = new CornerOverlay(widget); }
		overlay->configure(radius, viewport, cornerColor);
		return;
	}
	delete overlay;
	if (radius <= 0) { return; }
	if (!effect)
	{
		effect = new RoundedCornersEffect(widget);
		widget.setGraphicsEffect(effect);
	}
	effect->configure(radius, viewport, cornerColor);
}

} // namespace lmms::gui
