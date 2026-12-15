/*
 * ClapEffectControlDialog.h - control dialog for the CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
#define LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H

#include "EffectControlDialog.h"

namespace lmms
{

class ClapEffect;
class ClapX11Editor;

namespace gui
{

class HostedPluginPanel;

class ClapEffectControlDialog : public EffectControlDialog
{
	Q_OBJECT
public:
	explicit ClapEffectControlDialog(ClapEffect* effect);
	~ClapEffectControlDialog() override;

private:
	void openPresetFile(QWidget* parent);
	void savePresetFile(QWidget* parent);

	ClapEffect* m_effect = nullptr;
	ClapX11Editor* m_editor = nullptr;
	HostedPluginPanel* m_panel = nullptr;
};

} // namespace gui

} // namespace lmms

#endif // LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
