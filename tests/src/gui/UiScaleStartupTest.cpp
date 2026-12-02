#include <QtTest>

#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "UiScale.h"

class UiScaleStartupTest : public QObject
{
	Q_OBJECT

private slots:
	void startup_data()
	{
		QTest::addColumn<QByteArray>("existingScale");
		QTest::addColumn<bool>("unified");
		QTest::addColumn<int>("desktopPoints");
		QTest::addColumn<double>("textScale");
		QTest::addColumn<int>("configuredScale");
		QTest::addColumn<QByteArray>("scaleOverride");
		QTest::newRow("unset") << QByteArray() << true << 0 << 1.0 << 0 << QByteArray();
		QTest::newRow("normal") << QByteArray("1") << true << 0 << 1.0 << 0 << QByteArray();
		QTest::newRow("combined") << QByteArray("1.5") << true << 0 << 1.0 << 0 << QByteArray();
		QTest::newRow("invalid-existing-scale") << QByteArray("invalid") << false << 0 << 1.0 << 0 << QByteArray();
		QTest::newRow("gnome-default-font-and-text") << QByteArray("1") << true << 11 << 1.0 << 0 << QByteArray();
		QTest::newRow("gnome-different-font-same-text") << QByteArray("1") << true << 18 << 1.0 << 0 << QByteArray();
		QTest::newRow("gnome-text-200") << QByteArray("1") << true << 11 << 2.0 << 0 << QByteArray();
		QTest::newRow("gnome-text-50") << QByteArray("1") << true << 11 << 0.5 << 0 << QByteArray();
		QTest::newRow("gnome-text-200-display-150") << QByteArray("1.5") << true << 11 << 2.0 << 0 << QByteArray();
		QTest::newRow("cinnamon-text-150") << QByteArray("1") << true << -1 << 1.5 << 0 << QByteArray();
		QTest::newRow("manual-150") << QByteArray("1") << true << 0 << 1.0 << 150 << QByteArray();
		QTest::newRow("manual-137") << QByteArray("1") << true << 0 << 1.0 << 137 << QByteArray();
		QTest::newRow("manual-50") << QByteArray("1") << true << 0 << 1.0 << 50 << QByteArray();
		QTest::newRow("manual-50-display-150") << QByteArray("1.5") << true << 0 << 1.0 << 50 << QByteArray();
		QTest::newRow("manual-200-display-150") << QByteArray("1.5") << true << 0 << 1.0 << 200 << QByteArray();
		QTest::newRow("manual-overrides-system") << QByteArray("1") << true << 11 << 2.0 << 125 << QByteArray();
		QTest::newRow("environment-recovery") << QByteArray("1") << true << 0 << 1.0 << 200 << QByteArray("100");
		QTest::newRow("environment-50") << QByteArray("1") << true << 0 << 1.0 << 200 << QByteArray("50");
		QTest::newRow("invalid-environment-ignored") << QByteArray("1") << true << 0 << 1.0 << 150 << QByteArray("999");
	}

	void startup()
	{
		QFETCH(QByteArray, existingScale);
		QFETCH(bool, unified);
		QFETCH(int, desktopPoints);
		QFETCH(double, textScale);
		QFETCH(int, configuredScale);
		QFETCH(QByteArray, scaleOverride);
#ifdef Q_OS_WIN
		QSettings accessibility("HKEY_CURRENT_USER\\Software\\Microsoft\\Accessibility", QSettings::NativeFormat);
		bool validSystemScale = false;
		const int systemPercent = accessibility.value("TextScaleFactor", 100).toInt(&validSystemScale);
		textScale = validSystemScale && systemPercent > 0 ? qBound(1.0, systemPercent / 100.0, 2.0) : 1.0;
#endif
		QTemporaryDir temporary;
		QVERIFY(temporary.isValid());
		QFile config(temporary.filePath("lmmsrc.xml"));
		QVERIFY(config.open(QIODevice::WriteOnly));
		config.write("<lmms version=\"1.3.0\" configversion=\"3\">"
			"<app configured=\"1\"/><audioengine audiodev=\"Dummy (no sound output)\" mididev=\"Dummy\"/><ui uiscale=\""
			+ QByteArray::number(configuredScale) + "\"/></lmms>");
		config.close();

		auto environment = QProcessEnvironment::systemEnvironment();
		environment.insert("QT_QPA_PLATFORM", "offscreen");
		environment.remove("XDG_CURRENT_DESKTOP");
		environment.remove("QT_SCREEN_SCALE_FACTORS");
		environment.remove("QT_DEVICE_PIXEL_RATIO");
		if (existingScale.isNull()) { environment.remove("QT_SCALE_FACTOR"); }
		else { environment.insert("QT_SCALE_FACTOR", QString::fromLatin1(existingScale)); }
		environment.insert("LMMS_UI_SCALE_DIAGNOSTICS", "1");
		environment.insert("LMMS_THEME_PATH", LMMS_TEST_THEME);
		environment.remove("LMMS_UI_SCALE_PERCENT");
		if (!scaleOverride.isNull()) { environment.insert("LMMS_UI_SCALE_PERCENT", QString::fromLatin1(scaleOverride)); }
		if (desktopPoints)
		{
#ifdef Q_OS_LINUX
			if (desktopPoints == -1)
			{
				QFile mock(temporary.filePath("gsettings"));
				QVERIFY(mock.open(QIODevice::WriteOnly));
				mock.write("#!/bin/sh\n[ \"$2\" = org.cinnamon.desktop.interface ] || exit 1\nprintf '1.5\\n'\n");
				mock.close();
				QVERIFY(mock.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
				environment.insert("PATH", temporary.path() + QDir::listSeparator() + environment.value("PATH"));
				environment.insert("XDG_CURRENT_DESKTOP", "X-Cinnamon");
			}
			else
			{
				const auto gsettings = QStandardPaths::findExecutable("gsettings");
				if (gsettings.isEmpty()) { QSKIP("gsettings is not available"); }
				environment.insert("QT_QPA_PLATFORMTHEME", "gtk3");
				environment.insert("XDG_CURRENT_DESKTOP", "GNOME");
				environment.insert("GSETTINGS_BACKEND", "keyfile");
				environment.insert("XDG_CONFIG_HOME", temporary.path());
				auto setDesktopSetting = [&](const QString& key, const QString& value)
				{
					QProcess settings;
					settings.setProcessEnvironment(environment);
					settings.start(gsettings, {"set", "org.gnome.desktop.interface", key, value});
					return settings.waitForFinished(5000) && settings.exitCode() == 0;
				};
				if (!setDesktopSetting("font-name", QString("Sans %1").arg(desktopPoints))
					|| !setDesktopSetting("text-scaling-factor", QString::number(textScale)))
				{
					QSKIP("isolated GNOME settings are not available");
				}
			}
#else
			QSKIP("isolated GTK font settings are only available on Linux");
#endif
		}

		QProcess app;
		app.setProcessEnvironment(environment);
		app.setProcessChannelMode(QProcess::MergedChannels);
		app.start(LMMS_TEST_EXECUTABLE, {"--allowroot", "--config", config.fileName()});
		QVERIFY(app.waitForStarted(10000));
		QByteArray output;
		QElapsedTimer timer;
		timer.start();
		while (timer.elapsed() < 20000 && !output.contains("LMMS UI scale:"))
		{
			app.waitForReadyRead(500);
			output += app.readAll();
			if (app.state() == QProcess::NotRunning) { break; }
		}
		app.kill();
		app.waitForFinished();
		const QRegularExpression pattern("LMMS UI scale: unified=(\\d+) dpr=([0-9.]+) font_px=(\\d+) env=([^\\r\\n]*)");
		const auto match = pattern.match(QString::fromLocal8Bit(output));
		QVERIFY2(match.hasMatch(), output.constData());
		QCOMPARE(match.captured(1).toInt(), int(unified));
		QCOMPARE(match.captured(4), existingScale.isNull() ? QString("<unset>") : QString::fromLatin1(existingScale));
		if (unified)
		{
			bool validOverride = false;
			const int overridePercent = scaleOverride.toInt(&validOverride);
			const int selected = validOverride && (overridePercent == 0 || (overridePercent >= 50 && overridePercent <= 200))
				? overridePercent : configuredScale;
			const double uiScale = selected >= 50 && selected <= 200 ? selected / 100.0 : textScale;
			const double expectedDpr = uiScale * (existingScale.isNull() ? 1.0 : existingScale.toDouble());
			QVERIFY(qAbs(match.captured(2).toDouble() - expectedDpr) < 0.001);
			QCOMPARE(match.captured(3).toInt(), 12);
		}
		else
		{
			QVERIFY(match.captured(3).toInt() >= 12);
		}
	}

	void configPathsAndValidation()
	{
		QTemporaryDir temporary;
		QVERIFY(temporary.isValid());
		const QDir dir(temporary.path());
		const auto executable = dir.filePath("lmms");
		const auto explicitPath = dir.filePath("explicit.xml");
		QCOMPARE(lmms::gui::startupConfigPath(executable, explicitPath), explicitPath);
		QCOMPARE(lmms::gui::startupConfigPath(executable, {}), QDir::home().filePath(".lmmsrc.xml"));
		QFile portable(dir.filePath("portable_mode.txt"));
		QVERIFY(portable.open(QIODevice::WriteOnly));
		portable.close();
		QCOMPARE(lmms::gui::startupConfigPath(executable, {}), dir.filePath(".lmmsrc.xml"));
		QFile cache(dir.filePath("CMakeCache.txt"));
		QVERIFY(cache.open(QIODevice::WriteOnly));
		cache.write("lmms_BINARY_DIR:STATIC=" + dir.filePath("build").toUtf8() + "\n");
		cache.close();
		QCOMPARE(lmms::gui::startupConfigPath(executable, {}), dir.filePath("build/.lmmsrc.xml"));
		QFile config(explicitPath);
		QVERIFY(config.open(QIODevice::WriteOnly));
		config.write("<lmms><ui uiscale=\"175\"/></lmms>");
		config.close();
		QCOMPARE(lmms::gui::readUiScalePercent(explicitPath), 175);
		QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Truncate));
		config.write("<lmms><ui uiscale=\"50\"/></lmms>");
		config.close();
		QCOMPARE(lmms::gui::readUiScalePercent(explicitPath), 50);
		QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Truncate));
		config.write("<lmms><ui uiscale=\"50\"/><ui uiscale=\"125\"/></lmms>");
		config.close();
		QCOMPARE(lmms::gui::readUiScalePercent(explicitPath), 125);
		QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Truncate));
		config.write("<lmms><ui uiscale=\"999\"/></lmms>");
		config.close();
		QCOMPARE(lmms::gui::readUiScalePercent(explicitPath), 0);
		QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Truncate));
		config.write("<lmms><ui uiscale=\"200\">");
		config.close();
		QCOMPARE(lmms::gui::readUiScalePercent(explicitPath), 0);
	}
};

QTEST_GUILESS_MAIN(UiScaleStartupTest)
#include "UiScaleStartupTest.moc"
