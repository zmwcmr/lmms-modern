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
	QString nodeName() const override { return QStringLiteral("clapeffect"); }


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
