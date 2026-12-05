/*
 * ClapX11Editor.cpp - CLAP editor in the shared X11 window
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapX11Editor.h"

#include <QMetaObject>
#include <QTimer>

#include "ClapPluginHost.h"
#include "FontHelper.h"
#include "X11EditorWindow.h"

namespace lmms
{

ClapX11Editor::ClapX11Editor(ClapPluginHost* host, const QString& title,
	std::function<void()> closed, QObject* parent) :
	QObject(parent),
	m_host(host),
	m_window(std::make_unique<X11EditorWindow>(this)),
	m_closed(std::move(closed))
{
	if (m_host == nullptr) { return; }
	if (m_host->editorUsesFloatingWindow())
	{
		if (!m_host->openEditor(0)) { return; }
		m_host->setEditorClosedCallback([this](bool) {
			QMetaObject::invokeMethod(this, [this] {
				close();
				if (m_closed) { m_closed(); }
			}, Qt::QueuedConnection);
		});
		m_open = true;
		startPump();
		return;
	}
	if (!m_window->open({title, 80, 80, 800, 600, 0, false, true}))
	{
		return;
	}
	m_window->closeRequested = [this] {
		// This runs from inside the X11 event pump; deleting the editor here
		// would destroy the window while its own event loop is on the stack.
		QMetaObject::invokeMethod(this, [this] {
			close();
			if (m_closed) { m_closed(); }
		}, Qt::QueuedConnection);
	};
	m_window->resized = [this](int width, int height) {
		if (m_host != nullptr && m_host->canResizeEditor())
		{
			m_host->resizeEditor(width, height);
		}
	};
	// The plugin reports its size after create() and before show(); adopt it
	// first so the first frame is not painted into the placeholder window.
	m_host->setEditorPrepareCallback([this](int width, int height) {
		if (m_window == nullptr) { return; }
		m_window->resize(width, height);
		if (m_host != nullptr && !m_host->canResizeEditor())
		{
			m_window->setFixedSize(width, height);
		}
	});
	m_host->setEditorResizeCallback([this](int width, int height) {
		QMetaObject::invokeMethod(this, [this, width, height] {
			if (m_window) { m_window->resize(width, height); }
		}, Qt::QueuedConnection);
		return true;
	});
	m_host->setEditorShowCallback([this] {
		QMetaObject::invokeMethod(this, [this] {
			if (m_window) { m_window->show(); m_open = true; }
		}, Qt::QueuedConnection);
		return true;
	});
	m_host->setEditorHideCallback([this] {
		QMetaObject::invokeMethod(this, [this] {
			if (m_window) { m_window->hide(); m_open = false; }
		}, Qt::QueuedConnection);
		return true;
	});
	m_host->setEditorClosedCallback([this](bool) {
		QMetaObject::invokeMethod(this, [this] {
			close();
			if (m_closed) { m_closed(); }
		}, Qt::QueuedConnection);
	});
	// The plugin paints into this X11 window, so the interface scale has to be
	// passed through the host API; Qt cannot scale it for us here.
	m_host->setEditorScale(gui::pluginUiScale());
	if (!m_host->openEditor(m_window->window()))
	{
		m_window->close();
		return;
	}
	m_window->show();
	m_open = true;

	startPump();
}




void ClapX11Editor::startPump()
{
	// CLAP GUI toolkits (notably JUCE) pump their toolkit messages from a
	// host timer. The Qt event loop has to drive those callbacks, or the
	// editor window stays black.
	m_pump = new QTimer(this);
	m_pump->setInterval(16);
	connect(m_pump, &QTimer::timeout, this, [this] {
		if (m_host != nullptr) { m_host->onMainThread(); }
	});
	m_pump->start();
}

ClapX11Editor::~ClapX11Editor()
{
	close();
}

bool ClapX11Editor::isAvailable()
{
	return X11EditorWindow::isAvailable();
}

void ClapX11Editor::raise()
{
	if (m_window) { m_window->raise(); }
}

void ClapX11Editor::activate()
{
	if (m_window) { m_window->activate(); }
}

void ClapX11Editor::close()
{
	if (m_pump != nullptr)
	{
		m_pump->stop();
		m_pump->deleteLater();
		m_pump = nullptr;
	}
	if (m_host != nullptr) { m_host->closeEditor(); }
	if (m_window) { m_window->close(); }
	m_open = false;
}

} // namespace lmms
