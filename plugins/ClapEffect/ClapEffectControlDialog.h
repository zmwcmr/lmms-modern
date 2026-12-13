/*
 * ClapEffectControlDialog.h - control dialog for the CLAP effect host
 *
 * Copyright (c) 2026 LMMS contributors
 */

#ifndef LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
#define LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H

#include <QByteArray>

#include "EffectControlDialog.h"

class QGridLayout;
class QLabel;
class QPushButton;
class QTimer;
class QWidget;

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
	~ClapEffectControlDialog() override;

private:
	void storeSnapshot(int slot);
	void recallSnapshot(int slot);
	QString formatValue(uint32_t id, double value);
	void clearParameterWidgets();
	void rebuildParameters();
	void openPresetFile();
	void savePresetFile();
	void browsePresets();
	void updateCrashStatus();

	ClapEffect* m_effect = nullptr;
	ClapX11Editor* m_editor = nullptr;
	QPushButton* m_guiButton = nullptr;
	QLabel* m_crashLabel = nullptr;
	QPushButton* m_crashReloadButton = nullptr;
	QPushButton* m_crashDetailsButton = nullptr;
	QTimer* m_statusTimer = nullptr;
	QByteArray m_snapshotPrimary[2];
	QByteArray m_snapshotSecondary[2];
	bool m_hasSnapshot[2] = {};
	QWidget* m_parameterWidget = nullptr;
	QGridLayout* m_parameterGrid = nullptr;
	QLabel* m_parameterCount = nullptr;
};

} // namespace gui

} // namespace lmms

#endif // LMMS_GUI_CLAP_EFFECT_CONTROL_DIALOG_H
