#include "RoundedCorners.h"

#include <algorithm>
#include <cmath>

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

QRegion roundedRegion(const QRect& bounds, int radius)
{
	radius = std::min({radius, bounds.width() / 2, bounds.height() / 2});
	if (radius <= 0) { return QRegion(bounds); }

	// Sample at pixel centres and mirror each row so all four corners agree.
	QRegion region(bounds.adjusted(0, radius, 0, -radius));
	for (int y = 0; y < radius; ++y)
	{
		const double dy = radius - y - 0.5;
		const int inset = radius - qRound(std::sqrt(static_cast<double>(radius) * radius - dy * dy));
		const int width = bounds.width() - 2 * inset;
		region += QRect(bounds.left() + inset, bounds.top() + y, width, 1);
		region += QRect(bounds.left() + inset, bounds.bottom() - y, width, 1);
	}
	return region;
}

// Only translucent top-level popups need an antialiased composite.
class RoundedPopupEffect : public QGraphicsEffect
{
public:
	void configure(const QRect& bounds, int radius)
	{
		radius = std::min({radius, bounds.width() / 2, bounds.height() / 2});
		if (m_radius == radius && m_bounds == bounds) { return; }
		m_radius = radius;
		m_bounds = bounds;
		m_outline = {};
		m_outline.addRoundedRect(QRectF(bounds), radius, radius);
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
	int m_radius = 0;
	QRect m_bounds;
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
	// A graphics effect here would turn every child update into a repaint of
	// the entire workspace or MDI window. A mask leaves Qt's dirty region intact.
	if (radius <= 0)
	{
		widget.clearMask();
		return;
	}

	auto mask = roundedRegion(widget.rect(), radius);
	if (viewport.isValid() && viewport != widget.rect())
	{
		// Leave the scroll bars outside the viewport intact.
		mask -= QRegion(viewport) - roundedRegion(viewport, radius);
	}
	widget.setMask(mask);
}

void setRoundedPopupCorners(QWidget& popup, int radius)
{
	auto* effect = dynamic_cast<RoundedPopupEffect*>(popup.graphicsEffect());
	if (!effect)
	{
		effect = new RoundedPopupEffect;
		popup.setGraphicsEffect(effect);
	}
	effect->configure(popup.rect(), radius);
}

} // namespace lmms::gui
