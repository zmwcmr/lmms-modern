/*
 * SfzCcDefaults.h - reads the initial MIDI CC values of an SFZ instrument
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

#ifndef LMMS_SFZ_CC_DEFAULTS_H
#define LMMS_SFZ_CC_DEFAULTS_H

#include <QHash>
#include <QString>

namespace lmms
{

/**
 * Collects the `set_ccNN=value` defaults of an SFZ file.
 *
 * ARIA/Sforzando instrument views position their controls from these values, so
 * the panel has to know them before the user touches anything. sfizz applies
 * the defaults itself but does not expose them through its C API, hence this
 * small reader. It understands the subset of the SFZ preprocessor that is used
 * to build these lines: `#define $NAME value` and `#include "file.sfz"`.
 */
class SfzCcDefaults
{
public:
	//! Pitch bend range declared by an SFZ file, in cents
	struct BendRange
	{
		//! Range of the wheel above the center (sfizz defaults to 200)
		int upCents = 200;
		//! Range of the wheel below the center
		int downCents = 200;
	};

	//! Sample files referenced by an SFZ file
	struct SampleScan
	{
		//! Distinct sample references found
		int total = 0;
		//! Absolute paths which do not exist (deduplicated, file order)
		QStringList missing;
	};

	//! Everything the plugin needs from one pass over the file
	struct Info
	{
		//! MIDI CC number to its `set_ccNN` default value (0-127)
		QHash<int, int> ccValues;
		//! Key names: `label_keyNN` and keyswitch labels
		QHash<int, QString> keyLabels;
		BendRange bendRange;
		SampleScan samples;
		//! Keyswitch keys of the file (`sw_last` / `sw_lokey`..`sw_hikey`)
		QHash<int, QString> keyswitches;
		//! `sw_default` of the file, or -1 when it has none
		int defaultKeyswitch = -1;
		//! `#include` statements found, and the files which do not exist
		int includeCount = 0;
		QStringList missingIncludes;
	};

	//! Reads the whole file once; the getters below are convenience wrappers.
	//! `checkSamples` additionally looks up every `sample=` file on disk,
	//! which is skipped for the panel because it does file system traffic.
	static Info readInfo(const QString& sfzFile, bool checkSamples = false);

	//! Returns a map of MIDI CC number to its default value (0-127)
	static QHash<int, int> read(const QString& sfzFile);

	//! Returns the `bend_up`/`bend_down` range of an SFZ file. sfizz reads it
	//! from the file but does not expose it, so it is read here to translate
	//! the track's pitch bend into the file's scale.
	static BendRange readBendRange(const QString& sfzFile);

	//! Collects the `sample=` files of an SFZ file and reports the ones which
	//! are not on disk. sfizz silently drops missing samples, so this is the
	//! only way to tell the user why an instrument plays only partially.
	static SampleScan scanSamples(const QString& sfzFile);

	//! Index of every file below `root`, keyed by lower case file name. Used
	//! to find samples which moved to another folder.
	static QHash<QString, QStringList> indexSampleFiles(const QString& root);

	//! Pairs missing sample paths with the best match of an index; the lookup
	//! prefers candidates which share the longest trailing path.
	static QHash<QString, QString> locateSamples(const QStringList& missing,
			const QHash<QString, QStringList>& index);

	//! Reads the file with its `#include`s inlined and every `sample=` path
	//! made absolute, replacing the ones which `remap` knows. Returns an empty
	//! string and clears `*ok` when an include cannot be read, so the caller
	//! can fall back to loading the file normally.
	static QString flattenForRemap(const QString& sfzFile,
			const QHash<QString, QString>& defines,
			const QHash<QString, QString>& remap, bool* ok);

	//! Returns the key names of an SFZ file: `label_keyNN` and the keyswitch
	//! labels (`sw_label` with `sw_last`/`sw_lokey`..`sw_hikey`). sfizz only
	//! exposes the former through its C API, so the latter is read here.
	static QHash<int, QString> readKeyLabels(const QString& sfzFile);
};

} // namespace lmms

#endif // LMMS_SFZ_CC_DEFAULTS_H
