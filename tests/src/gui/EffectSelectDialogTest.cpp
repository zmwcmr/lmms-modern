#include <QApplication>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QtTest>

#include "EffectSelectDialog.h"
#include "Engine.h"

using namespace lmms::gui;

class EffectSelectDialogTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		lmms::Engine::init(true);
	}

	void cleanupTestCase()
	{
		lmms::Engine::destroy();
	}

	void listHasAccessibleName()
	{
		EffectSelectDialog dialog(nullptr);
		auto* list = dialog.findChild<QTableView*>();
		QVERIFY(list);
		QVERIFY(!list->accessibleName().isEmpty());
		QVERIFY(!list->accessibleDescription().isEmpty());
	}
};

QTEST_MAIN(EffectSelectDialogTest)
#include "EffectSelectDialogTest.moc"
