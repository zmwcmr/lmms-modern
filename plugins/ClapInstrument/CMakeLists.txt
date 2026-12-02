IF(NOT WANT_CLAP)
	RETURN()
ENDIF()

INCLUDE(BuildPlugin)

INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/include")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/src/3rdparty/clap/include")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/plugins/ClapBase")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/plugins/Vst3Base")

BUILD_PLUGIN(clapinstrument
	ClapInstrument.cpp
	ClapInstrumentView.cpp
	ClapSubPluginFeatures.cpp
	../ClapBase/ClapPluginHost.cpp
	../ClapBase/ClapRemoteHostClient.cpp
	../ClapBase/ClapX11Editor.cpp
	${CMAKE_SOURCE_DIR}/src/gui/X11EditorWindow.cpp
	ClapInstrument.h
	ClapInstrumentView.h
	ClapSubPluginFeatures.h
	../ClapBase/ClapPluginHost.h
	../ClapBase/ClapRemoteHostClient.h
	../ClapBase/ClapX11Editor.h
	MOCFILES ClapInstrument.h ClapInstrumentView.h
)

TARGET_LINK_LIBRARIES(clapinstrument Qt${QT_VERSION_MAJOR}::Network)

IF(LMMS_BUILD_LINUX)
	TARGET_LINK_LIBRARIES(clapinstrument X11)
ENDIF()
