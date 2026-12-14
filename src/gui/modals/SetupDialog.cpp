/*
 * SetupDialog.cpp - dialog for setting up LMMS
 *
 * Copyright (c) 2005-2014 Tobias Doerffel <tobydox/at/users.sourceforge.net>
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


#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGroupBox>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QImageReader>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStyleOptionSlider>
#include <QStyleOptionSpinBox>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <functional>

#include "AudioEngine.h"
#include "AutomatableModel.h"
#include "DeprecationHelper.h"
#include "embed.h"
#include "Engine.h"
#include "FileDialog.h"
#include "InlineValueEditor.h"
#include "LocaleHelper.h"
#include "MainWindow.h"
#include "MidiSetupWidget.h"
#include "NeonIconLight.h"
#include "NeonToolButtons.h"
#include "ProjectJournal.h"
#include "SetupDialog.h"
#include "TabBar.h"
#include "TabButton.h"
#include "TimeLineWidget.h"


// Platform-specific audio-interface classes.
#include "AudioAlsa.h"
#include "AudioAlsaSetupWidget.h"
#include "AudioDummy.h"
#include "AudioJack.h"
#include "AudioPortAudio.h"
#include "AudioPulseAudio.h"
#include "AudioSdl.h"
#include "AudioSndio.h"

// Platform-specific midi-interface classes.
#include "MidiAlsaRaw.h"
#include "MidiAlsaSeq.h"
#include "MidiApple.h"
#include "MidiDummy.h"
#include "MidiJack.h"
#include "MidiSndio.h"
#include "MidiWinMM.h"


namespace lmms::gui
{

namespace
{
// A spin box receives hover for the entire widget, including its buttons.
// Track the value area separately so the three surfaces can light independently.
class SetupSpinHover : public QObject
{
public:
	explicit SetupSpinHover(QWidget* dialog) : QObject(dialog), m_dialog(dialog)
	{
		qApp->installEventFilter(this);
	}

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		auto* widget = qobject_cast<QWidget*>(watched);
		if (!widget) { return false; }
		auto* spin = qobject_cast<QAbstractSpinBox*>(widget);
		if (!spin) { spin = qobject_cast<QAbstractSpinBox*>(widget->parentWidget()); }
		if (!spin || !m_dialog->isAncestorOf(spin)) { return false; }
		if (event->type() == QEvent::Polish || event->type() == QEvent::Show)
		{
			spin->setAttribute(Qt::WA_Hover);
		}
		if (event->type() != QEvent::HoverMove && event->type() != QEvent::HoverEnter
			&& event->type() != QEvent::HoverLeave && event->type() != QEvent::Enter
			&& event->type() != QEvent::Leave && event->type() != QEvent::MouseMove)
		{
			return false;
		}
		QStyleOptionSpinBox option;
		option.initFrom(spin);
		option.buttonSymbols = spin->buttonSymbols();
		const auto up = spin->style()->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxUp, spin);
		const auto down = spin->style()->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxDown, spin);
		// Prefer the position carried by the event. QCursor::pos() is not
		// updated by synthetic mouse events, which makes the hover state
		// impossible to exercise in headless GUI tests.
		QPoint pos;
		if (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverEnter)
		{
			auto* hover = static_cast<QHoverEvent*>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
			pos = spin->mapFromGlobal(hover->globalPosition().toPoint());
#else
			pos = spin->mapFromGlobal(widget->mapToGlobal(hover->pos()));
#endif
		}
		else if (event->type() == QEvent::MouseMove)
		{
			auto* mouse = static_cast<QMouseEvent*>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
			pos = spin->mapFromGlobal(mouse->globalPosition().toPoint());
#else
			pos = spin->mapFromGlobal(widget->mapToGlobal(mouse->pos()));
#endif
		}
		else
		{
			pos = spin->mapFromGlobal(QCursor::pos());
		}
		const bool overValue = spin->isEnabled() && spin->rect().contains(pos)
			&& !up.contains(pos) && !down.contains(pos);
		if (spin->property("lmmsSpinEditHover").toBool() != overValue)
		{
			spin->setProperty("lmmsSpinEditHover", overValue);
			spin->style()->unpolish(spin);
			spin->style()->polish(spin);
			spin->update();
		}
		return false;
	}

private:
	QWidget* m_dialog;
};

// Qt's stylesheet slider renderer does not draw tick marks once the groove
// and handle are customized. Keep the settings' discrete steps visible.
class SetupSlider : public QSlider
{
public:
	explicit SetupSlider(Qt::Orientation orientation, QWidget* parent = nullptr) : QSlider(orientation, parent)
	{
		setAttribute(Qt::WA_Hover);
		setCursor(Qt::ArrowCursor);
		setToolTip(QCoreApplication::translate("SetupDialog",
			"Drag to adjust; use the wheel to step, middle-click to reset, or double-click to enter a value."));
		connect(this, &QSlider::valueChanged, this, [this] {
			if (underMouse()) { updateHoverCursor(mapFromGlobal(QCursor::pos())); }
		});
	}

	using Transform = InlineValueEditor::ValueTransform;
	void setValueDisplay(Transform toDisplay, Transform fromDisplay, const QString& hint)
	{
		m_toDisplay = std::move(toDisplay);
		m_fromDisplay = std::move(fromDisplay);
		m_hint = hint;
	}
	void setResetAction(std::function<void()> reset) { m_reset = std::move(reset); }
	void setWheelStep(std::function<int(int, int)> step) { m_wheelStep = std::move(step); }

protected:
	bool event(QEvent* event) override
	{
		if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove)
		{
			updateHoverCursor(position(static_cast<QHoverEvent*>(event)));
		}
		return QSlider::event(event);
	}

	void mousePressEvent(QMouseEvent* event) override
	{
		if (event->button() == Qt::MiddleButton && m_reset)
		{
			m_reset();
			event->accept();
			return;
		}
		QSlider::mousePressEvent(event);
	}

	void mouseReleaseEvent(QMouseEvent* event) override
	{
		QSlider::mouseReleaseEvent(event);
		updateHoverCursor(position(event));
	}

	void wheelEvent(QWheelEvent* event) override
	{
		int delta = event->angleDelta().y();
		if (!delta) { delta = event->angleDelta().x(); }
		event->accept();
		if (!delta) { return; }
		int direction = delta > 0 ? 1 : -1;
		if (event->inverted()) { direction = -direction; }
		float sweep = 100.f;
		if (event->modifiers() == Qt::ShiftModifier) { sweep = 10.f; }
		else if (event->modifiers() == Qt::ControlModifier) { sweep = 1000.f; }
		else if (event->modifiers() == Qt::AltModifier) { sweep = 2000.f; }
		int step = std::max(1, qRound((maximum() - minimum()) / sweep));
		if (m_wheelStep) { step = m_wheelStep(direction, step); }
		setValue(value() + direction * step);
	}

	void mouseDoubleClickEvent(QMouseEvent* event) override
	{
		if (event->button() != Qt::LeftButton) { QSlider::mouseDoubleClickEvent(event); return; }
		if (!m_editModel)
		{
			m_editModel = new IntModel;
			m_editModel->setParent(this);
			m_editModel->setJournalling(false);
			connect(m_editModel, &IntModel::dataChanged, this, [this] { setValue(m_editModel->value()); });
		}
		{
			const QSignalBlocker blocker(m_editModel);
			m_editModel->setRange(minimum(), maximum());
			m_editModel->setValue(value());
		}
		InlineValueEditor::showEditorWithHint(this, m_editModel, m_hint, m_toDisplay, m_fromDisplay, 0);
		event->accept();
	}

	void contextMenuEvent(QContextMenuEvent* event) override
	{
		QMenu menu(this);
		auto* reset = menu.addAction(QCoreApplication::translate("SetupDialog", "Reset to default value"));
		reset->setEnabled(bool(m_reset));
		auto* copy = menu.addAction(QCoreApplication::translate("SetupDialog", "Copy value"));
		auto* paste = menu.addAction(QCoreApplication::translate("SetupDialog", "Paste value"));
		bool valid = false;
		const float input = LocaleHelper::toFloat(QGuiApplication::clipboard()->text(), &valid);
		paste->setEnabled(valid && std::isfinite(input));
		const auto* selected = menu.exec(event->globalPos());
		if (selected == reset && m_reset) { m_reset(); }
		else if (selected == copy)
		{
			QGuiApplication::clipboard()->setText(QString::number(m_toDisplay ? m_toDisplay(value()) : value()));
		}
		else if (selected == paste && valid && std::isfinite(input))
		{
			const float converted = m_fromDisplay ? m_fromDisplay(input) : input;
			setValue(qRound(std::clamp(converted, float(minimum()), float(maximum()))));
		}
	}

	void paintEvent(QPaintEvent* event) override
	{
		QSlider::paintEvent(event);
		if (!QFile::exists(ConfigManager::inst()->themeDir() + "horizontal_slider_hover.svg")
			|| tickPosition() == QSlider::NoTicks || maximum() <= minimum()) { return; }

		QStyleOptionSlider option;
		initStyleOption(&option);
		const auto handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
		option.sliderPosition = minimum();
		const int first = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this).center().x();
		option.sliderPosition = maximum();
		const int last = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this).center().x();
		const int interval = std::max(1, tickInterval() > 0 ? tickInterval() : singleStep());

		QPainter painter(this);
		painter.setPen(isEnabled() ? QColor("#73818c") : QColor("#465058"));
		for (int value = minimum(); value <= maximum(); value += interval)
		{
			const int x = first + qRound(double(value - minimum()) * (last - first) / (maximum() - minimum()));
			if (x < handle.left() || x > handle.right()) { painter.drawLine(x, height() - 4, x, height() - 2); }
		}
	}

private:
	void updateHoverCursor(const QPoint& pos)
	{
		QStyleOptionSlider option;
		initStyleOption(&option);
		const bool overHandle = isEnabled()
			&& style()->hitTestComplexControl(QStyle::CC_Slider, &option, pos, this) == QStyle::SC_SliderHandle;
		const auto shape = overHandle
			? (orientation() == Qt::Horizontal ? Qt::SizeHorCursor : Qt::SizeVerCursor) : Qt::ArrowCursor;
		if (cursor().shape() != shape) { setCursor(shape); }
	}
	IntModel* m_editModel = nullptr;
	Transform m_toDisplay;
	Transform m_fromDisplay;
	QString m_hint;
	std::function<void()> m_reset;
	std::function<int(int, int)> m_wheelStep;
};
}


constexpr int BUFFERSIZE_RESOLUTION = 32;

inline void labelWidget(QWidget * w, const QString & txt)
{
	auto title = new QLabel(txt, w);
	QFont f = title->font();
	f.setWeight(QFont::DemiBold);
	title->setFont(f);

	QBoxLayout * boxLayout = dynamic_cast<QBoxLayout *>(w->layout());
	assert(boxLayout);

	boxLayout->addWidget(title);
}




SetupDialog::SetupDialog(QWidget* parent, ConfigTab tab_to_open) :
	QDialog(parent),
	m_tooltips(!ConfigManager::inst()->value(
			"tooltips", "disabled").toInt()),
	m_displayWaveform(ConfigManager::inst()->value(
			"ui", "displaywaveform", "1").toInt()),
	m_printNoteLabels(ConfigManager::inst()->value(
			"ui", "printnotelabels").toInt()),
	m_showFaderTicks(ConfigManager::inst()->value(
			"ui", "showfaderticks").toInt()),
	m_compactTrackButtons(ConfigManager::inst()->value(
			"ui", "compacttrackbuttons").toInt()),
	m_oneInstrumentTrackWindow(ConfigManager::inst()->value(
			"ui", "oneinstrumenttrackwindow").toInt()),
	m_sideBarOnRight(ConfigManager::inst()->value(
			"ui", "sidebaronright").toInt()),
	m_ownWindowFrame(ConfigManager::inst()->value(
			"ui", "ownwindowframe", "1").toInt()),
	m_uiAnimations(ConfigManager::inst()->uiAnimationsEnabled()),
	m_letPreviewsFinish(ConfigManager::inst()->value(
			"ui", "letpreviewsfinish").toInt()),
	m_soloLegacyBehavior(ConfigManager::inst()->value(
			"app", "sololegacybehavior", "0").toInt()),
	m_trackDeletionWarning(ConfigManager::inst()->value(
			"ui", "trackdeletionwarning", "1").toInt()),
	m_mixerChannelDeletionWarning(ConfigManager::inst()->value(
			"ui", "mixerchanneldeletionwarning", "1").toInt()),
	m_MMPZ(!ConfigManager::inst()->value(
			"app", "nommpz").toInt()),
	m_disableBackup(!ConfigManager::inst()->value(
			"app", "disablebackup").toInt()),
	m_openLastProject(ConfigManager::inst()->value(
			"app", "openlastproject").toInt()),
	m_detachBehavior{ConfigManager::inst()->value("ui", "detachbehavior", "show")},
	m_loopMarkerMode{ConfigManager::inst()->value("app", "loopmarkermode", "dual")},
	m_autoScroll(ConfigManager::inst()->value("ui", "autoscroll", "stepped")),
	m_lang(ConfigManager::inst()->value(
			"app", "language")),
	m_saveInterval(	ConfigManager::inst()->value(
			"ui", "saveinterval").toInt() < 1 ?
			MainWindow::DEFAULT_SAVE_INTERVAL_MINUTES :
			ConfigManager::inst()->value(
			"ui", "saveinterval").toInt()),
	m_enableAutoSave(ConfigManager::inst()->value(
			"ui", "enableautosave", "1").toInt()),
	m_enableRunningAutoSave(ConfigManager::inst()->value(
			"ui", "enablerunningautosave", "0").toInt()),
	m_smoothScroll(ConfigManager::inst()->value(
			"ui", "smoothscroll").toInt()),
	m_animateAFP(ConfigManager::inst()->value(
			"ui", "animateafp", "1").toInt()),
	m_vstEmbedMethod(ConfigManager::inst()->vstEmbedMethod()),
	m_vstAlwaysOnTop(ConfigManager::inst()->value(
			"ui", "vstalwaysontop").toInt()),
	m_disableAutoQuit(ConfigManager::inst()->value(
			"ui", "disableautoquit", "1").toInt()),
	m_bufferSize(ConfigManager::inst()->value(
			"audioengine", "framesperaudiobuffer", QString::number(DEFAULT_AUDIO_BUFFER_SIZE)).toInt()),
	m_mixSanitization(ConfigManager::inst()->value(
			"audioengine", "sanitizemix", "1").toInt()),
	m_sampleRate(ConfigManager::inst()->value(
			"audioengine", "samplerate").toInt()),
	m_midiAutoQuantize(ConfigManager::inst()->value(
			"midi", "autoquantize", "0").toInt() != 0),
	m_workingDir(QDir::toNativeSeparators(ConfigManager::inst()->workingDir())),
	m_vstDir(QDir::toNativeSeparators(ConfigManager::inst()->vstDir())),
	m_ladspaDir(QDir::toNativeSeparators(ConfigManager::inst()->ladspaDir())),
	m_gigDir(QDir::toNativeSeparators(ConfigManager::inst()->gigDir())),
	m_sf2Dir(QDir::toNativeSeparators(ConfigManager::inst()->sf2Dir())),
#ifdef LMMS_HAVE_FLUIDSYNTH
	m_sf2File(QDir::toNativeSeparators(ConfigManager::inst()->sf2File())),
#endif
	m_themeDir(QDir::toNativeSeparators(ConfigManager::inst()->themeDir())),
	m_backgroundPicFile(QDir::toNativeSeparators(ConfigManager::inst()->backgroundPicFile()))
{
	new SetupSpinHover(this);
	setWindowIcon(embed::getIconPixmap("setup_general"));
	setWindowTitle(tr("Settings"));
	setWindowFlag(Qt::WindowContextHelpButtonHint, false);
	setModal(true);

	Engine::projectJournal()->setJournalling(false);


	// Main widget.
	auto main_w = new QWidget(this);

	// Vertical layout.
	auto vlayout = new QVBoxLayout(this);
	vlayout->setSpacing(0);
	vlayout->setContentsMargins(0, 0, 0, 0);

	// Horizontal layout.
	auto hlayout = new QHBoxLayout(main_w);
	hlayout->setSpacing(0);
	hlayout->setContentsMargins(0, 0, 0, 0);

	// Tab bar for the main tabs.
	m_tabBar = new TabBar(main_w, QBoxLayout::TopToBottom);
	m_tabBar->setExclusive(true);
	m_tabBar->setFixedWidth(72);

	// Settings widget.
	auto settings_w = new QWidget(main_w);

	auto settingsLayout = new QGridLayout(settings_w);

	// General widget.
	auto general_w = new QWidget(settings_w);
	auto general_layout = new QVBoxLayout(general_w);
	general_layout->setSpacing(10);
	general_layout->setContentsMargins(0, 0, 0, 0);
	labelWidget(general_w, tr("General"));

	// General scroll area.
	auto generalScroll = new QScrollArea(general_w);
	generalScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
	generalScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

	// General controls widget.
	auto generalControls = new QWidget(general_w);

	// Path selectors layout.
	auto generalControlsLayout = new QVBoxLayout;
	generalControlsLayout->setSpacing(10);
	generalControlsLayout->setContentsMargins(0, 0, 0, 0);

	auto addCheckBox = [&](const QString& ledText, QWidget* parent, QBoxLayout * layout,
									  bool initialState, const char* toggledSlot, bool showRestartWarning) -> QCheckBox * {
		auto checkBox = new QCheckBox(ledText, parent);
		checkBox->setChecked(initialState);
		connect(checkBox, SIGNAL(toggled(bool)), this, toggledSlot);

		if (showRestartWarning)
		{
			connect(checkBox, SIGNAL(toggled(bool)), this, SLOT(showRestartWarning()));
		}

		if (layout)
		{
			layout->addWidget(checkBox);
		}

		return checkBox;
	};

	const auto makeResetButton = [this](QWidget* parent)
	{
		auto* button = new QToolButton(parent);
		button->setFixedSize(32, 32); // 30 px plate with the shared 1 px margin
		button->setIconSize(QSize(icon::Medium, icon::Medium));
		button->setIcon(embed::getIconPixmap("reload", icon::Medium, icon::Medium));
		button->setToolTip(tr("Reset to default value"));
		installNeonToolButton(button);
		return button;
	};

	// GUI tab.
	QGroupBox * guiGroupBox = new QGroupBox(tr("Graphical user interface (GUI)"), generalControls);
	QVBoxLayout * guiGroupLayout = new QVBoxLayout(guiGroupBox);

	addCheckBox(tr("Enable tooltips"), guiGroupBox, guiGroupLayout,
		m_tooltips, SLOT(toggleTooltips(bool)), true);
	addCheckBox(tr("Enable master oscilloscope by default"), guiGroupBox, guiGroupLayout,
		m_displayWaveform, SLOT(toggleDisplayWaveform(bool)), true);
	addCheckBox(tr("Enable all note labels in Piano Roll"), guiGroupBox, guiGroupLayout,
		m_printNoteLabels, SLOT(toggleNoteLabels(bool)), false);
	addCheckBox(tr("Show fader ticks"), guiGroupBox, guiGroupLayout,
		m_showFaderTicks, SLOT(toggleShowFaderTicks(bool)), false);
	addCheckBox(tr("Use compact track buttons by default"), guiGroupBox, guiGroupLayout,
		m_compactTrackButtons, SLOT(toggleCompactTrackButtons(bool)), true);
	addCheckBox(tr("Enable one instrument track window mode"), guiGroupBox, guiGroupLayout,
		m_oneInstrumentTrackWindow, SLOT(toggleOneInstrumentTrackWindow(bool)), true);
	addCheckBox(tr("Show sidebar on the right-hand side"), guiGroupBox, guiGroupLayout,
		m_sideBarOnRight, SLOT(toggleSideBarOnRight(bool)), true);
	auto* ownFrameCheckBox = addCheckBox(tr("Use the LMMS window frame"), guiGroupBox, guiGroupLayout,
		m_ownWindowFrame, SLOT(toggleOwnWindowFrame(bool)), true);
	ownFrameCheckBox->setToolTip(tr("Draw the main window title bar in LMMS instead of using "
		"the window manager decoration. Restart LMMS to apply."));
	addCheckBox(tr("Let sample previews continue when mouse is released"), guiGroupBox, guiGroupLayout,
		m_letPreviewsFinish, SLOT(toggleLetPreviewsFinish(bool)), false);
	addCheckBox(tr("Mute automation tracks during solo"), guiGroupBox, guiGroupLayout,
		m_soloLegacyBehavior, SLOT(toggleSoloLegacyBehavior(bool)), false);
	addCheckBox(tr("Show warning when deleting tracks"), guiGroupBox, guiGroupLayout,
		m_trackDeletionWarning, SLOT(toggleTrackDeletionWarning(bool)), false);
	addCheckBox(tr("Show warning when deleting a mixer channel that is in use"), guiGroupBox, guiGroupLayout,
		m_mixerChannelDeletionWarning,	SLOT(toggleMixerChannelDeletionWarning(bool)), false);

	m_uiScaleSpinBox = new QSpinBox(guiGroupBox);
	m_uiScaleSpinBox->setObjectName("uiScaleSpinBox");
	// The special minimum represents automatic mode; all other values are
	// percentages and can be entered precisely, rather than in fixed steps.
	m_uiScaleSpinBox->setRange(49, 200);
	m_uiScaleSpinBox->setSpecialValueText(tr("Follow system"));
	m_uiScaleSpinBox->setSuffix("%");
	m_uiScaleSpinBox->setSingleStep(1);
	const int configuredScale = ConfigManager::inst()->value("ui", "uiscale", "0").toInt();
	m_uiScaleSpinBox->setValue(configuredScale >= 50 && configuredScale <= 200 ? configuredScale : 49);
	m_uiScaleSpinBox->setToolTip(tr("Follow the system text scale where available, or choose a percentage. "
		"The display scale still applies. Restart LMMS to apply."));
	connect(m_uiScaleSpinBox, qOverload<int>(&QSpinBox::valueChanged),
		this, &SetupDialog::showRestartWarning);
	auto* uiScaleLabel = new QLabel(tr("Interface scale"), guiGroupBox);
	uiScaleLabel->setBuddy(m_uiScaleSpinBox);
	// Native Wayland cannot carry an extra factor on top of the compositor's
	// buffer scale without leaving half-pixel seams, so the interface always
	// follows the desktop scale there.
	if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"), Qt::CaseInsensitive))
	{
		m_uiScaleSpinBox->setEnabled(false);
		m_uiScaleSpinBox->setToolTip(tr("Wayland uses the desktop display scale. "
			"Change it in the system settings."));
		uiScaleLabel->setEnabled(false);
	}
	guiGroupLayout->addWidget(uiScaleLabel);
	guiGroupLayout->addWidget(m_uiScaleSpinBox);

	m_pluginUiScaleSpinBox = new QSpinBox(guiGroupBox);
	m_pluginUiScaleSpinBox->setObjectName("pluginUiScaleSpinBox");
	m_pluginUiScaleSpinBox->setRange(49, 200);
	m_pluginUiScaleSpinBox->setSpecialValueText(tr("Follow display scale"));
	m_pluginUiScaleSpinBox->setSuffix("%");
	m_pluginUiScaleSpinBox->setSingleStep(1);
	const int configuredPluginScale = ConfigManager::inst()->value(
		"ui", "pluginscale", "0").toInt();
	m_pluginUiScaleSpinBox->setValue(
		configuredPluginScale >= 50 && configuredPluginScale <= 200
			? configuredPluginScale : 49);
	m_pluginUiScaleSpinBox->setToolTip(tr(
		"Scale plugin GUIs that support content scaling (VST3, CLAP, LV2). "
		"Fixed-size plugin GUIs keep their natural size. Restart LMMS to apply."));
	connect(m_pluginUiScaleSpinBox, qOverload<int>(&QSpinBox::valueChanged),
		this, &SetupDialog::showRestartWarning);
	auto* pluginUiScaleLabel = new QLabel(tr("Plugin UI scale"), guiGroupBox);
	pluginUiScaleLabel->setBuddy(m_pluginUiScaleSpinBox);
	guiGroupLayout->addWidget(pluginUiScaleLabel);
	guiGroupLayout->addWidget(m_pluginUiScaleSpinBox);

	m_detachBehaviorComboBox = new QComboBox{guiGroupBox};

	m_detachBehaviorComboBox->addItem(tr("Attach and show when closed"), "show");
	m_detachBehaviorComboBox->addItem(tr("Attach and hide when closed"), "hide");
	m_detachBehaviorComboBox->addItem(tr("Always detached"), "detached");

	m_detachBehaviorComboBox->setCurrentIndex(m_detachBehaviorComboBox->findData(m_detachBehavior));
	connect(m_detachBehaviorComboBox, qOverload<int>(&QComboBox::currentIndexChanged),
		this, &SetupDialog::detachBehaviorChanged);

	guiGroupLayout->addWidget(new QLabel{tr("Detached window behavior"), guiGroupBox});
	guiGroupLayout->addWidget(m_detachBehaviorComboBox);

	m_loopMarkerComboBox = new QComboBox{guiGroupBox};

	m_loopMarkerComboBox->addItem(tr("Dual-button"), "dual");
	m_loopMarkerComboBox->addItem(tr("Grab closest"), "closest");
	m_loopMarkerComboBox->addItem(tr("Handles"), "handles");

	m_loopMarkerComboBox->setCurrentIndex(m_loopMarkerComboBox->findData(m_loopMarkerMode));
	connect(m_loopMarkerComboBox, qOverload<int>(&QComboBox::currentIndexChanged),
		this, &SetupDialog::loopMarkerModeChanged);

	guiGroupLayout->addWidget(new QLabel{tr("Loop edit mode"), guiGroupBox});
	guiGroupLayout->addWidget(m_loopMarkerComboBox);

	m_autoScrollComboBox = new QComboBox{guiGroupBox};
	m_autoScrollComboBox->addItem(tr("Disabled"), TimeLineWidget::AutoScrollDisabledString);
	m_autoScrollComboBox->addItem(tr("Stepped (Scroll once the playhead goes out of view)"), TimeLineWidget::AutoScrollSteppedString);
	m_autoScrollComboBox->addItem(tr("Continuous (Scroll constantly to keep the playhead in the center)"), TimeLineWidget::AutoScrollContinuousString);
	m_autoScrollComboBox->setCurrentIndex(m_autoScrollComboBox->findData(m_autoScroll));
	connect(m_autoScrollComboBox, qOverload<int>(&QComboBox::currentIndexChanged),
		this, [this](){ m_autoScroll = m_autoScrollComboBox->currentData().toString(); });

	guiGroupLayout->addWidget(new QLabel{tr("Default autoscroll mode"), guiGroupBox});
	guiGroupLayout->addWidget(m_autoScrollComboBox);

	m_autoScrollResumeDelaySpinBox = new QSpinBox{guiGroupBox};
	m_autoScrollResumeDelaySpinBox->setRange(0, 10);
	m_autoScrollResumeDelaySpinBox->setSuffix(tr(" s"));
	m_autoScrollResumeDelaySpinBox->setToolTip(tr("Time without scrollbar interaction before auto-scrolling resumes. 0 resumes immediately."));
	m_autoScrollResumeDelaySpinBox->setValue(
		ConfigManager::inst()->value("ui", "autoscrollresumedelay", "2").toInt());

	guiGroupLayout->addWidget(new QLabel{tr("Auto-scroll resume delay"), guiGroupBox});
	guiGroupLayout->addWidget(m_autoScrollResumeDelaySpinBox);

	m_undoStepsSpinBox = new QSpinBox{guiGroupBox};
	m_undoStepsSpinBox->setRange(ProjectJournal::MinUndoStates, ProjectJournal::MaxUndoStates);
	m_undoStepsSpinBox->setToolTip(tr("How many undo steps are kept in memory. Larger values use more memory."));
	m_undoStepsSpinBox->setValue(
		ConfigManager::inst()->value("ui", "undosteps", QString::number(ProjectJournal::DefaultUndoStates)).toInt());

	guiGroupLayout->addWidget(new QLabel{tr("Undo steps"), guiGroupBox});
	guiGroupLayout->addWidget(m_undoStepsSpinBox);

	generalControlsLayout->addWidget(guiGroupBox);

	generalControlsLayout->addSpacing(10);

	// Projects tab.
	QGroupBox * projectsGroupBox = new QGroupBox(tr("Projects"), generalControls);
	QVBoxLayout * projectsGroupLayout = new QVBoxLayout(projectsGroupBox);

	addCheckBox(tr("Compress project files by default"), projectsGroupBox, projectsGroupLayout,
		m_MMPZ, SLOT(toggleMMPZ(bool)), true);
	addCheckBox(tr("Create a backup file when saving a project"), projectsGroupBox, projectsGroupLayout,
		m_disableBackup, SLOT(toggleDisableBackup(bool)), false);
	addCheckBox(tr("Reopen last project on startup"), projectsGroupBox, projectsGroupLayout,
		m_openLastProject, SLOT(toggleOpenLastProject(bool)), false);

	generalControlsLayout->addWidget(projectsGroupBox);

	generalControlsLayout->addSpacing(10);

	// Language tab.
	QGroupBox * languageGroupBox = new QGroupBox(tr("Language"), generalControls);
	QVBoxLayout * languageGroupLayout = new QVBoxLayout(languageGroupBox);

	auto changeLang = new QComboBox(languageGroupBox);
	languageGroupLayout->addWidget(changeLang);

	QDir dir(ConfigManager::inst()->localeDir());
	QStringList fileNames = dir.entryList(QStringList("*.qm"));
	for(int i = 0; i < fileNames.size(); ++i)
	{
		// Extract ISO-639 language code from filename
		fileNames[i].truncate(fileNames[i].lastIndexOf('.'));
		// Skip invalid language codes
		QLocale locale(fileNames[i]);
		if (locale.language() == QLocale::C)
		{
			continue;
		}
		// Display the native language name or fallback to the English name
		QString langName = locale.nativeLanguageName();
		if (langName.isEmpty())
		{
			langName = QLocale::languageToString(locale.language());
		}
		m_languages.append(fileNames[i]);
		changeLang->addItem(langName);
	}

	// If language unset, fallback to system language when available.
	if(m_lang == "")
	{
		QString tmp = QLocale::system().name().left(2);
		if(m_languages.contains(tmp))
		{
			m_lang = tmp;
		}
		else
		{
			m_lang = "en";
		}
	}

	for(int i = 0; i < changeLang->count(); ++i)
	{
		if(m_lang == m_languages.at(i))
		{
			changeLang->setCurrentIndex(i);
			break;
		}
	}

	connect(changeLang, SIGNAL(currentIndexChanged(int)),
			this, SLOT(setLanguage(int)));
	connect(changeLang, SIGNAL(currentIndexChanged(int)),
			this, SLOT(showRestartWarning()));

	generalControlsLayout->addWidget(languageGroupBox);
	generalControlsLayout->addSpacing(10);

	// General layout ordering.
	generalControlsLayout->addStretch();
	generalControls->setLayout(generalControlsLayout);
	generalScroll->setWidget(generalControls);
	generalScroll->setWidgetResizable(true);
	general_layout->addWidget(generalScroll, 1);



	// Performance widget.
	auto performance_w = new QWidget(settings_w);
	auto performance_layout = new QVBoxLayout(performance_w);
	performance_layout->setSpacing(10);
	performance_layout->setContentsMargins(0, 0, 0, 0);
	labelWidget(performance_w,
			tr("Performance"));


	// Autosave tab.
	QGroupBox * autoSaveBox = new QGroupBox(tr("Autosave"), performance_w);
	QVBoxLayout * autoSaveLayout = new QVBoxLayout(autoSaveBox);
	QHBoxLayout * autoSaveSubLayout = new QHBoxLayout();

	auto* autoSaveSlider = new SetupSlider(Qt::Horizontal, autoSaveBox);
	m_saveIntervalSlider = autoSaveSlider;
	m_saveIntervalSlider->setValue(m_saveInterval);
	m_saveIntervalSlider->setRange(1, 20);
	m_saveIntervalSlider->setTickInterval(1);
	m_saveIntervalSlider->setPageStep(1);
	m_saveIntervalSlider->setTickPosition(QSlider::TicksBelow);
	autoSaveSlider->setResetAction([this] { resetAutoSave(); });
	autoSaveSlider->setValueDisplay({}, {}, InlineValueEditor::rangeHint(1, 20, tr("minutes")));

	connect(m_saveIntervalSlider, SIGNAL(valueChanged(int)),
			this, SLOT(setAutoSaveInterval(int)));

	auto autoSaveResetBtn = makeResetButton(autoSaveBox);
	connect(autoSaveResetBtn, SIGNAL(clicked()),
		this, SLOT(resetAutoSave()));

	autoSaveSubLayout->addWidget(m_saveIntervalSlider);
	autoSaveSubLayout->addWidget(autoSaveResetBtn);

	autoSaveLayout->addLayout(autoSaveSubLayout);

	m_saveIntervalLbl = new QLabel(autoSaveBox);
	setAutoSaveInterval(m_saveIntervalSlider->value());
	autoSaveLayout->addWidget(m_saveIntervalLbl);

	m_autoSave = addCheckBox(tr("Enable autosave"), autoSaveBox, autoSaveLayout,
		m_enableAutoSave, SLOT(toggleAutoSave(bool)), false);

	m_runningAutoSave = addCheckBox(tr("Allow autosave while playing"), autoSaveBox, autoSaveLayout,
		m_enableRunningAutoSave, SLOT(toggleRunningAutoSave(bool)), false);

	m_saveIntervalSlider->setEnabled(m_enableAutoSave);
	m_runningAutoSave->setVisible(m_enableAutoSave);


	// UI effect vs. performance tab.
	QGroupBox * uiFxBox = new QGroupBox(tr("User interface (UI) effects vs. performance"), performance_w);
	QVBoxLayout * uiFxLayout = new QVBoxLayout(uiFxBox);

	addCheckBox(tr("Enable interface animations"), uiFxBox, uiFxLayout,
		m_uiAnimations, SLOT(toggleUiAnimations(bool)), false);
	addCheckBox(tr("Smooth scroll in Song Editor"), uiFxBox, uiFxLayout,
		m_smoothScroll, SLOT(toggleSmoothScroll(bool)), false);
	addCheckBox(tr("Display playback cursor in AudioFileProcessor"), uiFxBox, uiFxLayout,
		m_animateAFP, SLOT(toggleAnimateAFP(bool)), false);


	// Plugins group
	QGroupBox * pluginsBox = new QGroupBox(tr("Plugins"), performance_w);
	QVBoxLayout * pluginsLayout = new QVBoxLayout(pluginsBox);

	m_vstEmbedLbl = new QLabel(pluginsBox);
	m_vstEmbedLbl->setText(tr("VST plugins embedding:"));
	pluginsLayout->addWidget(m_vstEmbedLbl);

	m_vstEmbedComboBox = new QComboBox(pluginsBox);

	QStringList embedMethods = ConfigManager::availableVstEmbedMethods();
	m_vstEmbedComboBox->addItem(tr("No embedding"), "none");
	if(embedMethods.contains("qt"))
	{
		m_vstEmbedComboBox->addItem(tr("Embed using Qt API"), "qt");
	}
	if(embedMethods.contains("win32"))
	{
		m_vstEmbedComboBox->addItem(tr("Embed using native Win32 API"), "win32");
	}
	if(embedMethods.contains("xembed"))
	{
		m_vstEmbedComboBox->addItem(tr("Embed using XEmbed protocol"), "xembed");
	}
	m_vstEmbedComboBox->setCurrentIndex(m_vstEmbedComboBox->findData(m_vstEmbedMethod));
	connect(m_vstEmbedComboBox, SIGNAL(currentIndexChanged(int)),
			this, SLOT(vstEmbedMethodChanged()));
	pluginsLayout->addWidget(m_vstEmbedComboBox);

	auto* lv2UiLabel = new QLabel(tr("LV2 plugins UI:"), pluginsBox);
	pluginsLayout->addWidget(lv2UiLabel);

	auto* lv2UiComboBox = new QComboBox(pluginsBox);
	lv2UiComboBox->addItem(tr("Open in a separate window"), "floating");
	lv2UiComboBox->addItem(tr("Disabled"), "disabled");
	lv2UiComboBox->setCurrentIndex(lv2UiComboBox->findData(
		ConfigManager::inst()->lv2UiEmbedMethod()));
	connect(lv2UiComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, [lv2UiComboBox](int) {
			ConfigManager::inst()->setValue("ui", "lv2uimethod",
				lv2UiComboBox->currentData().toString());
		});
	pluginsLayout->addWidget(lv2UiComboBox);

	m_vstAlwaysOnTopCheckBox = addCheckBox(tr("Keep plugin windows on top when not embedded"), pluginsBox, pluginsLayout,
		m_vstAlwaysOnTop, SLOT(toggleVSTAlwaysOnTop(bool)), false);

	addCheckBox(tr("Keep effects running even without input"), pluginsBox, pluginsLayout,
		m_disableAutoQuit, SLOT(toggleDisableAutoQuit(bool)), false);


	// Performance layout ordering.
	performance_layout->addWidget(autoSaveBox);
	performance_layout->addWidget(uiFxBox);
	performance_layout->addWidget(pluginsBox);
	performance_layout->addStretch();



	// Audio widget.
	auto audio_w = new QWidget(settings_w);
	auto audio_layout = new QVBoxLayout(audio_w);
	audio_layout->setSpacing(10);
	audio_layout->setContentsMargins(0, 0, 0, 0);
	labelWidget(audio_w,
			tr("Audio"));

	// Audio interface group
	QGroupBox * audioInterfaceBox = new QGroupBox(tr("Audio interface"), audio_w);
	QVBoxLayout * audioInterfaceLayout = new QVBoxLayout(audioInterfaceBox);

	m_audioInterfaces = new QComboBox(audioInterfaceBox);
	audioInterfaceLayout->addWidget(m_audioInterfaces);

	// Ifaces-settings-widget.
	auto as_w = new QWidget(audio_w);

	auto as_w_layout = new QHBoxLayout(as_w);
	as_w_layout->setSpacing(0);
	as_w_layout->setContentsMargins(0, 0, 0, 0);

#ifdef LMMS_HAVE_JACK
	m_audioIfaceSetupWidgets[AudioJack::name()] =
			new AudioJack::setupWidget(as_w);
#endif

#ifdef LMMS_HAVE_ALSA
	m_audioIfaceSetupWidgets[AudioAlsa::name()] =
			new AudioAlsaSetupWidget(as_w);
#endif

#ifdef LMMS_HAVE_PULSEAUDIO
	m_audioIfaceSetupWidgets[AudioPulseAudio::name()] =
			new AudioPulseAudio::setupWidget(as_w);
#endif

#ifdef LMMS_HAVE_PORTAUDIO
	m_audioIfaceSetupWidgets[AudioPortAudio::name()] =
			new AudioPortAudioSetupWidget(as_w);
#endif

#ifdef LMMS_HAVE_SDL
	m_audioIfaceSetupWidgets[AudioSdl::name()] =
			new AudioSdl::setupWidget(as_w);
#endif

#ifdef LMMS_HAVE_SNDIO
	m_audioIfaceSetupWidgets[AudioSndio::name()] =
			new AudioSndio::setupWidget(as_w);
#endif

	m_audioIfaceSetupWidgets[AudioDummy::name()] =
			new AudioDummy::setupWidget(as_w);


	for(AswMap::iterator it = m_audioIfaceSetupWidgets.begin();
		it != m_audioIfaceSetupWidgets.end(); ++it)
	{
		m_audioIfaceNames[
			AudioDeviceSetupWidget::tr(it.key().toUtf8())] = it.key();
	}
	for(trMap::iterator it = m_audioIfaceNames.begin();
		it != m_audioIfaceNames.end(); ++it)
	{
		QWidget * audioWidget = m_audioIfaceSetupWidgets[it.value()];
		audioWidget->hide();
		as_w_layout->addWidget(audioWidget);
		m_audioInterfaces->addItem(it.key());
	}

	// If no preferred audio device is saved, save the current one.
	QString audioDevName = ConfigManager::inst()->value("audioengine", "audiodev");
	if (m_audioInterfaces->findText(audioDevName) < 0)
	{
		audioDevName = Engine::audioEngine()->audioDevName();
		ConfigManager::inst()->setValue("audioengine", "audiodev", audioDevName);
	}
	m_audioInterfaces->
		setCurrentIndex(m_audioInterfaces->findText(audioDevName));
	m_audioIfaceSetupWidgets[audioDevName]->show();

	connect(m_audioInterfaces, &QComboBox::textActivated, this, &SetupDialog::audioInterfaceChanged);

	auto sampleRateBox = new QGroupBox{tr("Sample rate"), audio_w};

	auto* sampleRateSlider = new SetupSlider{Qt::Horizontal};
	m_sampleRateSlider = sampleRateSlider;
	m_sampleRateSlider->setRange(0, SUPPORTED_SAMPLERATES.size() - 1);
	m_sampleRateSlider->setTickPosition(QSlider::TicksBelow);
	sampleRateSlider->setValueDisplay(
		[](float value) { return static_cast<float>(SUPPORTED_SAMPLERATES[static_cast<int>(value)]); },
		[](float value) {
			const auto it = std::min_element(SUPPORTED_SAMPLERATES.begin(), SUPPORTED_SAMPLERATES.end(),
				[value](int a, int b) { return std::abs(value - a) < std::abs(value - b); });
			return static_cast<float>(std::distance(SUPPORTED_SAMPLERATES.begin(), it));
		}, tr("Sample rate in Hz (nearest supported value)"));

	auto sampleRateResetButton = makeResetButton(sampleRateBox);

	auto sampleRateSubLayout = new QHBoxLayout{};
	sampleRateSubLayout->addWidget(m_sampleRateSlider);
	sampleRateSubLayout->addWidget(sampleRateResetButton);

	auto sampleRateLabel = new QLabel{sampleRateBox};
	auto sampleRateLayout = new QVBoxLayout{sampleRateBox};
	sampleRateLayout->addLayout(sampleRateSubLayout);
	sampleRateLayout->addWidget(sampleRateLabel);

	auto setSampleRate = [this, sampleRateLabel](int sampleRate)
	{	
		const auto it = std::ranges::find(SUPPORTED_SAMPLERATES, sampleRate);
		const auto index = it == SUPPORTED_SAMPLERATES.end() ? 0 : std::distance(SUPPORTED_SAMPLERATES.begin(), it);

		m_sampleRate = SUPPORTED_SAMPLERATES[index];
		m_sampleRateSlider->setValue(index);
		sampleRateLabel->setText(tr("Sample rate: %1").arg(m_sampleRate));
	};

	setSampleRate(m_sampleRate);
	sampleRateSlider->setResetAction([setSampleRate] { setSampleRate(SUPPORTED_SAMPLERATES.front()); });

	connect(m_sampleRateSlider, &QSlider::valueChanged, this, &SetupDialog::showRestartWarning);

	connect(m_sampleRateSlider, &QSlider::valueChanged, this,
		[setSampleRate](int value) { setSampleRate(SUPPORTED_SAMPLERATES[value]); });

	connect(sampleRateResetButton, &QToolButton::clicked, this,
		[setSampleRate] { setSampleRate(SUPPORTED_SAMPLERATES.front()); });

	// Buffer size group
	QGroupBox * bufferSizeBox = new QGroupBox(tr("Buffer size"), audio_w);
	QVBoxLayout * bufferSizeLayout = new QVBoxLayout(bufferSizeBox);
	QHBoxLayout * bufferSizeSubLayout = new QHBoxLayout();

	auto* bufferSizeSlider = new SetupSlider(Qt::Horizontal, bufferSizeBox);
	m_bufferSizeSlider = bufferSizeSlider;
	m_bufferSizeSlider->setRange(1, MAXIMUM_BUFFER_SIZE / BUFFERSIZE_RESOLUTION);
	m_bufferSizeSlider->setTickInterval(8);
	m_bufferSizeSlider->setPageStep(8);
	m_bufferSizeSlider->setValue(m_bufferSize / BUFFERSIZE_RESOLUTION);
	m_bufferSizeSlider->setTickPosition(QSlider::TicksBelow);
	bufferSizeSlider->setResetAction([this] { resetBufferSize(); });
	bufferSizeSlider->setValueDisplay(
		[](float value) { return value * BUFFERSIZE_RESOLUTION; },
		[](float value) { return value / BUFFERSIZE_RESOLUTION; },
		InlineValueEditor::rangeHint(BUFFERSIZE_RESOLUTION, MAXIMUM_BUFFER_SIZE, tr("frames")));
	bufferSizeSlider->setWheelStep([bufferSizeSlider](int direction, int step) {
		const int quantum = DEFAULT_BUFFER_SIZE / BUFFERSIZE_RESOLUTION;
		if (bufferSizeSlider->value() > quantum || (bufferSizeSlider->value() == quantum && direction > 0))
		{
			return std::max(quantum, ((step + quantum - 1) / quantum) * quantum);
		}
		return step;
	});

	connect(m_bufferSizeSlider, SIGNAL(valueChanged(int)),
			this, SLOT(setBufferSize(int)));
	connect(m_bufferSizeSlider, SIGNAL(valueChanged(int)),
			this, SLOT(showRestartWarning()));
	bufferSizeSubLayout->addWidget(m_bufferSizeSlider, 1);

	auto bufferSize_reset_btn = makeResetButton(bufferSizeBox);
	connect(bufferSize_reset_btn, SIGNAL(clicked()),
		this, SLOT(resetBufferSize()));
	bufferSizeSubLayout->addWidget(bufferSize_reset_btn);
	bufferSizeLayout->addLayout(bufferSizeSubLayout);

	m_bufferSizeLbl = new QLabel(bufferSizeBox);
	bufferSizeLayout->addWidget(m_bufferSizeLbl);

	m_bufferSizeWarnLbl = new QLabel(bufferSizeBox);
	m_bufferSizeWarnLbl->setWordWrap(true);
	bufferSizeLayout->addWidget(m_bufferSizeWarnLbl);

	setBufferSize(m_bufferSizeSlider->value());

	const auto otherBox = new QGroupBox(tr("Other"), audio_w);
	const auto otherBoxLayout = new QVBoxLayout{otherBox};

	const auto enableMixSanitizationCheckbox = addCheckBox(tr("Enable mix sanitization"), otherBox, otherBoxLayout,
		m_mixSanitization, SLOT(toggleMixSanitization(bool)), false);
	enableMixSanitizationCheckbox->setToolTip(tr("Provides protection from any plugins or tracks that generate "
												 "corrupted audio, but may negatively impact performance."));

	// Audio layout ordering.
	audio_layout->addWidget(audioInterfaceBox);
	audio_layout->addWidget(as_w);
	audio_layout->addWidget(sampleRateBox);
	audio_layout->addWidget(bufferSizeBox);
	audio_layout->addWidget(otherBox);
	audio_layout->addStretch();



	// MIDI widget.
	auto midi_w = new QWidget(settings_w);
	auto midi_layout = new QVBoxLayout(midi_w);
	midi_layout->setSpacing(10);
	midi_layout->setContentsMargins(0, 0, 0, 0);
	labelWidget(midi_w, tr("MIDI"));

	// MIDI interface group
	QGroupBox * midiInterfaceBox = new QGroupBox(tr("MIDI interface"), midi_w);
	QVBoxLayout * midiInterfaceLayout = new QVBoxLayout(midiInterfaceBox);

	m_midiInterfaces = new QComboBox(midiInterfaceBox);
	midiInterfaceLayout->addWidget(m_midiInterfaces);

	// Ifaces-settings-widget.
	auto ms_w = new QWidget(midi_w);

	auto ms_w_layout = new QHBoxLayout(ms_w);
	ms_w_layout->setSpacing(0);
	ms_w_layout->setContentsMargins(0, 0, 0, 0);

#ifdef LMMS_HAVE_ALSA
	m_midiIfaceSetupWidgets[MidiAlsaSeq::name()] =
			MidiSetupWidget::create<MidiAlsaSeq>(ms_w);
	m_midiIfaceSetupWidgets[MidiAlsaRaw::name()] =
			MidiSetupWidget::create<MidiAlsaRaw>(ms_w);
#endif

#ifdef LMMS_HAVE_JACK
	m_midiIfaceSetupWidgets[MidiJack::name()] =
			MidiSetupWidget::create<MidiJack>(ms_w);
#endif

#ifdef LMMS_HAVE_SNDIO
	m_midiIfaceSetupWidgets[MidiSndio::name()] =
			MidiSetupWidget::create<MidiSndio>(ms_w);
#endif

#ifdef LMMS_HAVE_WINMM
	m_midiIfaceSetupWidgets[MidiWinMM::name()] =
			MidiSetupWidget::create<MidiWinMM>(ms_w);
#endif

#ifdef LMMS_BUILD_APPLE
    m_midiIfaceSetupWidgets[MidiApple::name()] =
			MidiSetupWidget::create<MidiApple>(ms_w);
#endif

	m_midiIfaceSetupWidgets[MidiDummy::name()] =
			MidiSetupWidget::create<MidiDummy>(ms_w);


	for(MswMap::iterator it = m_midiIfaceSetupWidgets.begin();
		it != m_midiIfaceSetupWidgets.end(); ++it)
	{
		m_midiIfaceNames[
			MidiSetupWidget::tr(it.key().toUtf8())] = it.key();
	}
	for(trMap::iterator it = m_midiIfaceNames.begin();
		it != m_midiIfaceNames.end(); ++it)
	{
		QWidget * midiWidget = m_midiIfaceSetupWidgets[it.value()];
		midiWidget->hide();
		ms_w_layout->addWidget(midiWidget);
		m_midiInterfaces->addItem(it.key());
	}

	QString midiDevName = ConfigManager::inst()->value("audioengine", "mididev");
	if (m_midiInterfaces->findText(midiDevName) < 0)
	{
		midiDevName = Engine::audioEngine()->midiClientName();
		ConfigManager::inst()->setValue("audioengine", "mididev", midiDevName);
	}
	m_midiInterfaces->setCurrentIndex(m_midiInterfaces->findText(midiDevName));
	m_midiIfaceSetupWidgets[midiDevName]->show();

	connect(m_midiInterfaces, &QComboBox::textActivated, this, &SetupDialog::midiInterfaceChanged);

	// MIDI autoassign group
	QGroupBox * midiAutoAssignBox = new QGroupBox(tr("Automatically assign MIDI controller to selected track"), midi_w);
	QVBoxLayout * midiAutoAssignLayout = new QVBoxLayout(midiAutoAssignBox);

	m_assignableMidiDevices = new QComboBox(midiAutoAssignBox);
	midiAutoAssignLayout->addWidget(m_assignableMidiDevices);
	m_assignableMidiDevices->addItem("none");
	if ( !Engine::audioEngine()->midiClient()->isRaw() )
	{
		m_assignableMidiDevices->addItems(Engine::audioEngine()->midiClient()->readablePorts());
	}
	else
	{
		m_assignableMidiDevices->addItem("all");
	}
	int current = m_assignableMidiDevices->findText(ConfigManager::inst()->value("midi", "midiautoassign"));
	if (current >= 0)
	{
		m_assignableMidiDevices->setCurrentIndex(current);
	}

	// MIDI Recording tab
	auto* midiRecordingTab = new QGroupBox(tr("Behavior when recording"), midi_w);
	auto* midiRecordingLayout = new QVBoxLayout(midiRecordingTab);
	{
		auto *box = addCheckBox(tr("Auto-quantize notes in Piano Roll"),
								midiRecordingTab, midiRecordingLayout,
								m_midiAutoQuantize, SLOT(toggleMidiAutoQuantization(bool)),
								false);
		box->setToolTip(tr("If enabled, notes will be automatically quantized when recording them from a MIDI controller. If disabled, they are always recorded at the highest possible resolution."));
	}

	// MIDI layout ordering.
	midi_layout->addWidget(midiInterfaceBox);
	midi_layout->addWidget(ms_w);
	midi_layout->addWidget(midiAutoAssignBox);
	midi_layout->addWidget(midiRecordingTab);
	midi_layout->addStretch();



	// Paths widget.
	auto paths_w = new QWidget(settings_w);

	auto paths_layout = new QVBoxLayout(paths_w);
	paths_layout->setSpacing(10);
	paths_layout->setContentsMargins(0, 0, 0, 0);

	labelWidget(paths_w, tr("Paths"));


	// Paths scroll area.
	auto pathsScroll = new QScrollArea(paths_w);
	pathsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
	pathsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

	// Path selectors widget.
	auto pathSelectors = new QWidget(paths_w);

	// Path selectors layout.
	auto pathSelectorsLayout = new QVBoxLayout;
	pathSelectorsLayout->setSpacing(10);
	pathSelectorsLayout->setContentsMargins(0, 0, 0, 0);

	auto addPathEntry = [&](const QString& caption, const QString& content, const char* setSlot, const char* openSlot,
							QLineEdit*& lineEdit, const char* pixmap = "project_open") {
		auto pathEntryGroupBox = new QGroupBox(caption, pathSelectors);
		QHBoxLayout * pathEntryLayout = new QHBoxLayout(pathEntryGroupBox);

		lineEdit = new QLineEdit(content, pathEntryGroupBox);
		lineEdit->setProperty("lmmsPathField", true);
		lineEdit->setAccessibleName(caption);
		connect(lineEdit, SIGNAL(textChanged(const QString&)),
			this, setSlot);

		pathEntryLayout->addWidget(lineEdit, 1);

		auto selectBtn = new QPushButton(embed::getIconPixmap(pixmap, 14, 14), "", pathEntryGroupBox);
		selectBtn->setFixedWidth(24);
		selectBtn->setMinimumHeight(24);
		selectBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
		selectBtn->setAccessibleName(tr("Browse: %1").arg(caption));
		connect(selectBtn, SIGNAL(clicked()), this, openSlot);

		pathEntryLayout->addWidget(selectBtn, 0);

		pathSelectorsLayout->addWidget(pathEntryGroupBox);
		pathSelectorsLayout->addSpacing(10);
	};

	addPathEntry(tr("LMMS working directory"), m_workingDir,
		SLOT(setWorkingDir(const QString&)),
		SLOT(openWorkingDir()),
		m_workingDirLineEdit);
	addPathEntry(tr("VST plugins directory"), m_vstDir,
		SLOT(setVSTDir(const QString&)),
		SLOT(openVSTDir()),
		m_vstDirLineEdit);
	addPathEntry(tr("LADSPA plugins directories"), m_ladspaDir,
		SLOT(setLADSPADir(const QString&)),
		SLOT(openLADSPADir()),
		m_ladspaDirLineEdit, "add_folder");
	addPathEntry(tr("SF2 directory"), m_sf2Dir,
		SLOT(setSF2Dir(const QString&)),
		SLOT(openSF2Dir()),
		m_sf2DirLineEdit);
#ifdef LMMS_HAVE_FLUIDSYNTH
	addPathEntry(tr("Default SF2"), m_sf2File,
		SLOT(setSF2File(const QString&)),
		SLOT(openSF2File()),
		m_sf2FileLineEdit);
#endif
	addPathEntry(tr("GIG directory"), m_gigDir,
		SLOT(setGIGDir(const QString&)),
		SLOT(openGIGDir()),
		m_gigDirLineEdit);
	{
		auto themeGroupBox = new QGroupBox(tr("Theme"), pathSelectors);
		auto themeLayout = new QHBoxLayout(themeGroupBox);

		m_themeComboBox = new QComboBox(themeGroupBox);
		populateThemes();
		themeLayout->addWidget(m_themeComboBox, 1);

		auto selectBtn = new QPushButton(embed::getIconPixmap("project_open", 14, 14), "", themeGroupBox);
		selectBtn->setFixedSize(24, 24);
		connect(selectBtn, SIGNAL(clicked()), this, SLOT(openThemeDir()));
		themeLayout->addWidget(selectBtn, 0);

		connect(m_themeComboBox, qOverload<int>(&QComboBox::currentIndexChanged),
			this, [this](int index)
			{
				if (index < 0) { return; }
				setThemeDir(m_themeComboBox->itemData(index).toString());
				showRestartWarning();
			});

		pathSelectorsLayout->addWidget(themeGroupBox);
		pathSelectorsLayout->addSpacing(10);
	}
	addPathEntry(tr("Background artwork"), m_backgroundPicFile,
		SLOT(setBackgroundPicFile(const QString&)),
		SLOT(openBackgroundPicFile()),
		m_backgroundPicFileLineEdit);

	pathSelectorsLayout->addStretch();

	pathSelectors->setLayout(pathSelectorsLayout);

	pathsScroll->setWidget(pathSelectors);
	pathsScroll->setWidgetResizable(true);

	paths_layout->addWidget(pathsScroll, 1);
	paths_layout->addStretch();

	// Allow long pages to keep their controls at their natural height, including
	// with larger fonts or a small screen.
	const auto scrollPage = [settings_w](QWidget* page)
	{
		auto* scroll = new QScrollArea(settings_w);
		scroll->setWidgetResizable(true);
		scroll->setWidget(page);
		return scroll;
	};
	auto* performancePage = scrollPage(performance_w);
	auto* audioPage = scrollPage(audio_w);
	auto* midiPage = scrollPage(midi_w);

	// Overlap the pages and retain their size hints while hidden. TabBar owns
	// their visibility, while the grid keeps the dialog's minimum size stable.
	for (auto* page : {general_w, static_cast<QWidget*>(performancePage),
		static_cast<QWidget*>(audioPage), static_cast<QWidget*>(midiPage), paths_w})
	{
		auto policy = page->sizePolicy();
		policy.setRetainSizeWhenHidden(true);
		page->setSizePolicy(policy);
		settingsLayout->addWidget(page, 0, 0);
	}

	// Major tabs ordering. Every page icon carries a NeonIconLight so the
	// active page lights up with the same animated glow as the sidebar pages.
	const auto addSettingsTab = [this](QWidget* page, const QString& title, int id,
		bool addStretch, const char* iconName)
	{
		auto* tab = m_tabBar->addTab(page, title, id, addStretch, true, false);
		tab->setIcon(embed::getIconPixmap(iconName));
		auto* light = new NeonIconLight(tab, icon::Tab, QColor("#18ed72"));
		light->setIcon(tab->icon());
		return tab;
	};

	addSettingsTab(general_w, tr("General"), 0, false, "setup_general");
	addSettingsTab(performancePage, tr("Performance"), 1, false, "setup_performance");
	addSettingsTab(audioPage, tr("Audio"), 2, false, "setup_audio");
	addSettingsTab(midiPage, tr("MIDI"), 3, false, "setup_midi");
	addSettingsTab(paths_w, tr("Paths"), 4, true, "setup_directories");

	m_tabBar->setActiveTab(static_cast<int>(tab_to_open));

	// Horizontal layout ordering.
	hlayout->addSpacing(2);
	hlayout->addWidget(m_tabBar);
	hlayout->addSpacing(10);
	hlayout->addWidget(settings_w);
	hlayout->addSpacing(10);

	// Extras widget and layout.
	auto extras_w = new QWidget(this);
	auto extras_layout = new QHBoxLayout(extras_w);
	extras_layout->setSpacing(0);
	extras_layout->setContentsMargins(0, 0, 0, 0);

	// Restart warning label.
	restartWarningLbl = new QLabel(
			tr("Some changes require restarting."), extras_w);
	restartWarningLbl->setObjectName("restartWarning");
	restartWarningLbl->hide();

	// OK button.
	auto ok_btn = new QPushButton(embed::getIconPixmap("apply"), tr("OK"), extras_w);
	connect(ok_btn, SIGNAL(clicked()),
			this, SLOT(accept()));

	// Cancel button.
	auto cancel_btn = new QPushButton(embed::getIconPixmap("cancel"), tr("Cancel"), extras_w);
	connect(cancel_btn, SIGNAL(clicked()),
			this, SLOT(reject()));

	// Extras layout ordering.
	extras_layout->addSpacing(10);
	extras_layout->addWidget(restartWarningLbl);
	extras_layout->addStretch();
	extras_layout->addWidget(ok_btn);
	extras_layout->addSpacing(10);
	extras_layout->addWidget(cancel_btn);
	extras_layout->addSpacing(10);

	// Vertical layout ordering.
	vlayout->addWidget(main_w, 1);
	vlayout->addSpacing(10);
	vlayout->addWidget(extras_w);
	vlayout->addSpacing(10);

	// Ensure that we cannot make the dialog smaller than it wants to be
	setMinimumWidth(width());

	// Keyboard order: the tab strip first, then the fields of the pages, then
	// the dialog buttons. The pages are built before the strip, so otherwise
	// Tab from the last option walks every tab button before reaching OK.
	{
		const auto tabButtons = m_tabBar->findChildren<TabButton*>();
		QList<QWidget*> ring;
		for (QWidget* widget = nextInFocusChain(); widget && widget != this;
			widget = widget->nextInFocusChain())
		{
			if (!isAncestorOf(widget) || !(widget->focusPolicy() & Qt::TabFocus)) { continue; }
			ring.append(widget);
		}

		QList<QWidget*> order;
		QList<QWidget*> strips;
		for (auto* button : tabButtons) { order.append(button); strips.append(button); }
		for (auto* widget : ring)
		{
			if (strips.contains(widget) || widget == ok_btn || widget == cancel_btn) { continue; }
			order.append(widget);
		}
		order.append(ok_btn);
		order.append(cancel_btn);

		for (int i = 0; i + 1 < order.size(); ++i) { setTabOrder(order[i], order[i + 1]); }
	}

	show();
}




SetupDialog::~SetupDialog()
{
	Engine::projectJournal()->setJournalling(true);
}




void SetupDialog::accept()
{
	/* Hide dialog before setting values. This prevents an obscure bug
	where non-embedded VST windows would steal focus and prevent LMMS
	from taking mouse input, rendering the application unusable. */
	QDialog::accept();

	ConfigManager::inst()->setValue("tooltips", "disabled",
					QString::number(!m_tooltips));
	ConfigManager::inst()->setValue("ui", "displaywaveform",
					QString::number(m_displayWaveform));
	ConfigManager::inst()->setValue("ui", "printnotelabels",
					QString::number(m_printNoteLabels));
	ConfigManager::inst()->setValue("ui", "showfaderticks",
					QString::number(m_showFaderTicks));
	ConfigManager::inst()->setValue("ui", "undosteps",
					QString::number(m_undoStepsSpinBox->value()));
	if (Engine::projectJournal())
	{
		Engine::projectJournal()->setMaxUndoStates(m_undoStepsSpinBox->value());
	}
	ConfigManager::inst()->setValue("ui", "compacttrackbuttons",
					QString::number(m_compactTrackButtons));
	ConfigManager::inst()->setValue("ui", "oneinstrumenttrackwindow",
					QString::number(m_oneInstrumentTrackWindow));
	ConfigManager::inst()->setValue("ui", "sidebaronright",
					QString::number(m_sideBarOnRight));
	ConfigManager::inst()->setValue("ui", "ownwindowframe",
					QString::number(m_ownWindowFrame));
	ConfigManager::inst()->setValue("ui", "animations", QString::number(m_uiAnimations));
	ConfigManager::inst()->setValue("ui", "uiscale", QString::number(
		m_uiScaleSpinBox->value() == m_uiScaleSpinBox->minimum() ? 0 : m_uiScaleSpinBox->value()));
	ConfigManager::inst()->setValue("ui", "pluginscale", QString::number(
		m_pluginUiScaleSpinBox->value() == m_pluginUiScaleSpinBox->minimum() ? 0 : m_pluginUiScaleSpinBox->value()));
	ConfigManager::inst()->setValue("ui", "letpreviewsfinish",
					QString::number(m_letPreviewsFinish));
	ConfigManager::inst()->setValue("app", "sololegacybehavior",
					QString::number(m_soloLegacyBehavior));
	ConfigManager::inst()->setValue("ui", "trackdeletionwarning",
					QString::number(m_trackDeletionWarning));
	ConfigManager::inst()->setValue("ui", "mixerchanneldeletionwarning",
					QString::number(m_mixerChannelDeletionWarning));
	ConfigManager::inst()->setValue("app", "nommpz",
					QString::number(!m_MMPZ));
	ConfigManager::inst()->setValue("app", "disablebackup",
					QString::number(!m_disableBackup));
	ConfigManager::inst()->setValue("app", "openlastproject",
					QString::number(m_openLastProject));
	ConfigManager::inst()->setValue("ui", "detachbehavior", m_detachBehavior);
	ConfigManager::inst()->setValue("app", "loopmarkermode", m_loopMarkerMode);
	ConfigManager::inst()->setValue("app", "language", m_lang);
	ConfigManager::inst()->setValue("ui", "autoscroll", m_autoScroll);
	ConfigManager::inst()->setValue("ui", "autoscrollresumedelay",
					QString::number(m_autoScrollResumeDelaySpinBox->value()));
	ConfigManager::inst()->setValue("ui", "saveinterval",
					QString::number(m_saveInterval));
	ConfigManager::inst()->setValue("ui", "enableautosave",
					QString::number(m_enableAutoSave));
	ConfigManager::inst()->setValue("ui", "enablerunningautosave",
					QString::number(m_enableRunningAutoSave));
	ConfigManager::inst()->setValue("ui", "smoothscroll",
					QString::number(m_smoothScroll));
	ConfigManager::inst()->setValue("ui", "animateafp",
					QString::number(m_animateAFP));
	ConfigManager::inst()->setValue("ui", "vstembedmethod",
					m_vstEmbedComboBox->currentData().toString());
	ConfigManager::inst()->setValue("ui", "vstalwaysontop",
					QString::number(m_vstAlwaysOnTop));
	ConfigManager::inst()->setValue("ui", "disableautoquit",
					QString::number(m_disableAutoQuit));
	ConfigManager::inst()->setValue("audioengine", "audiodev",
					m_audioIfaceNames[m_audioInterfaces->currentText()]);
	ConfigManager::inst()->setValue("audioengine", "sanitizemix",
					QString::number(m_mixSanitization));
	ConfigManager::inst()->setValue("audioengine", "samplerate",
					QString::number(m_sampleRate));
	ConfigManager::inst()->setValue("audioengine", "framesperaudiobuffer",
					QString::number(m_bufferSize));
	ConfigManager::inst()->setValue("audioengine", "mididev",
					m_midiIfaceNames[m_midiInterfaces->currentText()]);
	ConfigManager::inst()->setValue("midi", "midiautoassign",
					m_assignableMidiDevices->currentText());
	ConfigManager::inst()->setValue("midi", "autoquantize", QString::number(m_midiAutoQuantize));


	ConfigManager::inst()->setWorkingDir(QDir::fromNativeSeparators(m_workingDir));
	ConfigManager::inst()->setVSTDir(QDir::fromNativeSeparators(m_vstDir));
	ConfigManager::inst()->setLADSPADir(QDir::fromNativeSeparators(m_ladspaDir));
	ConfigManager::inst()->setSF2Dir(QDir::fromNativeSeparators(m_sf2Dir));
#ifdef LMMS_HAVE_FLUIDSYNTH
	ConfigManager::inst()->setSF2File(m_sf2File);
#endif
	ConfigManager::inst()->setGIGDir(QDir::fromNativeSeparators(m_gigDir));
	ConfigManager::inst()->setThemeDir(QDir::fromNativeSeparators(m_themeDir));
	ConfigManager::inst()->setBackgroundPicFile(m_backgroundPicFile);

	// Tell all audio-settings-widgets to save their settings.
	for(AswMap::iterator it = m_audioIfaceSetupWidgets.begin();
		it != m_audioIfaceSetupWidgets.end(); ++it)
	{
		it.value()->saveSettings();
	}
	// Tell all MIDI-settings-widgets to save their settings.
	for(MswMap::iterator it = m_midiIfaceSetupWidgets.begin();
		it != m_midiIfaceSetupWidgets.end(); ++it)
	{
		it.value()->saveSettings();
	}
	ConfigManager::inst()->saveConfigFile();
}




// General settings slots.

void SetupDialog::toggleTooltips(bool enabled)
{
	m_tooltips = enabled;
}


void SetupDialog::toggleDisplayWaveform(bool enabled)
{
	m_displayWaveform = enabled;
}


void SetupDialog::toggleNoteLabels(bool enabled)
{
	m_printNoteLabels = enabled;
}

void SetupDialog::toggleShowFaderTicks(bool enabled)
{
	m_showFaderTicks = enabled;
}

void SetupDialog::toggleCompactTrackButtons(bool enabled)
{
	m_compactTrackButtons = enabled;
}


void SetupDialog::toggleOneInstrumentTrackWindow(bool enabled)
{
	m_oneInstrumentTrackWindow = enabled;
}


void SetupDialog::toggleSideBarOnRight(bool enabled)
{
	m_sideBarOnRight = enabled;
}

void SetupDialog::toggleOwnWindowFrame(bool enabled)
{
	m_ownWindowFrame = enabled;
}

void SetupDialog::toggleUiAnimations(bool enabled)
{
	m_uiAnimations = enabled;
}


void SetupDialog::toggleLetPreviewsFinish(bool enabled)
{
	m_letPreviewsFinish = enabled;
}


void SetupDialog::toggleTrackDeletionWarning(bool enabled)
{
	m_trackDeletionWarning = enabled;
}

void SetupDialog::toggleMixerChannelDeletionWarning(bool enabled)
{
	m_mixerChannelDeletionWarning = enabled;
}


void SetupDialog::toggleMMPZ(bool enabled)
{
	m_MMPZ = enabled;
}


void SetupDialog::toggleDisableBackup(bool enabled)
{
	m_disableBackup = enabled;
}


void SetupDialog::toggleOpenLastProject(bool enabled)
{
	m_openLastProject = enabled;
}


void SetupDialog::detachBehaviorChanged()
{
	m_detachBehavior = m_detachBehaviorComboBox->currentData().toString();
}


void SetupDialog::loopMarkerModeChanged()
{
	m_loopMarkerMode = m_loopMarkerComboBox->currentData().toString();
}


void SetupDialog::setLanguage(int lang)
{
	m_lang = m_languages[lang];
}


void SetupDialog::toggleSoloLegacyBehavior(bool enabled)
{
	m_soloLegacyBehavior = enabled;
}


// Performance settings slots.

void SetupDialog::setAutoSaveInterval(int value)
{
	m_saveInterval = value;
	m_saveIntervalSlider->setValue(m_saveInterval);
	QString minutes = m_saveInterval > 1 ? tr("minutes") : tr("minute");
	minutes = QString("%1 %2").arg(QString::number(m_saveInterval), minutes);
	minutes = m_enableAutoSave ?  minutes : tr("Disabled");
	m_saveIntervalLbl->setText(
		tr("Autosave interval: %1").arg(minutes));
}


void SetupDialog::toggleAutoSave(bool enabled)
{
	m_enableAutoSave = enabled;
	m_saveIntervalSlider->setEnabled(enabled);
	m_runningAutoSave->setVisible(enabled);
	setAutoSaveInterval(m_saveIntervalSlider->value());
}


void SetupDialog::toggleRunningAutoSave(bool enabled)
{
	m_enableRunningAutoSave = enabled;
}


void SetupDialog::resetAutoSave()
{
	setAutoSaveInterval(MainWindow::DEFAULT_SAVE_INTERVAL_MINUTES);
	m_autoSave->setChecked(true);
	m_runningAutoSave->setChecked(false);
}


void SetupDialog::toggleSmoothScroll(bool enabled)
{
	m_smoothScroll = enabled;
}


void SetupDialog::toggleAnimateAFP(bool enabled)
{
	m_animateAFP = enabled;
}


void SetupDialog::vstEmbedMethodChanged()
{
	m_vstEmbedMethod = m_vstEmbedComboBox->currentData().toString();
	m_vstAlwaysOnTopCheckBox->setVisible(m_vstEmbedMethod == "none");
}


void SetupDialog::toggleVSTAlwaysOnTop(bool enabled)
{
	m_vstAlwaysOnTop = enabled;
}


void SetupDialog::toggleDisableAutoQuit(bool enabled)
{
	m_disableAutoQuit = enabled;
}

void SetupDialog::toggleMixSanitization(bool enabled)
{
	m_mixSanitization = enabled;
	Engine::audioEngine()->setSanitizationEnabled(m_mixSanitization);
}

void SetupDialog::audioInterfaceChanged(const QString & iface)
{
	for(AswMap::iterator it = m_audioIfaceSetupWidgets.begin();
		it != m_audioIfaceSetupWidgets.end(); ++it)
	{
		it.value()->hide();
	}

	m_audioIfaceSetupWidgets[m_audioIfaceNames[iface]]->show();
}


void SetupDialog::updateBufferSizeWarning(int value)
{
	QString text = "<ul>";
	// 'value' is not a power of 2 (for value > 0) and under 256. On buffer sizes larger than 256
	// lmms works with chunks of size 256 and only the final mix will use the actual buffer size.
	// Plugins don't see a larger buffer size than 256 so anything larger than this is functionally
	// a 'power of 2' value.
	if(((value & (value - 1)) != 0) && value < 256)
	{
		text += "<li>" + tr("The currently selected value is not a power of 2 "
					"(32, 64, 128, 256). Some plugins may not be available.") + "</li>";
	}
	if(value <= 32)
	{
		text += "<li>" + tr("The currently selected value is less than or equal to 32. "
					"Some plugins may not be available.") + "</li>";
	}
	text += "</ul>";
	m_bufferSizeWarnLbl->setText(text);
}


void SetupDialog::setBufferSize(int value)
{
	const int step = DEFAULT_BUFFER_SIZE / BUFFERSIZE_RESOLUTION;
	if(value > step && value % step)
	{
		int mod_value = value % step;
		if(mod_value < step / 2)
		{
			m_bufferSizeSlider->setValue(value - mod_value);
		}
		else
		{
			m_bufferSizeSlider->setValue(value + step - mod_value);
		}
		return;
	}

	if(m_bufferSizeSlider->value() != value)
	{
		m_bufferSizeSlider->setValue(value);
	}

	m_bufferSize = value * BUFFERSIZE_RESOLUTION;
	m_bufferSizeLbl->setText(tr("Frames: %1\nLatency: %2 ms").arg(m_bufferSize).arg(
		1000.0f * m_bufferSize / Engine::audioEngine()->outputSampleRate(), 0, 'f', 1));
	updateBufferSizeWarning(m_bufferSize);
}


void SetupDialog::resetBufferSize()
{
	setBufferSize(DEFAULT_AUDIO_BUFFER_SIZE / BUFFERSIZE_RESOLUTION);
}


// MIDI settings slots.

void SetupDialog::midiInterfaceChanged(const QString & iface)
{
	for(MswMap::iterator it = m_midiIfaceSetupWidgets.begin();
		it != m_midiIfaceSetupWidgets.end(); ++it)
	{
		it.value()->hide();
	}

	m_midiIfaceSetupWidgets[m_midiIfaceNames[iface]]->show();
}

void SetupDialog::toggleMidiAutoQuantization(bool enabled)
{
	m_midiAutoQuantize = enabled;
}


// Paths settings slots.

void SetupDialog::openWorkingDir()
{
	QString new_dir = FileDialog::getExistingDirectory(this,
		tr("Choose the LMMS working directory"), m_workingDir);
	if (!new_dir.isEmpty())
	{
		m_workingDirLineEdit->setText(new_dir);
	}
}


void SetupDialog::setWorkingDir(const QString & workingDir)
{
	m_workingDir = workingDir;
}


void SetupDialog::openVSTDir()
{
	QString new_dir = FileDialog::getExistingDirectory(this,
		tr("Choose your VST plugins directory"), m_vstDir);
	if (!new_dir.isEmpty())
	{
		m_vstDirLineEdit->setText(new_dir);
	}
}


void SetupDialog::setVSTDir(const QString & vstDir)
{
	m_vstDir = vstDir;
}


void SetupDialog::openLADSPADir()
{
	QString new_dir = FileDialog::getExistingDirectory(this,
		tr("Choose your LADSPA plugins directory"), m_ladspaDir);
	if (!new_dir.isEmpty())
	{
		if(m_ladspaDirLineEdit->text() == "")
		{
			m_ladspaDirLineEdit->setText(new_dir);
		}
		else
		{
			m_ladspaDirLineEdit->setText(m_ladspaDirLineEdit->text() + "," +
								new_dir);
		}
	}
}


void SetupDialog::setLADSPADir(const QString & ladspaDir)
{
	m_ladspaDir = ladspaDir;
}


void SetupDialog::openSF2Dir()
{
	QString new_dir = FileDialog::getExistingDirectory(this,
		tr("Choose your SF2 directory"), m_sf2Dir);
	if (!new_dir.isEmpty())
	{
		m_sf2DirLineEdit->setText(new_dir);
	}
}


void SetupDialog::setSF2Dir(const QString & sf2Dir)
{
	m_sf2Dir = sf2Dir;
}


void SetupDialog::openSF2File()
{
#ifdef LMMS_HAVE_FLUIDSYNTH
	QString new_file = FileDialog::getOpenFileName(this,
		tr("Choose your default SF2"), m_sf2File, "SoundFont 2 files (*.sf2)");

	if (!new_file.isEmpty())
	{
		m_sf2FileLineEdit->setText(new_file);
	}
#endif
}


void SetupDialog::setSF2File(const QString & sf2File)
{
#ifdef LMMS_HAVE_FLUIDSYNTH
	m_sf2File = sf2File;
#endif
}


void SetupDialog::openGIGDir()
{
	QString new_dir = FileDialog::getExistingDirectory(this,
		tr("Choose your GIG directory"), m_gigDir);
	if(!new_dir.isEmpty())
	{
		m_gigDirLineEdit->setText(new_dir);
	}
}


void SetupDialog::setGIGDir(const QString & gigDir)
{
	m_gigDir = gigDir;
}


void SetupDialog::populateThemes()
{
	QString current = m_themeDir;
	if (!current.endsWith('/')) { current += '/'; }

	// List the themes bundled with LMMS, i.e. the directories next to the
	// default theme that contain a style sheet.
	QDir themeRoot{QStringLiteral("data:/themes")};
	for (const auto& name : themeRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
	{
		if (!QFileInfo::exists(themeRoot.filePath(name) + "/style.css")) { continue; }
		m_themeComboBox->addItem(name, QStringLiteral("data:/themes/%1/").arg(name));
	}

	// The configured theme may live outside that directory.
	if (!current.isEmpty() && m_themeComboBox->findData(current) < 0)
	{
		m_themeComboBox->addItem(QDir(current).dirName(), current);
	}

	const int index = m_themeComboBox->findData(current);
	if (index >= 0) { m_themeComboBox->setCurrentIndex(index); }
}


void SetupDialog::openThemeDir()
{
	QString newDir = FileDialog::getExistingDirectory(this,
		tr("Choose your theme directory"), m_themeDir);
	if (newDir.isEmpty()) { return; }
	if (!newDir.endsWith('/')) { newDir += '/'; }

	int index = m_themeComboBox->findData(newDir);
	if (index < 0)
	{
		m_themeComboBox->addItem(QDir(newDir).dirName(), newDir);
		index = m_themeComboBox->count() - 1;
	}
	m_themeComboBox->setCurrentIndex(index);
}


void SetupDialog::setThemeDir(const QString & themeDir)
{
	m_themeDir = themeDir;
}


void SetupDialog::openBackgroundPicFile()
{
	QList<QByteArray> fileTypesList = QImageReader::supportedImageFormats();
	QString fileTypes;
	for(int i = 0; i < fileTypesList.count(); i++)
	{
		if(fileTypesList[i] != fileTypesList[i].toUpper())
		{
			if(!fileTypes.isEmpty())
			{
				fileTypes += " ";
			}
			fileTypes += "*." + QString(fileTypesList[i]);
		}
	}

	QString dir = (m_backgroundPicFile.isEmpty()) ?
		m_themeDir :
		m_backgroundPicFile;
	QString new_file = FileDialog::getOpenFileName(this,
		tr("Choose your background picture"), dir, "Picture files (" + fileTypes + ")");

	if(!new_file.isEmpty())
	{
		m_backgroundPicFileLineEdit->setText(new_file);
	}
}


void SetupDialog::setBackgroundPicFile(const QString & backgroundPicFile)
{
	m_backgroundPicFile = backgroundPicFile;
}




void SetupDialog::showRestartWarning()
{
	restartWarningLbl->show();
}


} // namespace lmms::gui
