set(LMMS_TEST_CACHE_DIR "${CMAKE_CURRENT_BINARY_DIR}/test-cache")

set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)

set(LMMS_TESTS
	src/core/ArrayVectorTest.cpp
	src/core/DelayLineTest.cpp
	src/core/AudioBufferTest.cpp
	src/core/AudioBusHandleTest.cpp
	src/core/AudioDeviceConvertTest.cpp
	src/core/AudioEngineTest.cpp
	src/core/AutomatableModelTest.cpp
	src/core/ConfigUpgradeTest.cpp
	src/core/DataFileGuardTest.cpp
	src/core/MixerSidechainTest.cpp
	src/core/HostedEffectTest.cpp
	src/core/HostedInstrumentTest.cpp
	src/core/HostedPluginModelsTest.cpp
	src/core/ParameterCurveTest.cpp
	src/core/PluginCrashReportTest.cpp
	src/core/PluginHostPolicyTest.cpp
	src/core/PluginProcessSupervisorTest.cpp
	src/core/PluginCatalogTest.cpp
	src/core/PluginScanCacheTest.cpp
	src/core/PluginScanNotifierTest.cpp
	src/core/PluginTransportTest.cpp
	src/core/ProjectRendererTest.cpp
	src/core/ProjectSaveTest.cpp
	src/core/Base64Test.cpp
	src/core/MathTest.cpp
	src/core/ProjectVersionTest.cpp
	src/core/RelativePathsTest.cpp
	src/core/SampleDecoderTest.cpp
	src/core/SampleThumbnailCacheTest.cpp
	src/core/SongAutomationTest.cpp
	src/core/TempoMapTest.cpp
	src/core/TimelineTest.cpp
	src/core/TimePosTest.cpp
	src/core/ValidationTest.cpp
	src/core/X11EditorWindowTest.cpp
	src/core/InlineValueEditorTest.cpp
	src/gui/ToolButtonTest.cpp
	src/gui/UiFeedbackTest.cpp
	src/gui/CaptionWidgetsTest.cpp
	src/gui/CompactItemDelegateTest.cpp
	src/gui/ScrollBarStyleTest.cpp
	src/gui/SideBarWorkspaceTest.cpp
	src/gui/SetupUiScaleTest.cpp
	src/gui/BarModelEditorTest.cpp
	src/gui/PianoRollRecordingTest.cpp
	src/gui/SongEditorScrollTest.cpp
	src/gui/FontScaleTest.cpp
	src/gui/IconTest.cpp
	src/gui/AutomatableSliderTest.cpp
	src/gui/AccessibilityTest.cpp
	src/gui/TabOrderTest.cpp
	src/gui/EditorShortcutsTest.cpp
	src/gui/FileBrowserTest.cpp
	src/gui/HostedPluginPanelTest.cpp
	src/gui/PluginBrowserFavoritesTest.cpp
	src/gui/PluginScanManagerDialogTest.cpp
	src/gui/SubWindowTest.cpp
	src/gui/LcdFloatSpinBoxTest.cpp
	src/gui/DropDownInteractionTest.cpp
	src/gui/EffectSelectDialogTest.cpp
	src/tracks/AutomationTrackTest.cpp
	src/tracks/InstrumentTrackTest.cpp
	src/tracks/MidiClipTest.cpp
	src/tracks/NoteOffsetTest.cpp
)

if(LMMS_HAVE_LV2)
	list(APPEND LMMS_TESTS src/core/Lv2PresetTest.cpp)
	list(APPEND LMMS_TESTS src/core/Lv2PortTest.cpp)
	list(APPEND LMMS_TESTS src/core/Lv2HostClientTest.cpp)
	list(APPEND LMMS_TESTS src/core/Lv2ProcTest.cpp)
	list(APPEND LMMS_TESTS src/core/Lv2PluginHostTest.cpp)

	add_library(FakeLv2Gain MODULE plugins/fake-lv2-gain/gain.c)
	target_include_directories(FakeLv2Gain PRIVATE ${LV2_INCLUDE_DIRS})
	set_target_properties(FakeLv2Gain PROPERTIES
		PREFIX ""
		# The bundle manifests reference "gain.so"; keep that name on every
		# platform so lilv can open the module (Windows accepts any suffix).
		SUFFIX ".so"
		OUTPUT_NAME "gain"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-gain.lv2"
	)
	configure_file(plugins/fake-lv2-gain/manifest.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-gain.lv2/manifest.ttl" COPYONLY)
	configure_file(plugins/fake-lv2-gain/gain.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-gain.lv2/gain.ttl" COPYONLY)

	add_library(FakeLv2Midi MODULE plugins/fake-lv2-midi/midi.c)
	target_include_directories(FakeLv2Midi PRIVATE ${LV2_INCLUDE_DIRS})
	set_target_properties(FakeLv2Midi PROPERTIES
		PREFIX ""
		SUFFIX ".so"
		OUTPUT_NAME "midi"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-midi.lv2"
	)
	configure_file(plugins/fake-lv2-midi/manifest.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-midi.lv2/manifest.ttl" COPYONLY)
	configure_file(plugins/fake-lv2-midi/midi.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-midi.lv2/midi.ttl" COPYONLY)

	add_library(FakeLv2Transport MODULE plugins/fake-lv2-transport/transport.c)
	target_include_directories(FakeLv2Transport PRIVATE ${LV2_INCLUDE_DIRS})
	set_target_properties(FakeLv2Transport PROPERTIES
		PREFIX ""
		SUFFIX ".so"
		OUTPUT_NAME "transport"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-transport.lv2"
	)
	configure_file(plugins/fake-lv2-transport/manifest.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-transport.lv2/manifest.ttl" COPYONLY)
	configure_file(plugins/fake-lv2-transport/transport.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-transport.lv2/transport.ttl" COPYONLY)

	add_library(FakeLv2CrashDsp MODULE plugins/fake-lv2-crash-dsp/crash.c)
	target_include_directories(FakeLv2CrashDsp PRIVATE ${LV2_INCLUDE_DIRS})
	set_target_properties(FakeLv2CrashDsp PROPERTIES
		PREFIX ""
		OUTPUT_NAME "crash"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-crash-dsp.lv2"
	)
	configure_file(plugins/fake-lv2-crash-dsp/manifest.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-crash-dsp.lv2/manifest.ttl" COPYONLY)
	configure_file(plugins/fake-lv2-crash-dsp/crash.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-crash-dsp.lv2/crash.ttl" COPYONLY)

	add_library(FakeLv2CrashUi MODULE plugins/fake-lv2-crash-ui/crashui.c)
	target_include_directories(FakeLv2CrashUi PRIVATE ${LV2_INCLUDE_DIRS})
	set_target_properties(FakeLv2CrashUi PROPERTIES
		PREFIX ""
		OUTPUT_NAME "crashui"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-crash-ui.lv2"
	)
	configure_file(plugins/fake-lv2-crash-ui/manifest.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-crash-ui.lv2/manifest.ttl" COPYONLY)
	configure_file(plugins/fake-lv2-crash-ui/crashui.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-crash-ui.lv2/crashui.ttl" COPYONLY)

	add_library(FakeLv2Sidechain MODULE plugins/fake-lv2-sidechain/sidechain.c)
	target_include_directories(FakeLv2Sidechain PRIVATE ${LV2_INCLUDE_DIRS})
	set_target_properties(FakeLv2Sidechain PROPERTIES
		PREFIX ""
		SUFFIX ".so"
		OUTPUT_NAME "sidechain"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-sidechain.lv2"
	)
	configure_file(plugins/fake-lv2-sidechain/manifest.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-sidechain.lv2/manifest.ttl" COPYONLY)
	configure_file(plugins/fake-lv2-sidechain/sidechain.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-sidechain.lv2/sidechain.ttl" COPYONLY)

	add_library(FakeLv2MultiOut MODULE plugins/fake-lv2-multiout/multiout.c)
	target_include_directories(FakeLv2MultiOut PRIVATE ${LV2_INCLUDE_DIRS})
	set_target_properties(FakeLv2MultiOut PROPERTIES
		PREFIX ""
		SUFFIX ".so"
		OUTPUT_NAME "multiout"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-multiout.lv2"
	)
	configure_file(plugins/fake-lv2-multiout/manifest.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-multiout.lv2/manifest.ttl" COPYONLY)
	configure_file(plugins/fake-lv2-multiout/multiout.ttl
		"${CMAKE_CURRENT_BINARY_DIR}/lv2/fake-lv2-multiout.lv2/multiout.ttl" COPYONLY)
endif()

if(LMMS_BUILD_LINUX AND WANT_VST)
	add_library(FakeMidiVst SHARED plugins/fake-midi-vst.cpp)
	target_include_directories(FakeMidiVst PRIVATE ${CMAKE_SOURCE_DIR}/include)
	target_compile_features(FakeMidiVst PRIVATE cxx_std_17)
	set_target_properties(FakeMidiVst PROPERTIES
		PREFIX ""
		OUTPUT_NAME "fake-midi-vst"
	)

	add_library(FakeCrashVst SHARED plugins/fake-crash-vst.cpp)
	target_include_directories(FakeCrashVst PRIVATE ${CMAKE_SOURCE_DIR}/include)
	target_compile_features(FakeCrashVst PRIVATE cxx_std_17)
	set_target_properties(FakeCrashVst PROPERTIES
		PREFIX ""
		OUTPUT_NAME "fake-crash-vst"
	)

	add_library(FakeProgramVst SHARED plugins/fake-program-vst.cpp)
	target_include_directories(FakeProgramVst PRIVATE ${CMAKE_SOURCE_DIR}/include)
	target_compile_features(FakeProgramVst PRIVATE cxx_std_17)
	set_target_properties(FakeProgramVst PROPERTIES
		PREFIX ""
		OUTPUT_NAME "fake-program-vst"
	)

	add_library(FakeTransportVst SHARED plugins/fake-transport-vst.cpp)
	target_include_directories(FakeTransportVst PRIVATE ${CMAKE_SOURCE_DIR}/include)
	target_compile_features(FakeTransportVst PRIVATE cxx_std_17)
	set_target_properties(FakeTransportVst PROPERTIES
		PREFIX ""
		OUTPUT_NAME "fake-transport-vst"
	)
endif()

foreach(LMMS_TEST_SRC IN LISTS LMMS_TESTS)
	# TODO CMake 3.20: Use cmake_path
	get_filename_component(LMMS_TEST_NAME ${LMMS_TEST_SRC} NAME_WE)

	add_executable(${LMMS_TEST_NAME} ${LMMS_TEST_SRC})
	add_test(NAME ${LMMS_TEST_NAME} COMMAND ${LMMS_TEST_NAME})
	if(LMMS_TEST_SRC MATCHES "^src/gui/")
		set_property(TEST ${LMMS_TEST_NAME} APPEND PROPERTY LABELS "gui")
	endif()
	# QApplication-based tests share the X server: another test can move
	# the pointer or steal focus between a synthetic hover and a pixel
	# comparison. Serialize those tests, but keep the headless ones
	# parallel.
	file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${LMMS_TEST_SRC}"
		LMMS_TEST_SOURCE)
	if(LMMS_TEST_SOURCE MATCHES "LMMS_TEST_DATA_DIR")
		target_compile_definitions(${LMMS_TEST_NAME} PRIVATE LMMS_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/data")
	endif()
	if(LMMS_TEST_SOURCE MATCHES "QTEST_MAIN")
		set_tests_properties(${LMMS_TEST_NAME} PROPERTIES
			ENVIRONMENT "XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}"
			RESOURCE_LOCK "qt-gui")
	else()
		set_tests_properties(${LMMS_TEST_NAME} PROPERTIES
			ENVIRONMENT "XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")
	endif()

	# TODO CMake 3.12: Propagate usage requirements by linking to lmmsobjs
	target_include_directories(${LMMS_TEST_NAME} PRIVATE $<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>)

	target_static_libraries("${LMMS_TEST_NAME}" PRIVATE lmmsobjs)
	target_link_libraries(${LMMS_TEST_NAME} PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)

	target_compile_features(${LMMS_TEST_NAME} PRIVATE cxx_std_20)
	target_compile_definitions(${LMMS_TEST_NAME} PRIVATE LMMS_TESTING)
endforeach()

if(TARGET audiofileprocessor)
	add_dependencies(ProjectSaveTest audiofileprocessor)
	target_compile_definitions(ProjectSaveTest PRIVATE
		LMMS_TEST_AUDIOFILEPROCESSOR_PLUGIN="$<TARGET_FILE:audiofileprocessor>")
	set_target_properties(ProjectSaveTest PROPERTIES ENABLE_EXPORTS TRUE)
endif()

set_property(TEST MathTest SampleThumbnailCacheTest Base64Test ProjectRendererTest PluginScanNotifierTest
	DelayLineTest AudioBufferTest DataFileGuardTest TimePosTest APPEND PROPERTY LABELS "fast")
set_property(TEST AudioBufferTest AudioBusHandleTest AudioDeviceConvertTest AudioEngineTest DelayLineTest
	MixerSidechainTest ProjectRendererTest SampleDecoderTest APPEND PROPERTY LABELS "audio")
set_property(TEST DataFileGuardTest ProjectSaveTest ProjectVersionTest RelativePathsTest MidiClipTest
	InstrumentTrackTest SongAutomationTest APPEND PROPERTY LABELS "project")
set_property(TEST ProjectSaveTest APPEND PROPERTY LABELS "workflow")
set_property(TEST X11EditorWindowTest SubWindowTest TabOrderTest EditorShortcutsTest APPEND PROPERTY LABELS "x11")
if(TARGET Lv2HostClientTest)
	set_tests_properties(Lv2HostClientTest PROPERTIES LABELS "x11")
endif()

if(LMMS_BUILD_LINUX AND NOT CMAKE_CROSSCOMPILING)
	find_package(Python3 3.9 QUIET COMPONENTS Interpreter)
	if(Python3_Interpreter_FOUND)
		add_test(NAME TestHarnessTest COMMAND "${Python3_EXECUTABLE}" -B
			"${CMAKE_CURRENT_SOURCE_DIR}/test_harness.py")
		set_tests_properties(TestHarnessTest PROPERTIES LABELS "fast")
		foreach(suite IN ITEMS ProjectCliTest RenderTracksTest)
			add_test(NAME ${suite} COMMAND "${Python3_EXECUTABLE}" -B
				"${CMAKE_CURRENT_SOURCE_DIR}/project_cli.py" "$<TARGET_FILE:lmms>" ${suite})
			set_tests_properties(${suite} PROPERTIES TIMEOUT 120 LABELS "workflow")
		endforeach()
		set_property(TEST ProjectCliTest APPEND PROPERTY LABELS "project")
		set_property(TEST RenderTracksTest APPEND PROPERTY LABELS "audio")
	else()
		message(STATUS "Skipping project CLI and render tests (Python 3.9+ unavailable)")
	endif()
endif()

# These modules are opened through the same effect interface used by LMMS.
# The panel test can also instantiate a real plugin module for screenshots.
set_target_properties(HostedPluginPanelTest PROPERTIES ENABLE_EXPORTS TRUE)
set_target_properties(PluginBrowserFavoritesTest PROPERTIES ENABLE_EXPORTS TRUE)
if(TARGET clapeffect)
	add_dependencies(HostedPluginPanelTest clapeffect)
endif()
if(TARGET vst3effect)
	add_dependencies(HostedPluginPanelTest vst3effect)
endif()

if(TARGET delay AND TARGET multitapecho AND TARGET waveshaper)
	add_executable(EffectPanelLayoutTest src/gui/EffectPanelLayoutTest.cpp)
	target_include_directories(EffectPanelLayoutTest PRIVATE $<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>)
	target_static_libraries(EffectPanelLayoutTest PRIVATE lmmsobjs)
	target_link_libraries(EffectPanelLayoutTest PRIVATE ${QT_LIBRARIES} ${QT_QTTEST_LIBRARY})
	target_compile_features(EffectPanelLayoutTest PRIVATE cxx_std_20)
	target_compile_definitions(EffectPanelLayoutTest PRIVATE LMMS_TESTING)
	set_target_properties(EffectPanelLayoutTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_dependencies(EffectPanelLayoutTest delay multitapecho waveshaper)
	foreach(font_size 9 18)
		add_test(NAME EffectPanelLayoutTest_${font_size} COMMAND EffectPanelLayoutTest)
		set_tests_properties(EffectPanelLayoutTest_${font_size} PROPERTIES
			ENVIRONMENT "XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR};LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;LMMS_THEME_PATH=${CMAKE_SOURCE_DIR}/data/themes/default;LMMS_PANEL_TEST_FONT_PT=${font_size}"
			RESOURCE_LOCK "qt-gui")
	endforeach()
endif()

add_executable(UiScaleStartupTest src/gui/UiScaleStartupTest.cpp)
target_include_directories(UiScaleStartupTest PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(UiScaleStartupTest PRIVATE ${QT_LIBRARIES} ${QT_QTTEST_LIBRARY})
target_compile_features(UiScaleStartupTest PRIVATE cxx_std_20)
target_compile_definitions(UiScaleStartupTest PRIVATE
	LMMS_TEST_EXECUTABLE="$<TARGET_FILE:lmms>"
	LMMS_TEST_THEME="${CMAKE_SOURCE_DIR}/data/themes/default")
add_dependencies(UiScaleStartupTest lmms)
add_test(NAME UiScaleStartupTest COMMAND UiScaleStartupTest)
set_tests_properties(UiScaleStartupTest PROPERTIES RESOURCE_LOCK "qt-gui")

if(WANT_VST3)
	# The preset container is pure Qt and does not need the VST3 host
	add_executable(Vst3PresetTest
		src/core/Vst3PresetTest.cpp
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3Preset.cpp"
	)
	target_include_directories(Vst3PresetTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base"
		"${CMAKE_BINARY_DIR}/plugins/Vst3Base/vst3base"
	)
	target_static_libraries(Vst3PresetTest PRIVATE lmmsobjs)
	target_link_libraries(Vst3PresetTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(Vst3PresetTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst3PresetTest PRIVATE
		LMMS_TESTING
		VST3BASE_STATIC_DEFINE
	)
	add_test(NAME Vst3PresetTest COMMAND Vst3PresetTest)
endif()

if(TARGET sfizzplayer)
	# The SFZ player is a regular plugin module: the test drives it through the
	# generic Plugin / Instrument interfaces only.
	add_executable(SfizzPlayerTest
		src/core/SfizzPlayerTest.cpp
		# Standalone helpers of the plugin, compiled in so the test can use them
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer/SfzCcDefaults.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer/SfzUi.cpp"
	)
	target_include_directories(SfizzPlayerTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer")
	target_static_libraries(SfizzPlayerTest PRIVATE lmmsobjs)
	target_link_libraries(SfizzPlayerTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(SfizzPlayerTest PRIVATE cxx_std_20)
	target_compile_definitions(SfizzPlayerTest PRIVATE LMMS_TESTING)
	# Plugins resolve LMMS core symbols from the test executable, just like they
	# do from the lmms binary.
	set_target_properties(SfizzPlayerTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_dependencies(SfizzPlayerTest sfizzplayer)
	add_test(NAME SfizzPlayerTest COMMAND SfizzPlayerTest)
	set_tests_properties(SfizzPlayerTest PROPERTIES
		ENVIRONMENT "LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}"
		RESOURCE_LOCK "qt-gui")
endif()

if(TARGET sfizzplayer)
	# Paints the real instrument panel, which needs the whole GUI application.
	add_executable(SfizzPlayerViewTest
		src/gui/SfizzPlayerViewTest.cpp
		# The view widget is compiled in so the test can drive its controls
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer/SfzUi.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer/SfzUi.h"
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer/SfzUiView.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer/SfzUiView.h"
	)
	target_include_directories(SfizzPlayerViewTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/SfizzPlayer")
	target_static_libraries(SfizzPlayerViewTest PRIVATE lmmsobjs)
	target_link_libraries(SfizzPlayerViewTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(SfizzPlayerViewTest PRIVATE cxx_std_20)
	target_compile_definitions(SfizzPlayerViewTest PRIVATE LMMS_TESTING)
	set_target_properties(SfizzPlayerViewTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_dependencies(SfizzPlayerViewTest sfizzplayer)
	add_test(NAME SfizzPlayerViewTest COMMAND SfizzPlayerViewTest)
	set_tests_properties(SfizzPlayerViewTest PROPERTIES
		ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")
endif()

# Long-running helpers (GUI, TSAN, soak). All targets are EXCLUDE_FROM_ALL
# and are deliberately not registered as ctest tests.
add_subdirectory(stress)
if(TARGET Lv2ProcTest AND TARGET lmms-lv2-host AND TARGET FakeLv2Gain)
	add_dependencies(Lv2ProcTest lmms-lv2-host FakeLv2Gain)
	target_compile_definitions(Lv2ProcTest PRIVATE
		LMMS_FAKE_LV2_GAIN_BUNDLE="$<TARGET_FILE_DIR:FakeLv2Gain>")
	# The LV2 instrument module resolves LMMS core symbols from the test
	# executable, just like plugins resolve them from the lmms binary.
	set_target_properties(Lv2ProcTest PROPERTIES ENABLE_EXPORTS TRUE)
	set_tests_properties(Lv2ProcTest PROPERTIES
		ENVIRONMENT "LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}"
		RESOURCE_LOCK "qt-gui")
endif()

if(TARGET vstbase)
	add_executable(Vst2PluginHostTest src/core/Vst2PluginHostTest.cpp)
	target_include_directories(Vst2PluginHostTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/VstBase")
	target_static_libraries(Vst2PluginHostTest PRIVATE lmmsobjs)
	target_link_libraries(Vst2PluginHostTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
		vstbase
	)
	target_compile_features(Vst2PluginHostTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst2PluginHostTest PRIVATE LMMS_TESTING)
	# The VST2 host loads bitmaps of LMMS symbols from the executable.
	set_target_properties(Vst2PluginHostTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_test(NAME Vst2PluginHostTest COMMAND Vst2PluginHostTest)
	set_tests_properties(Vst2PluginHostTest PROPERTIES
		ENVIRONMENT "LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")
endif()

if(TARGET vstbase AND TARGET FakeCrashVst)
	add_executable(Vst2CrashTest src/core/Vst2CrashTest.cpp)
	target_include_directories(Vst2CrashTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/VstBase")
	target_static_libraries(Vst2CrashTest PRIVATE lmmsobjs)
	target_link_libraries(Vst2CrashTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
		vstbase
	)
	target_compile_features(Vst2CrashTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst2CrashTest PRIVATE
		LMMS_TESTING
		LMMS_FAKE_CRASH_VST="$<TARGET_FILE:FakeCrashVst>"
	)
	set_target_properties(Vst2CrashTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_dependencies(Vst2CrashTest FakeCrashVst lmms-vst2-host)
	add_test(NAME Vst2CrashTest COMMAND Vst2CrashTest)
	set_tests_properties(Vst2CrashTest PROPERTIES
		ENVIRONMENT "LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")

	add_executable(Vst2ProgramTest src/core/Vst2ProgramTest.cpp)
	target_include_directories(Vst2ProgramTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/VstBase"
	)
	target_static_libraries(Vst2ProgramTest PRIVATE lmmsobjs)
	target_link_libraries(Vst2ProgramTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
		vstbase
	)
	target_compile_features(Vst2ProgramTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst2ProgramTest PRIVATE
		LMMS_TESTING
		LMMS_FAKE_PROGRAM_VST="$<TARGET_FILE:FakeProgramVst>"
	)
	set_target_properties(Vst2ProgramTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_dependencies(Vst2ProgramTest FakeProgramVst lmms-vst2-host)
	add_test(NAME Vst2ProgramTest COMMAND Vst2ProgramTest)
	set_tests_properties(Vst2ProgramTest PROPERTIES
		ENVIRONMENT "LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")

	add_executable(Vst2TransportTest src/core/Vst2TransportTest.cpp)
	target_include_directories(Vst2TransportTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/VstBase"
	)
	target_static_libraries(Vst2TransportTest PRIVATE lmmsobjs)
	target_link_libraries(Vst2TransportTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
		vstbase
	)
	target_compile_features(Vst2TransportTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst2TransportTest PRIVATE
		LMMS_TESTING
		LMMS_FAKE_TRANSPORT_VST="$<TARGET_FILE:FakeTransportVst>"
	)
	set_target_properties(Vst2TransportTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_dependencies(Vst2TransportTest FakeTransportVst lmms-vst2-host)
	add_test(NAME Vst2TransportTest COMMAND Vst2TransportTest)
	set_tests_properties(Vst2TransportTest PROPERTIES
		ENVIRONMENT "LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")
endif()

if(WANT_CLAP)
	# A real CLAP bundle with one instrument and one effect class. The tests
	# load it through the same dlopen path as a user-installed plugin.
	add_library(FakeClap MODULE plugins/fake-clap/fake-clap.c)
	target_include_directories(FakeClap PRIVATE
		"${CMAKE_SOURCE_DIR}/src/3rdparty/clap/include")
	set_target_properties(FakeClap PROPERTIES
		PREFIX ""
		SUFFIX ".clap"
		OUTPUT_NAME "fake-clap"
		C_STANDARD 11
		C_STANDARD_REQUIRED ON
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/clap")

	add_executable(ClapScanTest src/core/ClapScanTest.cpp)
	target_include_directories(ClapScanTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/src/3rdparty/clap/include")
	target_static_libraries(ClapScanTest PRIVATE lmmsobjs)
	target_link_libraries(ClapScanTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(ClapScanTest PRIVATE cxx_std_20)
	target_compile_definitions(ClapScanTest PRIVATE
		LMMS_TESTING
		LMMS_FAKE_CLAP_BUNDLE="$<TARGET_FILE:FakeClap>"
	)
	add_dependencies(ClapScanTest FakeClap lmms-clap-scanner)
	add_test(NAME ClapScanTest COMMAND ClapScanTest)
	set_tests_properties(ClapScanTest PROPERTIES
		ENVIRONMENT "XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR};LMMS_CLAP_SCANNER=$<TARGET_FILE:lmms-clap-scanner>")

	add_executable(ClapPluginHostTest
		src/core/ClapPluginHostTest.cpp
		"${CMAKE_SOURCE_DIR}/plugins/ClapBase/ClapPluginHost.cpp"
	)
	target_include_directories(ClapPluginHostTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/ClapBase"
		"${CMAKE_SOURCE_DIR}/src/3rdparty/clap/include"
	)
	target_static_libraries(ClapPluginHostTest PRIVATE lmmsobjs)
	target_link_libraries(ClapPluginHostTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(ClapPluginHostTest PRIVATE cxx_std_20)
	target_compile_definitions(ClapPluginHostTest PRIVATE
		LMMS_TESTING
		LMMS_FAKE_CLAP_BUNDLE="$<TARGET_FILE:FakeClap>"
	)
	add_dependencies(ClapPluginHostTest FakeClap)
	add_test(NAME ClapPluginHostTest COMMAND ClapPluginHostTest)
	set_tests_properties(ClapPluginHostTest PROPERTIES
		ENVIRONMENT "XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")

	add_executable(ClapRemoteHostClientTest
		src/core/ClapRemoteHostClientTest.cpp
		"${CMAKE_SOURCE_DIR}/plugins/ClapBase/ClapRemoteHostClient.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/ClapBase/ClapPluginHost.cpp"
	)
	target_include_directories(ClapRemoteHostClientTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/ClapBase"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base"
		"${CMAKE_SOURCE_DIR}/src/3rdparty/clap/include"
	)
	target_static_libraries(ClapRemoteHostClientTest PRIVATE lmmsobjs)
	target_link_libraries(ClapRemoteHostClientTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
		Qt${QT_VERSION_MAJOR}::Network
	)
	target_compile_features(ClapRemoteHostClientTest PRIVATE cxx_std_20)
	target_compile_definitions(ClapRemoteHostClientTest PRIVATE
		LMMS_TESTING
		LMMS_FAKE_CLAP_BUNDLE="$<TARGET_FILE:FakeClap>"
		LMMS_TEST_CLAP_HOST="$<TARGET_FILE:lmms-clap-host>"
	)
	add_dependencies(ClapRemoteHostClientTest FakeClap lmms-clap-host)
	add_test(NAME ClapRemoteHostClientTest
		COMMAND ClapRemoteHostClientTest)
	set_tests_properties(ClapRemoteHostClientTest PROPERTIES
		ENVIRONMENT "XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")
endif()

# Load/save/load helper used by the local stress harness. Not registered as
# a ctest because it needs a project file and two output paths.
add_executable(LmmsRoundTrip stress/roundtrip.cpp)
target_include_directories(LmmsRoundTrip PRIVATE
	$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>)
target_static_libraries(LmmsRoundTrip PRIVATE lmmsobjs)
target_link_libraries(LmmsRoundTrip PRIVATE ${QT_LIBRARIES})
target_compile_features(LmmsRoundTrip PRIVATE cxx_std_20)
# Project instruments resolve core symbols from their host executable.
set_target_properties(LmmsRoundTrip PROPERTIES ENABLE_EXPORTS TRUE)

if(LMMS_BUILD_LINUX AND WANT_VST3 AND TARGET fake-vst3)
	set(FAKE_VST3_BUNDLE "${CMAKE_BINARY_DIR}/plugins/fake-vst3.vst3")
	set(FAKE_VST3_INSTRUMENT_ID "112233445566778899aabbccddee0001")
	set(FAKE_VST3_EFFECT_ID "112233445566778899aabbccddee0002")

	add_test(NAME vst3-scanner-fake
		COMMAND $<TARGET_FILE:lmms-vst3-scanner> --json "${FAKE_VST3_BUNDLE}"
			--output "${CMAKE_CURRENT_BINARY_DIR}/fake-scan.json")
	add_test(NAME vst3-host-fake-instrument
		COMMAND $<TARGET_FILE:vst3-host-test> "${FAKE_VST3_BUNDLE}"
			"${FAKE_VST3_INSTRUMENT_ID}")
	add_test(NAME vst3-host-fake-effect
		COMMAND $<TARGET_FILE:vst3-host-test> "${FAKE_VST3_BUNDLE}"
			"${FAKE_VST3_EFFECT_ID}" 0.5 --effect)
	add_test(NAME vst3-remote-host-fake-instrument
		COMMAND $<TARGET_FILE:vst3-remote-host-test> "${FAKE_VST3_BUNDLE}"
			"${FAKE_VST3_INSTRUMENT_ID}")
endif()

if(LMMS_BUILD_LINUX AND WANT_VST3 AND TARGET fake-vst3)
	add_executable(Vst3AutomationTest
		src/core/Vst3AutomationTest.cpp
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3ParameterModels.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3Host.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3Module.cpp"
	)
	target_include_directories(Vst3AutomationTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/travesty"
		"${CMAKE_BINARY_DIR}/plugins/Vst3Base/vst3base"
	)
	target_static_libraries(Vst3AutomationTest PRIVATE lmmsobjs)
	target_link_libraries(Vst3AutomationTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(Vst3AutomationTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst3AutomationTest PRIVATE
		LMMS_TESTING
		VST3_FAKE_BUNDLE="${FAKE_VST3_BUNDLE}"
		VST3_FAKE_CLASS="${FAKE_VST3_INSTRUMENT_ID}"
	)
	add_dependencies(Vst3AutomationTest fake-vst3)
	add_test(NAME Vst3AutomationTest COMMAND Vst3AutomationTest)
	set_tests_properties(Vst3AutomationTest PROPERTIES RESOURCE_LOCK "qt-gui")

	add_executable(Vst3PluginHostTest
		src/core/Vst3PluginHostTest.cpp
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3PluginHost.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3Host.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3Module.cpp"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/Vst3Preset.cpp"
	)
	target_include_directories(Vst3PluginHostTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base"
		"${CMAKE_SOURCE_DIR}/plugins/Vst3Base/travesty"
		"${CMAKE_BINARY_DIR}/plugins/Vst3Base/vst3base"
	)
	target_static_libraries(Vst3PluginHostTest PRIVATE lmmsobjs)
	target_link_libraries(Vst3PluginHostTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(Vst3PluginHostTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst3PluginHostTest PRIVATE
		LMMS_TESTING
		VST3BASE_STATIC_DEFINE
		VST3_FAKE_BUNDLE="${FAKE_VST3_BUNDLE}"
		VST3_FAKE_CLASS="${FAKE_VST3_INSTRUMENT_ID}"
		VST3_FAKE_EFFECT_CLASS="${FAKE_VST3_EFFECT_ID}"
	)
	add_dependencies(Vst3PluginHostTest fake-vst3)
	add_test(NAME Vst3PluginHostTest COMMAND Vst3PluginHostTest)
	set_tests_properties(Vst3PluginHostTest PROPERTIES RESOURCE_LOCK "qt-gui")

	if(TARGET lmms-vst3-host)
		add_executable(Vst3RemoteBusTest
			src/core/Vst3RemoteBusTest.cpp
		)
		target_include_directories(Vst3RemoteBusTest PRIVATE
			$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
			"${CMAKE_SOURCE_DIR}/plugins/Vst3Base"
		)
		target_static_libraries(Vst3RemoteBusTest PRIVATE lmmsobjs)
		target_link_libraries(Vst3RemoteBusTest PRIVATE
			${QT_LIBRARIES}
			${QT_QTTEST_LIBRARY}
			vst3base
		)
		target_compile_features(Vst3RemoteBusTest PRIVATE cxx_std_20)
		target_compile_definitions(Vst3RemoteBusTest PRIVATE
			LMMS_TESTING
			VST3_FAKE_BUNDLE="${FAKE_VST3_BUNDLE}"
			VST3_FAKE_EFFECT_CLASS="${FAKE_VST3_EFFECT_ID}"
			LMMS_VST3_HOST_EXECUTABLE="$<TARGET_FILE:lmms-vst3-host>"
		)
		set_target_properties(Vst3RemoteBusTest PROPERTIES ENABLE_EXPORTS TRUE)
		add_dependencies(Vst3RemoteBusTest fake-vst3 lmms-vst3-host)
		add_test(NAME Vst3RemoteBusTest COMMAND Vst3RemoteBusTest)
		set_tests_properties(Vst3RemoteBusTest PROPERTIES
			ENVIRONMENT "LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")
	endif()
endif()

if(LMMS_BUILD_LINUX AND WANT_VST3 AND TARGET fake-vst3 AND TARGET vst3instrument)
	add_executable(Vst3ProjectTest
		src/core/Vst3ProjectTest.cpp
	)
	target_include_directories(Vst3ProjectTest PRIVATE
		$<TARGET_PROPERTY:lmmsobjs,INCLUDE_DIRECTORIES>
	)
	target_static_libraries(Vst3ProjectTest PRIVATE lmmsobjs)
	target_link_libraries(Vst3ProjectTest PRIVATE
		${QT_LIBRARIES}
		${QT_QTTEST_LIBRARY}
	)
	target_compile_features(Vst3ProjectTest PRIVATE cxx_std_20)
	target_compile_definitions(Vst3ProjectTest PRIVATE
		LMMS_TESTING
		VST3_FAKE_BUNDLE="${FAKE_VST3_BUNDLE}"
		VST3_FAKE_CLASS="${FAKE_VST3_INSTRUMENT_ID}"
		VST3_FAKE_EFFECT_CLASS="${FAKE_VST3_EFFECT_ID}"
		VST3_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugins"
	)
	# Plugins resolve LMMS core symbols from the loading executable, as they
	# do when loaded by the lmms binary.
	set_target_properties(Vst3ProjectTest PROPERTIES ENABLE_EXPORTS TRUE)
	add_dependencies(Vst3ProjectTest fake-vst3 vst3instrument vst3effect lmms-vst3-host)
	add_test(NAME Vst3ProjectTest COMMAND Vst3ProjectTest)
	set_tests_properties(Vst3ProjectTest PROPERTIES RESOURCE_LOCK "qt-gui")
endif()

if(TARGET Lv2HostClientTest AND TARGET lmms-lv2-host AND TARGET FakeLv2Gain)
	add_dependencies(Lv2HostClientTest lmms-lv2-host FakeLv2Gain)
	if(TARGET FakeLv2Midi)
		add_dependencies(Lv2HostClientTest FakeLv2Midi)
	endif()
	if(TARGET FakeLv2Transport)
		add_dependencies(Lv2HostClientTest FakeLv2Transport)
		target_compile_definitions(Lv2HostClientTest PRIVATE
			LMMS_FAKE_LV2_TRANSPORT_BUNDLE="$<TARGET_FILE_DIR:FakeLv2Transport>")
	endif()
	if(TARGET FakeLv2CrashDsp AND TARGET FakeLv2CrashUi)
		add_dependencies(Lv2HostClientTest FakeLv2CrashDsp FakeLv2CrashUi)
	endif()
	if(TARGET FakeLv2Sidechain)
		add_dependencies(Lv2HostClientTest FakeLv2Sidechain)
	endif()
	if(TARGET FakeLv2MultiOut)
		add_dependencies(Lv2HostClientTest FakeLv2MultiOut)
	endif()
	target_compile_definitions(Lv2HostClientTest PRIVATE
		LMMS_LV2_HOST_EXECUTABLE="$<TARGET_FILE:lmms-lv2-host>"
		LMMS_FAKE_LV2_GAIN_BUNDLE="$<TARGET_FILE_DIR:FakeLv2Gain>"
		LMMS_FAKE_LV2_MIDI_BUNDLE="$<TARGET_FILE_DIR:FakeLv2Midi>"
		LMMS_FAKE_LV2_CRASH_DSP_BUNDLE="$<TARGET_FILE_DIR:FakeLv2CrashDsp>"
		LMMS_FAKE_LV2_CRASH_UI_BUNDLE="$<TARGET_FILE_DIR:FakeLv2CrashUi>"
		LMMS_FAKE_LV2_SIDECHAIN_BUNDLE="$<TARGET_FILE_DIR:FakeLv2Sidechain>"
		LMMS_FAKE_LV2_MULTIOUT_BUNDLE="$<TARGET_FILE_DIR:FakeLv2MultiOut>")
	target_include_directories(Lv2HostClientTest PRIVATE
		${Lilv_INCLUDE_DIRS}
		${LV2_INCLUDE_DIRS})
	target_link_libraries(Lv2HostClientTest PRIVATE Lilv::lilv)
endif()

if(TARGET Lv2PluginHostTest AND TARGET FakeLv2Gain)
	add_dependencies(Lv2PluginHostTest FakeLv2Gain)
	if(TARGET FakeLv2Transport)
		add_dependencies(Lv2PluginHostTest FakeLv2Transport)
	endif()
	if(TARGET FakeLv2Sidechain)
		add_dependencies(Lv2PluginHostTest FakeLv2Sidechain)
		target_compile_definitions(Lv2PluginHostTest PRIVATE
			LMMS_FAKE_LV2_SIDECHAIN_BUNDLE="$<TARGET_FILE_DIR:FakeLv2Sidechain>"
		LMMS_FAKE_LV2_MULTIOUT_BUNDLE="$<TARGET_FILE_DIR:FakeLv2MultiOut>")
	endif()
	if(TARGET lmms-lv2-host)
		add_dependencies(Lv2PluginHostTest lmms-lv2-host)
		add_test(NAME Lv2PluginHostTestRemote COMMAND Lv2PluginHostTest)
		set_tests_properties(Lv2PluginHostTestRemote PROPERTIES
			ENVIRONMENT "LMMS_LV2_TEST_REMOTE=1;LMMS_LV2_REMOTE=1;LMMS_PLUGIN_DIR=${CMAKE_BINARY_DIR}/plugins;XDG_CACHE_HOME=${LMMS_TEST_CACHE_DIR}")
	endif()
	target_compile_definitions(Lv2PluginHostTest PRIVATE
		LMMS_FAKE_LV2_GAIN_BUNDLE="$<TARGET_FILE_DIR:FakeLv2Gain>")
	target_include_directories(Lv2PluginHostTest PRIVATE
		${Lilv_INCLUDE_DIRS}
		${LV2_INCLUDE_DIRS})
	target_link_libraries(Lv2PluginHostTest PRIVATE Lilv::lilv)
endif()

# The close-request test drives a real X11 window and is sensitive to X
# server latency when many tests/lanes compete; run it alone.
if(TARGET X11EditorWindowTest)
	set_tests_properties(X11EditorWindowTest PROPERTIES RUN_SERIAL TRUE)
endif()

# Include optional hosts and separately registered GUI tests only when built.
get_property(registered_tests DIRECTORY PROPERTY TESTS)
foreach(test_name IN LISTS registered_tests)
	if(test_name MATCHES "^(Hosted|Plugin|Clap|Lv2|Vst[23]|vst3-|X11EditorWindow)")
		set_property(TEST ${test_name} APPEND PROPERTY LABELS "plugins")
	endif()
	if(test_name MATCHES "^(EffectPanelLayoutTest_|UiScaleStartupTest|SfizzPlayerViewTest|X11EditorWindowTest)")
		set_property(TEST ${test_name} APPEND PROPERTY LABELS "gui")
	endif()
endforeach()
