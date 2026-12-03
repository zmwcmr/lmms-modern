#ifndef LMMS_GUI_WINDOW_CHROME_H
#define LMMS_GUI_WINDOW_CHROME_H

#include <QHash>
#include <QList>
#include <QMargins>
#include <QObject>

class QWidget;

namespace lmms::gui
{

//! Gives LMMS' own and hosted plugin dialogs the same LMMS-drawn title bar as
//! the main window, instead of the window manager's decoration.
class WindowChrome : public QObject
{
	Q_OBJECT
public:
	//! Installs one application-wide filter; safe to call more than once.
	static void install();

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	explicit WindowChrome(QObject* parent = nullptr);

	void attach(QWidget* window);
	bool shouldFrame(QWidget* window) const;
	void layoutWindow(QWidget* window);
	void applyCorners(QWidget* window);
	void applyLayoutMargin(QWidget* window);

	QHash<QWidget*, QWidget*> m_bars;
	QHash<QWidget*, QList<QWidget*>> m_handles;
	QHash<QWidget*, QMargins> m_baseMargins;
};

} // namespace lmms::gui

#endif // LMMS_GUI_WINDOW_CHROME_H
