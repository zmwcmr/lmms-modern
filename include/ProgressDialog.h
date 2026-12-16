#ifndef LMMS_GUI_PROGRESS_DIALOG_H
#define LMMS_GUI_PROGRESS_DIALOG_H

#include <QDialog>

#include "lmms_export.h"

class QLabel;
class QProgressBar;
class QPushButton;

namespace lmms::gui
{

//! Progress dialog with a regular layout, so WindowChrome can give it the
//! LMMS title bar. QProgressDialog lays its children out by hand and has no
//! layout, which keeps it on the system decoration.
class LMMS_EXPORT ProgressDialog : public QDialog
{
	Q_OBJECT
public:
	ProgressDialog(const QString& labelText, const QString& cancelText,
		int minimum, int maximum, QWidget* parent = nullptr);

	void setLabelText(const QString& text);
	void setValue(int value);
	int value() const;
	void setMaximum(int maximum);
	//! Kept for QProgressDialog compatibility; the dialog is shown on the
	//! first value update when this is zero.
	void setMinimumDuration(int milliseconds);
	bool wasCanceled() const;

private:
	QLabel* m_label = nullptr;
	QProgressBar* m_bar = nullptr;
	QPushButton* m_cancel = nullptr;
	bool m_canceled = false;
	bool m_autoShow = false;
};

} // namespace lmms::gui

#endif // LMMS_GUI_PROGRESS_DIALOG_H
