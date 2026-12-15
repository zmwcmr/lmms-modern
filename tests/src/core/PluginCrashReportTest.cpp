/*
 * PluginCrashReportTest.cpp - crash report formatting and log persistence
 *
 * Copyright (c) 2026 LMMS contributors
 */

#include <QtTest>

#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>

#include "FakePluginHost.h"
#include "PluginHost.h"

using namespace lmms;

namespace
{

class RecordingFakeHost : public FakePluginHost
{
public:
	void trigger(PluginCrashReport report)
	{
		m_crashed = true;
		recordHostCrash(std::move(report));
	}

	bool hasHostCrashed() const override { return m_crashed; }
	QString hostCrashMessage() const override
	{
		return QStringLiteral("The fake host crashed.");
	}
	void clearHostCrash() override
	{
		m_crashed = false;
		clearHostCrashReport();
	}

private:
	bool m_crashed = false;
};

class MessageOnlyHost : public FakePluginHost
{
public:
	bool hasHostCrashed() const override { return true; }
	QString hostCrashMessage() const override
	{
		return QStringLiteral("Only a legacy message is available.");
	}
};

} // namespace

class PluginCrashReportTest : public QObject
{
	Q_OBJECT

private slots:
	void formatsAllFields()
	{
		PluginCrashReport report;
		report.crashed = true;
		report.format = PluginFormat::Vst3;
		report.phase = PluginCrashPhase::Processing;
		report.pluginName = QStringLiteral("Surge XT");
		report.pluginPath = QStringLiteral("/usr/lib/vst3/Surge XT.vst3");
		report.ownerName = QStringLiteral("Synth 1");
		report.hostExecutable = QStringLiteral("/usr/bin/lmms-vst3-host");
		report.hostPid = 1234;
		report.signalNumber = 11;
		report.timestamp = QDateTime(QDate(2026, 12, 15), QTime(14, 32, 11));
		report.message = QStringLiteral("The host stopped unexpectedly.");

		const QString text = formatPluginCrashReport(report);
		QVERIFY(text.contains(QStringLiteral("Plugin: Surge XT")));
		QVERIFY(text.contains(QStringLiteral("Owner: Synth 1")));
		QVERIFY(text.contains(QStringLiteral("Format: VST3")));
		QVERIFY(text.contains(
			QStringLiteral("Plugin path: /usr/lib/vst3/Surge XT.vst3")));
		QVERIFY(text.contains(
			QStringLiteral("Host: /usr/bin/lmms-vst3-host (PID 1234)")));
		QVERIFY(text.contains(
			QStringLiteral("Exit status: crashed, signal 11 (SIGSEGV)")));
		QVERIFY(text.contains(QStringLiteral("Stage: Processing")));
		QVERIFY(text.contains(QStringLiteral("The host stopped unexpectedly.")));
	}

	void writesUniqueLogFiles()
	{
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		PluginCrashReport report;
		report.crashed = true;
		report.format = PluginFormat::Clap;
		report.phase = PluginCrashPhase::Editor;
		report.pluginName = QStringLiteral("Dexed");
		report.hostPid = 77;
		report.exitCode = 3;
		report.timestamp = QDateTime(QDate(2026, 12, 15), QTime(14, 32, 11));
		report.message = QStringLiteral("CLAP host exited.");
		QString error;
		const QString first = writePluginCrashLog(report, directory.path(),
			&error);
		QVERIFY2(!first.isEmpty(), qPrintable(error));
		QVERIFY(QFileInfo::exists(first));
		QFile file(first);
		QVERIFY(file.open(QIODevice::ReadOnly));
		const QString text = QString::fromUtf8(file.readAll());
		QVERIFY(text.contains(QStringLiteral("Plugin: Dexed")));
		QVERIFY(text.contains(QStringLiteral("Format: CLAP")));
		QVERIFY(text.contains(QStringLiteral("Exit status: exited with code 3")));
		QVERIFY(text.contains(QStringLiteral("Stage: Editor")));
		QVERIFY(text.contains(first));

		const QString second = writePluginCrashLog(report, directory.path(),
			&error);
		QVERIFY2(!second.isEmpty(), qPrintable(error));
		QVERIFY(second != first);
		QVERIFY(QFileInfo::exists(second));
	}

	void recordsFirstCrashAndUsesContext()
	{
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		qputenv("LMMS_PLUGIN_CRASH_DIR", directory.path().toUtf8());
		const auto restore = qScopeGuard([] {
			qunsetenv("LMMS_PLUGIN_CRASH_DIR");
		});

		RecordingFakeHost host;
		host.setCrashContext(QStringLiteral("Bass Synth"),
			QStringLiteral("Track 1"));
		PluginCrashReport report;
		report.pluginPath = QStringLiteral("/plugins/bass.vst3");
		report.hostPid = 99;
		report.signalNumber = 6;
		report.phase = PluginCrashPhase::Processing;
		host.trigger(report);

		const PluginCrashReport stored = host.crashReport();
		QVERIFY(stored.crashed);
		QCOMPARE(stored.pluginName, QStringLiteral("Bass Synth"));
		QCOMPARE(stored.ownerName, QStringLiteral("Track 1"));
		QCOMPARE(stored.format, PluginFormat::Vst3);
		QCOMPARE(stored.hostPid, qint64(99));
		QCOMPARE(stored.signalNumber, 6);
		QCOMPARE(stored.phase, PluginCrashPhase::Processing);
		QVERIFY(!stored.logPath.isEmpty());
		QVERIFY(QFileInfo::exists(stored.logPath));
		const QString details = host.hostCrashDetails();
		QVERIFY(details.contains(QStringLiteral("Plugin: Bass Synth")));
		QVERIFY(details.contains(QStringLiteral("Owner: Track 1")));
		QVERIFY(details.contains(stored.logPath));

		// A second notification for the same failure must not overwrite the
		// first report or create a second log file.
		PluginCrashReport duplicate;
		duplicate.hostPid = 100;
		duplicate.exitCode = 7;
		host.trigger(duplicate);
		QCOMPARE(host.crashReport().hostPid, qint64(99));

		host.clearHostCrash();
		QVERIFY(!host.hasHostCrashed());
		host.trigger(duplicate);
		QCOMPARE(host.crashReport().hostPid, qint64(100));
	}

	void fallsBackToLegacyMessage()
	{
		MessageOnlyHost host;
		QCOMPARE(host.hostCrashDetails(),
			QStringLiteral("Only a legacy message is available."));
	}
};

QTEST_GUILESS_MAIN(PluginCrashReportTest)

#include "PluginCrashReportTest.moc"
