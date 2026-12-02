/*
 * SfzUi.cpp - ARIA/Sforzando instrument view (GUI XML) description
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

#include "SfzUi.h"

#include <QDir>
#include <QDirIterator>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

namespace lmms
{

namespace
{

//! Parses the `#RRGGBBAA` colours used by the ARIA view format
QColor parseColor( const QString & value )
{
	if( value.startsWith( QLatin1Char( '#' ) ) && value.size() == 9 )
	{
		bool ok = false;
		const uint rgba = value.mid( 1 ).toUInt( &ok, 16 );
		if( ok )
		{
			return QColor( static_cast<int>( ( rgba >> 24 ) & 0xff ),
					static_cast<int>( ( rgba >> 16 ) & 0xff ),
					static_cast<int>( ( rgba >> 8 ) & 0xff ),
					static_cast<int>( rgba & 0xff ) );
		}
	}

	return QColor( value );
}

//! Looks a file up in a directory, ignoring the case of the file name
QString findFileCaseInsensitive( const QDir & directory, const QString & name )
{
	const QFileInfo info( name );
	const QDir subDirectory( directory.filePath( info.path() ) );

	const QString direct = subDirectory.filePath( info.fileName() );
	if( QFileInfo::exists( direct ) ) { return direct; }

	const auto entries = subDirectory.entryInfoList(
			QDir::Files | QDir::NoDotAndDotDot );
	for( const QFileInfo & entry : entries )
	{
		if( entry.fileName().compare( info.fileName(), Qt::CaseInsensitive ) == 0 )
		{
			return entry.filePath();
		}
	}

	return QString();
}

//! Image references are relative to the XML, some libraries keep them one
//! directory up (shared by several pages)
QString resolveImage( const QDir & directory, const QString & name )
{
	if( name.isEmpty() ) { return QString(); }

	QString found = findFileCaseInsensitive( directory, name );
	if( !found.isEmpty() ) { return found; }

	QDir parent = directory;
	if( parent.cdUp() )
	{
		found = findFileCaseInsensitive( parent, name );
	}

	return found;
}

QPixmap loadPixmap( const QDir & directory, const QString & name, qreal dpr )
{
	const QString resolved = resolveImage( directory, name );
	if( resolved.isEmpty() ) { return QPixmap(); }

	if( dpr >= 1.5 )
	{
		const QFileInfo base( resolved );
		const QDir baseDirectory = base.absoluteDir();

		// Both `@2x` and `_2x` suffixes appear in the wild
		for( const QString & suffix : { QStringLiteral( "@2x" ),
					QStringLiteral( "_2x" ) } )
		{
			const QString hdName = base.completeBaseName() + suffix
				+ QLatin1Char( '.' ) + base.suffix();
			const QString hd = findFileCaseInsensitive( baseDirectory, hdName );
			if( !hd.isEmpty() )
			{
				QPixmap pixmap( hd );
				pixmap.setDevicePixelRatio( 2.0 );
				return pixmap;
			}
		}
	}

	return QPixmap( resolved );
}

QSize logicalSize( const QPixmap & pixmap )
{
	const qreal dpr = pixmap.isNull() ? 1.0 : pixmap.devicePixelRatio();
	return QSize( qRound( pixmap.width() / dpr ), qRound( pixmap.height() / dpr ) );
}

QHash<QString, QString> parseAttributes( const QString & text )
{
	static const QRegularExpression attribute(
			QStringLiteral( "([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*\"([^\"]*)\"" ) );

	QHash<QString, QString> attributes;
	auto it = attribute.globalMatch( text );
	while( it.hasNext() )
	{
		const auto match = it.next();
		attributes.insert( match.captured( 1 ).toLower(), match.captured( 2 ) );
	}
	return attributes;
}

int intAttribute( const QHash<QString, QString> & attributes, const char * name,
		int fallback = 0 )
{
	const auto value = attributes.constFind( QString::fromLatin1( name ) );
	return value == attributes.constEnd() ? fallback : value.value().toInt();
}

QString stringAttribute( const QHash<QString, QString> & attributes,
		const char * name )
{
	return attributes.value( QString::fromLatin1( name ) );
}

} // namespace


namespace
{

struct BankMatch
{
	QString bankFile;
	int programIndex = -1;
	QHash<QString, QString> defines;
};

//! Reads a bank file, tolerating the licence `<Key>` element before the root
bool readBank( const QString & bankFile, QDomDocument & document )
{
	QFile file( bankFile );
	if( !file.open( QIODevice::ReadOnly | QIODevice::Text ) ) { return false; }

	QString text = QString::fromUtf8( file.readAll() );
	static const QRegularExpression keyElement(
			QStringLiteral( "<Key>.*?</Key>" ),
			QRegularExpression::DotMatchesEverythingOption );
	text.remove( keyElement );
	// Qt 6 returns an explicit-bool ParseResult, Qt 5 a plain bool.
	return static_cast<bool>( document.setContent( text ) );
}

//! Bank files which may describe \a sfzFile, nearest directory first
QStringList findBankFiles( const QString & sfzFile )
{
	QStringList result;
	QDir directory = QFileInfo( sfzFile ).absoluteDir();
	for( int depth = 0; depth < 4 && directory.exists(); ++depth )
	{
		const auto bankFiles = directory.entryInfoList(
				{ QStringLiteral( "*.bank.xml" ) }, QDir::Files, QDir::Name );
		for( const QFileInfo & info : bankFiles )
		{
			result << info.absoluteFilePath();
		}
		if( !directory.cdUp() ) { break; }
	}
	return result;
}

//! Matches \a sfzFile against the programs of one bank file
BankMatch matchBankProgram( const QString & bankFile, const QString & sfzFile )
{
	QDomDocument parsed;
	if( !readBank( bankFile, parsed ) ) { return {}; }

	const QFileInfo sfzInfo( sfzFile );
	const QString canonicalSfz = sfzInfo.canonicalFilePath();
	const QString baseName = sfzInfo.completeBaseName();
	const QDir directory = QFileInfo( bankFile ).absoluteDir();

	const QDomElement root = parsed.documentElement();

	QHash<QString, QString> defines;
	for( QDomElement define = root.firstChildElement(
				QStringLiteral( "Define" ) );
			!define.isNull();
			define = define.nextSiblingElement( QStringLiteral( "Define" ) ) )
	{
		const QString name = define.attribute( QStringLiteral( "name" ) );
		if( !name.isEmpty() )
		{
			defines.insert( name, define.attribute( QStringLiteral( "value" ) ) );
		}
	}

	int programCount = 0;
	int singleProgramIndex = -1;
	int programIndex = 0;

	QDomElement program = root.firstChildElement(
			QStringLiteral( "AriaProgram" ) );
	for( ; !program.isNull(); program = program.nextSiblingElement(
				QStringLiteral( "AriaProgram" ) ), ++programIndex )
	{
		++programCount;
		singleProgramIndex = programIndex;

		if( program.attribute( QStringLiteral( "gui" ) ).isEmpty() ) { continue; }

		bool matches = false;
		bool hasElements = false;
		QDomElement element = program.firstChildElement(
				QStringLiteral( "AriaElement" ) );
		for( ; !element.isNull(); element = element.nextSiblingElement(
					QStringLiteral( "AriaElement" ) ) )
		{
			hasElements = true;
			const QString path = directory.filePath(
					QDir::fromNativeSeparators(
							element.attribute( QStringLiteral( "path" ) ) ) );
			const QFileInfo elementInfo( path );
			if( !canonicalSfz.isEmpty()
					&& elementInfo.canonicalFilePath() == canonicalSfz )
			{
				matches = true;
				break;
			}
			if( elementInfo.completeBaseName().compare( baseName,
						Qt::CaseInsensitive ) == 0 )
			{
				matches = true;
				break;
			}
		}

		// A bank with a single element often lists the view on the
		// program only, without an <AriaElement> to match against
		if( !matches && !hasElements && !canonicalSfz.isEmpty() )
		{
			matches = canonicalSfz.startsWith(
					directory.canonicalPath() + QLatin1Char( '/' ) );
		}

		if( matches )
		{
			return { bankFile, programIndex, defines };
		}
	}

	// The only program of a bank describes every SFZ of that library,
	// even if the file was renamed after the bank was written
	if( programCount == 1 && singleProgramIndex >= 0 && !canonicalSfz.isEmpty()
			&& canonicalSfz.startsWith(
					directory.canonicalPath() + QLatin1Char( '/' ) ) )
	{
		return { bankFile, singleProgramIndex, defines };
	}

	return {};
}

//! Finds the bank program which describes \a sfzFile (may be empty)
BankMatch findBankProgram( const QString & sfzFile )
{
	for( const QString & bankFile : findBankFiles( sfzFile ) )
	{
		const BankMatch match = matchBankProgram( bankFile, sfzFile );
		if( !match.bankFile.isEmpty() ) { return match; }
	}
	return {};
}

//! Resolves a path stored in a bank, tolerating the case of the file name
QString resolveBankPath( const QDir & directory, const QString & path )
{
	const QFileInfo info( directory.filePath( QDir::fromNativeSeparators( path ) ) );
	QString candidate = info.filePath();
	if( QFileInfo::exists( candidate ) ) { return candidate; }

	candidate = findFileCaseInsensitive( info.absoluteDir(), info.fileName() );
	return QFileInfo::exists( candidate ) ? candidate : QString();
}

} // namespace


QString SfzUi::findFor( const QString & sfzFile )
{
	const QFileInfo sfzInfo( sfzFile );
	const QDir directory = sfzInfo.absoluteDir();
	const QString baseName = sfzInfo.completeBaseName();

	// 1. A view with the same name next to the SFZ file
	const QStringList directCandidates{
		directory.filePath( baseName + QStringLiteral( ".xml" ) ),
		directory.filePath( QStringLiteral( "GUI/" ) + baseName + QStringLiteral( ".xml" ) )
	};
	for( const QString & candidate : directCandidates )
	{
		if( QFileInfo::exists( candidate ) ) { return candidate; }

		const QFileInfo info( candidate );
		const QString matched = findFileCaseInsensitive(
				QDir( info.absolutePath() ), info.fileName() );
		if( !matched.isEmpty() ) { return matched; }
	}

	// 2. A program entry of a Sforzando bank
	const BankMatch match = findBankProgram( sfzFile );
	if( match.bankFile.isEmpty() || match.programIndex < 0 ) { return QString(); }

	QFile bankFile( match.bankFile );
	if( !bankFile.open( QIODevice::ReadOnly | QIODevice::Text ) ) { return QString(); }

	QString bankText = QString::fromUtf8( bankFile.readAll() );
	static const QRegularExpression keyElement(
			QStringLiteral( "<Key>.*?</Key>" ),
			QRegularExpression::DotMatchesEverythingOption );
	bankText.remove( keyElement );

	QDomDocument document;
	if( !static_cast<bool>( document.setContent( bankText ) ) ) { return QString(); }

	QDomElement program = document.documentElement().firstChildElement(
			QStringLiteral( "AriaProgram" ) );
	for( int index = 0; !program.isNull() && index < match.programIndex; ++index )
	{
		program = program.nextSiblingElement( QStringLiteral( "AriaProgram" ) );
	}
	if( program.isNull() ) { return QString(); }

	return resolveBankPath( QFileInfo( match.bankFile ).absoluteDir(),
			program.attribute( QStringLiteral( "gui" ) ) );
}




QHash<QString, QString> SfzUi::bankDefines( const QString & sfzFile )
{
	return findBankProgram( sfzFile ).defines;
}




QVector<SfzUi::BankProgram> SfzUi::bankPrograms( const QString & sfzFile )
{
	QVector<BankProgram> programs;

	for( const QString & bankFile : findBankFiles( sfzFile ) )
	{
		QDomDocument document;
		if( !readBank( bankFile, document ) ) { continue; }

		const QDir directory = QFileInfo( bankFile ).absoluteDir();
		QDomElement program = document.documentElement().firstChildElement(
				QStringLiteral( "AriaProgram" ) );
		for( ; !program.isNull(); program = program.nextSiblingElement(
					QStringLiteral( "AriaProgram" ) ) )
		{
			BankProgram entry;
			entry.name = program.attribute( QStringLiteral( "name" ) ).trimmed();

			const QDomElement element = program.firstChildElement(
					QStringLiteral( "AriaElement" ) );
			if( !element.isNull() )
			{
				entry.sfzFile = resolveBankPath( directory,
						element.attribute( QStringLiteral( "path" ) ) );
			}
			if( entry.sfzFile.isEmpty() ) { continue; }
			if( entry.name.isEmpty() )
			{
				entry.name = QFileInfo( entry.sfzFile ).completeBaseName();
			}
			entry.guiFile = resolveBankPath( directory,
					program.attribute( QStringLiteral( "gui" ) ) );
			programs << entry;
		}

		// The nearest bank which lists programs is the one to offer
		if( !programs.isEmpty() ) { break; }
	}

	return programs;
}




bool SfzUi::load( const QString & xmlFile, qreal devicePixelRatio )
{
	QFile file( xmlFile );
	if( !file.open( QIODevice::ReadOnly | QIODevice::Text ) ) { return false; }

	QString text = QString::fromUtf8( file.readAll() );

	// The files in the wild are frequently not well formed XML, so strip the
	// comments first and scan the tags by hand.
	static const QRegularExpression comment(
			QStringLiteral( "<!--.*?-->" ),
			QRegularExpression::DotMatchesEverythingOption );
	text.remove( comment );

	static const QRegularExpression tagPattern(
			QStringLiteral( "<\\s*([A-Za-z][A-Za-z0-9_]*)([^<>]*)>" ) );

	auto guiTag = tagPattern.match( text );
	while( guiTag.hasMatch()
			&& guiTag.captured( 1 ).compare( QStringLiteral( "GUI" ),
					Qt::CaseInsensitive ) != 0 )
	{
		guiTag = tagPattern.match( text, guiTag.capturedEnd() );
	}
	if( !guiTag.hasMatch() ) { return false; }

	const auto guiAttributes = parseAttributes( guiTag.captured( 2 ) );
	const int width = intAttribute( guiAttributes, "w" );
	const int height = intAttribute( guiAttributes, "h" );
	if( width <= 0 || height <= 0 ) { return false; }

	m_size = QSize( width, height );
	m_file = xmlFile;
	m_elements.clear();

	const QDir directory = QFileInfo( xmlFile ).absoluteDir();

	int currentMenu = -1;
	auto it = tagPattern.globalMatch( text, guiTag.capturedEnd() );
	while( it.hasNext() )
	{
		const auto match = it.next();
		const QString tag = match.captured( 1 ).toLower();
		const auto attributes = parseAttributes( match.captured( 2 ) );

		if( tag == QStringLiteral( "optionitem" ) )
		{
			if( currentMenu < 0 ) { continue; }

			int value = 0;
			if( attributes.contains( QStringLiteral( "ccvalue" ) ) )
			{
				value = intAttribute( attributes, "ccvalue" );
			}
			else
			{
				value = qRound( stringAttribute( attributes, "value" ).toDouble()
						* 127.0 );
			}

			m_elements[currentMenu].options.append( qMakePair(
					stringAttribute( attributes, "name" ),
					qBound( 0, value, 127 ) ) );
			continue;
		}

		currentMenu = -1;

		addElement( tag, attributes, directory, devicePixelRatio );

		if( !m_elements.isEmpty()
				&& m_elements.last().type == Element::Type::OptionMenu )
		{
			currentMenu = m_elements.size() - 1;
		}
	}

	// Option menus without entries cannot show anything
	for( int i = m_elements.size() - 1; i >= 0; --i )
	{
		if( m_elements.at( i ).type == Element::Type::OptionMenu
				&& m_elements.at( i ).options.isEmpty() )
		{
			m_elements.remove( i );
		}
	}

	return !m_elements.isEmpty();
}




void SfzUi::addElement( const QString & tag,
		const QHash<QString, QString> & attributes, const QDir & directory,
		qreal dpr )
{
	Element parsed;
	parsed.rect = QRect( intAttribute( attributes, "x" ),
			intAttribute( attributes, "y" ),
			intAttribute( attributes, "w" ),
			intAttribute( attributes, "h" ) );
	parsed.param = attributes.contains( QStringLiteral( "param" ) )
		? intAttribute( attributes, "param", -1 )
		: -1;
	parsed.text = stringAttribute( attributes, "text" );
	parsed.alignment = stringAttribute( attributes, "alignment" );
	parsed.fontSpec = stringAttribute( attributes, "font_size" );
	if( attributes.contains( QStringLiteral( "color_text" ) ) )
	{
		parsed.textColor = parseColor( stringAttribute( attributes, "color_text" ) );
	}
	parsed.vertical = stringAttribute( attributes, "orientation" )
		.compare( QStringLiteral( "horizontal" ), Qt::CaseInsensitive ) != 0;
	parsed.frames = qMax( 1, intAttribute( attributes, "frames", 1 ) );
	parsed.command = stringAttribute( attributes, "command" );
	parsed.data0 = stringAttribute( attributes, "data0" );

	if( tag == QStringLiteral( "staticimage" ) )
	{
		parsed.type = Element::Type::Image;
		parsed.pixmap = loadPixmap( directory,
				stringAttribute( attributes, "image" ), dpr );
		if( parsed.pixmap.isNull() ) { return; }
		if( parsed.rect.width() <= 0 || parsed.rect.height() <= 0 )
		{
			parsed.rect.setSize( logicalSize( parsed.pixmap ) );
		}
	}
	else if( tag == QStringLiteral( "statictext" ) )
	{
		parsed.type = Element::Type::Text;
		if( parsed.rect.width() <= 0 ) { parsed.rect.setWidth( 100 ); }
		if( parsed.rect.height() <= 0 ) { parsed.rect.setHeight( 18 ); }
	}
	else if( tag == QStringLiteral( "knob" ) )
	{
		parsed.type = Element::Type::Knob;
		parsed.pixmap = loadPixmap( directory,
				stringAttribute( attributes, "image" ), dpr );
		if( parsed.pixmap.isNull() ) { return; }

		const QSize frameSize = logicalSize( parsed.pixmap );
		parsed.rect.setSize( QSize( frameSize.width(),
					frameSize.height() / parsed.frames ) );
	}
	else if( tag == QStringLiteral( "slider" ) )
	{
		parsed.type = Element::Type::Slider;
		parsed.background = loadPixmap( directory,
				stringAttribute( attributes, "image_bg" ), dpr );
		parsed.pixmap = loadPixmap( directory,
				stringAttribute( attributes, "image_handle" ), dpr );
		if( parsed.pixmap.isNull() && parsed.background.isNull() ) { return; }
		if( parsed.rect.width() <= 0 || parsed.rect.height() <= 0 )
		{
			const QSize size = parsed.background.isNull()
				? logicalSize( parsed.pixmap )
				: logicalSize( parsed.background );
			parsed.rect.setSize( parsed.vertical
					? size : QSize( size.width(), size.height() ) );
		}
	}
	else if( tag == QStringLiteral( "onoffbutton" ) )
	{
		parsed.type = Element::Type::OnOffButton;
		parsed.pixmap = loadPixmap( directory,
				stringAttribute( attributes, "image" ), dpr );
		if( parsed.pixmap.isNull() ) { return; }

		if( !attributes.contains( QStringLiteral( "frames" ) )
				&& parsed.rect.height() > 0 )
		{
			parsed.frames = qMax( 1, logicalSize( parsed.pixmap ).height()
					/ parsed.rect.height() );
		}
		if( parsed.rect.width() <= 0 || parsed.rect.height() <= 0 )
		{
			const QSize frameSize = logicalSize( parsed.pixmap );
			parsed.rect.setSize( QSize( frameSize.width(),
						frameSize.height() / parsed.frames ) );
		}
	}
	else if( tag == QStringLiteral( "optionmenu" ) )
	{
		parsed.type = Element::Type::OptionMenu;
		if( parsed.rect.width() <= 0 ) { parsed.rect.setWidth( 80 ); }
		if( parsed.rect.height() <= 0 ) { parsed.rect.setHeight( 18 ); }
	}
	else if( tag == QStringLiteral( "commandbutton" ) )
	{
		parsed.type = Element::Type::CommandButton;
		parsed.pixmap = loadPixmap( directory,
				stringAttribute( attributes, "image" ), dpr );
		if( !parsed.pixmap.isNull()
				&& ( parsed.rect.width() <= 0 || parsed.rect.height() <= 0 ) )
		{
			parsed.rect.setSize( logicalSize( parsed.pixmap ) );
		}
		if( parsed.rect.width() <= 0 || parsed.rect.height() <= 0 ) { return; }
	}
	else
	{
		// Unknown element (tabs, meters, ...) - ignore it instead of failing
		return;
	}

	m_elements.append( parsed );
}

} // namespace lmms
