#include <QEnterEvent>
#include <QMdiArea>
#include <QMoveEvent>
#include <QPushButton>
#include <QToolButton>
#include <QtTest>

#include "ConfigManager.h"
#include "SideBar.h"
#include "SideBarWidget.h"

class TrackingWorkspace : public QMdiArea
{
public:
	int resizeCount = 0;
	int paintCount = 0;

protected:
	void resizeEvent(QResizeEvent* event) override
	{
		++resizeCount;
		QMdiArea::resizeEvent(event);
	}

	void paintEvent(QPaintEvent* event) override
	{
		++paintCount;
		QMdiArea::paintEvent(event);
	}
};

class SideBarWorkspaceTest : public QObject
{
	Q_OBJECT

private slots:
	void freezesLayoutUntilSlideFinishes()
	{
		QSplitter splitter;
		splitter.resize(520, 360);
		auto* workspace = new QMdiArea;
		auto* panel = new lmms::gui::SideBarWorkspace(&splitter, workspace);
		splitter.show();
		QCoreApplication::processEvents();
		const auto initialSize = panel->size();
		QCOMPARE(workspace->size(), initialSize);

		panel->preparePreview();
		panel->freeze();
		QVERIFY(!workspace->updatesEnabled());
		panel->resize(initialSize.width() - 120, initialSize.height());
		QCOMPARE(workspace->size(), initialSize);

		panel->thaw();
		QVERIFY(workspace->updatesEnabled());
		QCOMPARE(workspace->size(), panel->size());
	}

	void grabsUnpreparedOrStalePreviewWhenFreezing()
	{
		QSplitter splitter;
		splitter.resize(520, 360);
		auto* workspace = new TrackingWorkspace;
		auto* panel = new lmms::gui::SideBarWorkspace(&splitter, workspace);
		splitter.show();
		QCoreApplication::processEvents();

		// Without a prepared preview the snapshot is taken on the spot: freezing
		// without one would let the workspace travel with the panel's moving edge.
		panel->freeze();
		QVERIFY(!workspace->updatesEnabled());
		panel->thaw();
		QVERIFY(workspace->updatesEnabled());

		panel->preparePreview();
		const int paintsSinceCapture = workspace->paintCount;
		workspace->viewport()->update();
		QTRY_VERIFY(workspace->paintCount > paintsSinceCapture);
		// The paint invalidated the prepared snapshot, so this freezes with a
		// fresh grab as well.
		panel->freeze();
		QVERIFY(!workspace->updatesEnabled());
		panel->thaw();
		QVERIFY(workspace->updatesEnabled());
	}

	void clipsFrozenWorkspaceWithoutResizingItPerFrame()
	{
		QSplitter splitter;
		splitter.resize(520, 360);
		auto* workspace = new TrackingWorkspace;
		auto* panel = new lmms::gui::SideBarWorkspace(&splitter, workspace);
		splitter.show();
		QCoreApplication::processEvents();
		const auto initialSize = workspace->size();
		workspace->resizeCount = 0;

		panel->freeze();
		panel->resize(initialSize.width() - 40, initialSize.height());
		panel->resize(initialSize.width() - 120, initialSize.height());
		QVERIFY(!workspace->updatesEnabled());
		QCOMPARE(workspace->size(), initialSize);
		QCOMPARE(workspace->resizeCount, 0);
		panel->thaw();
		QCOMPARE(workspace->size(), panel->size());
		QCOMPARE(workspace->resizeCount, 1);
	}
};

QTEST_MAIN(SideBarWorkspaceTest)
#include "SideBarWorkspaceTest.moc"
