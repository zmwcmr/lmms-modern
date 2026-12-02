#include <QFile>
#include <QLabel>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QtTest>

#include "ConfigManager.h"
#include "Engine.h"
#include "SetupDialog.h"
#include "UiScale.h"

class SetupUiScaleTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		QVERIFY(m_temporary.isValid());
		m_configPath = m_temporary.filePath("lmmsrc.xml");
		QFile config(m_configPath);
		QVERIFY(config.open(QIODevice::WriteOnly));
		config.write("<lmms version=\"1.3.0\" configversion=\"3\"><app configured=\"1\"/>"
			"<audioengine audiodev=\"Dummy (no sound output)\" mididev=\"Dummy\"/><ui uiscale=\"0\"/></lmms>");
		config.close();
		lmms::ConfigManager::inst()->loadConfigFile(m_configPath);
		lmms::Engine::init(true);
	}

	void selectionIsSavedOnlyOnAccept()
	{
		{
			lmms::gui::SetupDialog dialog;
			auto* scale = dialog.findChild<QSpinBox*>("uiScaleSpinBox");
			QVERIFY(scale);
			QCOMPARE(scale->minimum(), 49);
			QCOMPARE(scale->maximum(), 200);
			auto* warning = dialog.findChild<QLabel*>("restartWarning");
			QVERIFY(warning);
			QVERIFY(warning->isHidden());
			QCOMPARE(scale->value(), 49);
			scale->setValue(50);
			QVERIFY(!warning->isHidden());
			dialog.reject();
			QCOMPARE(lmms::gui::readUiScalePercent(m_configPath), 0);
		}
		{
			lmms::gui::SetupDialog dialog;
			auto* scale = dialog.findChild<QSpinBox*>("uiScaleSpinBox");
			QVERIFY(scale);
			scale->setValue(137);
			QVERIFY(QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection));
			QCOMPARE(lmms::gui::readUiScalePercent(m_configPath), 137);
		}
		lmms::gui::SetupDialog reopened;
		auto* scale = reopened.findChild<QSpinBox*>("uiScaleSpinBox");
		QVERIFY(scale);
		QCOMPARE(scale->value(), 137);
		scale->setValue(scale->minimum());
		QVERIFY(QMetaObject::invokeMethod(&reopened, "accept", Qt::DirectConnection));
		QCOMPARE(lmms::gui::readUiScalePercent(m_configPath), 0);
	}

	void cleanupTestCase() { lmms::Engine::destroy(); }

private:
	QTemporaryDir m_temporary;
	QString m_configPath;
};

QTEST_MAIN(SetupUiScaleTest)
#include "SetupUiScaleTest.moc"
