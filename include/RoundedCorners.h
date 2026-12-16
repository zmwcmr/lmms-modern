#ifndef LMMS_GUI_ROUNDED_CORNERS_H
#define LMMS_GUI_ROUNDED_CORNERS_H

#include <QRect>

class QWidget;

namespace lmms::gui
{

inline constexpr int WindowCornerRadius = 8;

bool supportsTranslucentCorners();

// Mask the workspace or MDI frame, optionally rounding the viewport inside it.
// Pass zero to restore square corners.
void setRoundedCorners(QWidget& widget, int radius, const QRect& viewport = {});

// For translucent top-level combo popups only.
void setRoundedPopupCorners(QWidget& popup, int radius);

} // namespace lmms::gui

#endif // LMMS_GUI_ROUNDED_CORNERS_H
