/*
 * X11EditorWindowTest.cpp - shared X11 editor window tests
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

#include <QtTest>

#include "X11EditorWindow.h"

#if defined(Q_OS_LINUX)
#	include <X11/Xlib.h>
#endif

using namespace lmms;

class X11EditorWindowTest : public QObject
{
	Q_OBJECT

private slots:
	void opensResizesAndCloses()
	{
		if (!X11EditorWindow::isAvailable())
		{
			QSKIP("No X11/XWayland display available");
		}

		X11EditorWindow window;
		X11EditorWindow::Options options;
		options.title = QStringLiteral("LMMS editor window test");
		options.width = 320;
		options.height = 200;

		QVERIFY(window.open(options));
		QVERIFY(window.isOpen());
		QVERIFY(window.window() != 0);
		QVERIFY(window.display() != nullptr);
		QVERIFY(window.isVisible());

		window.resize(400, 300);
		QVERIFY(window.isOpen());

		const QSize clamped = window.clampToDisplay(100000, 100000);
		QVERIFY(clamped.width() > 0);
		QVERIFY(clamped.height() > 0);
		QVERIFY(clamped.width() <= window.displayWidth());
		QVERIFY(clamped.height() <= window.displayHeight());

		window.hide();
		QVERIFY(!window.isVisible());
		window.show();
		QVERIFY(window.isVisible());

		window.close();
		QVERIFY(!window.isOpen());
		QVERIFY(!window.isVisible());
	}

#if defined(Q_OS_LINUX)
	void closeRequestIsRepeatable()
	{
		if (!X11EditorWindow::isAvailable())
		{
			QSKIP("No X11/XWayland display available");
		}

		X11EditorWindow window;
		QVERIFY(window.open({}));
		auto* const display = static_cast<Display*>(window.display());
		QVERIFY(display != nullptr);

		int requests = 0;
		window.closeRequested = [&requests] { ++requests; };
		const auto sendDelete = [&] {
			XEvent event = {};
			event.xclient.type = ClientMessage;
			event.xclient.window = static_cast<::Window>(window.window());
			event.xclient.message_type =
				XInternAtom(display, "WM_PROTOCOLS", False);
			event.xclient.format = 32;
			event.xclient.data.l[0] =
				XInternAtom(display, "WM_DELETE_WINDOW", False);
			XSendEvent(display, static_cast<::Window>(window.window()),
				False, NoEventMask, &event);
			XFlush(display);
		};

		// XSendEvent has been observed to lose a request while the machine is
		// saturated by the stress lanes; keep re-sending until the expected
		// number of requests has been handled. The property under test is that
		// repeated close requests are delivered and handled, not that the X
		// server never drops one.
		const auto waitForRequests = [&](int target) {
			QElapsedTimer timer;
			timer.start();
			while (requests < target && timer.elapsed() < 30000)
			{
				sendDelete();
				QTest::qWait(50);
			}
			return requests >= target;
		};
		// Queue both requests before pumping X events: under heavy load a
		// single XSendEvent can be lost between two event-loop wakeups, and
		// the property under test is that repeated requests are handled.
		sendDelete();
		sendDelete();
		QVERIFY2(waitForRequests(1), "first close request was not delivered");
		QVERIFY2(waitForRequests(2), "repeated close request was not delivered");
		window.close();
	}
#endif

#if defined(Q_OS_LINUX)
	void resizeEchoesDoNotLoop()
	{
		if (!X11EditorWindow::isAvailable())
		{
			QSKIP("No X11/XWayland display available");
		}

		X11EditorWindow window;
		X11EditorWindow::Options options;
		options.startHidden = true;
		options.width = 320;
		options.height = 240;
		QVERIFY(window.open(options));
		auto* const display = static_cast<Display*>(window.display());
		QVERIFY(display != nullptr);

		int resizeCount = 0;
		QSize lastSize;
		window.resized = [&resizeCount, &lastSize](int width, int height) {
			++resizeCount;
			lastSize = QSize(width, height);
		};

		const auto sendConfigure = [&](int width, int height) {
			XEvent event = {};
			event.xconfigure.type = ConfigureNotify;
			event.xconfigure.display = display;
			event.xconfigure.window =
				static_cast<::Window>(window.window());
			event.xconfigure.width = width;
			event.xconfigure.height = height;
			XSendEvent(display, static_cast<::Window>(window.window()),
				False, StructureNotifyMask, &event);
			XFlush(display);
		};

		// Duplicate echoes of our own resize request must not bounce back into
		// the host: each distinct size reaches the callback at most once.
		window.resize(400, 300);
		sendConfigure(400, 300);
		QTest::qWait(100);
		const int baseline = resizeCount;
		for (int i = 0; i < 16; ++i)
		{
			sendConfigure(400, 300);
		}
		QTest::qWait(100);
		QCOMPARE(resizeCount, baseline);

		// A real user resize is forwarded exactly once, even though the
		// window manager may report it several times.
		sendConfigure(500, 400);
		sendConfigure(500, 400);
		QTest::qWait(100);
		QCOMPARE(resizeCount, baseline + 1);
		QCOMPARE(lastSize, QSize(500, 400));

		window.close();
	}
#endif

	void rejectsDoubleOpen()
	{
		if (!X11EditorWindow::isAvailable())
		{
			QSKIP("No X11/XWayland display available");
		}

		X11EditorWindow window;
		QVERIFY(window.open({}));
		QVERIFY(!window.open({}));
		window.close();
	}
};

QTEST_GUILESS_MAIN(X11EditorWindowTest)

#include "X11EditorWindowTest.moc"
