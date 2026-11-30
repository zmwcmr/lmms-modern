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

	//! Returns a map of MIDI CC number to its default value (0-127)
	static QHash<int, int> read(const QString& sfzFile);

	//! Returns the `bend_up`/`bend_down` range of an SFZ file. sfizz reads it
	//! from the file but does not expose it, so it is read here to translate
	//! the track's pitch bend into the file's scale.
	static BendRange readBendRange(const QString& sfzFile);

	//! Returns the key names of an SFZ file: `label_keyNN` and the keyswitch
	//! labels (`sw_label` with `sw_last`/`sw_lokey`..`sw_hikey`). sfizz only
	//! exposes the former through its C API, so the latter is read here.
	static QHash<int, QString> readKeyLabels(const QString& sfzFile);
};

} // namespace lmms

#endif // LMMS_SFZ_CC_DEFAULTS_H
