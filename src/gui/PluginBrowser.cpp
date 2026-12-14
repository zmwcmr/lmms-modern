/*
 * PluginBrowser.cpp - implementation of the plugin-browser
 *
 * Copyright (c) 2005-2009 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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

#include "PluginBrowser.h"

#include "ClapScan.h"
#include "PluginScanNotifier.h"
#include "PluginScanManagerDialog.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QTreeWidget>

#include "embed.h"
#include "CompactItemDelegate.h"
#include "FontHelper.h"
#include "Engine.h"
#include "InstrumentTrack.h"
#include "Song.h"
#include "StringPairDrag.h"
#include "TrackContainerView.h"
#include "PluginFactory.h"
#include "PluginCatalog.h"

#include <algorithm>

namespace lmms::gui
{

namespace
{
constexpr int rootIconRole = Qt::UserRole + 10;

class PluginItem : public QTreeWidgetItem
{
public:
	explicit PluginItem(const PluginKey& key) : m_key(key)
	{
		setText(0, key.displayName());
		setIcon(0, key.logo()->pixmap());
		setToolTip(0, key.desc->subPluginFeatures
			? key.description()
			: PluginBrowser::tr(key.desc->description));
		setFlags(flags() | Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsDragEnabled);
	}

	const PluginKey& pluginKey() const { return m_key; }
	PluginKey& pluginKey() { return m_key; }

private:
	PluginKey m_key;
};


class PluginBrowserTree : public QTreeWidget
{
public:
	explicit PluginBrowserTree(QWidget* parent) : QTreeWidget(parent)
	{
		setObjectName(QStringLiteral("pluginBrowserTree"));
		setMouseTracking(true);
		setUniformRowHeights(true);
		setIconSize(QSize(icon::Small, icon::Small));
		setTextElideMode(Qt::ElideMiddle);
		setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		setItemDelegate(new CompactItemDelegate(this));
		connect(this, &QTreeWidget::itemExpanded, this, [](QTreeWidgetItem* item) {
			const auto custom = item->data(0, rootIconRole).toString();
			item->setIcon(0, embed::getIconPixmap(custom.isEmpty()
				? std::string_view("folder_opened")
				: std::string_view(custom.toUtf8().constData())));
		});
		connect(this, &QTreeWidget::itemCollapsed, this, [](QTreeWidgetItem* item) {
			const auto custom = item->data(0, rootIconRole).toString();
			item->setIcon(0, embed::getIconPixmap(custom.isEmpty()
				? std::string_view("folder")
				: std::string_view(custom.toUtf8().constData())));
		});
	}

protected:
	void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override
	{
		if (!rootIsDecorated() || !index.isValid() || !model()->hasChildren(index)) { return; }
		CompactItemDelegate::paintBranch(*painter, rect, indentation(), isExpanded(index) ? 90.0 : 0.0,
			*this, m_mousePos);
	}

	void mousePressEvent(QMouseEvent* event) override
	{
		QTreeWidget::mousePressEvent(event);
		m_pressItem = nullptr;
		if (event->button() == Qt::LeftButton)
		{
			m_pressPos = event->pos();
			m_pressItem = dynamic_cast<PluginItem*>(itemAt(event->pos()));
		}
	}

	void mouseMoveEvent(QMouseEvent* event) override
	{
		m_mousePos = event->pos();
		viewport()->update();
		if (m_pressItem && (event->buttons() & Qt::LeftButton)
			&& (event->pos() - m_pressPos).manhattanLength() >= QApplication::startDragDistance())
		{
			auto* item = m_pressItem;
			m_pressItem = nullptr;
			auto& key = item->pluginKey();
			Engine::setDndPluginKey(&key);
			PluginCatalog::recordRecent(key);
			new StringPairDrag(QStringLiteral("instrument"),
				QString::fromUtf8(key.desc->name), key.logo()->pixmap(), this);
			event->accept();
			return;
		}
		QTreeWidget::mouseMoveEvent(event);
	}

	void mouseDoubleClickEvent(QMouseEvent* event) override
	{
		if (event->button() == Qt::LeftButton)
		{
			const QModelIndex index = indexAt(QPoint(viewport()->width() - 1, event->pos().y()));
			if (index.isValid() && model()->hasChildren(index))
			{
				const QRect itemRect = visualRect(index);
				const QPointF arrowCenter(itemRect.left() - indentation() / 2.0, itemRect.center().y());
				if (QRectF(arrowCenter.x() - 8.0, arrowCenter.y() - 8.0, 16.0, 16.0).contains(QPointF(event->pos())))
				{
					setExpanded(index, !isExpanded(index));
					event->accept();
					return;
				}
			}
		}
		QTreeWidget::mouseDoubleClickEvent(event);
	}

	void mouseReleaseEvent(QMouseEvent* event) override
	{
		m_pressItem = nullptr;
		QTreeWidget::mouseReleaseEvent(event);
	}

	void leaveEvent(QEvent* event) override
	{
		m_mousePos = QPoint(-1, -1);
		viewport()->update();
		QTreeWidget::leaveEvent(event);
	}

	bool viewportEvent(QEvent* event) override
	{
		if (event->type() == QEvent::Leave)
		{
			m_mousePos = QPoint(-1, -1);
			viewport()->update();
		}
		return QTreeWidget::viewportEvent(event);
	}

private:
	QPoint m_pressPos;
	QPoint m_mousePos{-1, -1};
	PluginItem* m_pressItem = nullptr;
};
}

PluginBrowser::PluginBrowser( QWidget * _parent ) :
	SideBarWidget( tr( "Instrument plugins" ),
				embed::getIconPixmap( "plugins" ).transformed( QTransform().rotate( 90 ) ), _parent )
{
	setWindowTitle( tr( "Instrument browser" ) );
	m_view = new QWidget( contentParent() );
	//m_view->setFrameShape( QFrame::NoFrame );

	addContentWidget( m_view );

	auto view_layout = new QVBoxLayout(m_view);
	view_layout->setContentsMargins(5, 5, 5, 5);
	view_layout->setSpacing( 5 );


	auto hint = new QLabel( tr( "Drag an instrument "
					"into either the Song Editor, the "
					"Pattern Editor or an "
					"existing instrument track." ),
								m_view );
	hint->setWordWrap( true );
	hint->setFont(bodyFont(hint->font()));

	m_searchBar = new QLineEdit(m_view);
	m_searchBar->setFont(bodyFont(m_searchBar->font()));
	m_searchBar->setPlaceholderText(tr("Search"));
	m_searchBar->setMaxLength(64);
	m_searchBar->setClearButtonEnabled(true);
	m_searchBar->addAction(embed::getIconPixmap("zoom"), QLineEdit::LeadingPosition);

	m_descTree = new PluginBrowserTree(m_view);
	m_descTree->setFont(bodyFont(m_descTree->font()));
	m_descTree->setColumnCount( 1 );
	m_descTree->header()->setVisible( false );
	m_descTree->setIndentation(20);
	m_descTree->setSelectionMode( QAbstractItemView::SingleSelection );
	m_descTree->setSelectionBehavior( QAbstractItemView::SelectRows );
	m_descTree->setContextMenuPolicy( Qt::CustomContextMenu );

	connect( m_searchBar, SIGNAL( textEdited( const QString& ) ),
			this, SLOT( onFilterChanged( const QString& ) ) );

	connect(&ClapScanner::instance(), &ClapScanner::scanFinished, this,
		[this](int) { reloadPlugins(); });
	connect(&PluginScanNotifier::instance(), &PluginScanNotifier::scanFinished,
		this, [this](int) { reloadPlugins(); });

	connect( m_descTree, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
		auto* item = dynamic_cast<PluginItem*>(m_descTree->itemAt(pos));
		if (!item) { return; }

		const auto key = item->pluginKey();
		QMenu menu(m_descTree);
		menu.addAction(tr("Send to new instrument track"),
			[this, key] { openInNewInstrumentTrack(key); });
		const bool favorite = PluginCatalog::isFavorite(key);
		menu.addAction(favorite ? tr("Remove from favorites")
			: tr("Add to favorites"), [this, key, favorite] {
				PluginCatalog::setFavorite(key, !favorite);
				reloadPlugins();
			});
		if (!PluginCatalog::recentIds().isEmpty())
		{
			menu.addAction(tr("Clear recently used"), [this] {
				PluginCatalog::clearRecent();
				reloadPlugins();
			});
		}
		if (auto* features = key.desc->subPluginFeatures; features && features->canRescan())
		{
			menu.addAction(tr("Rescan plugins"), [this, features] {
				features->rescan();
				updateScanProgress();
			});
		}
		menu.exec(m_descTree->viewport()->mapToGlobal(pos));
	});

	view_layout->addWidget( hint );
	view_layout->addWidget( m_searchBar );

	bool canRescan = false;
	for (const auto desc : getPluginFactory()->descriptors(Plugin::Type::Instrument))
	{
		if (desc->hidden)
		{
			continue;
		}
		if (desc->subPluginFeatures && desc->subPluginFeatures->canRescan())
		{
			canRescan = true;
			break;
		}
	}
	{
		auto* scanButton = new QPushButton(tr("Scan manager..."), m_view);
		scanButton->setProperty("lmmsRole", "action");
		scanButton->setProperty("lmmsSize", "regular");
		scanButton->setFont(bodyFont(scanButton->font()));
		scanButton->setToolTip(tr("Review, disable or clear cached plugin scans"));
		connect(scanButton, &QPushButton::clicked, this, [this] {
			PluginScanManagerDialog dialog(this);
			dialog.exec();
			rescanPlugins();
		});
		view_layout->addWidget(scanButton);
	}
	if (canRescan)
	{
		auto* rescanButton = new QPushButton(tr("Rescan plugins"), m_view);
		rescanButton->setProperty("lmmsRole", "action");
		rescanButton->setProperty("lmmsSize", "regular");
		rescanButton->setFont(bodyFont(rescanButton->font()));
		rescanButton->setToolTip(tr("Scan for newly installed VST plugins"));
		connect(rescanButton, &QPushButton::clicked,
			this, &PluginBrowser::rescanPlugins);
		view_layout->addWidget(rescanButton);
	}

	auto* scanProgressRow = new QHBoxLayout();
	m_scanLabel = new QLabel(m_view);
	m_scanLabel->setWordWrap(true);
	m_scanLabel->setFont(bodyFont(m_scanLabel->font()));
	scanProgressRow->addWidget(m_scanLabel, 1);
	m_scanProgress = new QProgressBar(m_view);
	m_scanProgress->setTextVisible(false);
	m_scanProgress->setMinimumWidth(90);
	scanProgressRow->addWidget(m_scanProgress);
	m_cancelScanButton = new QPushButton(tr("Cancel"), m_view);
	m_cancelScanButton->setToolTip(tr(
		"Stop scanning and keep the plugins checked so far"));
	scanProgressRow->addWidget(m_cancelScanButton);
	view_layout->addLayout(scanProgressRow);
	connect(m_cancelScanButton, &QPushButton::clicked, this,
		&PluginBrowser::cancelScans);
	connect(&PluginScanNotifier::instance(),
		&PluginScanNotifier::scanProgressChanged, this,
		[this](int) { updateScanProgress(); });

	view_layout->addWidget( m_descTree );

	// Add plugins to the tree
	addPlugins();
	updateScanProgress();

	// Resize
	m_descTree->header()->setStretchLastSection(true);
	m_descTree->header()->setSectionResizeMode(QHeaderView::Stretch);

	// Hide empty roots
	updateRootVisibilities();
}


void PluginBrowser::updateRootVisibility( int rootIndex )
{
	QTreeWidgetItem * root = m_descTree->topLevelItem( rootIndex );
	if (!root) { return; }

	bool hasVisibleChild = false;
	for (int i = 0; i < root->childCount(); ++i)
	{
		if (!root->child(i)->isHidden())
		{
			hasVisibleChild = true;
			break;
		}
	}
	root->setHidden(!hasVisibleChild);
}


void PluginBrowser::updateRootVisibilities()
{
	int rootCount = m_descTree->topLevelItemCount();
	for (int rootIndex = 0; rootIndex < rootCount; ++rootIndex)
	{
		updateRootVisibility( rootIndex );
	}
}


void PluginBrowser::rescanPlugins()
{
	for (const auto type : {Plugin::Type::Instrument, Plugin::Type::Effect})
	{
		for (const auto desc : getPluginFactory()->descriptors(type))
		{
			if (desc->hidden)
			{
				continue;
			}
			if (auto* features = desc->subPluginFeatures;
				features && features->canRescan())
			{
				features->rescan();
			}
		}
	}
	// Scans run on worker threads; results arrive through the notifier.
	updateScanProgress();
}




void PluginBrowser::updateScanProgress()
{
	const PluginScanFormat formats[] = {
		PluginScanFormat::Vst2, PluginScanFormat::Vst3,
		PluginScanFormat::Lv2, PluginScanFormat::Clap};
	QStringList lines;
	int done = 0;
	int total = 0;
	bool running = false;
	bool anyTotal = false;
	for (const auto format : formats)
	{
		const auto progress = PluginScanNotifier::instance().progress(format);
		if (!progress.running) { continue; }
		running = true;
		done += progress.done;
		if (progress.total > 0)
		{
			total += progress.total;
			anyTotal = true;
		}
		QString line = QStringLiteral("%1 %2/%3")
			.arg(pluginScanFormatName(format).toUpper())
			.arg(progress.done)
			.arg(progress.total > 0 ? QString::number(progress.total)
				: QStringLiteral("?"));
		if (!progress.current.isEmpty())
		{
			line += QStringLiteral(": ") + progress.current;
		}
		if (progress.cancelRequested)
		{
			line += tr(" (cancelling...)");
		}
		lines << line;
	}
	m_scanLabel->setVisible(running);
	m_scanProgress->setVisible(running);
	m_cancelScanButton->setVisible(running);
	if (!running)
	{
		return;
	}
	m_scanLabel->setText(lines.join(QLatin1Char('\n')));
	if (anyTotal && total > 0)
	{
		m_scanProgress->setRange(0, total);
		m_scanProgress->setValue(std::min(done, total));
	}
	else
	{
		m_scanProgress->setRange(0, 0);
	}
}




void PluginBrowser::cancelScans()
{
	PluginScanNotifier::instance().requestCancelAll();
}


void PluginBrowser::reloadPlugins()
{
	addPlugins();
	updateRootVisibilities();
	onFilterChanged(m_searchBar->text());
}


void PluginBrowser::onFilterChanged( const QString & filter )
{
	int rootCount = m_descTree->topLevelItemCount();
	for (int rootIndex = 0; rootIndex < rootCount; ++rootIndex)
	{
		QTreeWidgetItem * root = m_descTree->topLevelItem( rootIndex );

		int itemCount = root->childCount();
		for (int itemIndex = 0; itemIndex < itemCount; ++itemIndex)
		{
			QTreeWidgetItem * item = root->child( itemIndex );
			auto* pluginItem = dynamic_cast<PluginItem*>(item);
			if (pluginItem && pluginItem->text(0).contains(filter, Qt::CaseInsensitive))
			{
				item->setHidden( false );
			}
			else
			{
				item->setHidden( true );
			}
		}
	}
	updateRootVisibilities();
	if (!filter.isEmpty())
	{
		for (int rootIndex = 0; rootIndex < rootCount; ++rootIndex)
		{
			auto* root = m_descTree->topLevelItem(rootIndex);
			if (!root->isHidden()) { root->setExpanded(true); }
		}
	}
	m_descTree->viewport()->update();
}


void PluginBrowser::addPlugins()
{
	// Add a root node to the plugin tree with the specified `label` and return it
	const auto addRoot = [this](auto label, auto icon, bool keepIcon = false)
	{
		const auto root = new QTreeWidgetItem();
		root->setText(0, label);
		root->setIcon(0, embed::getIconPixmap(icon));
		if (keepIcon)
		{
			root->setData(0, rootIconRole,
				QString::fromLatin1(icon));
		}
		m_descTree->addTopLevelItem(root);
		return root;
	};

	// Add the plugin identified by `key` to the tree under the root node `root`
	const auto addPlugin = [](const auto& key, auto root)
	{
		root->addChild(new PluginItem(key));
	};

	// Remove any existing plugins from the tree
	m_descTree->clear();

	Plugin::Descriptor::SubPluginFeatures::KeyList allKeys;

	// Favorites and recents come first; empty roots are hidden below.
	const auto favoritesRoot = addRoot(tr("Favorites"), "star", true);
	const auto recentRoot = addRoot(tr("Recently used"),
		"project_open_recent", true);

	// Fetch and sort all instrument plugin descriptors
	auto descs = getPluginFactory()->descriptors(Plugin::Type::Instrument);
	std::sort(descs.begin(), descs.end(),
		[](auto d1, auto d2)
		{
			return qstricmp(d1->displayName, d2->displayName) < 0;
		}
	);

	// Add a root node to the tree for native LMMS plugins. The tree starts
	// collapsed; typing in the search field expands the matching roots.
	const auto lmmsRoot = addRoot("LMMS", "folder");

	// Add all of the descriptors to the tree
	for (const auto desc : descs)
	{
		if (desc->hidden)
		{
			continue;
		}
		if (desc->subPluginFeatures)
		{
			// Fetch and sort all subplugins for this plugin descriptor
			auto subPluginKeys = Plugin::Descriptor::SubPluginFeatures::KeyList{};
			desc->subPluginFeatures->listSubPluginKeys(desc, subPluginKeys);
			std::sort(subPluginKeys.begin(), subPluginKeys.end(),
				[](const auto& l, const auto& r)
				{
					return QString::compare(l.displayName(), r.displayName(), Qt::CaseInsensitive) < 0;
				}
			);
			allKeys += subPluginKeys;

			// Create a root node for this plugin and add the subplugins under it
			const auto root = addRoot(desc->displayName, "folder");
			for (const auto& key : subPluginKeys) { addPlugin(key, root); }
		}
		else
		{
			const auto key = Plugin::Descriptor::SubPluginFeatures::Key(
				desc, desc->name);
			allKeys << key;
			addPlugin(key, lmmsRoot);
		}
	}

	const auto keyForId = [&allKeys](const QString& id) -> const PluginKey* {
		for (const auto& key : allKeys)
		{
			if (PluginCatalog::keyId(key) == id) { return &key; }
		}
		return nullptr;
	};
	for (const auto& id : PluginCatalog::favoriteIds())
	{
		if (const auto* key = keyForId(id)) { addPlugin(*key, favoritesRoot); }
	}
	for (const auto& id : PluginCatalog::recentIds())
	{
		if (const auto* key = keyForId(id)) { addPlugin(*key, recentRoot); }
	}
}




void PluginBrowser::openInNewInstrumentTrack(const PluginKey& key)
{
	PluginCatalog::recordRecent(key);
	auto* trackContainer = Engine::getSong();
	auto* track = dynamic_cast<InstrumentTrack*>(Track::create(Track::Type::Instrument, trackContainer));
	auto* loader = new InstrumentLoaderThread(this, track, QString::fromUtf8(key.desc->name), key);
	loader->start();
}

} // namespace lmms::gui
