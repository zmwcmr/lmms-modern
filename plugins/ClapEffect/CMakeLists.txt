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
	../ClapInstrument/ClapSubPluginFeatures.cpp
	../ClapBase/ClapPluginHost.cpp
	../ClapBase/ClapRemoteHostClient.cpp
	ClapEffect.h
	../ClapInstrument/ClapSubPluginFeatures.h
	../ClapBase/ClapPluginHost.h
	../ClapBase/ClapRemoteHostClient.h
	MOCFILES ClapEffect.h
)

TARGET_LINK_LIBRARIES(clapeffect Qt5::Network)
