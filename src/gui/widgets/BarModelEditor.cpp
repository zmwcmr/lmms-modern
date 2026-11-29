#include "BarModelEditor.h"

#include <algorithm>
#include <cmath>
#include <QEvent>
#include <QFile>
#include <QPainter>

#include "ConfigManager.h"
#include "embed.h"

namespace lmms::gui
{

BarModelEditor::BarModelEditor(QString text, FloatModel * floatModel, QWidget * parent) :
	FloatModelEditorBase(DirectionOfManipulation::Horizontal, parent),
	m_text(text),
	m_backgroundBrush(palette().base()),
	m_barBrush(palette().button()),
	m_textColor(palette().text().color())
{
	setModel(floatModel);
	setToolTip(text);
	setAccessibleName(text);
	setAttribute(Qt::WA_Hover);
	connect(this, &BarModelEditor::sliderPressed, this, [this] { setPosition(m_lastMousePos); });
}

QSizePolicy BarModelEditor::sizePolicy() const
{
	return QSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

QSize BarModelEditor::minimumSizeHint() const
{
	auto const fm = fontMetrics();
	return QSize(70, std::max(24, fm.height() + 6));
}

QSize BarModelEditor::sizeHint() const
{
	return minimumSizeHint();
}

QBrush const & BarModelEditor::getBackgroundBrush() const
{
	return m_backgroundBrush;
}

void BarModelEditor::setBackgroundBrush(QBrush const & backgroundBrush)
{
	m_backgroundBrush = backgroundBrush;
}

QBrush const & BarModelEditor::getBarBrush() const
{
	return m_barBrush;
}

void BarModelEditor::setBarBrush(QBrush const & barBrush)
{
	m_barBrush = barBrush;
}

QColor const & BarModelEditor::getTextColor() const
{
	return m_textColor;
}

void BarModelEditor::setTextColor(QColor const & textColor)
{
	m_textColor = textColor;
}


void BarModelEditor::setPosition(const QPoint& p)
{
	FloatModel* mod = model();
	if (mod->range() == 0 || valueRect().width() <= 0) { return; }

	const float percentage = std::clamp(static_cast<float>(p.x() - valueRect().left()) / valueRect().width(), 0.0f, 1.0f);
	const float scaledValue = mod->inverseNormValue(percentage);
	const auto step = mod->step<float>();
	const float roundedValue = step > 0 ? std::round(scaledValue / step) * step : scaledValue;
	mod->setValue(roundedValue); // percentage could have been outside 0..1, but it gets clamped in here
}


QRect BarModelEditor::valueRect() const
{
	return rect().marginsRemoved(QMargins(7, 0, 7, 0));
}

bool BarModelEditor::event(QEvent* event)
{
	const bool handled = FloatModelEditorBase::event(event);
	switch (event->type())
	{
	case QEvent::HoverEnter:
	case QEvent::HoverLeave:
	case QEvent::MouseButtonPress:
	case QEvent::MouseButtonRelease:
	case QEvent::EnabledChange:
		update();
		break;
	default:
		break;
	}
	return handled;
}


void BarModelEditor::paintEvent(QPaintEvent *event)
{
	QWidget::paintEvent(event);

	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	if (!isEnabled()) { painter.setOpacity(0.45); }
	painter.setPen(getBarBrush().color());
	painter.setBrush(getBackgroundBrush());
	painter.drawRoundedRect(QRectF(0.5, (height() - 6.0) / 2, width() - 1.0, 5.0), 2, 2);

	const auto* mod = model();
	const auto percentage = std::clamp(mod->normValue(mod->value()), 0.0f, 1.0f);
	const int center = valueRect().left() + qRound(percentage * valueRect().width());
	const bool hasHoverArtwork = QFile::exists(ConfigManager::inst()->themeDir() + "horizontal_slider_hover.svg");
	const char* handleName = !hasHoverArtwork ? "horizontal_slider"
		: currentInteraction() == InteractionType::MouseDrag ? "horizontal_slider_pressed"
		: underMouse() ? "horizontal_slider_hover" : "horizontal_slider";
	const auto handle = embed::getIconPixmap(handleName, 14, 24);
	painter.drawPixmap(QRect(center - 7, (height() - 24) / 2, 14, 24), handle);
}

} // namespace lmms::gui
