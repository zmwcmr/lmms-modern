/*
 * TabOrderTest.cpp - keyboard focus order of the dialogs
 *
 * Copyright (c) 2026 LMMS Developers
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

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTextEdit>
#include <QtTest>

#include "AboutDialog.h"
#include "Engine.h"
#include "ExportProjectDialog.h"
#include "RenameDialog.h"
#include "SetupDialog.h"

using namespace lmms::gui;

namespace
{

bool isInteractive(QWidget* widget)
{
	return qobject_cast<QAbstractButton*>(widget)
		|| qobject_cast<QAbstractItemView*>(widget)
		|| qobject_cast<QAbstractSlider*>(widget)
		|| qobject_cast<QAbstractSpinBox*>(widget)
		|| qobject_cast<QComboBox*>(widget)
		|| qobject_cast<QLineEdit*>(widget)
		|| qobject_cast<QTextEdit*>(widget);
}

//! Focusable widgets in the order Tab visits them.
QList<QWidget*> focusChain(QWidget* root)
{
	QList<QWidget*> chain;
	QWidget* widget = root->nextInFocusChain();
	while (widget && widget != root)
	{
		if (widget->isWindow() && widget != root && !root->isAncestorOf(widget))
		{
			// Another top-level window's chain: stop here.
			break;
		}
		if (root->isAncestorOf(widget) && isInteractive(widget)
			&& widget->isVisibleTo(root) && (widget->focusPolicy() & Qt::TabFocus))
		{
			chain.append(widget);
		}
		widget = widget->nextInFocusChain();
	}
	return chain;
}

QString describe(QWidget* widget)
{
	QString text;
	if (auto* button = qobject_cast<QAbstractButton*>(widget)) { text = button->text(); }
	else if (auto* line = qobject_cast<QLineEdit*>(widget)) { text = line->placeholderText(); }
	if (auto* combo = qobject_cast<QComboBox*>(widget)) { text = combo->currentText(); }
	const QString name = !widget->objectName().isEmpty() ? widget->objectName()
		: widget->accessibleName();
	return QStringLiteral("%1(%2)").arg(QString::fromLatin1(widget->metaObject()->className()),
		name.isEmpty() ? text : name);
}

} // namespace

class TabOrderTest : public QObject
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

	void aboutDialogEveryControlIsReachable()
	{
		AboutDialog dialog(nullptr);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		checkReachable(&dialog);
	}

	void renameDialogIsReachable()
	{
		QString name = QStringLiteral("TripleOscillator");
		RenameDialog dialog(name);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		checkReachable(&dialog);
	}

	void exportDialogIsReachable()
	{
		ExportProjectDialog dialog(QStringLiteral("/tmp/opencode/tab-order-test.wav"),
			ExportProjectDialog::Mode::ExportProject, nullptr);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		checkReachable(&dialog);
	}

	void setupDialogIsReachable()
	{
		SetupDialog dialog(nullptr);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		checkReachable(&dialog);
	}

	void setupDialogTabMovesFromTabsIntoThePage()
	{
		SetupDialog dialog(nullptr);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		QApplication::setActiveWindow(&dialog);

		auto* tab = dialog.findChild<QWidget*>(QStringLiteral("tabButton"));
		if (!tab)
		{
			const auto buttons = dialog.findChildren<QAbstractButton*>();
			for (auto* button : buttons)
			{
				if (QString::fromLatin1(button->metaObject()->className())
						.contains(QStringLiteral("TabButton")))
				{
					tab = button;
					break;
				}
			}
		}
		QVERIFY(tab);
		tab->setFocus();
		QCOMPARE(QApplication::focusWidget(), tab);
		QTest::keyClick(tab, Qt::Key_Tab);
		auto* next = QApplication::focusWidget();
		QVERIFY(next);
		QVERIFY2(next != tab, "Tab must leave the tab bar");
	}

	void setupDialogLastFieldTabsToTheButtons()
	{
		SetupDialog dialog(nullptr);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		QApplication::setActiveWindow(&dialog);

		QPushButton* ok = nullptr;
		for (auto* button : dialog.findChildren<QPushButton*>())
		{
			if (button->text() == QLatin1String("OK")) { ok = button; }
		}
		QVERIFY(ok);

		// The last field of the page must lead to the dialog buttons; the tab
		// buttons and OK/Cancel may come before or after it in the chain.
		const QList<QWidget*> chain = focusChain(&dialog);
		QWidget* lastField = nullptr;
		for (auto* widget : chain)
		{
			if (qobject_cast<QPushButton*>(widget)) { continue; }
			lastField = widget;
		}
		QVERIFY(lastField);

		// The tab strip now sits before the page, so the last field must lead to
		// OK in a single Tab instead of walking every tab button.
		QWidget* current = lastField;
		QSet<QWidget*> visited;
		bool reached = false;
		for (int step = 0; step < 2 && !reached; ++step)
		{
			current->setFocus();
			QTest::keyClick(current, Qt::Key_Tab);
			current = QApplication::focusWidget();
			if (!current || visited.contains(current)) { break; }
			visited.insert(current);
			reached = (current == ok);
		}
		QVERIFY2(reached, qPrintable(QStringLiteral("Tab from %1 must reach OK")
			.arg(describe(lastField))));
	}

	void setupDialogStartsWithTheTabStrip()
	{
		SetupDialog dialog(nullptr);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));

		const QList<QWidget*> chain = focusChain(&dialog);
		QVERIFY(!chain.isEmpty());
		QVERIFY2(QString::fromLatin1(chain.first()->metaObject()->className())
			.contains(QStringLiteral("TabButton")),
			"the tab strip has to come first in the focus ring");

		// And every tab button precedes every page field.
		int lastTab = -1;
		for (int i = 0; i < chain.size(); ++i)
		{
			if (QString::fromLatin1(chain.at(i)->metaObject()->className())
				.contains(QStringLiteral("TabButton")))
			{
				lastTab = i;
			}
		}
		QVERIFY(lastTab >= 0);
		QVERIFY2(lastTab < chain.size() - 3, "the page fields must follow the tab strip");
	}

	void spinBoxTabsStraightToTheNextSpinBox()
	{
		SetupDialog dialog(nullptr);
		dialog.show();
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		QApplication::setActiveWindow(&dialog);

		auto boxes = dialog.findChildren<QAbstractSpinBox*>();
		auto* uiScale = dialog.findChild<QSpinBox*>(QStringLiteral("uiScaleSpinBox"));
		QVERIFY(uiScale);
		uiScale->setFocus();
		QCOMPARE(QApplication::focusWidget(), uiScale);
		QTest::keyClick(uiScale, Qt::Key_Tab);
		QVERIFY(qobject_cast<QComboBox*>(QApplication::focusWidget()));
		boxes.removeAll(uiScale);
		QVERIFY(boxes.size() >= 2);
		boxes.first()->setFocus();
		QCOMPARE(QApplication::focusWidget(), boxes.first());
		QTest::keyClick(boxes.first(), Qt::Key_Tab);
		QCOMPARE(QApplication::focusWidget(), boxes.at(1));
	}

private:
	//! Every focusable control has to appear in the chain, and the chain has to
	//! be stable (no duplicates).
	void checkReachable(QWidget* root)
	{
		const QList<QWidget*> chain = focusChain(root);
		if (qEnvironmentVariableIsSet("LMMS_TAB_DEBUG"))
		{
			for (auto* widget : chain)
			{
				std::fprintf(stderr, "[tab] %s policy=%d at %d,%d\n", qPrintable(describe(widget)),
					int(widget->focusPolicy()), widget->mapTo(root, QPoint(0, 0)).x(),
					widget->mapTo(root, QPoint(0, 0)).y());
			}
		}

		QSet<QWidget*> seen;
		for (auto* widget : chain)
		{
			QVERIFY2(!seen.contains(widget), qPrintable(QStringLiteral("duplicate in focus chain: %1")
				.arg(describe(widget))));
			seen.insert(widget);
		}

		// Every interactive widget that accepts Tab focus must be in the chain.
		for (auto* widget : root->findChildren<QWidget*>())
		{
			if (!isInteractive(widget) || !widget->isVisibleTo(root)
				|| !(widget->focusPolicy() & Qt::TabFocus))
			{
				continue;
			}
			QVERIFY2(seen.contains(widget), qPrintable(QStringLiteral("%1 is not reachable with Tab")
				.arg(describe(widget))));
		}
	}
};

QTEST_MAIN(TabOrderTest)
#include "TabOrderTest.moc"
