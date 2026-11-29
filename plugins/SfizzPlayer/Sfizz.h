/*
 * Sfizz.h - SFZ instrument player powered by the embedded sfizz engine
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

#ifndef LMMS_SFIZZ_H
#define LMMS_SFIZZ_H

#include <QHash>
#include <QMutex>
#include <QString>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "AutomatableModel.h"
#include "Instrument.h"
#include "InstrumentView.h"

struct sfizz_synth_t;

namespace lmms
{

class InstrumentTrack;
class NotePlayHandle;

class SfizzInstrument : public Instrument
{
	Q_OBJECT
public:
	SfizzInstrument(InstrumentTrack* instrumentTrack);
	~SfizzInstrument() override;

	void play(SampleFrame* workingBuffer) override;
	void playNote(NotePlayHandle* note, SampleFrame* workingBuffer) override;
	void deleteNotePluginData(NotePlayHandle* note) override;

	void saveSettings(QDomDocument& doc, QDomElement& elem) override;
	void loadSettings(const QDomElement& elem) override;

	void loadFile(const QString& file) override;

	QString nodeName() const override;

	gui::PluginView* instantiateView(QWidget* parent) override;

	FloatModel& gainModel() { return m_gainModel; }
	FloatModel& voicesModel() { return m_voicesModel; }

	//! Path of the currently loaded (or last attempted) SFZ file
	const QString& sfzFile() const { return m_sfzFile; }
	//! Human readable load state, shown by the view
	const QString& statusText() const { return m_status; }
	//! Whether statusText() describes a loading failure
	bool statusIsError() const { return m_statusError; }

	//! Queues a MIDI CC change coming from the instrument view. The value is
	//! handed to the engine from the audio thread before the next render.
	void setControlValue( int cc, int value );
	//! `label_ccNN` texts of the loaded SFZ file, used for tooltips
	QHash<int, QString> controlLabels() const { return m_ccLabels; }

signals:
	void sfzFileChanged();
	void statusChanged();

private slots:
	//! Applies sample rate / block size changes from the control thread
	void syncEngineParameters();
	void updateVoices();

private:
	//! Result of a background parse, applied on the GUI thread
	struct LoadResult;
	//! Keeps an in-flight parse from posting to a destroyed instrument
	struct LoadGuard;

	void applyLoadResult( const std::shared_ptr<LoadResult>& result );

	void ensureBuffers(f_cnt_t frames);
	void applySampleRateAndBlockSize();
	void applyPendingControls();

	struct NoteData
	{
		int midiNote;
		bool noteOffSent;
	};

	sfizz_synth_t* m_synth;
	mutable QMutex m_synthMutex;

	//! Planar render buffers handed to sfizz_render_block()
	std::vector<float> m_left;
	std::vector<float> m_right;

	int m_synthBlockSize;

	QString m_sfzFile;
	QString m_status;
	bool m_statusError;

	FloatModel m_gainModel;
	FloatModel m_voicesModel;

	//! sfizz' own default global volume in dB, used as the base of the gain knob
	float m_defaultVolumeDb;
	float m_appliedGainDb;
	bool m_sustainPedal;

	std::atomic<bool> m_engineParametersDirty;

	//! Guards posting the result of a background parse to this object
	std::shared_ptr<LoadGuard> m_loadGuard;
	//! Monotonic id so a superseded parse never replaces a newer file
	std::atomic<quint64> m_loadGeneration;

	//! Latest UI value per MIDI CC plus a dirty mask handed to the audio thread
	std::array<std::atomic<int>, 128> m_controlValues;
	std::atomic<quint64> m_controlDirty[2];
	QHash<int, QString> m_ccLabels;
};

} // namespace lmms

#endif // LMMS_SFIZZ_H
