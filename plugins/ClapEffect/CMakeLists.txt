IF(NOT WANT_CLAP)
	RETURN()
ENDIF()

INCLUDE(BuildPlugin)

INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/include")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/src/3rdparty/clap/include")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/plugins/ClapBase")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/plugins/Vst3Base")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/plugins/ClapInstrument")

BUILD_PLUGIN(clapeffect
	ClapEffect.cpp
	ClapEffectControlDialog.cpp
	../ClapInstrument/ClapSubPluginFeatures.cpp
	../ClapBase/ClapPluginHost.cpp
	../ClapBase/ClapRemoteHostClient.cpp
	../ClapBase/ClapX11Editor.cpp
	${CMAKE_SOURCE_DIR}/src/gui/X11EditorWindow.cpp
	ClapEffect.h
	ClapEffectControlDialog.h
	../ClapInstrument/ClapSubPluginFeatures.h
	../ClapBase/ClapPluginHost.h
	../ClapBase/ClapRemoteHostClient.h
	../ClapBase/ClapX11Editor.h
	MOCFILES ClapEffect.h ClapEffectControlDialog.h
)

TARGET_LINK_LIBRARIES(clapeffect Qt${QT_VERSION_MAJOR}::Network)

IF(LMMS_BUILD_LINUX)
	TARGET_LINK_LIBRARIES(clapeffect X11)
ENDIF()
