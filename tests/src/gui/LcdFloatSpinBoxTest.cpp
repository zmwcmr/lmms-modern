#include <QLabel>
#include <QDir>
#include <QHoverEvent>
#include <QtTest>

#include "Engine.h"
#include "InlineValueEditor.h"
#include "LcdFloatSpinBox.h"
#include "LcdSpinBox.h"
#include "LmmsPalette.h"
#include "LmmsStyle.h"

using lmms::FloatModel;
using lmms::gui::InlineValueEditor;
using lmms::gui::LcdFloatSpinBox;
using lmms::gui::LmmsPalette;
using lmms::gui::LmmsStyle;

class LcdFloatSpinBoxTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		const auto theme = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../../data/themes/default");
		QDir::setSearchPaths("resources", {theme});
		QDir::setSearchPaths("artwork", {theme});
		lmms::Engine::init(true);
		m_style = new LmmsStyle;
		QApplication::setStyle(m_style);
		m_palette = new LmmsPalette(nullptr, m_style);
		QApplication::setPalette(m_palette->palette());
	}
	void cleanupTestCase() { lmms::Engine::destroy(); }

	void editsFloatValueInPlace()
	{
		FloatModel model{440.f, 100.f, 1000.f, 0.1f};
		LcdFloatSpinBox spin{4, 3, QStringLiteral("test")};
		spin.setModel(&model);
		spin.resize(240, 80);
		spin.show();
		QCoreApplication::processEvents();

		QTest::mouseDClick(&spin, Qt::LeftButton, Qt::NoModifier, spin.rect().center());

		auto* editor = spin.findChild<InlineValueEditor*>();
		QVERIFY(editor);
		QCOMPARE(editor->text(), QStringLiteral("440.000"));

		auto* hint = spin.findChild<QLabel*>(QStringLiteral("inlineValueEditorHint"));
		QVERIFY(hint);
		QCOMPARE(hint->text(), InlineValueEditor::rangeHint(100.f, 1000.f));

		editor->setText(QStringLiteral("442.5"));
		QTest::keyClick(editor, Qt::Key_Return);
		QCOMPARE(model.value(), 442.5f);
		QTRY_VERIFY(!spin.findChild<InlineValueEditor*>());
	}

	void numericControlsHighlightOnlyTheValueArea()
	{
		lmms::IntModel intModel{12, 0, 100};
		lmms::gui::LcdSpinBox integer{3, nullptr};
		integer.setModel(&intModel);
		integer.setLabel("VALUE");
		integer.show();
		QCoreApplication::processEvents();
		sendLeave(integer);
		const auto normal = integer.grab().toImage();
		sendHover(integer, QPoint(integer.width() / 2, integer.cellHeight() / 2));
		QCOMPARE(integer.cursor().shape(), Qt::SizeVerCursor);
		QVERIFY(integer.grab().toImage() != normal);
		integer.setEnabled(false);
		const auto disabled = integer.grab().toImage();
		sendHover(integer, QPoint(integer.width() / 2, integer.cellHeight() / 2));
		QCOMPARE(integer.grab().toImage(), disabled);
		integer.setEnabled(true);
		sendHover(integer, QPoint(integer.width() / 2, integer.cellHeight() / 2));
		sendHover(integer, QPoint(integer.width() / 2, integer.height() - 1));
		QCOMPARE(integer.cursor().shape(), Qt::ArrowCursor);
		QCOMPARE(integer.grab().toImage(), normal);

		FloatModel floatModel{4.f, 0.f, 10.f, 0.1f};
		LcdFloatSpinBox floating{2, 2, QStringLiteral("test")};
		floating.setModel(&floatModel);
		floating.setLabel("VALUE");
		floating.show();
		QCoreApplication::processEvents();
		sendLeave(floating);
		const auto floatNormal = floating.grab().toImage();
		sendHover(floating, QPoint(floating.width() / 2, 3));
		QCOMPARE(floating.cursor().shape(), Qt::SizeVerCursor);
		QVERIFY(floating.grab().toImage() != floatNormal);
		sendHover(floating, QPoint(floating.width() / 2, floating.height() - 1));
		QCOMPARE(floating.cursor().shape(), Qt::ArrowCursor);
		QCOMPARE(floating.grab().toImage(), floatNormal);
	}

private:
	static void sendHover(QWidget& widget, const QPoint& pos)
	{
		// QWidget::event(Enter) marks the widget as under the mouse; the
		// :hover style depends on that state, not on a synthetic HoverMove.
		QEvent enter(QEvent::Enter);
		QApplication::sendEvent(&widget, &enter);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QHoverEvent event(QEvent::HoverMove, pos, pos, QPointF(-1, -1));
#else
		QHoverEvent event(QEvent::HoverMove, pos, QPointF(-1, -1));
#endif
		QApplication::sendEvent(&widget, &event);
	}

	static void sendLeave(QWidget& widget)
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QHoverEvent event(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1),
			QPointF(-1, -1));
#else
		QHoverEvent event(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1));
#endif
		QApplication::sendEvent(&widget, &event);
	}

	LmmsStyle* m_style = nullptr;
	LmmsPalette* m_palette = nullptr;
};

QTEST_MAIN(LcdFloatSpinBoxTest)
#include "LcdFloatSpinBoxTest.moc"
