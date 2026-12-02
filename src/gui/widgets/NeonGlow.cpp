/*
 * NeonGlow.cpp - soft light around UI graphics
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

#include "NeonGlow.h"

#include <algorithm>
#include <vector>

#include <QPainter>
#include <QRadialGradient> // IWYU pragma: keep

namespace lmms::gui::neon
{

QImage halo(const QImage& core, int radius, const QColor& color, qreal strength)
{
	if (core.isNull()) { return {}; }

	const qreal dpr = core.devicePixelRatio();
	const qreal pixelRadius = radius * dpr;
	const int reach = qCeil(pixelRadius);
	std::vector<float> weights(2 * reach + 1);
	float total = 0;
	for (int i = -reach; i <= reach; ++i)
	{
		const qreal distance = i / pixelRadius;
		const qreal falloff = std::max(0.0, 1.0 - distance * distance);
		weights[i + reach] = falloff * falloff;
		total += weights[i + reach];
	}
	for (float& weight : weights) { weight /= total; }

	const QImage mask = core.convertToFormat(QImage::Format_Alpha8);
	const int width = mask.width();
	const int height = mask.height();
	std::vector<float> horizontal(width * height, 0.0f);

	// Blur the alpha in two passes. Missing samples outside the image are
	// transparent, so the light fades naturally into the surrounding pixels.
	for (int y = 0; y < height; ++y)
	{
		const auto* source = mask.constScanLine(y);
		for (int x = 0; x < width; ++x)
		{
			float& alpha = horizontal[y * width + x];
			for (int i = std::max(-reach, -x); i <= std::min(reach, width - 1 - x); ++i)
			{
				alpha += source[x + i] * weights[i + reach];
			}
		}
	}

	QImage result(core.size(), QImage::Format_ARGB32_Premultiplied);
	result.setDevicePixelRatio(dpr);
	for (int y = 0; y < height; ++y)
	{
		auto* target = reinterpret_cast<QRgb*>(result.scanLine(y));
		const int first = std::max(-reach, -y);
		const int last = std::min(reach, height - 1 - y);
		for (int x = 0; x < width; ++x)
		{
			float alpha = 0.0f;
			for (int i = first; i <= last; ++i)
			{
				alpha += horizontal[(y + i) * width + x] * weights[i + reach];
			}
			target[x] = qPremultiply(qRgba(color.red(), color.green(), color.blue(),
				qRound(alpha * strength * color.alphaF())));
		}
	}
	return result;
}

void addLcdGlow(QImage& image, int columns)
{
	const QColor light(11, 213, 86);
	const int rowHeight = image.height() / 2;
	for (int column = 0; column < columns; ++column)
	{
		const int left = image.width() * column / columns;
		const int right = image.width() * (column + 1) / columns;
		QImage mask(right - left, rowHeight, QImage::Format_Alpha8);
		mask.setDevicePixelRatio(image.devicePixelRatio());
		for (int y = 0; y < rowHeight; ++y)
		{
			auto* alpha = mask.scanLine(y);
			const auto* pixels = reinterpret_cast<const QRgb*>(image.constScanLine(y)) + left;
			for (int x = 0; x < mask.width(); ++x)
			{
				// The glyph is drawn in a single colour on opaque black.
				alpha[x] = std::min(255, qGreen(pixels[x]) * 255 / light.green());
			}
		}
		// LCD strokes are much thinner than button icons. Give their halo
		// enough intensity to remain visible after the sprite is downsampled,
		// while keeping the bright core and the gaps between segments legible.
		const QImage glow = halo(mask, CompactRadius, light, 0.62);
		for (int y = 0; y < rowHeight; ++y)
		{
			auto* pixels = reinterpret_cast<QRgb*>(image.scanLine(y)) + left;
			const auto* blurred = reinterpret_cast<const QRgb*>(glow.constScanLine(y));
			const auto* alpha = mask.constScanLine(y);
			for (int x = 0; x < mask.width(); ++x)
			{
				const int coverage = 255 - alpha[x];
				const auto original = pixels[x];
				pixels[x] = qRgb(qRed(original) + qRed(blurred[x]) * coverage / 255,
					qGreen(original) + qGreen(blurred[x]) * coverage / 255,
					qBlue(original) + qBlue(blurred[x]) * coverage / 255);
			}
		}
	}
}

void tint(QImage& image, const QColor& color, qreal level)
{
	QPainter painter(&image);
	painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);
	painter.setOpacity(level);
	painter.fillRect(QRectF(QPointF{}, QSizeF(image.size()) / image.devicePixelRatio()), color);
}

QPixmap buttonIcon(const QPixmap& source, int radius, const QColor& color, qreal level)
{
	if (source.isNull()) { return {}; }

	// Use equal device-pixel padding on each side so the glyph stays centred
	// and full sized, including at fractional display scales.
	const qreal dpr = source.devicePixelRatioF();
	const int padding = qCeil(radius * dpr);
	QImage core(source.size() + QSize(2 * padding, 2 * padding), QImage::Format_ARGB32_Premultiplied);
	core.setDevicePixelRatio(dpr);
	core.fill(Qt::transparent);
	{
		QPainter painter(&core);
		painter.drawPixmap(QPointF(padding / dpr, padding / dpr), source);
	}
	if (level <= 0.0) { return QPixmap::fromImage(core); }

	tint(core, color, level);
	const auto glow = halo(core, radius, color, 0.72);
	QImage result(core.size(), core.format());
	result.setDevicePixelRatio(dpr);
	result.fill(Qt::transparent);
	{
		QPainter painter(&result);
		const QRectF rect(QPointF{}, QSizeF(result.size()) / dpr);
		QRadialGradient reflection(rect.center(), std::min(rect.width(), rect.height()) / 2.0);
		QColor reflected = color;
		reflected.setAlphaF(0.06);
		reflection.setColorAt(0.0, reflected);
		reflected.setAlphaF(0.04);
		reflection.setColorAt(0.55, reflected);
		reflected.setAlphaF(0.0);
		reflection.setColorAt(1.0, reflected);
		painter.setOpacity(level);
		painter.fillRect(rect, reflection);
		painter.drawImage(0, 0, glow);
		painter.setOpacity(1.0);
		painter.drawImage(0, 0, core);
	}
	return QPixmap::fromImage(result);
}

} // namespace lmms::gui::neon
