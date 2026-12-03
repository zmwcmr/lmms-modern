#ifndef LMMS_GUI_ROUNDED_CORNERS_H
#define LMMS_GUI_ROUNDED_CORNERS_H

#include <QRect>

class QWidget;

namespace lmms::gui
{

bool supportsTranslucentCorners();

// The optional viewport has its own corners inside the surrounding scroll area.
void setRoundedCorners(QWidget& widget, int radius, const QRect& viewport = {});

} // namespace lmms::gui

#endif // LMMS_GUI_ROUNDED_CORNERS_H
