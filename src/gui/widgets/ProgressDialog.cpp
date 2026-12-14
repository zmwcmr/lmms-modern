#include "ProgressDialog.h"

#include <QGridLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVariant>

namespace lmms::gui
{

ProgressDialog::ProgressDialog(const QString& labelText, const QString& cancelText,
	int minimum, int maximum, QWidget* parent) :
	QDialog(parent)
{
	setWindowFlag(Qt::WindowContextHelpButtonHint, false);

	setMinimumWidth(360);
	m_label = new QLabel(labelText, this);
	m_label->setWordWrap(false);
	m_bar = new QProgressBar(this);
	m_bar->setRange(minimum, maximum);
	m_bar->setTextVisible(true);

	m_cancel = new QPushButton(cancelText, this);
	m_cancel->setProperty("lmmsRole", "action");
	m_cancel->setProperty("lmmsSize", "dialog");
	connect(m_cancel, &QPushButton::clicked, this, [this] {
		m_canceled = true;
		m_cancel->setEnabled(false);
	});

	auto* layout = new QGridLayout(this);
	layout->setContentsMargins(11, 11, 11, 11);
	layout->setHorizontalSpacing(8);
	layout->setVerticalSpacing(8);
	layout->addWidget(m_label, 0, 0, 1, 2);
	layout->addWidget(m_bar, 1, 0, 1, 2);
	layout->addWidget(m_cancel, 2, 1, 1, 1, Qt::AlignRight);
	layout->setColumnStretch(0, 1);
}

void ProgressDialog::setLabelText(const QString& text)
{
	m_label->setText(text);
}

void ProgressDialog::setValue(int value)
{
	m_bar->setValue(value);
	if (m_autoShow && !isVisible()) { show(); }
}

int ProgressDialog::value() const
{
	return m_bar->value();
}

void ProgressDialog::setMaximum(int maximum)
{
	m_bar->setMaximum(maximum);
}

void ProgressDialog::setMinimumDuration(int milliseconds)
{
	m_autoShow = milliseconds == 0;
}

bool ProgressDialog::wasCanceled() const
{
	return m_canceled;
}

} // namespace lmms::gui
