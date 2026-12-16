IF(NOT WANT_SFZ)
	RETURN()
ENDIF()

# The sfizz engine is vendored under src/3rdparty/sfizz and built here as a
# static library which is linked into the plugin. It is configured to build
# only the library core: no stand-alone JACK client, no renderer, no tests and
# no upstream install rules.
#
# sfizz pins its own C++ standard (see src/3rdparty/sfizz/UPSTREAM.md); the
# options have to be forced into the cache before add_subdirectory() so that
# the vendored defaults do not turn half of the engine on.
SET(SFIZZ_SHARED              OFF CACHE BOOL "" FORCE)
SET(SFIZZ_JACK                OFF CACHE BOOL "" FORCE)
SET(SFIZZ_RENDER              OFF CACHE BOOL "" FORCE)
SET(SFIZZ_TESTS               OFF CACHE BOOL "" FORCE)
SET(SFIZZ_DEMOS               OFF CACHE BOOL "" FORCE)
SET(SFIZZ_BENCHMARKS          OFF CACHE BOOL "" FORCE)
SET(SFIZZ_DEVTOOLS            OFF CACHE BOOL "" FORCE)
SET(SFIZZ_GIT_SUBMODULE_CHECK OFF CACHE BOOL "" FORCE)
SET(SFIZZ_USE_SNDFILE         OFF CACHE BOOL "" FORCE)
SET(SFIZZ_USE_SYSTEM_ABSEIL   OFF CACHE BOOL "" FORCE)
SET(SFIZZ_USE_SYSTEM_GHC_FS   OFF CACHE BOOL "" FORCE)
SET(SFIZZ_USE_SYSTEM_SIMDE    OFF CACHE BOOL "" FORCE)
SET(ENABLE_LTO                OFF CACHE BOOL "" FORCE)

# Mark the vendored engine as a system subtree so its targets use the
# third-party warning flags (-w) instead of the project's -Werror set.
# Keep author warnings visible without promoting vendored diagnostics to errors.
set(CMAKE_SUPPRESS_DEVELOPER_ERRORS TRUE)
if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.25")
	ADD_SUBDIRECTORY("${CMAKE_SOURCE_DIR}/src/3rdparty/sfizz"
		"${CMAKE_BINARY_DIR}/3rdparty/sfizz" EXCLUDE_FROM_ALL SYSTEM)
else()
	ADD_SUBDIRECTORY("${CMAKE_SOURCE_DIR}/src/3rdparty/sfizz"
		"${CMAKE_BINARY_DIR}/3rdparty/sfizz" EXCLUDE_FROM_ALL)
endif()
unset(CMAKE_SUPPRESS_DEVELOPER_ERRORS)

INCLUDE(BuildPlugin)

BUILD_PLUGIN(sfizzplayer
	Sfizz.cpp
	Sfizz.h
	SfizzView.cpp
	SfizzView.h
	SfzCcDefaults.cpp
	SfzCcDefaults.h
	SfzUi.cpp
	SfzUi.h
	SfzUiView.cpp
	SfzUiView.h
	MOCFILES Sfizz.h SfizzView.h SfzUiView.h
	EMBEDDED_RESOURCES "${CMAKE_CURRENT_SOURCE_DIR}/*.png"
)

# sfizz::static exports the engine headers and propagates its own static
# dependencies (abseil, st_audiofile and friends) to the linker.
TARGET_LINK_LIBRARIES(sfizzplayer sfizz::static)
