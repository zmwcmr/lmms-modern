/*
 * SfizzView.h - view of the SFZ Player plugin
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

#ifndef LMMS_SFIZZ_VIEW_H
#define LMMS_SFIZZ_VIEW_H

#include <QStringList>

#include "InstrumentView.h"

class QComboBox;
class QDialog;
class QLabel;
class QPushButton;
class QTimer;

namespace lmms
{

class SfizzInstrument;

namespace gui
{

class Knob;
class SfzUiView;

/**
 * Shows the ARIA/Sforzando view of the loaded SFZ file when it has one and
 * falls back to a small generic panel (file, gain, polyphony) otherwise.
 */
class SfizzView : public InstrumentView
{
	Q_OBJECT
public:
	SfizzView( Instrument * _instrument, QWidget * _parent );
	~SfizzView() override = default;


private slots:
	void openSfzFile();
	void locateSamples();
	void updateFileLabel();
	void updateStatusLabel();
	QString missingNotice() const;
	void fileChanged();

private:
	void modelChanged() override;
	void contextMenuEvent( QContextMenuEvent * event ) override;

	void rebuild();
	void clearPanel();
	void openPerformanceDialog();
	void rememberRecentFile();
	void buildFallbackPanel();
	bool buildInstrumentUi();
	//! Opens the automatable knobs for the labelled CCs
	void openParametersDialog();
	void adaptWindowSize();

	SfizzInstrument * m_sfizz = nullptr;

	QTimer * m_reloadTimer = nullptr;
	QPointer<QDialog> m_parametersDialog;
	QLabel * m_fileLabel = nullptr;
	QLabel * m_statusLabel = nullptr;
	QLabel * m_bendLabel = nullptr;
	QPushButton * m_openButton = nullptr;
	Knob * m_gainKnob = nullptr;
	Knob * m_voicesKnob = nullptr;
	SfzUiView * m_uiView = nullptr;
	QComboBox * m_programCombo = nullptr;
	//! Missing file notice already announced in the ARIA panel overlay
	QString m_missingNotified;
};

} // namespace gui

} // namespace lmms

#endif // LMMS_SFIZZ_VIEW_H
