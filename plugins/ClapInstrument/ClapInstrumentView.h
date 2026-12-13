/*
 * ClapInstrumentView.h - view for the CLAP instrument host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_CLAP_INSTRUMENT_VIEW_H
#define LMMS_CLAP_INSTRUMENT_VIEW_H

#include "InstrumentView.h"

namespace lmms
{

class ClapInstrument;
class ClapX11Editor;

namespace gui
{

class HostedPluginPanel;

class ClapInstrumentView : public InstrumentView
{
	Q_OBJECT
public:
	ClapInstrumentView(Instrument* instrument, QWidget* parent);
	~ClapInstrumentView() override;

	QSize sizeHint() const override { return QSize(380, 360); }
	QSize minimumSizeHint() const override { return QSize(320, 240); }

private:
	void modelChanged() override;
	bool isResizable() const override { return true; }
	void openPresetFile(QWidget* parent);
	void savePresetFile(QWidget* parent);

	ClapInstrument* m_instrument = nullptr;
	HostedPluginPanel* m_panel = nullptr;
	ClapX11Editor* m_editor = nullptr;
};

} // namespace gui

} // namespace lmms

#endif
