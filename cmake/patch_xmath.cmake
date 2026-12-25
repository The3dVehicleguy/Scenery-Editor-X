# --------------------------------
# Makes the fetched xMath compile with GCC and Clang
# --------------------------------
# TVector3's constants (ZERO, ONE, VEC3_INFINITY...) are member templates whose parameter has the same name as the
# struct's, T. MSVC accepts that; the standard does not, and GCC and Clang stop there. This renames the constants'
# parameter to U, which changes nothing for the code that uses them (Vec3::VEC3_INFINITY<float>). It does nothing once
# xMath itself has the fix.
#
#   INCLUDE(cmake/patch_xmath.cmake) and SEDX_PATCH_XMATH(<xMath folder>), or
#   cmake -DXMATH_DIR=<xMath folder> -P cmake/patch_xmath.cmake

FUNCTION(SEDX_PATCH_XMATH xmath_dir)
	SET(_header "${xmath_dir}/xMath/includes/vec3.h")
	IF(NOT EXISTS "${_header}")
		MESSAGE(WARNING "xMath has no ${_header}: its vector constants were not checked for GCC and Clang")
		RETURN()
	ENDIF()

	FILE(READ "${_header}" _text)
	SET(_before "${_text}")
	STRING(REGEX REPLACE
		"template<typename T>([ \t\r\n]+static inline constexpr TVector3)<T>( [A-Z0-9_]+ = TVector3)(<T>)?\\("
		"template<typename U>\\1<U>\\2<U>(" _text "${_text}")

	# The values of those constants: every T(...) and numeric_limits<T> on their lines, one per line and pass
	SET(_previous "")
	WHILE(NOT _text STREQUAL _previous)
		SET(_previous "${_text}")
		STRING(REGEX REPLACE "(constexpr TVector3<U> [A-Z0-9_]+ = [^\n]*[(, -])T\\(" "\\1U(" _text "${_text}")
		STRING(REGEX REPLACE "(constexpr TVector3<U> [A-Z0-9_]+ = [^\n]*numeric_limits)<T>" "\\1<U>" _text "${_text}")
	ENDWHILE()

	IF(NOT _text STREQUAL _before)
		FILE(WRITE "${_header}" "${_text}")
		MESSAGE(STATUS "Patched xMath's TVector3 constants for GCC and Clang")
	ENDIF()
ENDFUNCTION()

IF(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
	IF(NOT XMATH_DIR)
		MESSAGE(FATAL_ERROR "Pass the xMath folder: cmake -DXMATH_DIR=<folder> -P cmake/patch_xmath.cmake")
	ENDIF()
	SEDX_PATCH_XMATH("${XMATH_DIR}")
ENDIF()
