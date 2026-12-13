/*
 * ClapEffect.h - CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_CLAP_EFFECT_H
#define LMMS_CLAP_EFFECT_H

#include "HostedEffect.h"

class QTimer;

namespace lmms
{

class ClapEffect : public HostedEffect
{
	Q_OBJECT
public:
	ClapEffect(Model* parent,
		const Descriptor::SubPluginFeatures::Key* key);
	~ClapEffect() override = default;

	void saveSettings(QDomDocument& doc, QDomElement& parent) override;
	void loadSettings(const QDomElement& parent) override;

	const QString& filePath() const { return m_path; }

	//! `.clapstate` preset files wrap the plugin's state extension
	bool canUsePresetFiles() const;
	bool loadPresetFile(const QString& path, QString* error = nullptr);
	bool savePresetFile(const QString& path, QString* error = nullptr);

	//! Recreate a dead DSP host, restoring its last known state when possible.
	bool reloadPlugin();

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
