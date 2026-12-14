/*
 * Vst3EffectControlDialog.h - control dialog for the VST3 effect host
 *
 * Copyright (c) 2026 LMMS developers
 *
 * This file is part of LMMS - https://lmms.io
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public
 * License along with this program (see COPYING); if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA.
 *
 */

#ifndef LMMS_GUI_VST3_EFFECT_CONTROL_DIALOG_H
#define LMMS_GUI_VST3_EFFECT_CONTROL_DIALOG_H

#include <QPointer>

#include "EffectControlDialog.h"

class QComboBox;
class QLabel;
class QPushButton;
class QTimer;

namespace lmms
{

class Vst3EffectControls;
class Vst3EditorWindow;

namespace gui
{

class Vst3EffectControlDialog : public EffectControlDialog
{
	Q_OBJECT
public:
	explicit Vst3EffectControlDialog(Vst3EffectControls* controls);
	~Vst3EffectControlDialog() override = default;

private:
	void openPresetFile();
	void savePresetFile();
	void browsePresets();
	void refreshProgramUnit();
	void updateCrashStatus();

	QPointer<Vst3EditorWindow> m_editorWindow;
	QPushButton* m_guiButton = nullptr;
	QComboBox* m_programBox = nullptr;
	QComboBox* m_unitBox = nullptr;
	QLabel* m_crashLabel = nullptr;
	QPushButton* m_crashReloadButton = nullptr;
	QPushButton* m_crashDetailsButton = nullptr;
	QTimer* m_statusTimer = nullptr;
	Vst3EffectControls* m_controls = nullptr;
};

} // namespace gui

} // namespace lmms

#endif // LMMS_GUI_VST3_EFFECT_CONTROL_DIALOG_H
