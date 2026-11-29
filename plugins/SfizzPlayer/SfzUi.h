/*
 * SfzUi.h - ARIA/Sforzando instrument view (GUI XML) description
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

#ifndef LMMS_SFZ_UI_H
#define LMMS_SFZ_UI_H

#include <QColor>
#include <QDir>
#include <QHash>
#include <QPixmap>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVector>

namespace lmms
{

/**
 * A parsed ARIA/Sforzando instrument view.
 *
 * Sforzando/ARIA instruments may ship an XML file next to (or referenced from a
 * `.bank.xml` for) the SFZ file which describes a bitmap based user interface:
 * background images, labels and controls that are bound to MIDI CC numbers.
 * The SFZ in turn reacts to those CCs through `*_oncc` opcodes, so the panel
 * only has to send CC messages to the engine.
 *
 * The files in the wild are often not well formed XML (a stray `/>`, an
 * unterminated comment, ...), so they are read with a tolerant tag scanner
 * instead of a strict XML parser.
 */
class SfzUi
{
public:
	struct Element
	{
		enum class Type
		{
			Image,
			Text,
			Knob,
			Slider,
			OnOffButton,
			OptionMenu,
			CommandButton
		};

		Type type = Type::Image;

		//! Position and size in the logical coordinate system of the XML
		QRect rect;

		QPixmap pixmap;
		QPixmap background;

		//! Number of stacked frames in pixmap (knobs, buttons)
		int frames = 1;

		//! MIDI CC the control is bound to, -1 if none
		int param = -1;

		bool vertical = true;

		QString text;
		QString alignment;
		QString fontSpec;
		QColor textColor = QColor( 255, 255, 255 );

		//! OptionMenu entries: label and its CC value (0-127)
		QVector<QPair<QString, int>> options;

		QString command;
		QString data0;
	};

	//! One `<AriaProgram>` entry of a Sforzando/ARIA bank
	struct BankProgram
	{
		QString name;
		//! Resolved `.sfz` path of the program, empty if it cannot be found
		QString sfzFile;
		//! Resolved view XML of the program, empty if it has none
		QString guiFile;
	};

	//! Finds the view XML for an SFZ file, empty if the instrument has none
	static QString findFor( const QString & sfzFile );

	//! Programs of the bank that describes \a sfzFile, nearest bank first
	static QVector<BankProgram> bankPrograms( const QString & sfzFile );

	//! `$variable` definitions a Sforzando bank supplies to its SFZ files
	static QHash<QString, QString> bankDefines( const QString & sfzFile );

	//! \a devicePixelRatio is used to prefer the high DPI image variants
	bool load( const QString & xmlFile, qreal devicePixelRatio = 1.0 );

	bool isValid() const { return !m_elements.isEmpty(); }
	QSize size() const { return m_size; }
	const QVector<Element> & elements() const { return m_elements; }
	const QString & file() const { return m_file; }

private:
	void addElement( const QString & tag, const QHash<QString, QString> & attributes,
			const QDir & directory, qreal devicePixelRatio );

	QSize m_size;
	QVector<Element> m_elements;
	QString m_file;
};

} // namespace lmms

#endif // LMMS_SFZ_UI_H
