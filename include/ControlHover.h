/* Shared hover material for painted controls; see ui-spec.md section 2.4.3. */
#ifndef LMMS_GUI_CONTROL_HOVER_H
#define LMMS_GUI_CONTROL_HOVER_H

#include <QLinearGradient>
#include <QPainter>
#include <QPixmap>

namespace lmms::gui
{

inline void drawControlHover(QPainter& painter, const QRectF& bounds, qreal radius, bool elliptical = false)
{
	if (bounds.width() <= 1 || bounds.height() <= 1) { return; }
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, radius > 0 || elliptical);
	QLinearGradient border(bounds.topLeft(), bounds.bottomLeft());
	border.setColorAt(0, QColor(255, 255, 255, 31));
	border.setColorAt(0.5, QColor(0, 0, 0, 64));
	border.setColorAt(1, QColor(0, 0, 0, 115));
	painter.setPen(QPen(QBrush(border), 1));
	painter.setBrush(QColor(255, 255, 255, 38));
	const auto plate = bounds.adjusted(0.5, 0.5, -0.5, -0.5);
	if (elliptical) { painter.drawEllipse(plate); }
	else { painter.drawRoundedRect(plate, radius, radius); }
	painter.restore();
}

// Apply the same hover tint through the artwork's alpha rather than painting a
// new plate over transparent margins or a light's existing halo.
inline void drawPixmapHover(QPainter& painter, const QPoint& origin, const QPixmap& mask)
{
	if (mask.isNull()) { return; }
	QImage tint = mask.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
	QPainter tintPainter(&tint);
	tintPainter.setCompositionMode(QPainter::CompositionMode_SourceIn);
	tintPainter.fillRect(tint.rect(), QColor(255, 255, 255, 38));
	tintPainter.end();
	painter.drawImage(origin, tint);
}

inline QRect opaquePixmapBounds(const QPixmap& pixmap)
{
	const auto image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
	int left = image.width(), top = image.height(), right = -1, bottom = -1;
	for (int y = 0; y < image.height(); ++y)
	{
		const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
		for (int x = 0; x < image.width(); ++x)
		{
			if (qAlpha(row[x]) < 128) { continue; }
			left = qMin(left, x); right = qMax(right, x);
			top = qMin(top, y); bottom = qMax(bottom, y);
		}
	}
	if (right < left) { return {}; }
	const qreal scale = pixmap.devicePixelRatioF();
	return QRectF(left / scale, top / scale, (right - left + 1) / scale,
		(bottom - top + 1) / scale).toAlignedRect();
}

inline void drawControlFaceHover(QPainter& painter, const QRectF& bounds, qreal radius, bool elliptical = false)
{
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(255, 255, 255, 38));
	const auto face = bounds.adjusted(0.5, 0.5, -0.5, -0.5);
	if (elliptical) { painter.drawEllipse(face); }
	else { painter.drawRoundedRect(face, radius, radius); }
	painter.restore();
}

} // namespace lmms::gui

#endif // LMMS_GUI_CONTROL_HOVER_H
