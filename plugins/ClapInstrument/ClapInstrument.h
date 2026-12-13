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
	const QString& filePath() const { return m_path; }

	//! `.clapstate` preset files wrap the plugin's state extension
	bool canUsePresetFiles() const;
	bool loadPresetFile(const QString& path, QString* error = nullptr);
	bool savePresetFile(const QString& path, QString* error = nullptr);

	//! Unload and reload the bundle, then rebuild the parameter models.
	bool reloadPlugin();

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
