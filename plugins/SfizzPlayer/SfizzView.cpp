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
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QGridLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPointer>
#include <QPushButton>
#include <QTimer>

#include "ConfigManager.h"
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
	// sfizz remembers the modification time of the SFZ file and its includes,
	// so an edited instrument can follow the file on disk.
	m_reloadTimer = new QTimer( this );
	m_reloadTimer->setInterval( 2000 );
	connect( m_reloadTimer, &QTimer::timeout, this, [this] {
		if( m_sfizz != nullptr && m_sfizz->needsReload() )
		{
			m_sfizz->reloadFile();
		}
	} );
	m_reloadTimer->start();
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
	rememberRecentFile();
}




void SfizzView::clearPanel()
{
	const auto children = findChildren<QWidget *>( QString(), Qt::FindDirectChildrenOnly );
	for( QWidget * child : children )
	{
		// The panel is rebuilt from signals, and a context menu is a child of
		// this widget, so deleting immediately could free the widget which is
		// still handling the event.
		child->hide();
		child->deleteLater();
	}

	m_fileLabel = nullptr;
	m_statusLabel = nullptr;
	m_bendLabel = nullptr;
	m_openButton = nullptr;
	m_gainKnob = nullptr;
	m_voicesKnob = nullptr;
	m_uiView = nullptr;
	m_programCombo = nullptr;
	m_missingNotified.clear();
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
	// The panel may be built after the file finished loading, so the current
	// status (and the missing sample notice) has to be shown once here.
	updateStatusLabel();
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

	// The drawn knobs follow automation and MIDI controllers as well
	for( int cc = 0; cc < 128; ++cc )
	{
		if( FloatModel * model = m_sfizz->controlModel( cc ) )
		{
			connect( model, &AutomatableModel::dataChanged, m_uiView,
					[m_sfizz = m_sfizz, view = m_uiView, cc] {
						if( FloatModel * current = m_sfizz->controlModel( cc ) )
						{
							view->setValue( cc, qRound( current->value() ) );
						}
					} );
		}
	}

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

	m_bendLabel = new QLabel( this );
	m_bendLabel->setGeometry( 14, 208, 222, 16 );
	m_bendLabel->setAlignment( Qt::AlignHCenter | Qt::AlignVCenter );
	QFont bendFont = m_bendLabel->font();
	if( bendFont.pointSizeF() > 0 )
	{
		bendFont.setPointSizeF( bendFont.pointSizeF() * 0.85 );
	}
	m_bendLabel->setFont( bendFont );
	m_bendLabel->setToolTip( tr( "Largest pitch bend the loaded file "
			"can produce; the project pitch range is scaled to it" ) );

	setFixedSize( FallbackWidth, FallbackHeight );

	updateFileLabel();
	updateStatusLabel();
}




void SfizzView::openParametersDialog()
{
	if( m_sfizz == nullptr )
	{
		return;
	}

	const QHash<int, QString> labels = m_sfizz->controlLabels();
	if( labels.isEmpty() )
	{
		QMessageBox::information( this, tr( "SFZ parameters" ),
				tr( "The loaded SFZ file does not label any MIDI CC." ) );
		return;
	}

	if( m_parametersDialog != nullptr )
	{
		m_parametersDialog->close();
	}

	auto * dialog = new QDialog( this );
	dialog->setAttribute( Qt::WA_DeleteOnClose );
	dialog->setWindowTitle( tr( "SFZ parameters" ) );

	auto * grid = new QGridLayout( dialog );
	grid->setContentsMargins( 8, 8, 8, 8 );
	grid->setHorizontalSpacing( 6 );
	grid->setVerticalSpacing( 2 );

	QList<int> ccs = labels.keys();
	std::sort( ccs.begin(), ccs.end() );

	constexpr int columns = 4;
	for( int index = 0; index < ccs.size(); ++index )
	{
		const int cc = ccs.at( index );
		const int column = index % columns;
		const int row = index / columns;

		Knob * knob = new Knob( KnobType::Bright26, dialog );
		knob->setModel( m_sfizz->controlModel( cc ) );
		knob->setToolTip( tr( "MIDI CC %1: %2" ).arg( cc )
				.arg( labels.value( cc ) ) );
		grid->addWidget( knob, row * 2, column, Qt::AlignHCenter );

		auto * name = new QLabel( labels.value( cc ), dialog );
		name->setAlignment( Qt::AlignHCenter | Qt::AlignTop );
		name->setToolTip( tr( "MIDI CC %1" ).arg( cc ) );
		QFont font = name->font();
		if( font.pointSizeF() > 0 )
		{
			font.setPointSizeF( font.pointSizeF() * 0.8 );
		}
		name->setFont( font );
		grid->addWidget( name, row * 2 + 1, column );
	}

	m_parametersDialog = dialog;
	dialog->show();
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
	// A different file brings different labels and CC models, so the open
	// parameter window would keep showing the previous instrument
	if( m_parametersDialog != nullptr )
	{
		m_parametersDialog->close();
	}

	rememberRecentFile();
	// A new file may come with a different view, which can have another size
	rebuild();
}




void SfizzView::rememberRecentFile()
{
	if( m_sfizz == nullptr || m_sfizz->sfzFile().isEmpty() )
	{
		return;
	}

	const QString file = m_sfizz->sfzFile();
	ConfigManager * config = ConfigManager::inst();
	config->setValue( "sfizzplayer", "lastdir",
			QFileInfo( file ).absolutePath() );

	// Unit separator: cannot appear in a path
	const QChar separator( QChar::fromLatin1( '\x1f' ) );
	QStringList recent = config->value( "sfizzplayer", "recent", "" )
			.split( separator, Qt::SkipEmptyParts );
	recent.removeAll( file );
	recent.prepend( file );
	while( recent.size() > 8 ) { recent.removeLast(); }
	config->setValue( "sfizzplayer", "recent", recent.join( separator ) );
}




void SfizzView::openPerformanceDialog()
{
	if( m_sfizz == nullptr )
	{
		return;
	}

	QDialog dialog( this );
	dialog.setWindowTitle( tr( "SFZ engine settings" ) );

	auto * form = new QFormLayout( &dialog );

	auto * preload = new QSpinBox( &dialog );
	preload->setRange( 0, 4096 );
	preload->setSuffix( tr( " KB" ) );
	preload->setValue( m_sfizz->preloadKb() );
	preload->setToolTip( tr( "Audio preloaded per sample file; larger values "
			"start voices faster but use more memory. Changing it reloads "
			"the instrument." ) );
	form->addRow( tr( "Preload:" ), preload );

	auto * sampleQuality = new QSpinBox( &dialog );
	sampleQuality->setRange( 0, 10 );
	sampleQuality->setValue( m_sfizz->sampleQuality() );
	sampleQuality->setToolTip( tr( "Resampling quality for files without a "
			"sample_quality opcode" ) );
	form->addRow( tr( "Sample quality:" ), sampleQuality );

	auto * oscQuality = new QSpinBox( &dialog );
	oscQuality->setRange( 0, 10 );
	oscQuality->setValue( m_sfizz->oscillatorQuality() );
	oscQuality->setToolTip( tr( "Oscillator quality for files without an "
			"oscillator_quality opcode" ) );
	form->addRow( tr( "Oscillator quality:" ), oscQuality );

	auto * buttons = new QDialogButtonBox( QDialogButtonBox::Ok
			| QDialogButtonBox::Cancel, &dialog );
	form->addRow( buttons );
	QObject::connect( buttons, &QDialogButtonBox::accepted,
			&dialog, &QDialog::accept );
	QObject::connect( buttons, &QDialogButtonBox::rejected,
			&dialog, &QDialog::reject );

	if( dialog.exec() != QDialog::Accepted )
	{
		return;
	}

	// Applying can reload the file, which rebuilds this panel and deletes the
	// dialog; do it after the dialog is gone.
	const int preloadKb = preload->value();
	const int quality = sampleQuality->value();
	const int oscQualityValue = oscQuality->value();
	QTimer::singleShot( 0, this, [this, preloadKb, quality, oscQualityValue] {
		if( m_sfizz != nullptr )
		{
			m_sfizz->setPerformanceSettings( preloadKb, quality,
					oscQualityValue );
		}
	} );
}




void SfizzView::locateSamples()
{
	if( m_sfizz == nullptr )
	{
		return;
	}

	const QString start = m_sfizz->sampleRoot().isEmpty()
			? QFileInfo( m_sfizz->sfzFile() ).absolutePath()
			: m_sfizz->sampleRoot();
	const QString dir = FileDialog::getExistingDirectory( this,
			tr( "Folder to search for the missing samples" ), start );
	if( dir.isEmpty() )
	{
		return;
	}

	m_sfizz->setSampleRoot( dir );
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
	else
	{
		directory = ConfigManager::inst()->value( "sfizzplayer", "lastdir" );
	}

	const QString file = FileDialog::getOpenFileName( this,
			tr( "Open SFZ file" ), directory,
			tr( "SFZ instruments (*.sfz);;All files (*)" ) );

	if( !file.isEmpty() )
	{
		ConfigManager::inst()->setValue( "sfizzplayer", "lastdir",
				QFileInfo( file ).absolutePath() );
		m_sfizz->loadFile( file );
	}
}




void SfizzView::contextMenuEvent( QContextMenuEvent * event )
{
	QMenu menu( this );
	QAction * open = menu.addAction( tr( "Open SFZ file..." ) );
	connect( open, &QAction::triggered, this, &SfizzView::openSfzFile );

	// Loading rebuilds this panel, so the menu has to be gone first: it is a
	// child of the view and would be deleted while it is still executing.
	QAction * reload = menu.addAction( tr( "Reload" ) );
	connect( reload, &QAction::triggered, this, [this] {
		QTimer::singleShot( 0, this, [this] {
			if( m_sfizz != nullptr ) { m_sfizz->reloadFile(); }
		} );
	} );

	if( m_sfizz != nullptr && !m_sfizz->missingSampleFiles().isEmpty() )
	{
		QAction * locate = menu.addAction( tr( "Locate missing samples..." ) );
		connect( locate, &QAction::triggered, this, [this] {
			QTimer::singleShot( 0, this, [this] { locateSamples(); } );
		} );
	}
	if( m_sfizz != nullptr && !m_sfizz->sampleRoot().isEmpty() )
	{
		QAction * forget = menu.addAction( tr( "Clear sample folder" ) );
		connect( forget, &QAction::triggered, this, [this] {
			QTimer::singleShot( 0, this, [this] {
				if( m_sfizz != nullptr ) { m_sfizz->setSampleRoot( QString() ); }
			} );
		} );
	}

	if( m_sfizz != nullptr && !m_sfizz->keyswitchLabels().isEmpty() )
	{
		const QHash<int, QString> keyswitches = m_sfizz->keyswitchLabels();
		QMenu * articulationMenu = menu.addMenu( tr( "Articulation" ) );

		QAction * fileDefault = articulationMenu->addAction( tr( "File default" ) );
		fileDefault->setCheckable( true );
		fileDefault->setChecked( m_sfizz->articulation() < 0 );
		connect( fileDefault, &QAction::triggered, this, [this] {
			if( m_sfizz != nullptr ) { m_sfizz->setArticulation( -1 ); }
		} );

		QList<int> keys = keyswitches.keys();
		std::sort( keys.begin(), keys.end() );
		for( int key : keys )
		{
			QAction * action = articulationMenu->addAction(
					tr( "%1 (key %2)" ).arg( keyswitches.value( key ) ).arg( key ) );
			action->setCheckable( true );
			action->setChecked( m_sfizz->articulation() == key );
			connect( action, &QAction::triggered, this, [this, key] {
				if( m_sfizz != nullptr ) { m_sfizz->setArticulation( key ); }
			} );
		}
		menu.addSeparator();
	}

	QAction * parameters = menu.addAction( tr( "Parameters..." ) );
	connect( parameters, &QAction::triggered, this, [this] {
		QTimer::singleShot( 0, this, [this] { openParametersDialog(); } );
	} );

	QAction * performance = menu.addAction( tr( "Performance..." ) );
	connect( performance, &QAction::triggered,
			this, &SfizzView::openPerformanceDialog );

	const QChar separator( QChar::fromLatin1( '\x1f' ) );
	const QStringList recent = ConfigManager::inst()->value(
			"sfizzplayer", "recent", "" ).split( separator,
				Qt::SkipEmptyParts );
	if( !recent.isEmpty() )
	{
		QMenu * recentMenu = menu.addMenu( tr( "Recent SFZ files" ) );
		for( const QString & file : recent )
		{
			QAction * action = recentMenu->addAction(
					QFontMetrics( recentMenu->font() ).elidedText(
						QFileInfo( file ).fileName(), Qt::ElideMiddle,
						320 ) );
			action->setToolTip( file );
			connect( action, &QAction::triggered, this, [this, file] {
				// The panel is rebuilt (and the menu deleted) on load
				QTimer::singleShot( 0, this, [this, file] {
					if( m_sfizz != nullptr ) { m_sfizz->loadFile( file ); }
				} );
			} );
		}
	}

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




QString SfizzView::missingNotice() const
{
	if( m_sfizz == nullptr ) { return QString(); }

	const int samples = m_sfizz->missingSampleFiles().size();
	const int includes = m_sfizz->missingIncludeFiles().size();
	QStringList parts;
	if( samples > 0 )
	{
		parts << tr( "%1 sample file(s)" ).arg( samples );
	}
	if( includes > 0 )
	{
		parts << tr( "%1 include file(s)" ).arg( includes );
	}
	if( parts.isEmpty() ) { return QString(); }

	return tr( "%1 missing\n(see Engine info)" )
			.arg( parts.join( tr( " and " ) ) );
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
		else if( m_sfizz->missingSampleFiles().isEmpty()
				&& m_sfizz->missingIncludeFiles().isEmpty() )
		{
			m_uiView->setOverlay( QString() );
		}
		else
		{
			// A partially broken library loads "fine", so say once that some
			// notes will stay silent; the full list is in the engine info.
			const QString notice = missingNotice();
			if( m_missingNotified != notice )
			{
				m_missingNotified = notice;
				SfzUiView * const view = m_uiView;
				view->setOverlay( notice, false );
				QTimer::singleShot( 6000, this, [this, view, notice] {
					if( m_uiView == view && m_sfizz != nullptr
							&& !m_sfizz->statusIsError()
							&& missingNotice() == notice )
					{
						view->setOverlay( QString() );
					}
				} );
			}
		}
		return;
	}

	if( m_statusLabel == nullptr )
	{
		return;
	}

	const QString status = m_sfizz->statusText();
	const QString elided = QFontMetrics( m_statusLabel->font() ).elidedText(
				status, Qt::ElideRight, m_statusLabel->width() );

	const QStringList missing = m_sfizz->missingSampleFiles()
			+ m_sfizz->missingIncludeFiles();
	QString tip = status;
	if( !missing.isEmpty() )
	{
		tip += QLatin1Char( '\n' );
		tip += missing.mid( 0, 8 ).join( QLatin1Char( '\n' ) );
	}
	m_statusLabel->setToolTip( tip );

	// LMMS installs a global stylesheet, so palettes do not colour QLabels
	const char * colour = m_sfizz->statusIsError() ? "#e27474"
			: ( missing.isEmpty() ? "#a4b2be" : "#e8ba6e" );
	m_statusLabel->setText( QStringLiteral( "<span style=\"color:%1\">%2</span>" )
			.arg( QLatin1String( colour ), elided.toHtmlEscaped() ) );

	if( m_bendLabel != nullptr )
	{
		const int up = m_sfizz->bendUpCents();
		const int down = m_sfizz->bendDownCents();
		const QString text = m_sfizz->sfzFile().isEmpty()
				? QString()
				: ( up == down
					? tr( "Pitch bend: \u00b1%1 cents" ).arg( up )
					: tr( "Pitch bend: -%1 / +%2 cents" )
							.arg( down ).arg( up ) );
		m_bendLabel->setText( text.isEmpty() ? text
				: QStringLiteral( "<span style=\"color:#7c8894\">%1</span>" )
						.arg( text.toHtmlEscaped() ) );
	}
}

} // namespace lmms::gui
