# Only the shipped theme is installed. "legacy" is a frozen snapshot of the old
# look that stays in the repository for comparison, not in the package.
FILE(GLOB_RECURSE _theme_files RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
	"default/*.png" "default/*.svg" "default/*.css")
LIST(SORT _theme_files)
FOREACH(_theme_file ${_theme_files})
	GET_FILENAME_COMPONENT(_theme_dir "${_theme_file}" DIRECTORY)
	INSTALL(FILES "${CMAKE_CURRENT_SOURCE_DIR}/${_theme_file}"
		DESTINATION "${LMMS_DATA_DIR}/themes/${_theme_dir}")
ENDFOREACH(_theme_file)
