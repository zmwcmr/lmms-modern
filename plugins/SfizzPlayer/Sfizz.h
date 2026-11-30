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
#include <QStringList>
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
	bool handleMidiEvent(const MidiEvent& event,
			const TimePos& time = TimePos(), f_cnt_t offset = 0) override;

	QString nodeName() const override;

	QHash<int, QString> keyLabels() const override { return m_keyLabels; }

	gui::PluginView* instantiateView(QWidget* parent) override;

	FloatModel& gainModel() { return m_gainModel; }
	FloatModel& voicesModel() { return m_voicesModel; }

	//! Path of the currently loaded (or last attempted) SFZ file
	const QString& sfzFile() const { return m_sfzFile; }
	//! Re-reads the loaded file (after fixing files on disk)
	void reloadFile();
	//! True when the SFZ file or one of its includes changed on disk
	bool needsReload() const;
	//! Folder searched for samples which the SFZ cannot find; empty disables
	//! the search. Changing it reloads the file.
	void setSampleRoot(const QString& dir);
	const QString& sampleRoot() const { return m_sampleRoot; }
	//! Samples which were found in the sample folder instead of their path
	int locatedSampleCount() const { return m_locatedSamples; }
	//! Human readable load state, shown by the view
	const QString& statusText() const { return m_status; }
	//! Whether statusText() describes a loading failure
	bool statusIsError() const { return m_statusError; }

	//! Queues a MIDI CC change coming from the instrument view. The value is
	//! handed to the engine from the audio thread before the next render.
	void setControlValue( int cc, int value );
	//! Automatable model of a MIDI CC (0-127), used by the parameter knobs
	FloatModel* controlModel( int cc );
	//! `label_ccNN` texts of the loaded SFZ file, used for tooltips
	QHash<int, QString> controlLabels() const { return m_ccLabels; }
	//! Pitch bend range declared by the loaded file, in cents
	int bendUpCents() const
	{
		return m_bendUpCents.load( std::memory_order_relaxed );
	}
	int bendDownCents() const
	{
		return m_bendDownCents.load( std::memory_order_relaxed );
	}
	//! Distinct `sample=` references of the loaded file
	int sampleCount() const { return m_sampleCount; }
	//! Samples of the loaded file which are not on disk (absolute paths)
	const QStringList& missingSampleFiles() const { return m_missingSamples; }
	//! `#include` files which do not exist (absolute paths)
	const QStringList& missingIncludeFiles() const { return m_missingIncludes; }
	//! Keyswitch key -> articulation name of the loaded file
	const QHash<int, QString>& keyswitchLabels() const { return m_keyswitchLabels; }
	//! Selected keyswitch key, or -1 to follow the file's `sw_default`
	int articulation() const { return m_articulation; }
	//! Selects an articulation; -1 restores the file default
	void setArticulation(int key);
	//! CC values changed from the SFZ defaults, for saving and the panel
	QHash<int, int> controlValues() const;
	//! Multi-line engine diagnostics (regions, memory, unknown opcodes)
	QString engineInfo() const;

	//! Engine tuning shown in the performance dialog
	int preloadKb() const { return m_preloadKb; }
	int sampleQuality() const
	{
		return m_sampleQuality.load( std::memory_order_relaxed );
	}
	int oscillatorQuality() const
	{
		return m_oscQuality.load( std::memory_order_relaxed );
	}
	//! Applies new engine tuning; a preload change reloads the file
	void setPerformanceSettings( int preloadKb, int sampleQuality,
			int oscQuality );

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
	void pushControlModel(int cc);
	void applyPitchBend();
	void applyArticulation();
	void syncTransport();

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
	//! True while the synth is in sfizz' offline rendering mode
	bool m_freewheeling = false;

	//! Engine tuning; quality is latched for the audio thread
	int m_preloadKb;
	std::atomic<int> m_sampleQuality;
	std::atomic<int> m_oscQuality;
	std::atomic<bool> m_qualityDirty;
	//! Opcodes sfizz did not understand, shown in the engine info dialog
	QString m_unknownOpcodes;
	//! `key_label` names of the loaded file
	QHash<int, QString> m_keyLabels;
	//! `sample=` references of the loaded file and the missing ones
	int m_sampleCount = 0;
	QStringList m_missingSamples;
	//! `#include` statements of the file and the missing ones
	int m_includeCount = 0;
	QStringList m_missingIncludes;
	//! Keyswitches of the loaded file, the selected one and the file default
	QHash<int, QString> m_keyswitchLabels;
	int m_articulation = -1;
	int m_defaultKeyswitch = -1;
	//! Set when the articulation has to be sent to a fresh synth
	std::atomic<bool> m_articulationDirty { true };
	//! Folder which is searched for missing samples, and how many were found
	QString m_sampleRoot;
	int m_locatedSamples = 0;
	//! True while a background parse is in flight
	std::atomic<bool> m_loading { false };

	//! Latest MIDI performance state, handed to sfizz from the audio thread
	std::atomic<int> m_channelPressure;
	std::atomic<int> m_program;
	std::atomic<bool> m_channelPressureDirty;
	std::atomic<bool> m_programDirty;
	std::atomic<bool> m_allSoundOff;

	//! Pitch bend range declared by the loaded file, in cents
	std::atomic<int> m_bendUpCents;
	std::atomic<int> m_bendDownCents;
	//! Set when the wheel has to be re-sent (new synth, new bend range)
	std::atomic<bool> m_pitchBendDirty;
	//! Last pitch bend handed to sfizz (audio thread only)
	int m_lastMidiPitch;
	int m_lastPitchRange;

	//! Last transport state sent to sfizz (audio thread only)
	float m_lastBpm;
	int m_lastBeatsPerBar;
	int m_lastBeatUnit;
	int m_lastPlaybackState;

	//! One model per MIDI CC so any of them can be automated
	std::array<std::unique_ptr<FloatModel>, 128> m_ccModels;
	//! CCs whose value came from the project (do not reset to file defaults)
	std::array<bool, 128> m_controlFromProject {};
	//! Latest UI value per MIDI CC plus a dirty mask handed to the audio thread
	std::array<std::atomic<int>, 128> m_controlValues;
	std::atomic<quint64> m_controlDirty[2];
	//! CC numbers which received a value at least once (saved with the project)
	std::atomic<quint64> m_controlTouched[2];
	QHash<int, QString> m_ccLabels;
};

} // namespace lmms

#endif // LMMS_SFIZZ_H
