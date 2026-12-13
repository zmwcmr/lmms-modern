/* Startup helpers for the user-selected interface scale. */
#ifndef LMMS_GUI_UI_SCALE_H
#define LMMS_GUI_UI_SCALE_H

#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

namespace lmms::gui
{

// Mirrors ConfigManager's installed, portable and development config paths.
// This is needed before QApplication is created, when ConfigManager cannot
// yet be instantiated. An explicit --config always takes precedence.
inline QString startupConfigPath(const QString& executablePath, const QString& overridePath)
{
	if (!overridePath.isEmpty()) { return overridePath; }
	const QDir appDir(QFileInfo(executablePath).absolutePath());
	QString path = QFileInfo::exists(appDir.filePath("portable_mode.txt"))
		? appDir.filePath(".lmmsrc.xml") : QDir::home().filePath(".lmmsrc.xml");
	QFile cache(appDir.filePath("CMakeCache.txt"));
	if (cache.open(QIODevice::ReadOnly | QIODevice::Text))
	{
		QTextStream stream(&cache);
		while (!stream.atEnd())
		{
			const QString line = stream.readLine();
			if (line.startsWith("lmms_BINARY_DIR:"))
			{
				path = QDir(line.section('=', -1).trimmed()).filePath(".lmmsrc.xml");
				break;
			}
		}
	}
	return path;
}

// 0 means follow the system; an invalid or missing setting does the same.
inline int readUiScalePercent(const QString& configPath)
{	QFile file(configPath);
	if (!file.open(QIODevice::ReadOnly)) { return 0; }
	QDomDocument document;
	if (!document.setContent(&file)) { return 0; }
	QString setting;
	for (auto ui = document.documentElement().firstChildElement("ui"); !ui.isNull();
		ui = ui.nextSiblingElement("ui"))
	{
		// ConfigManager replaces a section when a later element has attributes.
		if (ui.hasAttributes()) { setting = ui.attribute("uiscale"); }
	}
	bool valid = false;
	const int value = setting.toInt(&valid);
	return valid && value >= 50 && value <= 200 ? value : 0;
}

//! Plugin GUI scale in percent; 0 means "follow the display scale".
inline int readPluginUiScalePercent(const QString& configPath)
{
	QFile file(configPath);
	if (!file.open(QIODevice::ReadOnly)) { return 0; }
	QDomDocument document;
	if (!document.setContent(&file)) { return 0; }
	QString setting;
	for (auto ui = document.documentElement().firstChildElement("ui"); !ui.isNull();
		ui = ui.nextSiblingElement("ui"))
	{
		if (ui.hasAttributes()) { setting = ui.attribute("pluginscale"); }
	}
	bool valid = false;
	const int value = setting.toInt(&valid);
	return valid && value >= 50 && value <= 200 ? value : 0;
}

} // namespace lmms::gui

#endif
