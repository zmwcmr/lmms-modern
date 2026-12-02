#include <QtTest>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPixmapCache>
#include <QPainter>
#include <QSvgRenderer>
#include <QTemporaryDir>

#include "embed.h"

using namespace lmms;

namespace {

auto hasVisiblePixels(const QPixmap& pixmap) -> bool
{
	const auto image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
	for (int y = 0; y < image.height(); ++y)
	{
		const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
		for (int x = 0; x < image.width(); ++x)
		{
			if (qAlpha(line[x]) > 0) { return true; }
		}
	}
	return false;
}

auto centerColor(const QPixmap& pixmap) -> QColor
{
	const auto image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
	return image.pixelColor(image.width() / 2, image.height() / 2);
}

auto alphaImage(const QPixmap& pixmap) -> QImage
{
	return pixmap.toImage().convertToFormat(QImage::Format_Alpha8);
}

} // namespace

class IconTest : public QObject
{
	Q_OBJECT

private slots:
	void initTestCase()
	{
		m_themeDir = QDir::cleanPath(
			QCoreApplication::applicationDirPath() + QStringLiteral("/../../data/themes/default"));
		QDir::setSearchPaths(QStringLiteral("artwork"), {m_themeDir});
		qApp->setProperty("_lmms_iconColor", QColor(QStringLiteral("#d1d8e4")));
		QPixmapCache::clear();
	}

	void sizeTokens()
	{
		QCOMPARE(icon::Small, 16);
		QCOMPARE(icon::Medium, 24);
		QCOMPARE(icon::Large, 32);
		QCOMPARE(icon::Tab, 48);
	}

	void lcdGlowStaysInEnabledCells()
	{
		for (const auto& name : {"lcd_11green", "lcd_11green_dot", "lcd_19green", "lcd_19green_dot"})
		{
			const auto pixmap = embed::getIconPixmap(name);
			QVERIFY2(!pixmap.isNull(), name);
			const auto actual = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
			QImage original(actual.size(), QImage::Format_ARGB32);
			original.fill(Qt::transparent);
			QSvgRenderer renderer(m_themeDir + QLatin1Char('/') + name + QStringLiteral(".svg"));
			QVERIFY(renderer.isValid());
			QPainter painter(&original);
			renderer.render(&painter);
			painter.end();
			const int rowHeight = actual.height() / 2;
			int haloPixels = 0;
			for (int y = 0; y < actual.height(); ++y)
			{
				for (int x = 0; x < actual.width(); ++x)
				{
					const auto before = original.pixel(x, y);
					const auto after = actual.pixel(x, y);
					if (y >= rowHeight) { QCOMPARE(after, before); }
					else if (qGreen(before) <= 11 && qGreen(after) > qGreen(before)) { ++haloPixels; }
				}
			}
			QVERIFY2(haloPixels > 0, name);
			if (!QByteArray(name).contains("dot"))
			{
				// Column 10 has only dark segments: they must not glow or receive
				// light from adjacent characters.
				const int left = actual.width() * 10 / 13;
				const int right = actual.width() * 11 / 13;
				int darkSegments = 0;
				for (int y = 0; y < rowHeight; ++y)
					for (int x = left; x < right; ++x)
					{
						QCOMPARE(actual.pixel(x, y), original.pixel(x, y));
						if (qGreen(actual.pixel(x, y)) > 0) { ++darkSegments; }
					}
				QVERIFY(darkSegments > 0);
			}
		}
	}

	void foundationIconsRender()
	{
		const QStringList names{
			QStringLiteral("play"), QStringLiteral("pause"), QStringLiteral("stop"),
			QStringLiteral("record"), QStringLiteral("edit_undo"), QStringLiteral("edit_redo"),
			QStringLiteral("add"), QStringLiteral("close"), QStringLiteral("project_save"),
			QStringLiteral("project_open"), QStringLiteral("folder"), QStringLiteral("project_file"),
			QStringLiteral("sample_file"), QStringLiteral("zoom"), QStringLiteral("metronome"),
			QStringLiteral("gear"), QStringLiteral("speaker"), QStringLiteral("headphones"),
			QStringLiteral("speaker_slash"),
			QStringLiteral("instrument_track"), QStringLiteral("sample_track"),
			QStringLiteral("pattern_track"), QStringLiteral("automation_track"),
			QStringLiteral("master_volume"), QStringLiteral("reload"), QStringLiteral("clock"),
			QStringLiteral("tempo_sync"), QStringLiteral("edit_draw"), QStringLiteral("edit_erase"),
			QStringLiteral("edit_select"), QStringLiteral("edit_cut"), QStringLiteral("edit_copy"),
			QStringLiteral("edit_paste"), QStringLiteral("quantize"), QStringLiteral("project_new"),
			QStringLiteral("project_export"), QStringLiteral("project_import"),
			QStringLiteral("star"), QStringLiteral("home"), QStringLiteral("plugins"),
			QStringLiteral("help"),
			QStringLiteral("file"), QStringLiteral("midi_file"), QStringLiteral("preset_file"),
			QStringLiteral("soundfont_file"), QStringLiteral("vst_plugin_file"),
			QStringLiteral("project_open_recent"), QStringLiteral("folder_locked"),
			QStringLiteral("setup_general"), QStringLiteral("setup_audio"),
			QStringLiteral("setup_midi"), QStringLiteral("setup_directories"),
			QStringLiteral("setup_performance"), QStringLiteral("plugin_tab"),
			QStringLiteral("env_lfo_tab"), QStringLiteral("func_tab"),
			QStringLiteral("fx_tab"), QStringLiteral("midi_tab"), QStringLiteral("tuning_tab"),
			QStringLiteral("mixer"), QStringLiteral("new_channel"), QStringLiteral("muted"),
			QStringLiteral("controller"), QStringLiteral("info"), QStringLiteral("error"),
			QStringLiteral("edit_knife"), QStringLiteral("edit_merge"), QStringLiteral("edit_move"),
			QStringLiteral("edit_rename"), QStringLiteral("edit_unlink"), QStringLiteral("edit_tangent"),
			QStringLiteral("edit_draw_small"), QStringLiteral("flip_x"), QStringLiteral("flip_y"),
			QStringLiteral("gridmode"), QStringLiteral("proportional_snap"), QStringLiteral("cut_overlaps"),
			QStringLiteral("arp_up"), QStringLiteral("arp_down"), QStringLiteral("arp_up_and_down"),
			QStringLiteral("arp_free"), QStringLiteral("arp_random"), QStringLiteral("arp_sort"),
			QStringLiteral("arp_sync"), QStringLiteral("cancel"), QStringLiteral("discard"),
			QStringLiteral("restore"), QStringLiteral("maximize"), QStringLiteral("detach"),
			QStringLiteral("add_automation"), QStringLiteral("add_folder"),
			QStringLiteral("add_pattern_track"), QStringLiteral("add_sample_track"),
			QStringLiteral("note"), QStringLiteral("note_whole"), QStringLiteral("note_half"),
			QStringLiteral("note_quarter"), QStringLiteral("note_eighth"),
			QStringLiteral("note_sixteenth"), QStringLiteral("note_thirtysecond"),
			QStringLiteral("note_double_whole"), QStringLiteral("note_none"),
			QStringLiteral("note_triplethalf"), QStringLiteral("note_tripletquarter"),
			QStringLiteral("note_tripleteighth"), QStringLiteral("note_tripletsixteenth"),
			QStringLiteral("note_tripletthirtysecond"), QStringLiteral("text_block"),
			QStringLiteral("text_bold"), QStringLiteral("text_italic"),
			QStringLiteral("text_under"), QStringLiteral("text_left"),
			QStringLiteral("text_center"), QStringLiteral("text_right"),
			QStringLiteral("autoscroll_on"), QStringLiteral("autoscroll_off"),
			QStringLiteral("autoscroll_continuous_on"), QStringLiteral("autoscroll_stepped_on"),
			QStringLiteral("back_to_start"), QStringLiteral("back_to_zero"),
			QStringLiteral("loop_points_on"), QStringLiteral("loop_points_off"),
			QStringLiteral("dont_know"), QStringLiteral("hint"), QStringLiteral("ignore"),
			QStringLiteral("uhoh"), QStringLiteral("whatsthis"),
			QStringLiteral("unknown_file"), QStringLiteral("unavailable_sound"),
			QStringLiteral("factory_files"), QStringLiteral("folder_opened"),
			QStringLiteral("fullscreen"), QStringLiteral("project_new_from_template"),
			QStringLiteral("project_notes"), QStringLiteral("project_saveas"),
			QStringLiteral("exit"), QStringLiteral("keep_stop_position"),
			QStringLiteral("master_pitch"), QStringLiteral("max_length"),
			QStringLiteral("min_length"), QStringLiteral("microtuner"),
			QStringLiteral("piano"), QStringLiteral("songeditor"),
			QStringLiteral("song_editor_snap"), QStringLiteral("song_editor_zoom"),
			QStringLiteral("zoom_x"), QStringLiteral("zoom_y"),
			QStringLiteral("analysis"), QStringLiteral("apply"),
			QStringLiteral("apply-selected"), QStringLiteral("colorize"),
			QStringLiteral("chord"), QStringLiteral("scale"), QStringLiteral("computer"),
			QStringLiteral("automation"), QStringLiteral("ghost_note"),
			QStringLiteral("automation_ghost_note"), QStringLiteral("clear_ghost_note"),
			QStringLiteral("clear_notes_out_of_bounds"), QStringLiteral("edit_draw_outvalue"),
			QStringLiteral("progression_discrete"), QStringLiteral("progression_cubic_hermite"),
			QStringLiteral("auto_resize"), QStringLiteral("auto_resize_disable"),
			QStringLiteral("fill"), QStringLiteral("glue"), QStringLiteral("tool"),
			QStringLiteral("insert_bar"), QStringLiteral("remove_bar"),
			QStringLiteral("clone_pattern_track_clip"), QStringLiteral("midi_cc_rack"),
			QStringLiteral("pattern_track_btn"), QStringLiteral("step_btn_add"),
			QStringLiteral("step_btn_remove"), QStringLiteral("step_btn_duplicate"),
			QStringLiteral("record_accompany"), QStringLiteral("record_step_off"),
			QStringLiteral("record_step_on"),
			QStringLiteral("sin_wave_active"), QStringLiteral("sin_wave_inactive"),
			QStringLiteral("triangle_wave_active"), QStringLiteral("triangle_wave_inactive"),
			QStringLiteral("saw_wave_active"), QStringLiteral("saw_wave_inactive"),
			QStringLiteral("square_wave_active"), QStringLiteral("square_wave_inactive"),
			QStringLiteral("moog_saw_wave_active"), QStringLiteral("moog_saw_wave_inactive"),
			QStringLiteral("round_square_wave_active"), QStringLiteral("round_square_wave_inactive"),
			QStringLiteral("random_wave_active"), QStringLiteral("random_wave_inactive"),
			QStringLiteral("white_noise_wave_active"), QStringLiteral("white_noise_wave_inactive"),
			QStringLiteral("exp_wave_active"), QStringLiteral("exp_wave_inactive"),
			QStringLiteral("usr_wave_active"), QStringLiteral("usr_wave_inactive"),
			QStringLiteral("filter_lp"), QStringLiteral("filter_hp"), QStringLiteral("filter_bp"),
			QStringLiteral("filter_notch"), QStringLiteral("filter_ap"),
			QStringLiteral("filter_2lp"), QStringLiteral("ports"),
		};

		for (const auto& name : names)
		{
			for (const int size : {icon::Small, icon::Medium, icon::Tab})
			{
				const auto pixmap = embed::getIconPixmap(name.toUtf8().constData(), size, size);
				QVERIFY2(!pixmap.isNull(), qPrintable(name));
				QCOMPARE(embed::logicalSize(pixmap), QSize(size, size));
				QVERIFY2(hasVisiblePixels(pixmap), qPrintable(name));
			}
		}
	}

	void currentColorFollowsTint()
	{
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const auto path = QDir(directory.path()).filePath(QStringLiteral("tint"));
		QFile file(path + QStringLiteral(".svg"));
		QVERIFY(file.open(QIODevice::WriteOnly));
		QVERIFY(file.write(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">)"
		                   R"(<rect width="24" height="24" fill="currentColor"/></svg>)") > 0);
		file.close();

		QPixmapCache::clear();
		const auto red = embed::getIconPixmap(path.toStdString(), 24, 24, QColor(QStringLiteral("#ff0000")));
		const auto green = embed::getIconPixmap(path.toStdString(), 24, 24, QColor(QStringLiteral("#00ff00")));

		QCOMPARE(centerColor(red), QColor(QStringLiteral("#ff0000")));
		QCOMPARE(centerColor(green), QColor(QStringLiteral("#00ff00")));
		QVERIFY(alphaImage(red) == alphaImage(green));
	}

	void currentColorUsesThemeInk()
	{
		QTemporaryDir directory;
		QVERIFY(directory.isValid());
		const auto path = QDir(directory.path()).filePath(QStringLiteral("ink"));
		QFile file(path + QStringLiteral(".svg"));
		QVERIFY(file.open(QIODevice::WriteOnly));
		QVERIFY(file.write(R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">)"
		                   R"(<rect width="24" height="24" fill="currentColor"/></svg>)") > 0);
		file.close();

		qApp->setProperty("_lmms_iconColor", QColor(QStringLiteral("#123456")));
		QPixmapCache::clear();
		const auto pixmap = embed::getIconPixmap(path.toStdString(), 24, 24);
		QCOMPARE(centerColor(pixmap), QColor(QStringLiteral("#123456")));

		qApp->setProperty("_lmms_iconColor", QColor(QStringLiteral("#d1d8e4")));
		QPixmapCache::clear();
	}

	void allDefaultIconsRender()
	{
		const QDir directory(m_themeDir);
		const auto files = directory.entryList({QStringLiteral("*.svg")}, QDir::Files);
		QVERIFY(!files.isEmpty());

		for (const auto& file : files)
		{
			const auto name = directory.filePath(QFileInfo(file).completeBaseName());
			const auto pixmap = embed::getIconPixmap(name.toStdString(), icon::Medium, icon::Medium);
			QVERIFY2(!pixmap.isNull(), qPrintable(file));
			QVERIFY2(hasVisiblePixels(pixmap), qPrintable(file));
		}
	}

private:
	QString m_themeDir;
};

QTEST_MAIN(IconTest)
#include "IconTest.moc"
