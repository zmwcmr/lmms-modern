#include <QtTest>

#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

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
		QTest::newRow("unset") << QByteArray() << true << 0 << 1.0;
		QTest::newRow("normal") << QByteArray("1") << true << 0 << 1.0;
		QTest::newRow("combined") << QByteArray("1.5") << true << 0 << 1.0;
		QTest::newRow("invalid-existing-scale") << QByteArray("invalid") << false << 0 << 1.0;
		QTest::newRow("gnome-default-font-and-text") << QByteArray("1") << true << 11 << 1.0;
		QTest::newRow("gnome-different-font-same-text") << QByteArray("1") << true << 18 << 1.0;
		QTest::newRow("gnome-text-200") << QByteArray("1") << true << 11 << 2.0;
		QTest::newRow("gnome-text-200-display-150") << QByteArray("1.5") << true << 11 << 2.0;
	}

	void startup()
	{
		QFETCH(QByteArray, existingScale);
		QFETCH(bool, unified);
		QFETCH(int, desktopPoints);
		QFETCH(double, textScale);
		QTemporaryDir temporary;
		QVERIFY(temporary.isValid());
		QFile config(temporary.filePath("lmmsrc.xml"));
		QVERIFY(config.open(QIODevice::WriteOnly));
		config.write("<lmms version=\"1.3.0\" configversion=\"3\">"
			"<app configured=\"1\"/><audioengine audiodev=\"Dummy (no sound output)\" mididev=\"Dummy\"/>"
			"</lmms>");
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
		if (desktopPoints)
		{
#ifdef Q_OS_LINUX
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
			const double expectedDpr = textScale * (existingScale.isNull() ? 1.0 : existingScale.toDouble());
			QVERIFY(qAbs(match.captured(2).toDouble() - expectedDpr) < 0.001);
			QCOMPARE(match.captured(3).toInt(), 12);
		}
		else
		{
			QVERIFY(match.captured(3).toInt() >= 12);
		}
	}
};

QTEST_GUILESS_MAIN(UiScaleStartupTest)
#include "UiScaleStartupTest.moc"
