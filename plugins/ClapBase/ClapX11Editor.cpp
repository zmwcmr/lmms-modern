/*
 * ClapX11Editor.cpp - CLAP editor in the shared X11 window
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include "ClapX11Editor.h"

#include "ClapPluginHost.h"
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
	if (m_host == nullptr || !m_window->open({title, 80, 80, 800, 600})) { return; }
	m_window->closeRequested = [this] {
		close();
		if (m_closed) { m_closed(); }
	};
	if (!m_host->openEditor(m_window->window()))
	{
		m_window->close();
		return;
	}
	m_window->show();
	m_open = true;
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
	if (m_host != nullptr) { m_host->closeEditor(); }
	if (m_window) { m_window->close(); }
	m_open = false;
}

} // namespace lmms
