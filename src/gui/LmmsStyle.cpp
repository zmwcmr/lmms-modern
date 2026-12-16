/*
 * LmmsStyle.cpp - the graphical style used by LMMS to create a consistent
 *				  interface
 *
 * Copyright (c) 2007-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#include <algorithm>
#include <array>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>  // IWYU pragma: keep
#include <QPixmapCache>
#include <QPushButton>
#include <QRadioButton>
#include <QToolButton>
#include <QFontMetrics>
#include <QMdiSubWindow>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStyleFactory>
#include <QStyleOption>
#include <QStyleOptionSlider>
#include <QTimer>
#include <QVariant>

#include "ConfigManager.h"
#include "ControlHover.h"
#include "embed.h"
#include "FontHelper.h"
#include "LcdFloatSpinBox.h"
#include "LcdWidget.h"
#include "LmmsPalette.h"
#include "LmmsStyle.h"
#include "RoundedCorners.h"
#include "TextFloat.h"


namespace lmms::gui
{

QPalette * LmmsStyle::s_palette = nullptr;

int LmmsStyle::uiAnimationDuration(const QWidget* widget, int maximum)
{
	if (!ConfigManager::inst()->uiAnimationsEnabled()) { return 0; }
	return qBound(0, widget->style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, widget), maximum);
}

namespace
{
QString scaledStyleSheet(QString css)
{
	// Theme files use design pixels. In the startup fallback, scale only font
	// declarations; with unified UI scaling, scaledFontSize keeps design sizes.
	static const QRegularExpression fontSizeRe(QStringLiteral(R"((font-size\s*:\s*)(\d+)(\s*px))"));

	QString scaled;
	int offset = 0;
	auto matches = fontSizeRe.globalMatch(css);
	while (matches.hasNext())
	{
		const auto match = matches.next();
		scaled += css.mid(offset, match.capturedStart() - offset);
		scaled += match.captured(1);
		scaled += QString::number(scaledFontSize(match.captured(2).toInt()));
		scaled += match.captured(3);
		offset = match.capturedEnd();
	}
	scaled += css.mid(offset);
	return scaled;
}

QColor styleColor(const char* key, const QColor& fallback)
{
	const auto color = qApp->property(key).value<QColor>();
	return color.isValid() ? color : fallback;
}

constexpr int PopupRadius = WindowCornerRadius;
constexpr int OptionRadius = 4;
constexpr int OptionLeadingSpace = 6;
constexpr int OptionTrailingSpace = 24;
constexpr auto PopupKeyboardNavigation = "_lmms_popupKeyboardNavigation";
constexpr auto PopupBorderColor = "_lmms_popupBorderColor";

const QComboBox* comboForPopup(const QWidget* widget)
{
	return widget && widget->windowType() == Qt::Popup
		? qobject_cast<const QComboBox*>(widget->parentWidget()) : nullptr;
}

const QComboBox* comboForOptions(const QWidget* widget)
{
	return qobject_cast<const QAbstractItemView*>(widget) ? comboForPopup(widget->parentWidget()) : nullptr;
}

QRegion roundedPopupRegion(const QRect& rect)
{
	QPainterPath path;
	path.addRoundedRect(QRectF(rect), PopupRadius, PopupRadius);
	return QRegion(path.toFillPolygon().toPolygon());
}


//! Triangle used by the scroll bar arrows and the tree branch indicators.
//! Drawn here instead of as a QSS image so it follows the theme ink, which a
//! stylesheet SVG cannot do (Qt's SVG loader has no currentColor).
void drawThemeTriangle(QPainter* painter, const QRectF& rect, Qt::ArrowType direction,
	const QColor& color)
{
	QPolygonF triangle;
	switch (direction)
	{
	case Qt::UpArrow:
		triangle << QPointF(rect.center().x(), rect.top()) << rect.bottomLeft() << rect.bottomRight();
		break;
	case Qt::DownArrow:
		triangle << rect.topLeft() << rect.topRight() << QPointF(rect.center().x(), rect.bottom());
		break;
	case Qt::LeftArrow:
		triangle << QPointF(rect.left(), rect.center().y()) << rect.topRight() << rect.bottomRight();
		break;
	case Qt::RightArrow:
	default:
		triangle << rect.topLeft() << rect.bottomLeft() << QPointF(rect.right(), rect.center().y());
		break;
	}

	painter->save();
	painter->setRenderHint(QPainter::Antialiasing, true);
	painter->setPen(Qt::NoPen);
	painter->setBrush(color);
	painter->drawPolygon(triangle);
	painter->restore();
}

//! Paints the bright core and soft halo of a checked box or radio button.
void drawLitIndicator(QPainter* painter, const QRectF& slot, bool radio, bool enabled,
	const QColor& accent)
{
	if (slot.width() < 8 || slot.height() < 8) { return; }

	const QColor core = enabled ? accent : QColor(52, 74, 62);
	const QRectF coreRect = slot.adjusted(3, 3, -3, -3);

	const auto face = [&](const QRectF& r, qreal radius) {
		if (radio) { painter->drawEllipse(r); }
		else { painter->drawRoundedRect(r, radius, radius); }
	};

	painter->save();
	painter->setRenderHint(QPainter::Antialiasing, true);
	painter->setPen(Qt::NoPen);

	const qreal haloRadius = std::min(slot.width(), slot.height()) / 2.0;
	const qreal coreEdge = std::min(coreRect.width(), coreRect.height()) / (2.0 * haloRadius);
	QRadialGradient halo(slot.center(), haloRadius);
	QColor glow = core;
	glow.setAlpha(enabled ? 120 : 63);
	halo.setColorAt(coreEdge, glow);
	glow.setAlpha(enabled ? 40 : 22);
	halo.setColorAt((coreEdge + 1.0) / 2.0, glow);
	glow.setAlpha(0);
	halo.setColorAt(1.0, glow);
	painter->fillRect(slot, halo);

	QRadialGradient gradient(coreRect.center(), coreRect.width() / 2.0);
	gradient.setColorAt(0.0, enabled ? core.lighter(150) : core.lighter(115));
	gradient.setColorAt(1.0, core);
	painter->setPen(QPen(enabled ? core.lighter(130) : QColor(0, 0, 0, 60), 1));
	painter->setBrush(gradient);
	face(coreRect.adjusted(0.5, 0.5, -0.5, -0.5), 3);

	painter->restore();
}

void resetStyleColors()
{
	for (const auto* key : {"_lmms_activeTitleText", "_lmms_inactiveTitleText", "_lmms_titleText",
		"_lmms_mdiButton", "_lmms_frameInner", "_lmms_linkColor",
		"_lmms_activeTitleMarkerColor", "_lmms_groupBoxHeaderColor", PopupBorderColor, "_lmms_placeholderText"})
	{
		qApp->setProperty(key, QVariant{});
	}
}
}

QLinearGradient getGradient( const QColor & _col, const QRectF & _rect )
{
	QLinearGradient g( _rect.topLeft(), _rect.bottomLeft() );

	qreal hue = _col.hueF();
	qreal value = _col.valueF();
	qreal saturation = _col.saturationF();

	QColor c = _col;
	c.setHsvF( hue, 0.42 * saturation, 0.98 * value ); // TODO: MIDI clip: 1.08
	g.setColorAt( 0, c );
	c.setHsvF( hue, 0.58 * saturation, 0.95 * value ); // TODO: MIDI clip: 1.05
	g.setColorAt( 0.25, c );
	c.setHsvF( hue, 0.70 * saturation, 0.93 * value ); // TODO: MIDI clip: 1.03
	g.setColorAt( 0.5, c );

	c.setHsvF( hue, 0.95 * saturation, 0.9 * value );
	g.setColorAt( 0.501, c );
	c.setHsvF( hue * 0.95, 0.95 * saturation, 0.95 * value );
	g.setColorAt( 0.75, c );
	c.setHsvF( hue * 0.90, 0.95 * saturation, 1 * value );
	g.setColorAt( 1.0, c );

	return g;
}



QLinearGradient darken( const QLinearGradient & _gradient )
{
	QGradientStops stops = _gradient.stops();
	for (auto& stop : stops)
	{
		QColor color = stop.second;
		stop.second = color.lighter(133);
	}

	QLinearGradient g = _gradient;
	g.setStops(stops);
	return g;
}



void drawPath( QPainter *p, const QPainterPath &path,
			   const QColor &col, const QColor &borderCol,
			   bool dark = false )
{
	const QRectF pathRect = path.boundingRect();

	const QLinearGradient baseGradient = getGradient(col, pathRect);
	const QLinearGradient darkGradient = darken(baseGradient);

	p->setOpacity(0.25);

	// glow
	if (dark)
		p->strokePath(path, QPen(darkGradient, 4));
	else
		p->strokePath(path, QPen(baseGradient, 4));

	p->setOpacity(1.0);

	// fill
	if (dark)
		p->fillPath(path, darkGradient);
	else
		p->fillPath(path, baseGradient);

	// TODO: Remove??
	/*
	QLinearGradient g(pathRect.topLeft(), pathRect.topRight());
	g.setCoordinateMode(QGradient::ObjectBoundingMode);

	p->setOpacity(0.2);
	p->fillPath(path, g);*/
	// END: Remove??

	p->setOpacity(0.5);

	// highlight (pattern)
	if (dark)
		p->strokePath(path, QPen(borderCol.lighter(133), 2));
	else
		p->strokePath(path, QPen(borderCol, 2));
}



void LmmsStyle::polish(QWidget* widget)
{
	QProxyStyle::polish(widget);
	if (qobject_cast<QAbstractButton*>(widget) && !widget->testAttribute(Qt::WA_SetCursor))
	{
		widget->setCursor(Qt::PointingHandCursor);
	}
	const bool comboPopup = comboForPopup(widget) != nullptr;
	if ((comboPopup || qobject_cast<QMenu*>(widget)) && styleColor(PopupBorderColor, {}).isValid()
		&& supportsTranslucentCorners())
	{
		widget->setAttribute(Qt::WA_TranslucentBackground);
	}
	if (comboPopup)
	{
		widget->installEventFilter(this);
	}
	else if (comboForOptions(widget))
	{
		auto* view = static_cast<QAbstractItemView*>(widget);
		view->installEventFilter(this);
		view->viewport()->installEventFilter(this);
	}
}

bool LmmsStyle::eventFilter(QObject* watched, QEvent* event)
{
	auto* widget = qobject_cast<QWidget*>(watched);
	if (widget && styleColor(PopupBorderColor, {}).isValid())
	{
		const auto type = event->type();
		if (comboForPopup(widget))
		{
			if (widget->testAttribute(Qt::WA_TranslucentBackground))
			{
				if (type == QEvent::Show || type == QEvent::Resize)
				{
					setRoundedPopupCorners(*widget, PopupRadius);
				}
			}
			else if (type == QEvent::Show)
			{
				widget->setMask(roundedPopupRegion(widget->rect()));
			}
			else if (type == QEvent::Resize && widget->isVisible())
			{
				// The combo's popup clears its mask during its own resize handler.
				QTimer::singleShot(0, widget, [widget] {
					if (widget->isVisible() && styleColor(PopupBorderColor, {}).isValid())
					{
						widget->setMask(roundedPopupRegion(widget->rect()));
					}
				});
			}
		}
		else if (type == QEvent::KeyPress || type == QEvent::MouseMove
			|| type == QEvent::MouseButtonPress || type == QEvent::Hide)
		{
			auto* view = qobject_cast<QAbstractItemView*>(widget);
			if (!view) { view = qobject_cast<QAbstractItemView*>(widget->parentWidget()); }
			if (comboForOptions(view))
			{
				const bool keyboard = type == QEvent::KeyPress;
				if (keyboard != view->property(PopupKeyboardNavigation).toBool())
				{
					view->setProperty(PopupKeyboardNavigation, keyboard);
					view->viewport()->update();
				}
			}
		}
	}
	return QProxyStyle::eventFilter(watched, event);
}

int LmmsStyle::styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
	QStyleHintReturn* result) const
{
	if (hint == SH_Menu_Mask && qobject_cast<const QMenu*>(widget) && option
		&& styleColor(PopupBorderColor, {}).isValid())
	{
		if (widget->testAttribute(Qt::WA_TranslucentBackground)) { return 0; }
		if (auto* mask = qstyleoption_cast<QStyleHintReturnMask*>(result))
		{
			mask->region = roundedPopupRegion(option->rect);
			return 1;
		}
	}
	return QProxyStyle::styleHint(hint, option, widget, result);
}

QSize LmmsStyle::sizeFromContents(ContentsType type, const QStyleOption* option,
	const QSize& contents, const QWidget* widget) const
{
	auto size = QProxyStyle::sizeFromContents(type, option, contents, widget);
	if (type == CT_ItemViewItem && option && comboForOptions(widget)
		&& styleColor(PopupBorderColor, {}).isValid())
	{
		size.rwidth() += OptionLeadingSpace + OptionTrailingSpace;
		size.setHeight(std::max({size.height(), 24, option->fontMetrics.height() + 8}));
	}
	return size;
}

void LmmsStyle::drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
	const QWidget* widget) const
{
	if (element == CE_ItemViewItem && styleColor(PopupBorderColor, {}).isValid())
	{
		const auto* combo = comboForOptions(widget);
		const auto* item = qstyleoption_cast<const QStyleOptionViewItem*>(option);
		if (combo && item)
		{
			painter->save();
			painter->setRenderHint(QPainter::Antialiasing);
			const bool enabled = item->state & State_Enabled;
			// Qt moves the selection with either the mouse or the keyboard.
			// Hover can still refer to the previous row after a key press.
			const bool pointed = enabled && (item->state & State_Selected);
			const QRectF shape = QRectF(item->rect).adjusted(0.5, 1.5, -0.5, -1.5);
			const auto accent = styleColor("_lmms_iconAccentColor", QColor("#0bd556"));
			if (pointed)
			{
				painter->setPen(Qt::NoPen);
				painter->setBrush(QColor(255, 255, 255, 38));
				painter->drawRoundedRect(shape, OptionRadius, OptionRadius);
				if ((item->state & State_HasFocus) && widget->property(PopupKeyboardNavigation).toBool())
				{
					painter->setPen(QPen(accent, 1));
					painter->setBrush(Qt::NoBrush);
					painter->drawRoundedRect(shape, OptionRadius, OptionRadius);
				}
			}

			auto label = *item;
			label.state &= ~(State_Selected | State_MouseOver | State_HasFocus);
			label.backgroundBrush = Qt::NoBrush;
			label.rect = visualRect(item->direction, item->rect,
				item->rect.adjusted(OptionLeadingSpace, 0, -OptionTrailingSpace, 0));
			QProxyStyle::drawControl(element, &label, painter, widget);

			if (item->index == combo->model()->index(combo->currentIndex(), combo->modelColumn(),
				combo->rootModelIndex()))
			{
				const auto marker = visualRect(item->direction, item->rect,
					QRect(item->rect.right() - 19, item->rect.center().y() - 8, 16, 16));
				const QPoint center = marker.center();
				const QPoint tick[] = {center + QPoint(-4, 0), center + QPoint(-1, 3), center + QPoint(5, -3)};
				painter->setPen(QPen(accent, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
				painter->drawPolyline(tick, 3);
			}
			painter->restore();
			return;
		}
	}
	QProxyStyle::drawControl(element, option, painter, widget);
}


LmmsStyle::LmmsStyle() :
	QProxyStyle()
{
	QFile file( "resources:style.css" );
	file.open( QIODevice::ReadOnly );
	qApp->setStyleSheet( scaledStyleSheet( QString::fromUtf8( file.readAll() ) ) );

	m_styleReloader.addPath(QFileInfo{file}.absoluteFilePath());
	connect(&m_styleReloader, &QFileSystemWatcher::fileChanged, this,
		[this](const QString& path)
		{
			if (auto file = QFile{path}; file.exists())
			{
				file.open(QIODevice::ReadOnly);
				resetStyleColors();
				qApp->setStyleSheet(scaledStyleSheet(QString::fromUtf8(file.readAll())));
				// The hidden palette used during startup is not automatically
				// repolished on stylesheet reload. Read the new style properties
				// from a freshly polished palette before widgets repaint.
				LmmsPalette refreshedPalette(nullptr, this);
				const auto palette = refreshedPalette.palette();
				if (s_palette) { *s_palette = palette; }
				qApp->setPalette(palette);
				// `currentColor` icons are resolved against the palette at
				// load time, so cached pixmaps belong to the previous theme.
				QPixmapCache::clear();
				TextFloat::displayMessage(
					tr("Theme updated"),
					tr("LMMS theme file %1 has been reloaded.").arg(file.fileName()),
					embed::getIconPixmap("colorize"),
					3000
				);
				// Handle delete + overwrite events
				if (!m_styleReloader.files().contains(path))
				{
					m_styleReloader.addPath(path);
				}
			}
		}
	);

	if( s_palette != nullptr ) { qApp->setPalette( *s_palette ); }

	setBaseStyle( QStyleFactory::create( "Fusion" ) );
}




QPalette LmmsStyle::standardPalette() const
{
	if( s_palette != nullptr) { return * s_palette; }

	QPalette pal = QProxyStyle::standardPalette();

	return( pal );
}


void LmmsStyle::drawComplexControl( ComplexControl control,
					const QStyleOptionComplex * option,
					QPainter *painter,
						const QWidget *widget ) const
{
	// fix broken titlebar styling on win32
	if( control == CC_TitleBar )
	{
#ifndef Q_OS_WIN
		// LMMS paints its own sub-window title bar. The stock one (system menu
		// icon on the left, title text and buttons) must never be painted: Qt
		// asks for it when a sub-window is maximized, which dropped the plain
		// app icon onto the child's menu bar.
		Q_UNUSED(option);
		Q_UNUSED(painter);
		Q_UNUSED(widget);
		return;
#else
		const auto titleBar = qstyleoption_cast<const QStyleOptionTitleBar*>(option);
		if( titleBar )
		{
			QStyleOptionTitleBar so( *titleBar );
			so.palette = standardPalette();
			so.palette.setColor( QPalette::HighlightedText,
				( titleBar->titleBarState & State_Active ) ?
					styleColor("_lmms_activeTitleText", QColor(255, 255, 255)) :
						styleColor("_lmms_inactiveTitleText", QColor(192, 192, 192)) );
			so.palette.setColor( QPalette::Text,
							styleColor("_lmms_titleText", QColor(64, 64, 64)) );
			QProxyStyle::drawComplexControl( control, &so,
							painter, widget );
			return;
		}
#endif
	}
	else if (control == CC_MdiControls)
	{
		// Qt paints its own restore/close buttons for a maximized MDI window.
		// Draw them with the theme's plate and icons so they match the sub-window
		// buttons instead of the base style's stock glyphs on a light face.
		const auto drawControl = [&](QStyle::SubControl subControl, const char* iconName) {
			const QRect rect = subControlRect(control, option, subControl, widget);
			if (!rect.isValid()) { return; }

			QPainterPath path;
			path.addRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
			const bool hovered = option->activeSubControls & subControl;
			painter->fillPath(path, hovered ? QColor(255, 255, 255, 38) : QColor(255, 255, 255, 13));
			painter->setPen(QColor(0, 0, 0, 64));
			painter->drawPath(path);

			const QPixmap pixmap = embed::getIconPixmap(iconName, 16, 16);
			if (pixmap.isNull()) { return; }
			const QSize logical = pixmap.size() / pixmap.devicePixelRatioF();
			painter->drawPixmap(rect.center() - QPoint(logical.width() / 2, logical.height() / 2),
				pixmap);
		};
		drawControl(SC_MdiCloseButton, "close");
		drawControl(SC_MdiNormalButton, "restore");
		drawControl(SC_MdiMinButton, "minimize");
		return;
	}
	else if( control == CC_ScrollBar )
	{
		if( const auto * bar = qstyleoption_cast<const QStyleOptionSlider *>( option ) )
		{
			drawScrollBar( bar, painter, widget );
			return;
		}
	}
	QProxyStyle::drawComplexControl( control, option, painter, widget );
}



void LmmsStyle::drawScrollBar( const QStyleOptionSlider * bar, QPainter * painter,
				const QWidget * widget ) const
{
	const bool enabled = bar->state & QStyle::State_Enabled;
	const bool sunken = bar->state & QStyle::State_Sunken;
	const bool horizontal = bar->orientation == Qt::Horizontal;

	const QColor background = QApplication::palette().color(QPalette::Window);
	const QColor ink = styleColor("_lmms_iconColor", QApplication::palette().color(QPalette::WindowText));

	painter->save();

	// Groove, including the two button cells. The theme keeps a 3 px strip on
	// one side (it used to be a border of the same colour), which is where the
	// handle starts.
	const QRect track = horizontal ? bar->rect.adjusted(0, 3, 0, 0)
		: bar->rect.adjusted(3, 0, 0, 0);
	painter->fillRect(bar->rect, background);

	// A pressed page darkens the groove, like the stylesheet used to.
	if (sunken && (bar->activeSubControls & (QStyle::SC_ScrollBarSubPage | QStyle::SC_ScrollBarAddPage)))
	{
		const QRect page = subControlRect(QStyle::CC_ScrollBar, bar,
			(bar->activeSubControls & QStyle::SC_ScrollBarSubPage) ? QStyle::SC_ScrollBarSubPage
				: QStyle::SC_ScrollBarAddPage, widget);
		painter->fillRect(page.intersected(track), QColor(0, 0, 0, 50));
	}

	// End buttons: a small triangle in the ink colour.
	const struct { QStyle::SubControl control; Qt::ArrowType direction; } buttons[] = {
		{QStyle::SC_ScrollBarSubLine, horizontal ? Qt::LeftArrow : Qt::UpArrow},
		{QStyle::SC_ScrollBarAddLine, horizontal ? Qt::RightArrow : Qt::DownArrow},
	};
	QColor arrow = ink;
	arrow.setAlphaF(enabled ? 0.6 : 0.35);
	for (const auto& button : buttons)
	{
		// Centre the triangle on the track the handle travels in, not on the
		// full widget: the 3 px strip shifts the handle towards one side, so a
		// widget-centred arrow reads as sitting high (or left).
		const QRect cell = subControlRect(QStyle::CC_ScrollBar, bar, button.control, widget);
		const QPointF centre = horizontal
			? QPointF(QRectF(cell).center().x(), QRectF(track).center().y())
			: QPointF(QRectF(track).center().x(), QRectF(cell).center().y());
		// Larger than the old 3x4 asset so the arrow stays legible at 100%.
		const qreal along = 6.0;
		const qreal across = 8.0;
		const QSizeF boxSize = horizontal ? QSizeF(along, across) : QSizeF(across, along);
		const QRectF box(centre.x() - boxSize.width() / 2, centre.y() - boxSize.height() / 2,
			boxSize.width(), boxSize.height());
		drawThemeTriangle(painter, box, button.direction, arrow);
	}

	// Handle. The theme asks for a 24 px minimum; enforce it here because the
	// base style rounds the length to device pixels and can end up just under.
	QRect slider = subControlRect(QStyle::CC_ScrollBar, bar, QStyle::SC_ScrollBarSlider, widget);
	if (horizontal)
	{
		if (slider.width() < 24) { slider.setLeft(slider.center().x() - 12); slider.setWidth(24); }
		slider = slider.intersected(bar->rect);
	}
	else
	{
		if (slider.height() < 24) { slider.setTop(slider.center().y() - 12); slider.setHeight(24); }
		slider = slider.intersected(bar->rect);
	}
	const bool sliderActive = bar->activeSubControls & QStyle::SC_ScrollBarSlider;
	QColor handle = styleColor("_lmms_scrollHandle", QColor(93, 107, 119));
	qreal radius = 4.0;
	if (!enabled)
	{
		handle = background;
		radius = 1.0;
	}
	else if (sliderActive && sunken)
	{
		handle = styleColor("_lmms_scrollHandlePressed", QColor(255, 255, 255));
	}
	else if (sliderActive && (bar->state & QStyle::State_MouseOver))
	{
		handle = styleColor("_lmms_scrollHandleHover", QColor(117, 129, 139));
	}

	const QRectF handleRect = QRectF(slider).intersected(track);
	// A scroll bar without a range draws no handle, like the stylesheet did.
	if (bar->minimum != bar->maximum && !handleRect.isEmpty())
	{
		painter->setRenderHint(QPainter::Antialiasing, true);
		painter->setPen(Qt::NoPen);
		painter->setBrush(handle);
		painter->drawRoundedRect(handleRect, radius, radius);
	}

	painter->restore();
}




void LmmsStyle::drawPrimitive( PrimitiveElement element,
		const QStyleOption *option, QPainter *painter,
		const QWidget *widget) const
{
	// Tree branch indicators keep the same shape the stylesheet image had, but
	// are painted in the muted ink so a light theme can flip them.
	if (element == QStyle::PE_IndicatorBranch && (option->state & QStyle::State_Children))
	{
		const bool open = option->state & QStyle::State_Open;
		const qreal side = std::min(option->rect.width(), option->rect.height());
		if (side > 2)
		{
			const QRectF centre(option->rect.center().x() - side * 0.21,
				option->rect.center().y() - side * 0.21, side * 0.42, side * 0.42);
			QColor color = styleColor("_lmms_iconColor",
				QApplication::palette().color(QPalette::WindowText));
			color.setAlphaF(option->state & QStyle::State_Enabled ? 0.75 : 0.45);
			drawThemeTriangle(painter, centre, open ? Qt::DownArrow : Qt::RightArrow, color);
			return;
		}
	}

	if (element == QStyle::PE_IndicatorRadioButton || element == QStyle::PE_IndicatorCheckBox)
	{
		// Themed check/radio indicators. A checked control reads as "lit" like
		// the mixer's effect enable light: a soft accent glow with no tick glyph.
		const bool radio = element == QStyle::PE_IndicatorRadioButton;
		const bool on = (option->state & QStyle::State_On) != 0;
		const bool partial = (option->state & QStyle::State_NoChange) != 0;
		const bool enabled = (option->state & QStyle::State_Enabled) != 0;
		const bool hovered = (option->state & QStyle::State_MouseOver) != 0;

		// The indicator reserves a ring of space around the core so that the lit
		// state can glow outwards without touching the label.
		constexpr qreal glowRing = 3.0;
		const QRectF rect = QRectF(option->rect);
		const QRectF coreRect = rect.adjusted(glowRing, glowRing, -glowRing, -glowRing);
		if (coreRect.width() < 6 || coreRect.height() < 6) { return; }

		const QColor accent = styleColor("_lmms_iconAccentColor", QColor(11, 213, 86));

		const auto drawFace = [&](const QRectF& r, qreal radius) {
			const qreal radiusToUse = radio ? r.width() / 2.0 : radius;
			if (radio) { painter->drawEllipse(r); }
			else { painter->drawRoundedRect(r, radiusToUse, radiusToUse); }
		};

		if (on || partial)
		{
			drawLitIndicator(painter, rect, radio, enabled, accent);
			if (enabled && hovered && !(option->state & QStyle::State_Sunken))
			{
				drawControlFaceHover(*painter, coreRect, radio ? 2 : 3, radio);
			}
			return;
		}

		// Unchecked: the same small dark plate as the plugin LEDs.
		QColor face(31, 39, 46);
		QColor border(93, 102, 111);
		border.setAlpha(!enabled ? 90 : 230);

		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, true);
		painter->setPen(QPen(border, 1));
		painter->setBrush(enabled ? face : QColor(26, 31, 35));
		drawFace(coreRect.adjusted(0.5, 0.5, -0.5, -0.5), 2);
		painter->restore();
		if (enabled && hovered && !(option->state & QStyle::State_Sunken))
		{
			drawControlFaceHover(*painter, coreRect, 2, radio);
		}
		return;
	}

	if (element == QStyle::PE_FrameFocusRect && widget)
	{
		// Mouse clicks focus buttons too; the ring is for keyboard users, so it
		// only appears when the focus came from Tab/backtab or a shortcut.
		if (!widget->property("lmmsKeyboardFocus").toBool())
		{
			return;
		}

		const bool isCheckBox = qobject_cast<const QCheckBox*>(widget) != nullptr;
		const bool isRadioButton = qobject_cast<const QRadioButton*>(widget) != nullptr;
		// Every button, including LMMS' custom-painted ones (LED switches,
		// automatable toggle buttons), gets the same keyboard ring.
		const bool isButton = qobject_cast<const QAbstractButton*>(widget) != nullptr;

		if (!isButton)
		{
			QProxyStyle::drawPrimitive(element, option, painter, widget);
			return;
		}

		// Qt asks for the focus rectangle at different places depending on the
		// control (the button bevel, the button label, a check box label).
		// Together with the stylesheet outline that painted two nested green
		// rings. LMMS draws exactly one thin ring instead: around the whole
		// button, around the check indicator and its label for check boxes.
		QRect rect = widget->rect();
		if (isCheckBox || isRadioButton)
		{
			// Keep the ring around the indicator and its label instead of the
			// whole (often very wide) row the check box lives in.
			const QSize hint = widget->sizeHint();
			rect = QRect(rect.left(), rect.top() + (rect.height() - hint.height()) / 2,
				std::min(rect.width(), hint.width()), hint.height());
		}
		if (rect.width() < 8 || rect.height() < 8) { return; }

		const QColor focusColor = styleColor("_lmms_iconAccentColor", QColor(11, 213, 86));

		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, true);
		painter->setPen(QPen(focusColor, 1));
		painter->setBrush(Qt::NoBrush);
		painter->drawRoundedRect(QRectF(rect).adjusted(2, 2, -2, -2), 3, 3);
		painter->restore();
		return;
	}

	if (element == QStyle::PE_Frame && widget
		&& (qobject_cast<const LcdWidget*>(widget) || qobject_cast<const LcdFloatSpinBox*>(widget))
		&& ConfigManager::inst()->themeDir() == ConfigManager::inst()->defaultThemeDir())
	{
		const QRectF frame = QRectF(option->rect).adjusted(0.5, 0.5, -0.5, -0.5);
		painter->save();
		painter->setRenderHint(QPainter::Antialiasing);
		painter->setPen(Qt::NoPen);
		painter->setBrush(option->palette.brush(QPalette::Base));
		painter->drawRoundedRect(frame, 3, 3);
		if ((option->state & QStyle::State_Enabled) && (option->state & QStyle::State_MouseOver))
		{
			painter->setBrush(QColor(255, 255, 255, 38));
			painter->drawRoundedRect(frame, 3, 3);
		}
		painter->setPen(QPen(styleColor("_lmms_frameInner", QColor("#373c42")), 1));
		painter->setBrush(Qt::NoBrush);
		painter->drawRoundedRect(frame, 3, 3);
		painter->restore();
		return;
	}

	if( element == QStyle::PE_Frame ||
			element == QStyle::PE_FrameLineEdit ||
			element == QStyle::PE_PanelLineEdit )
	{
		const QRect rect = option->rect;

		QColor black = styleColor("_lmms_frameInner", QColor(0, 0, 0));
		QColor shadow = option->palette.shadow().color();
		QColor highlight = option->palette.highlight().color();

		int a100 = 165;
		int a75 = static_cast<int>( a100 * .75 );
		int a50 = static_cast<int>( a100 * .6 );
		int a25 = static_cast<int>( a100 * .33 );

		auto lines = std::array<QLine, 4>{};
		auto points = std::array<QPoint, 4>{};

		// black inside lines
		// 50%
		black.setAlpha(a100);
		painter->setPen(QPen(black, 0));
		lines[0] = QLine(rect.left() + 2, rect.top() + 1,
					rect.right() - 2, rect.top() + 1);
		lines[1] = QLine(rect.left() + 2, rect.bottom() - 1,
					rect.right() - 2, rect.bottom() - 1);
		lines[2] = QLine(rect.left() + 1, rect.top() + 2,
					rect.left() + 1, rect.bottom() - 2);
		lines[3] = QLine(rect.right() - 1, rect.top() + 2,
					rect.right() - 1, rect.bottom() - 2);
		painter->drawLines(lines.data(), 4);

		// black inside dots
		black.setAlpha(a50);
		painter->setPen(QPen(black, 0));
		points[0] = QPoint(rect.left() + 2, rect.top() + 2);
		points[1] = QPoint(rect.left() + 2, rect.bottom() - 2);
		points[2] = QPoint(rect.right() - 2, rect.top() + 2);
		points[3] = QPoint(rect.right() - 2, rect.bottom() - 2);
		painter->drawPoints(points.data(), 4);


		// outside lines - shadow
		// 100%
		shadow.setAlpha(a75);
		painter->setPen(QPen(shadow, 0));
		lines[0] = QLine(rect.left() + 2, rect.top(),
						rect.right() - 2, rect.top());
		lines[1] = QLine(rect.left(), rect.top() + 2,
						rect.left(), rect.bottom() - 2);
		painter->drawLines(lines.data(), 2);

		// outside corner dots - shadow
		// 75%
		shadow.setAlpha(a50);
		painter->setPen(QPen(shadow, 0));
		points[0] = QPoint(rect.left() + 1, rect.top() + 1);
		points[1] = QPoint(rect.right() - 1, rect.top() + 1);
		painter->drawPoints(points.data(), 2);

		// outside end dots - shadow
		// 50%
		shadow.setAlpha(a25);
		painter->setPen(QPen(shadow, 0));
		points[0] = QPoint(rect.left() + 1, rect.top());
		points[1] = QPoint(rect.left(), rect.top() + 1);
		points[2] = QPoint(rect.right() - 1, rect.top());
		points[3] = QPoint(rect.left(), rect.bottom() - 1);
		painter->drawPoints(points.data(), 4);


		// outside lines - highlight
		// 100%
		highlight.setAlpha(a75);
		painter->setPen(QPen(highlight, 0));
		lines[0] = QLine(rect.left() + 2, rect.bottom(),
					rect.right() - 2, rect.bottom());
		lines[1] = QLine(rect.right(), rect.top() + 2,
					rect.right(), rect.bottom() - 2);
		painter->drawLines(lines.data(), 2);

		// outside corner dots - highlight
		// 75%
		highlight.setAlpha(a50);
		painter->setPen(QPen(highlight, 0));
		points[0] = QPoint(rect.left() + 1, rect.bottom() - 1);
		points[1] = QPoint(rect.right() - 1, rect.bottom() - 1);
		painter->drawPoints(points.data(), 2);

		// outside end dots - highlight
		// 50%
		highlight.setAlpha(a25);
		painter->setPen(QPen(highlight, 0));
		points[0] = QPoint(rect.right() - 1, rect.bottom());
		points[1] = QPoint(rect.right(), rect.bottom() - 1);
		points[2] = QPoint(rect.left() + 1, rect.bottom());
		points[3] = QPoint(rect.right(), rect.top() + 1);
		painter->drawPoints(points.data(), 4);
	}
	else
	{
		QProxyStyle::drawPrimitive( element, option, painter, widget );
	}

}


int LmmsStyle::pixelMetric( PixelMetric _metric, const QStyleOption * _option,
						const QWidget * _widget ) const
{
	switch( _metric )
	{
		case QStyle::PM_ButtonMargin:
			return 3;

		case QStyle::PM_ButtonIconSize:
			return 20;

		case QStyle::PM_ScrollBarExtent:
			return 12;

		case QStyle::PM_ScrollBarSliderMin:
			return 24;

		case QStyle::PM_IndicatorWidth:
		case QStyle::PM_IndicatorHeight:
		case QStyle::PM_ExclusiveIndicatorWidth:
		case QStyle::PM_ExclusiveIndicatorHeight:
			// 10 px core plus a 3 px glow ring on each side.
			return 16;

		case QStyle::PM_ToolBarItemMargin:
			return 1;

		case QStyle::PM_ToolBarItemSpacing:
			return 2;

		case QStyle::PM_ToolBarExtensionExtent:
			if (_widget && _widget->property("lmmsWideOverflowButton").toBool()) { return 28; }
			return QProxyStyle::pixelMetric(_metric, _option, _widget);

		case QStyle::PM_TitleBarHeight:
			if (qobject_cast<const QMdiSubWindow*>(_widget))
			{
				// Qt uses this metric to position the editor below our custom title bar.
				return std::max(24, QFontMetrics(titleFont(_widget->font())).height() + 6);
			}
			return 24;

		default:
			return QProxyStyle::pixelMetric( _metric, _option, _widget );
	}
}


QImage LmmsStyle::colorizeXpm( const char * const * xpm, const QBrush& fill ) const
{
	QImage arrowXpm( xpm );
	QImage arrow( arrowXpm.size(), QImage::Format_ARGB32 );
	QPainter arrowPainter( &arrow );
	arrowPainter.fillRect( arrow.rect(), fill );
	arrowPainter.end();
	arrow.setAlphaChannel( arrowXpm );

	return arrow;
}


void LmmsStyle::hoverColors( bool sunken, bool hover, bool active, QColor& color, QColor& blend ) const
{
	if( active )
	{
		if( sunken )
		{
			color = QColor( 75, 75, 75 );
			blend = QColor( 65, 65, 65 );
		}
		else if( hover )
		{
			color = QColor( 100, 100, 100 );
			blend = QColor( 75, 75, 75 );
		}
		else
		{
			color = QColor( 21, 21, 21 );
			blend = QColor( 33, 33, 33 );
		}
	}
	else
	{
		color = QColor( 21, 21, 21 );
		blend = QColor( 33, 33, 33 );
	}
}


} // namespace lmms::gui
