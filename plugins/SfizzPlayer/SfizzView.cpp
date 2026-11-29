/*
 * SfizzView.cpp - view of the SFZ Player plugin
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

#include "SfizzView.h"

#include <algorithm>

#include <QColor>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QTimer>

#include "FileDialog.h"
#include "InstrumentTrackWindow.h"
#include "Knob.h"
#include "Sfizz.h"
#include "SfzCcDefaults.h"
#include "SfzUi.h"
#include "SfzUiView.h"

#include "embed.h"

namespace lmms::gui
{

namespace
{

constexpr int FallbackWidth = 250;
constexpr int FallbackHeight = 250;

} // namespace


SfizzView::SfizzView( Instrument * _instrument, QWidget * _parent ) :
	InstrumentView( _instrument, _parent )
{
}




void SfizzView::modelChanged()
{
	m_sfizz = castModel<SfizzInstrument>();

	if( m_sfizz == nullptr )
	{
		return;
	}

	connect( m_sfizz, &SfizzInstrument::sfzFileChanged,
				this, &SfizzView::fileChanged, Qt::UniqueConnection );
	connect( m_sfizz, &SfizzInstrument::statusChanged,
				this, &SfizzView::updateStatusLabel, Qt::UniqueConnection );

	rebuild();
}




void SfizzView::clearPanel()
{
	const auto children = findChildren<QWidget *>( QString(), Qt::FindDirectChildrenOnly );
	for( QWidget * child : children )
	{
		delete child;
	}

	m_fileLabel = nullptr;
	m_statusLabel = nullptr;
	m_openButton = nullptr;
	m_gainKnob = nullptr;
	m_voicesKnob = nullptr;
	m_uiView = nullptr;
	m_programCombo = nullptr;
}




void SfizzView::rebuild()
{
	clearPanel();

	if( m_sfizz == nullptr )
	{
		return;
	}

	if( !buildInstrumentUi() )
	{
		buildFallbackPanel();
	}

	adaptWindowSize();
}




bool SfizzView::buildInstrumentUi()
{
	if( m_sfizz->sfzFile().isEmpty() )
	{
		return false;
	}

	const QString uiFile = SfzUi::findFor( m_sfizz->sfzFile() );
	if( uiFile.isEmpty() )
	{
		return false;
	}

	SfzUi ui;
	if( !ui.load( uiFile, devicePixelRatioF() ) )
	{
		return false;
	}

	setAutoFillBackground( false );
	setPalette( QPalette() );

	// Bank programs are the intended entry points of Sforzando libraries;
	// offer them instead of making the user pick a file from the browser.
	int topBar = 0;
	const QVector<SfzUi::BankProgram> programs =
			SfzUi::bankPrograms( m_sfizz->sfzFile() );
	if( programs.size() > 1 )
	{
		m_programCombo = new QComboBox( this );
		m_programCombo->setToolTip( tr( "Program of the SFZ bank" ) );
		for( const auto & program : programs )
		{
			m_programCombo->addItem( program.name );
		}

		const QString current =
				QFileInfo( m_sfizz->sfzFile() ).canonicalFilePath();
		for( int index = 0; index < programs.size(); ++index )
		{
			if( QFileInfo( programs[index].sfzFile ).canonicalFilePath()
					== current )
			{
				m_programCombo->setCurrentIndex( index );
				break;
			}
		}

		// Keep the arrow inside the instrument window, which may be narrower
		// than a wide ARIA panel.
		topBar = m_programCombo->sizeHint().height() + 6;
		const int comboWidth = std::min( ui.size().width() - 6, 240 );
		m_programCombo->setGeometry( 3, 3, comboWidth, topBar - 6 );
		m_programCombo->show();

		connect( m_programCombo,
				QOverload<int>::of( &QComboBox::currentIndexChanged ),
				this, [this, programs]( int index )
				{
					if( m_sfizz == nullptr || index < 0
							|| index >= programs.size() )
					{
						return;
					}
					const QString target = programs[index].sfzFile;
					if( target.isEmpty()
							|| QFileInfo( target ).canonicalFilePath()
								== QFileInfo( m_sfizz->sfzFile() ).canonicalFilePath() )
					{
						return;
					}
					// Queue the load: the resulting fileChanged() rebuilds this
					// panel and deletes the combo, which must not happen from
					// inside its own signal.
					QTimer::singleShot( 0, this, [this, target] {
						if( m_sfizz != nullptr ) { m_sfizz->loadFile( target ); }
					} );
				} );
	}

	// CC values saved with the project win over the file's `set_cc` defaults
	QHash<int, int> values = SfzCcDefaults::read( m_sfizz->sfzFile() );
	const QHash<int, int> saved = m_sfizz->controlValues();
	for( auto it = saved.constBegin(); it != saved.constEnd(); ++it )
	{
		values.insert( it.key(), it.value() );
	}

	m_uiView = new SfzUiView( ui, values, m_sfizz->controlLabels(), this );
	m_uiView->move( 0, topBar );
	m_uiView->show();

	connect( m_uiView, &SfzUiView::ccChanged,
				m_sfizz, &SfizzInstrument::setControlValue );

	if( m_sfizz->statusIsError() )
	{
		m_uiView->setOverlay( m_sfizz->statusText(), true );
	}

	setFixedSize( ui.size().width(), ui.size().height() + topBar );
	return true;
}




void SfizzView::buildFallbackPanel()
{
	setAutoFillBackground( true );
	QPalette pal;
	pal.setBrush( backgroundRole(), PLUGIN_NAME::getIconPixmap( "artwork" ) );
	setPalette( pal );

	m_fileLabel = new QLabel( this );
	m_fileLabel->setGeometry( 14, 16, 222, 20 );
	m_fileLabel->setAlignment( Qt::AlignHCenter | Qt::AlignVCenter );
	m_fileLabel->setToolTip( tr( "Loaded SFZ file" ) );
	QPalette filePalette = m_fileLabel->palette();
	filePalette.setColor( QPalette::WindowText, QColor( 232, 238, 242 ) );
	m_fileLabel->setPalette( filePalette );

	m_statusLabel = new QLabel( this );
	m_statusLabel->setGeometry( 14, 36, 222, 16 );
	m_statusLabel->setAlignment( Qt::AlignHCenter | Qt::AlignVCenter );
	QFont statusFont = m_statusLabel->font();
	if( statusFont.pointSizeF() > 0 )
	{
		statusFont.setPointSizeF( statusFont.pointSizeF() * 0.85 );
	}
	m_statusLabel->setFont( statusFont );
	m_statusLabel->setToolTip( tr( "Loading state reported by the sfizz engine" ) );

	m_openButton = new QPushButton( tr( "Open SFZ..." ), this );
	m_openButton->setGeometry( 75, 60, 100, 26 );
	connect( m_openButton, SIGNAL( clicked() ), this, SLOT( openSfzFile() ) );

	m_gainKnob = new Knob( KnobType::Bright26, this );
	m_gainKnob->move( 62, 108 );
	m_gainKnob->setHintText( tr( "Gain:" ), "dB" );
	m_gainKnob->setToolTip( tr( "Output gain applied on top of the SFZ file" ) );
	m_gainKnob->setModel( &m_sfizz->gainModel() );

	m_voicesKnob = new Knob( KnobType::Bright26, this );
	m_voicesKnob->move( 148, 108 );
	m_voicesKnob->setHintText( tr( "Voices:" ), "" );
	m_voicesKnob->setToolTip( tr( "Maximum number of simultaneously playing voices" ) );
	m_voicesKnob->setModel( &m_sfizz->voicesModel() );

	auto * hint = new QLabel( tr( "Pitch bend range comes from the SFZ file" ), this );
	hint->setGeometry( 14, 208, 222, 16 );
	hint->setAlignment( Qt::AlignHCenter | Qt::AlignVCenter );
	QPalette hintPalette = hint->palette();
	hintPalette.setColor( QPalette::WindowText, QColor( 124, 136, 148 ) );
	hint->setPalette( hintPalette );

	setFixedSize( FallbackWidth, FallbackHeight );

	updateFileLabel();
	updateStatusLabel();
}




void SfizzView::adaptWindowSize()
{
	if( auto * window = instrumentTrackWindow() )
	{
		window->adjustSize();
	}
}




void SfizzView::fileChanged()
{
	// A new file may come with a different view, which can have another size
	rebuild();
}




void SfizzView::openSfzFile()
{
	if( m_sfizz == nullptr )
	{
		return;
	}

	QString directory;
	if( !m_sfizz->sfzFile().isEmpty() )
	{
		directory = QFileInfo( m_sfizz->sfzFile() ).absolutePath();
	}

	const QString file = FileDialog::getOpenFileName( this,
			tr( "Open SFZ file" ), directory,
			tr( "SFZ instruments (*.sfz);;All files (*)" ) );

	if( !file.isEmpty() )
	{
		m_sfizz->loadFile( file );
	}
}




void SfizzView::contextMenuEvent( QContextMenuEvent * event )
{
	QMenu menu( this );
	QAction * open = menu.addAction( tr( "Open SFZ file..." ) );
	connect( open, &QAction::triggered, this, &SfizzView::openSfzFile );

	QAction * info = menu.addAction( tr( "Engine info..." ) );
	connect( info, &QAction::triggered, this, [this] {
		if( m_sfizz != nullptr )
		{
			QMessageBox::information( this, tr( "SFZ engine info" ),
					m_sfizz->engineInfo() );
		}
	} );

	menu.exec( event->globalPos() );
}




void SfizzView::updateFileLabel()
{
	if( m_sfizz == nullptr || m_fileLabel == nullptr )
	{
		return;
	}

	const QString path = m_sfizz->sfzFile();
	QString text = tr( "(no file loaded)" );

	if( !path.isEmpty() )
	{
		text = QFontMetrics( m_fileLabel->font() ).elidedText(
				QFileInfo( path ).fileName(), Qt::ElideMiddle,
				m_fileLabel->width() );
	}

	m_fileLabel->setText( text );
	m_fileLabel->setToolTip( path );
}




void SfizzView::updateStatusLabel()
{
	if( m_sfizz == nullptr )
	{
		return;
	}

	if( m_uiView != nullptr )
	{
		if( m_sfizz->statusIsError() )
		{
			m_uiView->setOverlay( m_sfizz->statusText(), true );
		}
		else
		{
			m_uiView->setOverlay( QString() );
		}
		return;
	}

	if( m_statusLabel == nullptr )
	{
		return;
	}

	const QString status = m_sfizz->statusText();
	m_statusLabel->setText( QFontMetrics( m_statusLabel->font() ).elidedText(
				status, Qt::ElideRight, m_statusLabel->width() ) );
	m_statusLabel->setToolTip( status );

	QPalette pal = m_statusLabel->palette();
	pal.setColor( QPalette::WindowText,
			m_sfizz->statusIsError()
				? QColor( 226, 116, 116 )
				: QColor( 164, 178, 190 ) );
	m_statusLabel->setPalette( pal );
}

} // namespace lmms::gui
