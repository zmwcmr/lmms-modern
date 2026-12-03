#include "RoundedCorners.h"

#include <algorithm>

#include <QGraphicsEffect>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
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

class RoundedCornersEffect : public QGraphicsEffect
{
public:
	explicit RoundedCornersEffect(QWidget& widget) : QGraphicsEffect(&widget), m_widget(widget) {}

	void configure(int radius, const QRect& viewport)
	{
		const auto bounds = m_widget.rect();
		if (m_radius == radius && m_bounds == bounds && m_viewport == viewport) { return; }
		m_radius = radius;
		m_bounds = bounds;
		m_viewport = viewport;
		m_outline = roundedOutline(bounds, radius);
		if (viewport.isValid() && viewport != bounds)
		{
			QPainterPath viewportArea;
			viewportArea.addRect(QRectF(viewport));
			const auto viewportOutline = roundedOutline(viewport, radius);
			m_outline = m_outline.subtracted(viewportArea.subtracted(viewportOutline));
		}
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
	void draw(QPainter* painter) override
	{
		if (!painter->isActive()) { return; }
		QPoint offset;
		const auto source = sourcePixmap(Qt::LogicalCoordinates, &offset, NoPad);
		if (source.isNull()) { return; }
		// Let Qt composite the widget subtree with a single origin before clipping it.
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing);
		painter->setClipPath(m_outline, Qt::IntersectClip);
		painter->drawPixmap(offset, source);
		painter->restore();
	}

private:
	QWidget& m_widget;
	int m_radius = 0;
	QRect m_bounds;
	QRect m_viewport;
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

void setRoundedCorners(QWidget& widget, int radius, const QRect& viewport)
{
	auto* effect = dynamic_cast<RoundedCornersEffect*>(widget.graphicsEffect());
	if (radius <= 0)
	{
		if (effect)
		{
			widget.setGraphicsEffect(nullptr);
			widget.clearMask();
		}
		return;
	}
	if (!effect)
	{
		effect = new RoundedCornersEffect(widget);
		widget.setGraphicsEffect(effect);
	}
	effect->configure(radius, viewport);
}

} // namespace lmms::gui
