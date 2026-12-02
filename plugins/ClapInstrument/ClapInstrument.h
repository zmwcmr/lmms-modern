/*
 * ClapInstrument.h - CLAP instrument host
 *
 * Copyright (c) 2026 LMMS contributors
 *
 * This file is part of LMMS - https://lmms.io
 */

#ifndef LMMS_CLAP_INSTRUMENT_H
#define LMMS_CLAP_INSTRUMENT_H

#include "HostedInstrument.h"

class QTimer;

namespace lmms
{

class ClapInstrument : public HostedInstrument
{
	Q_OBJECT
public:
	ClapInstrument(InstrumentTrack* instrumentTrack,
		const Plugin::Descriptor::SubPluginFeatures::Key* key);
	~ClapInstrument() override;

	void saveSettings(QDomDocument& doc, QDomElement& parent) override;
	void loadSettings(const QDomElement& parent) override;
	QString nodeName() const override;

	gui::PluginView* instantiateView(QWidget* parent) override;

private:
	bool openPlugin();
	void connectHostFeedback();
	void pumpHost();

	QString m_path;
	QString m_classId;
	QTimer* m_feedbackTimer = nullptr;
};

} // namespace lmms

#endif
