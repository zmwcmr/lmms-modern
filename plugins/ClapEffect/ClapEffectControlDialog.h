/*
 * ClapEffectControlDialog.h - control dialog for the CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
#define LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H

#include <QByteArray>

#include "EffectControlDialog.h"

class QPushButton;

namespace lmms
{

class ClapEffect;
class ClapX11Editor;

namespace gui
{

class ClapEffectControlDialog : public EffectControlDialog
{
	Q_OBJECT
public:
	explicit ClapEffectControlDialog(ClapEffect* effect);
	~ClapEffectControlDialog() override = default;

private:
	void storeSnapshot(int slot);
	void recallSnapshot(int slot);
	QString formatValue(uint32_t id, double value);

	ClapEffect* m_effect = nullptr;
	ClapX11Editor* m_editor = nullptr;
	QPushButton* m_guiButton = nullptr;
	QByteArray m_snapshotPrimary[2];
	QByteArray m_snapshotSecondary[2];
	bool m_hasSnapshot[2] = {};
};

} // namespace gui

} // namespace lmms

#endif // LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
