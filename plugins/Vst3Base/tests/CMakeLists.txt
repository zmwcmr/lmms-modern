ADD_EXECUTABLE(vst3-host-test
	host_test.cpp
	../Vst3Host.cpp
	../Vst3Module.cpp
)

TARGET_INCLUDE_DIRECTORIES(vst3-host-test
	PRIVATE
		../
		../travesty
		"${CMAKE_CURRENT_BINARY_DIR}/../vst3base"
		"${CMAKE_SOURCE_DIR}/include"
)

TARGET_COMPILE_DEFINITIONS(vst3-host-test PRIVATE VST3BASE_STATIC_DEFINE)

TARGET_LINK_LIBRARIES(vst3-host-test Qt${QT_VERSION_MAJOR}::Core)
IF(APPLE)
	FIND_LIBRARY(COREFOUNDATION_FRAMEWORK CoreFoundation)
	IF(COREFOUNDATION_FRAMEWORK)
		TARGET_LINK_LIBRARIES(vst3-host-test "${COREFOUNDATION_FRAMEWORK}")
	ENDIF()
ENDIF()

SET_TARGET_PROPERTIES(vst3-host-test PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
)

IF(LMMS_BUILD_LINUX)
	SET(VST3_REMOTE_HOST_SRC ../Vst3RemoteHostClient.cpp)
ELSE()
	SET(VST3_REMOTE_HOST_SRC ../Vst3RemoteHostClientStub.cpp)
ENDIF()

ADD_EXECUTABLE(vst3-editor-test
	editor_test.cpp
	../Vst3Host.cpp
	../Vst3Module.cpp
	../Vst3EditorWidget.cpp
	../Vst3EditorWindow.cpp
	../Vst3X11Editor.cpp
	${CMAKE_SOURCE_DIR}/src/gui/X11EditorWindow.cpp
	../Vst3RemoteEditorClient.cpp
	../Vst3RemoteEditorWidget.cpp
	${VST3_REMOTE_HOST_SRC}
)

TARGET_INCLUDE_DIRECTORIES(vst3-editor-test
	PRIVATE
		../
		../travesty
		"${CMAKE_CURRENT_BINARY_DIR}/../vst3base"
		"${CMAKE_SOURCE_DIR}/include"
)

TARGET_COMPILE_DEFINITIONS(vst3-editor-test PRIVATE VST3BASE_STATIC_DEFINE)

TARGET_LINK_LIBRARIES(vst3-editor-test Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Network)
IF(APPLE)
	FIND_LIBRARY(COREFOUNDATION_FRAMEWORK CoreFoundation)
	IF(COREFOUNDATION_FRAMEWORK)
		TARGET_LINK_LIBRARIES(vst3-editor-test "${COREFOUNDATION_FRAMEWORK}")
	ENDIF()
ENDIF()
IF(LMMS_BUILD_LINUX)
	TARGET_LINK_LIBRARIES(vst3-editor-test X11)
ENDIF()

SET_TARGET_PROPERTIES(vst3-editor-test PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
)

IF(LMMS_BUILD_LINUX)
ADD_EXECUTABLE(vst3-remote-host-test
	remote_host_test.cpp
	../Vst3RemoteHostClient.cpp
	../Vst3Host.cpp
	../Vst3Module.cpp
)

TARGET_INCLUDE_DIRECTORIES(vst3-remote-host-test
	PRIVATE
		../
		../travesty
		"${CMAKE_CURRENT_BINARY_DIR}/../vst3base"
		"${CMAKE_SOURCE_DIR}/include"
)

TARGET_COMPILE_DEFINITIONS(vst3-remote-host-test PRIVATE VST3BASE_STATIC_DEFINE)

TARGET_LINK_LIBRARIES(vst3-remote-host-test
	Qt${QT_VERSION_MAJOR}::Core
	Qt${QT_VERSION_MAJOR}::Network
)

ADD_DEPENDENCIES(vst3-remote-host-test lmms-vst3-host)

SET_TARGET_PROPERTIES(vst3-remote-host-test PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
)
ENDIF()

IF(LMMS_BUILD_LINUX)
	IF(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
		SET(FAKE_VST3_ARCH "aarch64-linux")
	ELSEIF(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
		SET(FAKE_VST3_ARCH "x86_64-linux")
	ELSE()
		SET(FAKE_VST3_ARCH "${CMAKE_SYSTEM_PROCESSOR}-linux")
	ENDIF()

	ADD_LIBRARY(fake-vst3 SHARED fake-vst3.cpp)
	TARGET_INCLUDE_DIRECTORIES(fake-vst3 PRIVATE ../)
	SET_TARGET_PROPERTIES(fake-vst3 PROPERTIES
		PREFIX ""
		OUTPUT_NAME "fake-vst3"
		LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/fake-vst3.vst3/Contents/${FAKE_VST3_ARCH}"
	)
	ADD_DEPENDENCIES(vst3-host-test fake-vst3)
	ADD_DEPENDENCIES(vst3-remote-host-test fake-vst3)
	ADD_DEPENDENCIES(lmms-vst3-scanner fake-vst3)

ENDIF()
