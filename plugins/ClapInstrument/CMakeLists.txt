IF(NOT WANT_CLAP)
	RETURN()
ENDIF()

INCLUDE(BuildPlugin)

INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/include")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/src/3rdparty/clap/include")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/plugins/ClapBase")

BUILD_PLUGIN(clapinstrument
	ClapInstrument.cpp
	ClapInstrumentView.cpp
	ClapSubPluginFeatures.cpp
	../ClapBase/ClapPluginHost.cpp
	ClapInstrument.h
	ClapInstrumentView.h
	ClapSubPluginFeatures.h
	../ClapBase/ClapPluginHost.h
	MOCFILES ClapInstrument.h ClapInstrumentView.h
)
