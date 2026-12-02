/*
 * ClapEffectControlDialog.h - control dialog for the CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
#define LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H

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
	ClapEffect* m_effect = nullptr;
	ClapX11Editor* m_editor = nullptr;
	QPushButton* m_guiButton = nullptr;
};

} // namespace gui

} // namespace lmms

#endif // LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
