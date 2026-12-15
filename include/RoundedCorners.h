#ifndef LMMS_GUI_ROUNDED_CORNERS_H
#define LMMS_GUI_ROUNDED_CORNERS_H

#include <QColor>
#include <QRect>

class QWidget;

namespace lmms::gui
{

//! Radius shared by the main window, the workspace and the MDI sub-windows
//! (ui-spec: one 8 px corner scale for every framed surface).
inline constexpr int WindowCornerRadius = 8;

bool supportsTranslucentCorners();

//! Round the four corners of @p widget.
//!
//! The optional @p viewport has its own corners inside the surrounding scroll
//! area. @p cornerColor fills the pixels the rounded outline takes away; pass
//! an opaque surface colour for widgets that sit on top of another surface so
//! a translucent window never shows the desktop through an interior corner.
//! Leave it transparent for top-level windows, whose corners should blend into
//! the desktop.
void setRoundedCorners(QWidget& widget, int radius, const QRect& viewport = {},
	const QColor& cornerColor = {});

} // namespace lmms::gui

#endif // LMMS_GUI_ROUNDED_CORNERS_H
