if(NOT LMMS_HAVE_VST)
	RETURN()
ENDIF()

INCLUDE(BuildPlugin)
INCLUDE(ExternalProject)

# CMake 4.5: ExternalProject_Add() sets CMAKE_INSTALL_PREFIX to <INSTALL_DIR>.
# This doesn't affect the code below because we skip the install step anyway.
IF(POLICY CMP0225)
	CMAKE_POLICY(SET CMP0225 NEW)
ENDIF()

# These variables are not meant to be used normally, except packaging.
# Keep the VST2 host naming consistent with lmms-vst3-host / lmms-clap-host
# / lmms-lv2-host. Wine builds use distinct suffixes on Linux so the PE
# helpers can live beside the native Linux host in PLUGIN_DIR.
IF(LMMS_BUILD_LINUX)
	SET(_VST2_HOST_DEFAULT_32 "32/lmms-vst2-host-wine32")
	SET(_VST2_HOST_DEFAULT_64 "lmms-vst2-host-wine64")
	SET(_VST2_HOST_DEFAULT_NATIVE_64 "lmms-vst2-host")
ELSE()
	SET(_VST2_HOST_DEFAULT_32 "32/lmms-vst2-host")
	SET(_VST2_HOST_DEFAULT_64 "lmms-vst2-host")
ENDIF()
SET(LMMS_VST2_HOST_FILEPATH_32 "${_VST2_HOST_DEFAULT_32}"
	CACHE STRING "Relative file path to the 32-bit VST2 host")
SET(LMMS_VST2_HOST_FILEPATH_64 "${_VST2_HOST_DEFAULT_64}"
	CACHE STRING "Relative file path to the 64-bit VST2 host")
IF(LMMS_BUILD_LINUX)
	SET(LMMS_VST2_HOST_NATIVE_FILEPATH_64 "${_VST2_HOST_DEFAULT_NATIVE_64}"
		CACHE STRING "Relative file path to the native Linux VST2 host")
ENDIF()

ADD_SUBDIRECTORY(vstbase)

SET(EXTERNALPROJECT_ARGS
	SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/RemoteVstPlugin"
	#INSTALL_COMMAND ""
	BUILD_ALWAYS ON
	# Skip the install step.
	INSTALL_COMMAND ""
)

set(export_variables
		"LMMS_SOURCE_DIR"
		"LMMS_BINARY_DIR"
		"CMAKE_MODULE_PATH"
		"CMAKE_RUNTIME_OUTPUT_DIRECTORY"
		"CMAKE_BUILD_TYPE"
		"LMMS_BUILD_LINUX"
		"LMMS_BUILD_WIN32"
		"PLUGIN_DIR"
		"LMMS_HAVE_LIBRT"
		"USE_WERROR"
)

SET(EXTERNALPROJECT_CMAKE_ARGS
	"-DBUILD_WITH_EXTERNALPROJECT=ON"
)

macro(_export_var_to_external var_name)
	list(APPEND EXTERNALPROJECT_CMAKE_ARGS "-D${var_name}=${${var_name}}")
endmacro()
foreach(var ${export_variables})
	_export_var_to_external(${var})
endforeach()

# build 32 bit version of RemoteVstPlugin
if(LMMS_HAVE_VST_32)
	INCLUDE("${CMAKE_CURRENT_LIST_DIR}/RemoteVstPlugin32.cmake")
ENDIF()
# build 64 bit version of RemoteVstPlugin
if(LMMS_HAVE_VST_64)
	INCLUDE("${CMAKE_CURRENT_LIST_DIR}/RemoteVstPlugin64.cmake")
ENDIF()

IF(LMMS_BUILD_LINUX)
	INCLUDE("${CMAKE_CURRENT_LIST_DIR}/NativeLinuxRemoteVstPlugin64.cmake")
ENDIF()
