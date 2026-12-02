/*
 * ClapX11Editor.h - CLAP editor in the shared X11 window
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_CLAP_X11_EDITOR_H
#define LMMS_CLAP_X11_EDITOR_H

#include <functional>
#include <memory>

#include <QObject>
#include <QString>

class QTimer;

namespace lmms
{

class ClapPluginHost;
class X11EditorWindow;

class ClapX11Editor : public QObject
{
public:
	ClapX11Editor(ClapPluginHost* host, const QString& title,
		std::function<void()> closed, QObject* parent = nullptr);
	~ClapX11Editor() override;

	static bool isAvailable();

	bool isOpen() const { return m_open; }
	void raise();
	void activate();
	void close();

private:
	void startPump();

	ClapPluginHost* m_host = nullptr;
	std::unique_ptr<X11EditorWindow> m_window;
	QTimer* m_pump = nullptr;
	std::function<void()> m_closed;
	bool m_open = false;
};

} // namespace lmms

#endif
