/*
 * SfzCcDefaults.cpp - reads the initial MIDI CC values of an SFZ instrument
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

#include "SfzCcDefaults.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

namespace lmms
{

namespace
{

constexpr int MaxIncludeDepth = 8;

//! Removes `//` and `/* */` comments, keeping line structure intact.
QString stripComments( const QString & text )
{
	QString result;
	result.reserve( text.size() );

	bool inBlockComment = false;
	for( int i = 0; i < text.size(); ++i )
	{
		const QChar current = text.at( i );

		if( inBlockComment )
		{
			if( current == QLatin1Char( '*' ) && i + 1 < text.size()
					&& text.at( i + 1 ) == QLatin1Char( '/' ) )
			{
				inBlockComment = false;
				++i;
			}
			continue;
		}

		if( current == QLatin1Char( '/' ) && i + 1 < text.size() )
		{
			const QChar next = text.at( i + 1 );
			if( next == QLatin1Char( '/' ) )
			{
				while( i < text.size() && text.at( i ) != QLatin1Char( '\n' ) ) { ++i; }
				result += QLatin1Char( '\n' );
				continue;
			}
			if( next == QLatin1Char( '*' ) )
			{
				inBlockComment = true;
				++i;
				continue;
			}
		}

		result += current;
	}

	return result;
}

//! Expands `$NAME` references, a few passes deep so nested defines work.
QString expandMacros( const QString & text, const QHash<QString, QString> & macros )
{
	static const QRegularExpression reference( QStringLiteral( "\\$[A-Za-z_][A-Za-z0-9_]*" ) );

	QString result = text;
	for( int pass = 0; pass < 8; ++pass )
	{
		bool replaced = false;
		QString expanded;
		int lastEnd = 0;

		auto it = reference.globalMatch( result );
		while( it.hasNext() )
		{
			const auto match = it.next();
			const QString name = match.captured().mid( 1 );
			const auto value = macros.constFind( name );
			if( value == macros.constEnd() ) { continue; }

			expanded += result.mid( lastEnd, match.capturedStart() - lastEnd );
			expanded += value.value();
			lastEnd = match.capturedEnd();
			replaced = true;
		}

		if( !replaced ) { break; }

		expanded += result.mid( lastEnd );
		result = expanded;
	}

	return result;
}

struct Reader
{
	QHash<QString, QString> macros;
	QHash<int, int> values;
	QHash<int, QString> keyLabels;
	//! `bend_up`/`bend_down` values of the file, with how often each appears
	QHash<int, int> bendUpCounts;
	QHash<int, int> bendDownCounts;
	//! Keyswitch state of the block being read
	QString swLabel;
	int swLast = -1;
	int swLo = -1;
	int swHi = -1;
	QStringList filesInProgress;
};

//! Returns the value which appears most often, or `fallback` when none did
int mostCommon( const QHash<int, int> & counts, int fallback )
{
	int best = fallback;
	int bestCount = 0;
	for( auto it = counts.constBegin(); it != counts.constEnd(); ++it )
	{
		if( it.value() > bestCount )
		{
			best = it.key();
			bestCount = it.value();
		}
	}
	return best;
}

//! Records the pending keyswitch label for the pending key or key range
void commitKeyswitchLabel( Reader & reader )
{
	if( reader.swLabel.isEmpty() ) { return; }
	if( reader.swLast >= 0 && reader.swLast < 128 )
	{
		reader.keyLabels.insert( reader.swLast, reader.swLabel );
	}
	if( reader.swLo >= 0 && reader.swHi >= reader.swLo )
	{
		for( int key = reader.swLo; key <= std::min( reader.swHi, 127 ); ++key )
		{
			reader.keyLabels.insert( key, reader.swLabel );
		}
	}
}

void readFile( const QString & path, Reader & reader, int depth );

void readText( const QString & text, const QString & baseDir, Reader & reader, int depth )
{
	static const QRegularExpression definePattern(
			QStringLiteral( "^\\s*#define\\s+\\$?([A-Za-z_][A-Za-z0-9_]*)\\s+(.+)$" ) );
	static const QRegularExpression includePattern(
			QStringLiteral( "^\\s*#include\\s+\"([^\"]+)\"" ) );
	static const QRegularExpression setCcPattern(
			QStringLiteral( "^\\s*set_cc(\\d+)\\s*=\\s*(-?[0-9]+(?:\\.[0-9]+)?)" ) );
	static const QRegularExpression keyLabelPattern(
			QStringLiteral( "^\\s*label_key(\\d+)\\s*=\\s*(.+)$" ) );
	static const QRegularExpression swLabelPattern(
			QStringLiteral( "^\\s*sw_label\\s*=\\s*(.+)$" ) );
	static const QRegularExpression swLastPattern(
			QStringLiteral( "^\\s*sw_last\\s*=\\s*(-?\\d+)" ) );
	static const QRegularExpression swLoPattern(
			QStringLiteral( "^\\s*sw_lokey\\s*=\\s*(-?\\d+)" ) );
	static const QRegularExpression swHiPattern(
			QStringLiteral( "^\\s*sw_hikey\\s*=\\s*(-?\\d+)" ) );
	static const QRegularExpression bendUpPattern(
			QStringLiteral( "^\\s*bend_up\\s*=\\s*(-?[0-9]+(?:\\.[0-9]+)?)" ) );
	static const QRegularExpression bendDownPattern(
			QStringLiteral( "^\\s*bend_down\\s*=\\s*(-?[0-9]+(?:\\.[0-9]+)?)" ) );

	const auto lines = stripComments( text ).split( QLatin1Char( '\n' ) );
	for( const QString & rawLine : lines )
	{
		const QString line = rawLine.trimmed();
		if( line.isEmpty() ) { continue; }

		if( auto match = definePattern.match( line ); match.hasMatch() )
		{
			reader.macros.insert( match.captured( 1 ), match.captured( 2 ).trimmed() );
			continue;
		}

		if( auto match = includePattern.match( line ); match.hasMatch() )
		{
			if( depth >= MaxIncludeDepth ) { continue; }

			const QString included = QDir( baseDir ).filePath(
					QDir::fromNativeSeparators( match.captured( 1 ) ) );
			readFile( included, reader, depth + 1 );
			continue;
		}

		const QString expanded = expandMacros( line, reader.macros );

		if( expanded.startsWith( QLatin1Char( '<' ) ) )
		{
			commitKeyswitchLabel( reader );
			reader.swLabel.clear();
			reader.swLast = -1;
			reader.swLo = -1;
			reader.swHi = -1;
			continue;
		}

		if( auto match = keyLabelPattern.match( expanded ); match.hasMatch() )
		{
			const int key = match.captured( 1 ).toInt();
			const QString label = match.captured( 2 ).trimmed();
			if( key >= 0 && key < 128 && !label.isEmpty() )
			{
				reader.keyLabels.insert( key, label );
			}
			continue;
		}

		if( auto match = swLabelPattern.match( expanded ); match.hasMatch() )
		{
			reader.swLabel = match.captured( 1 ).trimmed();
			commitKeyswitchLabel( reader );
			continue;
		}
		if( auto match = swLastPattern.match( expanded ); match.hasMatch() )
		{
			reader.swLast = match.captured( 1 ).toInt();
			commitKeyswitchLabel( reader );
			continue;
		}
		if( auto match = swLoPattern.match( expanded ); match.hasMatch() )
		{
			reader.swLo = match.captured( 1 ).toInt();
			commitKeyswitchLabel( reader );
			continue;
		}
		if( auto match = swHiPattern.match( expanded ); match.hasMatch() )
		{
			reader.swHi = match.captured( 1 ).toInt();
			commitKeyswitchLabel( reader );
			continue;
		}

		if( auto match = bendUpPattern.match( expanded ); match.hasMatch() )
		{
			const int cents = qRound( match.captured( 1 ).toDouble() );
			reader.bendUpCounts[cents] += 1;
			continue;
		}
		if( auto match = bendDownPattern.match( expanded ); match.hasMatch() )
		{
			const int cents = qRound( match.captured( 1 ).toDouble() );
			reader.bendDownCounts[cents] += 1;
			continue;
		}

		if( auto match = setCcPattern.match( expanded ); match.hasMatch() )
		{
			const int cc = match.captured( 1 ).toInt();
			if( cc < 0 || cc > 127 ) { continue; }

			const int value = qBound( 0, qRound( match.captured( 2 ).toDouble() ), 127 );
			reader.values.insert( cc, value );
		}
	}
}

void readFile( const QString & path, Reader & reader, int depth )
{
	const QFileInfo info( path );
	if( !info.exists() || !info.isFile() ) { return; }

	const QString canonical = info.canonicalFilePath();
	if( canonical.isEmpty() ) { return; }

	// Guard against include cycles
	if( reader.filesInProgress.contains( canonical ) ) { return; }

	QFile file( path );
	if( !file.open( QIODevice::ReadOnly | QIODevice::Text ) ) { return; }

	const QString text = QString::fromUtf8( file.readAll() );

	reader.filesInProgress.append( canonical );
	readText( text, info.absolutePath(), reader, depth );
	reader.filesInProgress.removeLast();
}

} // namespace


QHash<int, int> SfzCcDefaults::read( const QString & sfzFile )
{
	Reader reader;
	readFile( sfzFile, reader, 0 );
	return reader.values;
}




QHash<int, QString> SfzCcDefaults::readKeyLabels( const QString & sfzFile )
{
	Reader reader;
	readFile( sfzFile, reader, 0 );
	return reader.keyLabels;
}




SfzCcDefaults::BendRange SfzCcDefaults::readBendRange( const QString & sfzFile )
{
	Reader reader;
	readFile( sfzFile, reader, 0 );

	BendRange range;
	range.upCents = mostCommon( reader.bendUpCounts, range.upCents );
	range.downCents = mostCommon( reader.bendDownCounts, range.downCents );

	// `bend_down` is normally written as a positive number of cents
	range.upCents = qBound( 0, range.upCents, 12000 );
	range.downCents = qBound( 0, qAbs( range.downCents ), 12000 );
	return range;
}

} // namespace lmms
