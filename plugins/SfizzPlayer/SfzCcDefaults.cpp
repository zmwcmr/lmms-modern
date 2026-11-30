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
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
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
	QHash<int, QString> keyswitches;
	int defaultKeyswitch = -1;
	//! `bend_up`/`bend_down` values of the file, with how often each appears
	QHash<int, int> bendUpCounts;
	QHash<int, int> bendDownCounts;
	//! Keyswitch state of the block being read
	QString swLabel;
	int swLast = -1;
	int swLo = -1;
	int swHi = -1;
	QStringList filesInProgress;
	//! Directory of the top level file; sfizz resolves samples against it
	QString rootDir;
	//! `default_path` prefix, verbatim (sfizz concatenates it to the name)
	QString defaultPath;
	QSet<QString> checkedSamples;
	QStringList missingSamples;
	int sampleCount = 0;
	//! `#include` statements and the ones which could not be read
	int includeCount = 0;
	QStringList missingIncludes;
	//! Whether `sample=` files are looked up on disk
	bool checkSamples = false;
};

//! Records a `sample=` reference, and reports it when the file is missing.
//! Mirrors sfizz: paths are relative to the top level SFZ, `sample=*sine`
//! style names are built in, and a `../` prefix is retried from the root.
void checkSample( Reader & reader, QString name )
{
	if( !reader.checkSamples || name.isEmpty()
			|| name.startsWith( QLatin1Char( '*' ) ) ) { return; }

	name.replace( QLatin1Char( '\\' ), QLatin1Char( '/' ) );

	// sfizz concatenates `default_path` without adding a separator
	QString combined = reader.defaultPath + name;
	if( combined.isEmpty() ) { return; }

	const QDir root( reader.rootDir );
	const QString absolute = QDir::cleanPath( root.filePath( combined ) );
	if( reader.checkedSamples.contains( absolute ) ) { return; }
	reader.checkedSamples.insert( absolute );
	++reader.sampleCount;

	if( QFileInfo::exists( absolute ) ) { return; }

	// Some libraries write paths relative to a sub folder; sfizz retries them
	// without the leading `..` components
	QString trimmed = combined;
	while( trimmed.startsWith( QLatin1String( "../" ) ) )
	{
		trimmed.remove( 0, 3 );
		if( QFileInfo::exists(
				QDir::cleanPath( root.filePath( trimmed ) ) ) ) { return; }
	}

	reader.missingSamples.append( absolute );
}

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
		reader.keyswitches.insert( reader.swLast, reader.swLabel );
	}
	if( reader.swLo >= 0 && reader.swHi >= reader.swLo )
	{
		for( int key = reader.swLo; key <= std::min( reader.swHi, 127 ); ++key )
		{
			reader.keyLabels.insert( key, reader.swLabel );
			reader.keyswitches.insert( key, reader.swLabel );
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
	static const QRegularExpression swDefaultPattern(
			QStringLiteral( "^\\s*sw_default\\s*=\\s*(-?\\d+)" ) );
	static const QRegularExpression bendUpPattern(
			QStringLiteral( "^\\s*bend_up\\s*=\\s*(-?[0-9]+(?:\\.[0-9]+)?)" ) );
	static const QRegularExpression bendDownPattern(
			QStringLiteral( "^\\s*bend_down\\s*=\\s*(-?[0-9]+(?:\\.[0-9]+)?)" ) );
	static const QRegularExpression defaultPathPattern(
			QStringLiteral( "^\\s*default_path\\s*=\\s*(.+)$" ) );
	static const QRegularExpression samplePattern(
			QStringLiteral( "\\bsample\\s*=\\s*(?:\"([^\"]*)\"|([^\\s]+))" ) );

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
			++reader.includeCount;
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
			// sfizz forgets the default path when a new control header starts
			if( expanded.startsWith( QLatin1String( "<control" ) ) )
			{
				reader.defaultPath.clear();
			}
			// A region header may carry opcodes on the same line
			if( auto match = samplePattern.match( expanded ); match.hasMatch() )
			{
				checkSample( reader, match.captured( 1 ).isEmpty()
						? match.captured( 2 ) : match.captured( 1 ) );
			}
			continue;
		}

		if( auto match = defaultPathPattern.match( expanded ); match.hasMatch() )
		{
			QString path = match.captured( 1 ).trimmed();
			if( path.startsWith( QLatin1Char( '"' ) )
					&& path.endsWith( QLatin1Char( '"' ) ) && path.size() >= 2 )
			{
				path = path.mid( 1, path.size() - 2 );
			}
			path.replace( QLatin1Char( '\\' ), QLatin1Char( '/' ) );
			reader.defaultPath = path;
			continue;
		}

		if( auto match = samplePattern.match( expanded ); match.hasMatch() )
		{
			checkSample( reader, match.captured( 1 ).isEmpty()
					? match.captured( 2 ) : match.captured( 1 ) );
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

		if( auto match = swDefaultPattern.match( expanded ); match.hasMatch() )
		{
			reader.defaultKeyswitch = match.captured( 1 ).toInt();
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
	if( !info.exists() || !info.isFile() )
	{
		if( depth > 0 )
		{
			// sfizz only prints this on stderr; the player reports it instead
			const QString absolute = QDir::cleanPath( QFileInfo( path ).absoluteFilePath() );
			if( !reader.missingIncludes.contains( absolute ) )
			{
				reader.missingIncludes.append( absolute );
			}
		}
		return;
	}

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


//! Writes an SFZ file with its includes inlined and all sample paths absolute
struct Flattener
{
	QString root;
	QHash<QString, QString> macros;
	const QHash<QString, QString> & remap;
	QStringList stack;
	QStringList out;
	QString defaultPath;
	bool ok = true;

	explicit Flattener( const QHash<QString, QString> & remapped )
		: remap( remapped )
	{
	}

	void read( const QString & path, int depth )
	{
		if( !ok ) { return; }

		const QFileInfo info( path );
		if( !info.exists() || !info.isFile() )
		{
			ok = false;
			return;
		}
		const QString canonical = info.canonicalFilePath();
		if( canonical.isEmpty() || stack.contains( canonical ) ) { return; }

		QFile file( path );
		if( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
		{
			ok = false;
			return;
		}

		stack.append( canonical );
		readText( QString::fromUtf8( file.readAll() ), info.absolutePath(),
				depth );
		stack.removeLast();
	}

	QString resolve( const QString & name ) const
	{
		QString path = name;
		path.replace( QLatin1Char( '\\' ), QLatin1Char( '/' ) );
		return QDir::cleanPath( QDir( root ).filePath( defaultPath + path ) );
	}

	void readText( const QString & raw, const QString & baseDir, int depth )
	{
		static const QRegularExpression definePattern(
				QStringLiteral( "^\\s*#define\\s+\\$?([A-Za-z_][A-Za-z0-9_]*)\\s+(.+)$" ) );
		static const QRegularExpression includePattern(
				QStringLiteral( "^\\s*#include\\s+\"([^\"]+)\"" ) );
		static const QRegularExpression defaultPathPattern(
				QStringLiteral( "^\\s*default_path\\s*=\\s*(.+)$" ) );
		static const QRegularExpression samplePattern(
				QStringLiteral( "\\bsample\\s*=\\s*(?:\"([^\"]*)\"|([^\\s]+))" ) );

		const QStringList lines = stripComments( raw ).split( QLatin1Char( '\n' ) );
		for( const QString & rawLine : lines )
		{
			if( !ok ) { return; }
			const QString line = rawLine.trimmed();

			if( line.isEmpty() )
			{
				out.append( QString() );
				continue;
			}

			if( auto match = definePattern.match( line ); match.hasMatch() )
			{
				macros.insert( match.captured( 1 ), match.captured( 2 ).trimmed() );
				out.append( line );
				continue;
			}

			if( auto match = includePattern.match( line ); match.hasMatch() )
			{
				if( depth >= MaxIncludeDepth )
				{
					out.append( line );
					continue;
				}
				const QString included = QDir( baseDir ).filePath(
						QDir::fromNativeSeparators( match.captured( 1 ) ) );
				read( included, depth + 1 );
				continue;
			}

			// `default_path` is dropped: sample paths become absolute instead
			if( auto match = defaultPathPattern.match( line ); match.hasMatch() )
			{
				QString path = expandMacros( match.captured( 1 ).trimmed(),
						macros ).trimmed();
				if( path.startsWith( QLatin1Char( '"' ) )
						&& path.endsWith( QLatin1Char( '"' ) ) && path.size() >= 2 )
				{
					path = path.mid( 1, path.size() - 2 );
				}
				path.replace( QLatin1Char( '\\' ), QLatin1Char( '/' ) );
				defaultPath = path;
				continue;
			}

			if( line.startsWith( QLatin1Char( '<' ) )
					&& line.startsWith( QLatin1String( "<control" ) ) )
			{
				defaultPath.clear();
			}

			const QString expanded = expandMacros( line, macros );
			auto match = samplePattern.match( expanded );
			if( !match.hasMatch() )
			{
				out.append( expanded );
				continue;
			}

			const QString name = match.captured( 1 ).isEmpty()
					? match.captured( 2 ) : match.captured( 1 );
			if( name.startsWith( QLatin1Char( '*' ) ) )
			{
				out.append( expanded );
				continue;
			}

			const QString original = resolve( name );
			const auto replacement = remap.constFind( original );
			const QString target = replacement == remap.constEnd()
					? original : replacement.value();

			QString rewritten = expanded;
			rewritten.replace( match.capturedStart(), match.capturedLength(),
					QStringLiteral( "sample=" ) + target );
			out.append( rewritten );
		}
	}
};

} // namespace


SfzCcDefaults::Info SfzCcDefaults::readInfo( const QString & sfzFile,
		bool checkSamples )
{
	Reader reader;
	reader.checkSamples = checkSamples;
	reader.rootDir = QFileInfo( sfzFile ).absolutePath();
	readFile( sfzFile, reader, 0 );

	Info info;
	info.ccValues = reader.values;
	info.keyLabels = reader.keyLabels;

	info.bendRange.upCents = mostCommon( reader.bendUpCounts,
			info.bendRange.upCents );
	info.bendRange.downCents = mostCommon( reader.bendDownCounts,
			info.bendRange.downCents );
	// `bend_down` is normally written as a positive number of cents
	info.bendRange.upCents = qBound( 0, info.bendRange.upCents, 12000 );
	info.bendRange.downCents = qBound( 0, qAbs( info.bendRange.downCents ), 12000 );

	info.samples.total = reader.sampleCount;
	info.samples.missing = reader.missingSamples;
	info.keyswitches = reader.keyswitches;
	info.defaultKeyswitch = reader.defaultKeyswitch;
	info.includeCount = reader.includeCount;
	info.missingIncludes = reader.missingIncludes;
	return info;
}




QHash<int, int> SfzCcDefaults::read( const QString & sfzFile )
{
	return readInfo( sfzFile ).ccValues;
}




QHash<int, QString> SfzCcDefaults::readKeyLabels( const QString & sfzFile )
{
	return readInfo( sfzFile ).keyLabels;
}




SfzCcDefaults::BendRange SfzCcDefaults::readBendRange( const QString & sfzFile )
{
	return readInfo( sfzFile ).bendRange;
}





SfzCcDefaults::SampleScan SfzCcDefaults::scanSamples( const QString & sfzFile )
{
	return readInfo( sfzFile, true ).samples;
}




QHash<QString, QStringList> SfzCcDefaults::indexSampleFiles( const QString & root )
{
	QHash<QString, QStringList> index;
	if( root.isEmpty() ) { return index; }

	// Any file may be a sample (formats vary), so the whole tree is indexed
	// once per load; the walk stops on absurdly large folders.
	int seen = 0;
	QDirIterator it( root, QDir::Files, QDirIterator::Subdirectories );
	while( it.hasNext() && seen < 500000 )
	{
		const QString file = it.next();
		++seen;
		index[QFileInfo( file ).fileName().toLower()].append( file );
	}
	return index;
}




namespace
{

//! Number of trailing path components the two paths share
int tailScore( const QString & candidate, const QString & missing )
{
	const QStringList a = candidate.split( QLatin1Char( '/' ) );
	const QStringList b = missing.split( QLatin1Char( '/' ) );
	int score = 0;
	for( int i = 1; i <= qMin( a.size(), b.size() ); ++i )
	{
		if( a.at( a.size() - i ).compare( b.at( b.size() - i ),
					Qt::CaseSensitive ) != 0 )
		{
			break;
		}
		++score;
	}
	return score;
}

} // namespace


QHash<QString, QString> SfzCcDefaults::locateSamples(
		const QStringList & missing,
		const QHash<QString, QStringList> & index )
{
	QHash<QString, QString> matches;
	for( const QString & path : missing )
	{
		const QFileInfo info( path );
		const auto candidates = index.constFind( info.fileName().toLower() );
		if( candidates == index.constEnd() ) { continue; }

		QString best;
		int bestScore = -1;
		for( const QString & candidate : candidates.value() )
		{
			const int score = tailScore( candidate, path );
			if( score > bestScore )
			{
				bestScore = score;
				best = candidate;
			}
		}
		if( !best.isEmpty() ) { matches.insert( path, best ); }
	}
	return matches;
}




QString SfzCcDefaults::flattenForRemap( const QString & sfzFile,
		const QHash<QString, QString> & defines,
		const QHash<QString, QString> & remap, bool * ok )
{
	if( ok != nullptr ) { *ok = false; }

	Flattener flattener( remap );
	flattener.root = QFileInfo( sfzFile ).absolutePath();
	for( auto it = defines.constBegin(); it != defines.constEnd(); ++it )
	{
		flattener.out.append( QStringLiteral( "#define %1 %2" )
				.arg( it.key(), it.value() ) );
	}
	flattener.read( sfzFile, 1 );

	if( !flattener.ok )
	{
		if( ok != nullptr ) { *ok = false; }
		return QString();
	}

	if( ok != nullptr ) { *ok = true; }
	return flattener.out.join( QLatin1Char( '\n' ) );
}

} // namespace lmms
