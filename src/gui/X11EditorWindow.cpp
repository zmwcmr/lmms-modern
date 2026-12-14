/*
 * X11EditorWindow.cpp - shared floating X11 editor window
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 */

#include "X11EditorWindow.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include <QDebug>
#include <QMetaObject>
#include <QSocketNotifier>
#include <QTimer>

#if defined(Q_OS_LINUX)
#	include <X11/Xlib.h>
#	include <X11/Xutil.h>
#endif

namespace lmms
{

#if defined(Q_OS_LINUX)

X11EditorWindow::X11EditorWindow(QObject* parent) :
	QObject(parent)
{
}




X11EditorWindow::~X11EditorWindow()
{
	close();
}




bool X11EditorWindow::isAvailable()
{
	// DISPLAY being set is not enough: a stale XAUTHORITY makes
	// XOpenDisplay() fail with "Authorization required", and callers use this
	// probe to decide whether to skip X11-only work.
	if (qEnvironmentVariableIsEmpty("DISPLAY"))
	{
		return false;
	}
	Display* display = XOpenDisplay(nullptr);
	if (display == nullptr)
	{
		return false;
	}
	XCloseDisplay(display);
	return true;
}




bool X11EditorWindow::open(const Options& options)
{
	if (isOpen())
	{
		return false;
	}

	auto* const display = XOpenDisplay(nullptr);
	if (display == nullptr)
	{
		return false;
	}

	const int screen = DefaultScreen(display);
	const Window root = RootWindow(display, screen);
	const unsigned long border = options.screenBorderColors
		? BlackPixel(display, screen) : 0;
	const unsigned long background = options.screenBorderColors
		? WhitePixel(display, screen) : 0;
	const Window window = XCreateSimpleWindow(display, root,
		options.x, options.y,
		static_cast<unsigned int>(std::max(options.width, 1)),
		static_cast<unsigned int>(std::max(options.height, 1)),
		static_cast<unsigned int>(std::max(options.borderWidth, 0)),
		border, background);
	if (window == 0)
	{
		XCloseDisplay(display);
		return false;
	}

	m_display = display;
	m_window = window;
	m_currentWidth = std::max(options.width, 1);
	m_currentHeight = std::max(options.height, 1);
	m_forwardedWidth = -1;
	m_forwardedHeight = -1;

	if (!options.title.isEmpty())
	{
		setTitle(options.title);
	}
	XSelectInput(display, window,
		StructureNotifyMask | ExposureMask | FocusChangeMask);
	m_wmDelete = XInternAtom(display, "WM_DELETE_WINDOW", False);
	XSetWMProtocols(display, window, &m_wmDelete, 1);

	if (!options.startHidden)
	{
		XMapWindow(display, window);
		m_visible = true;
	}
	// Flush before another process attaches to the window: an out-of-process
	// editor connects to the same X server and must find the parent window,
	// and the WM must see the map request.
	XSync(display, False);

	m_notifier = new QSocketNotifier(ConnectionNumber(display),
		QSocketNotifier::Read, this);
	connect(m_notifier, &QSocketNotifier::activated, this, [this] {
		processEvents();
	});

	if (m_resizeTimer == nullptr)
	{
		m_resizeTimer = new QTimer(this);
		m_resizeTimer->setSingleShot(true);
		// Cap how often an interactive drag reaches the plugin. Each resize
		// makes the editor relayout and repaint, which is expensive for large
		// plugin UIs.
		m_resizeTimer->setInterval(16);
		connect(m_resizeTimer, &QTimer::timeout, this,
			[this] { dispatchResize(); });
	}
	return true;
}




void X11EditorWindow::close()
{
	if (m_notifier != nullptr)
	{
		m_notifier->setEnabled(false);
		m_notifier->deleteLater();
		m_notifier = nullptr;
	}
	if (m_resizeTimer != nullptr) { m_resizeTimer->stop(); }
	m_pendingResize = false;

	destroyWindow();
	m_visible = false;
	m_hasFixedSize = false;
	m_expectResize = false;
	m_currentWidth = 0;
	m_currentHeight = 0;
	m_forwardedWidth = -1;
	m_forwardedHeight = -1;
	clearCallbacks();
}




void X11EditorWindow::destroyWindow()
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr)
	{
		m_window = 0;
		return;
	}
	if (m_window != 0)
	{
		XDestroyWindow(display, static_cast<::Window>(m_window));
		m_window = 0;
	}
	XCloseDisplay(display);
	m_display = nullptr;
}




void X11EditorWindow::clearCallbacks()
{
	resized = {};
	closeRequested = {};
	destroyed = {};
}




void X11EditorWindow::show()
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0)
	{
		return;
	}
	XMapWindow(display, static_cast<::Window>(m_window));
	XRaiseWindow(display, static_cast<::Window>(m_window));
	m_visible = true;
	XFlush(display);
}




void X11EditorWindow::hide()
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0)
	{
		return;
	}
	XUnmapWindow(display, static_cast<::Window>(m_window));
	m_visible = false;
	XFlush(display);
}




void X11EditorWindow::raise()
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0)
	{
		return;
	}
	XRaiseWindow(display, static_cast<::Window>(m_window));
	XFlush(display);
}




void X11EditorWindow::activate()
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0)
	{
		return;
	}
	XSetInputFocus(display, static_cast<::Window>(m_window),
		RevertToParent, CurrentTime);
	XFlush(display);
}




void X11EditorWindow::setTitle(const QString& title)
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0)
	{
		return;
	}
	const QByteArray utf8 = title.toUtf8();
	XStoreName(display, static_cast<::Window>(m_window), utf8.constData());
	XFlush(display);
}




void X11EditorWindow::resize(int width, int height)
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0 || width <= 0 || height <= 0)
	{
		return;
	}
	// Echoes of a size we already requested (or the size the window already
	// has) must not generate another XResizeWindow: plugins that report their
	// size from inside onSize() would otherwise ping-pong with the window
	// manager and repaint the editor continuously.
	if (m_expectResize
		&& width == m_expectedWidth && height == m_expectedHeight)
	{
		return;
	}
	if (!m_expectResize
		&& width == m_currentWidth && height == m_currentHeight)
	{
		return;
	}
	// Some plugins report a size that differs from the size they were given
	// by the window manager's border/rounding (typically one pixel). Treat
	// that as the same size instead of starting an endless resize ping-pong.
	if (!m_expectResize
		&& std::abs(width - m_currentWidth) <= 2
		&& std::abs(height - m_currentHeight) <= 2)
	{
		return;
	}
	m_expectResize = true;
	m_expectedWidth = width;
	m_expectedHeight = height;
	XResizeWindow(display, static_cast<::Window>(m_window),
		static_cast<unsigned int>(width),
		static_cast<unsigned int>(height));
	XFlush(display);
}




QSize X11EditorWindow::resizeClamped(int width, int height, int marginX,
	int marginY)
{
	const QSize clamped = clampToDisplay(width, height, marginX, marginY);
	resize(clamped.width(), clamped.height());
	return clamped;
}




QSize X11EditorWindow::clampToDisplay(int width, int height, int marginX,
	int marginY) const
{
	const int maxWidth = std::max(displayWidth() - marginX, 320);
	const int maxHeight = std::max(displayHeight() - marginY, 240);
	return QSize(std::clamp(width, 1, maxWidth),
		std::clamp(height, 1, maxHeight));
}




void X11EditorWindow::setFixedSize(int width, int height)
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0 || width <= 0 || height <= 0)
	{
		return;
	}
	XSizeHints hints{};
	hints.flags = PMinSize | PMaxSize;
	hints.min_width = hints.max_width = width;
	hints.min_height = hints.max_height = height;
	XSetNormalHints(display, static_cast<::Window>(m_window), &hints);
	m_hasFixedSize = true;
	XFlush(display);
}




void X11EditorWindow::clearFixedSize()
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr || m_window == 0 || !m_hasFixedSize)
	{
		return;
	}
	XSizeHints hints{};
	hints.flags = 0;
	XSetNormalHints(display, static_cast<::Window>(m_window), &hints);
	m_hasFixedSize = false;
	XFlush(display);
}




int X11EditorWindow::displayWidth() const
{
	auto* const display = static_cast<Display*>(m_display);
	return display != nullptr
		? DisplayWidth(display, DefaultScreen(display)) : 0;
}




int X11EditorWindow::displayHeight() const
{
	auto* const display = static_cast<Display*>(m_display);
	return display != nullptr
		? DisplayHeight(display, DefaultScreen(display)) : 0;
}




void X11EditorWindow::processEvents()
{
	auto* const display = static_cast<Display*>(m_display);
	if (display == nullptr)
	{
		return;
	}

	while (m_display != nullptr && m_window != 0 && XPending(display) > 0)
	{
		XEvent event = {};
		XNextEvent(display, &event);

		if (event.type == ClientMessage
			&& m_wmDelete != 0
			&& static_cast<unsigned long>(event.xclient.data.l[0])
				== m_wmDelete)
		{
			// Invoke a copy: a callback may clear or replace the original.
			auto callback = closeRequested;
			if (callback) { callback(); }
			// The callback may have closed the window.
			if (m_display == nullptr) { return; }
			continue;
		}

		if (event.type == ConfigureNotify
			&& static_cast<unsigned long>(event.xconfigure.window) == m_window)
		{
			const int width = event.xconfigure.width;
			const int height = event.xconfigure.height;
			m_currentWidth = width;
			m_currentHeight = height;
			if (m_expectResize
				&& width == m_expectedWidth && height == m_expectedHeight)
			{
				// Echo of our own resize() call. Stay in "expecting" mode so
				// duplicate ConfigureNotify events cannot bounce back into
				// resizeEditor() and repaint the editor forever.
				continue;
			}
			m_expectResize = false;
			if (width == m_forwardedWidth && height == m_forwardedHeight)
			{
				continue;
			}
			// Throttle interactive resizes: the plugin is only asked to
			// relayout at the timer interval, with the latest size.
			m_pendingResize = true;
			m_pendingWidth = width;
			m_pendingHeight = height;
			scheduleResizeDispatch();
			continue;
		}

		if (event.type == DestroyNotify
			&& static_cast<unsigned long>(event.xdestroywindow.window) == m_window)
		{
			if (m_resizeTimer != nullptr) { m_resizeTimer->stop(); }
			m_pendingResize = false;
			m_window = 0;
			m_visible = false;
			m_expectResize = false;
			auto callback = destroyed;
			if (callback) { callback(); }
			return;
		}
	}
}




void X11EditorWindow::scheduleResizeDispatch()
{
	if (!m_pendingResize || m_display == nullptr || m_window == 0)
	{
		return;
	}
	if (m_pendingWidth == m_forwardedWidth
		&& m_pendingHeight == m_forwardedHeight)
	{
		m_pendingResize = false;
		return;
	}
	if (m_resizeTimer == nullptr)
	{
		dispatchResize();
		return;
	}
	if (!m_resizeTimer->isActive()) { m_resizeTimer->start(); }
}




void X11EditorWindow::dispatchResize()
{
	if (!m_pendingResize || m_display == nullptr || m_window == 0)
	{
		return;
	}
	m_pendingResize = false;
	const int width = m_pendingWidth;
	const int height = m_pendingHeight;
	if (width == m_forwardedWidth && height == m_forwardedHeight)
	{
		return;
	}
	m_forwardedWidth = width;
	m_forwardedHeight = height;
	auto callback = resized;
	if (callback) { callback(width, height); }
}

#else // Q_OS_LINUX

X11EditorWindow::X11EditorWindow(QObject* parent) :
	QObject(parent)
{
}

X11EditorWindow::~X11EditorWindow() = default;
bool X11EditorWindow::isAvailable() { return false; }
bool X11EditorWindow::open(const Options&) { return false; }
void X11EditorWindow::close() {}
void X11EditorWindow::destroyWindow() {}
void X11EditorWindow::clearCallbacks() {}
void X11EditorWindow::show() {}
void X11EditorWindow::hide() {}
void X11EditorWindow::raise() {}
void X11EditorWindow::activate() {}
void X11EditorWindow::setTitle(const QString&) {}
void X11EditorWindow::resize(int, int) {}
QSize X11EditorWindow::resizeClamped(int, int, int, int) { return {}; }
QSize X11EditorWindow::clampToDisplay(int, int, int, int) const { return {}; }
void X11EditorWindow::setFixedSize(int, int) {}
void X11EditorWindow::clearFixedSize() {}
int X11EditorWindow::displayWidth() const { return 0; }
int X11EditorWindow::displayHeight() const { return 0; }
void X11EditorWindow::processEvents() {}

#endif // Q_OS_LINUX

} // namespace lmms
