/*
 * ClapScanTest.cpp - CLAP bundle discovery tests
 *
 * Copyright (c) 2026 LMMS contributors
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

#include <QtTest>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "ClapScan.h"

using namespace lmms;

namespace
{

class EnvironmentGuard
{
public:
	explicit EnvironmentGuard(const char* name) :
		m_name(name),
		m_value(qgetenv(name)),
		m_hadValue(qEnvironmentVariableIsSet(name))
	{
	}

	~EnvironmentGuard()
	{
		if (m_hadValue) { qputenv(m_name.constData(), m_value); }
		else { qunsetenv(m_name.constData()); }
	}

private:
	QByteArray m_name;
	QByteArray m_value;
	bool m_hadValue;
};

const PluginScanEntry* findById(const std::vector<PluginScanEntry>& entries,
	const QString& id)
{
	for (const auto& entry : entries)
	{
		if (entry.classId == id) { return &entry; }
	}
	return nullptr;
}

} // namespace

class ClapScanTest : public QObject
{
	Q_OBJECT

private slots:
	void bundleReportsEveryClass()
	{
		const auto entries = scanClapBundle(
			QStringLiteral(LMMS_FAKE_CLAP_BUNDLE));
		QCOMPARE(entries.size(), std::size_t(2));

		const auto* instrument = findById(entries,
			QStringLiteral("org.lmms.fake.instrument"));
		QVERIFY(instrument != nullptr);
		QCOMPARE(instrument->format, PluginScanFormat::Clap);
		QCOMPARE(instrument->name, QStringLiteral("Fake CLAP Instrument"));
		QCOMPARE(instrument->vendor, QStringLiteral("LMMS Tests"));
		QCOMPARE(instrument->version, QStringLiteral("1.0.0"));
		QVERIFY(instrument->isInstrument);
		QVERIFY(!instrument->isEffect);
		QCOMPARE(instrument->uniqueId, instrument->classId);
		QCOMPARE(instrument->classes.size(), std::size_t(1));
		QCOMPARE(instrument->classes.front().id, instrument->classId);
		QVERIFY(instrument->classes.front().isInstrument);
		QVERIFY(QFileInfo(instrument->path).isAbsolute());

		const auto* effect = findById(entries,
			QStringLiteral("org.lmms.fake.effect"));
		QVERIFY(effect != nullptr);
		QCOMPARE(effect->name, QStringLiteral("Fake CLAP Effect"));
		QVERIFY(!effect->isInstrument);
		QVERIFY(effect->isEffect);
	}

	void ignoresFilesWithoutAClapEntry()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto path = dir.filePath(QStringLiteral("not-a-plugin.clap"));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("not a shared object");
		file.close();

		QVERIFY(scanClapBundle(path).empty());
		QVERIFY(scanClapBundle(dir.filePath(QStringLiteral("missing.clap")))
			.empty());
		QVERIFY(scanClapBundle(QString()).empty());
	}

	void searchPathFollowsEnvironment()
	{
		EnvironmentGuard guard("CLAP_PATH");
		QTemporaryDir first;
		QTemporaryDir second;
		QVERIFY(first.isValid());
		QVERIFY(second.isValid());
		const auto home = QDir::homePath() + QStringLiteral("/.clap");
		qputenv("CLAP_PATH", (first.path() + QLatin1Char(':') + second.path()
			+ QLatin1Char(':') + home + QLatin1Char(':') + first.path())
			.toUtf8());

		const auto paths = clapSearchPaths();
		QCOMPARE(paths.size(), 5);
		QCOMPARE(paths[0], first.path());
		QCOMPARE(paths[1], second.path());
		QCOMPARE(paths[2], home);
		QCOMPARE(paths[3], QStringLiteral("/usr/lib/clap"));
		QCOMPARE(paths[4], QStringLiteral("/usr/local/lib/clap"));
	}

	void scanBundlesReadsCLapPath()
	{
		EnvironmentGuard guard("CLAP_PATH");
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto path = dir.filePath(QStringLiteral("fake.clap"));
		QVERIFY(QFile::copy(QStringLiteral(LMMS_FAKE_CLAP_BUNDLE), path));
		qputenv("CLAP_PATH", dir.path().toUtf8());

		const auto entries = scanClapBundles();
		QVERIFY(entries.size() >= 2);
		const auto* effect = findById(entries,
			QStringLiteral("org.lmms.fake.effect"));
		QVERIFY(effect != nullptr);
		QCOMPARE(QFileInfo(effect->path).canonicalFilePath(),
			QFileInfo(path).canonicalFilePath());
	}
};

QTEST_GUILESS_MAIN(ClapScanTest)
#include "ClapScanTest.moc"
