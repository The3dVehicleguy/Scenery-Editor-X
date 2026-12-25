#!/usr/bin/env bash
# Checks that GCC and Clang accept every source of the editor (the AppCore and SceneryEditorX targets), so that the
# Linux and macOS builds don't break unnoticed while everybody builds with MSVC. Syntax only: nothing is optimized,
# linked or run, so no Vulkan SDK, vcpkg or GPU is needed, only the libraries' headers.
#
#   bash scripts/ci/editor_syntax_check.sh [--release] [<part of a source's path> ...]
#
# Checks the Debug configuration unless --release is given; with paths, only the sources matching one of them.
#
# Needs git, cmake (it runs cmake/patch_xmath.cmake), libcurl's and zlib's headers (libcurl4-openssl-dev and zlib1g-dev
# on Linux, the macOS SDK's own, mingw-w64-ucrt-x86_64-curl in MSYS2) and the submodules SDL, entt, json and libconfig.
# The other libraries' headers are fetched once, at the versions vcpkg and the Vulkan SDK have them. The
# editor-syntax workflow (.github/workflows/editor-syntax.yml) runs it on Linux and macOS.
#
# Environment: CXX (default g++, clang++ on macOS), SEDX_SYNTAX_OUT (default build/editor-syntax),
# MACOSX_DEPLOYMENT_TARGET (macOS, default 13.0 like the editor build), JOBS (default: the number of processors).

set -euo pipefail
cd "$(dirname "$0")/../.."

case "$(uname -s)" in
	Darwin) PLATFORM=macos ;;
	*_NT*|MINGW*|MSYS*|CYGWIN*) PLATFORM=windows ;;
	*) PLATFORM=linux ;;
esac

if [ "$PLATFORM" = macos ]; then
	: "${CXX:=clang++}"
	: "${MACOSX_DEPLOYMENT_TARGET:=13.0}"
else
	: "${CXX:=g++}"
fi
: "${JOBS:=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"

CONFIG=Debug
if [ "${1:-}" = --release ]; then
	CONFIG=Release
	shift
fi

case "$($CXX --version | head -1)" in
	*clang*) COMPILER=clang ;;
	*) COMPILER=gcc ;;
esac

OUT=${SEDX_SYNTAX_OUT:-build/editor-syntax}
DEPS=$OUT/deps
WORK=$OUT/$COMPILER-$CONFIG
rm -rf "$WORK"
mkdir -p "$DEPS" "$WORK"

# ----------------------------------------------------
# Headers
# ----------------------------------------------------

# fetch <folder> <GitHub repository> <tag, branch or commit> [<only this folder of it>]
fetch() {
	local dir="$DEPS/$1"
	if [ "$(cat "$dir.ref" 2>/dev/null)" = "$2 $3" ]; then
		return
	fi
	echo "  fetching $2 $3"
	rm -rf "$dir"
	git init -q "$dir"
	git -C "$dir" remote add origin "https://github.com/$2.git"
	if [ -n "${4:-}" ]; then
		git -C "$dir" sparse-checkout set "$4"
	fi
	git -C "$dir" fetch -q --depth 1 --filter=blob:none origin "$3"
	git -C "$dir" -c advice.detachedHead=false checkout -q FETCH_HEAD
	echo "$2 $3" > "$dir.ref"
}

echo "Editor syntax check on $PLATFORM with $CXX ($COMPILER, $CONFIG)"
fetch vulkan-headers KhronosGroup/Vulkan-Headers vulkan-sdk-1.4.350.0 include
fetch volk zeux/volk vulkan-sdk-1.4.350.0
fetch vma GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator v3.3.0 include
fetch slang shader-slang/slang v2026.8 include
fetch fmt fmtlib/fmt 12.2.1 include
fetch spdlog gabime/spdlog v1.17.0 include
fetch portable-file-dialogs samhocevar/portable-file-dialogs 0.1.0
fetch stb nothings/stb 2c980bb59875b0d32144a71867fbdebb2f77cd20
# CMakeLists.txt takes xMath's main branch too, and patches it the same way. The commit it is at now is fetched, so that
# a copy from an earlier run doesn't stay behind; without a network that copy is used.
xmath_commit=$(git ls-remote https://github.com/The3dVehicleguy/xMath.git refs/heads/main 2>/dev/null | cut -f1) || true
if [ -n "$xmath_commit" ] || [ ! -f "$DEPS/xmath.ref" ]; then
	fetch xmath The3dVehicleguy/xMath "${xmath_commit:-main}"
fi
cmake -DXMATH_DIR="$DEPS/xmath" -P cmake/patch_xmath.cmake

# The Vulkan SDK's layout: volk/volk.h, vma/vk_mem_alloc.h, slang/slang.h
mkdir -p "$WORK/sdk/volk" "$WORK/sdk/vma" "$WORK/sdk/slang"
cp "$DEPS"/volk/volk.[ch] "$WORK/sdk/volk/"
cp "$DEPS"/vma/include/*.h "$WORK/sdk/vma/"
cp "$DEPS"/slang/include/*.h "$WORK/sdk/slang/"

# ----------------------------------------------------
# Sources, as source/SceneryEditorX/CMakeLists.txt and source/Editor/CMakeLists.txt choose them
# ----------------------------------------------------

SOURCE=source
XMATH=$DEPS/xmath
if [ "$COMPILER" = gcc ]; then
	# GCC forgets the #pragma once of a precompiled header that starts with a byte order mark, and many of ours and
	# xMath's do (cmake/pch.cmake doesn't precompile with GCC for that reason). Without a precompiled header this check
	# takes several times as long, so GCC gets copies without the marks.
	mkdir -p "$WORK/tree"
	cp -R source/SceneryEditorX source/Editor source/resource.h "$WORK/tree/"
	cp -R "$DEPS/xmath/xMath" "$WORK/tree/"
	find "$WORK/tree" -type f \( -name '*.h' -o -name '*.hpp' -o -name '*.cpp' \) -exec sed -i '1s/^\xEF\xBB\xBF//' {} +
	SOURCE=$WORK/tree
	XMATH=$WORK/tree
fi

case "$PLATFORM" in
	linux) SKIP='/platform/(windows|mac)/|/imgui_impl_win32[.]' ;;
	macos) SKIP='/platform/(windows|linux)/|/imgui_impl_win32[.]' ;;
	windows) SKIP='^$' ;;
esac

# list_sources <target's folder> [<part of a path> ...]
list_sources() {
	local folder=$1
	shift
	# The one Windows platform source every platform builds is crash_diagnostics. A font tool of Dear ImGui's that is a
	# program of its own isn't in the build
	find "$SOURCE/$folder" -name '*.cpp' | awk -v skip="$SKIP" '/\/platform\/windows\/crash_diagnostics[.]/ || $0 !~ skip' |
		grep -v '/binary_to_compressed_c\.cpp$' | sort |
		if [ $# -gt 0 ]; then grep -F "$(printf '%s\n' "$@")" || true; else cat; fi
}

# ----------------------------------------------------
# Compiler options
# ----------------------------------------------------

# write_options <file> <definitions of the target alone ...>
write_options() {
	local file=$1
	shift
	{
		echo "-std=c++20"
		if [ "$PLATFORM" = macos ]; then
			# No warnings but one: macOS disks take an #include in the wrong case by default, Linux ones don't
			echo "-Wno-everything"
			echo "-Werror=nonportable-include-path"
		else
			echo "-w"
		fi
		[ "$PLATFORM" = windows ] || echo "-pthread"
		for dir in "$SOURCE" dependency dependency/freetype dependency/entt/src dependency/ktx/include dependency/ktx/other_include \
			dependency/renderdoc dependency/monocypher dependency/json/include dependency/libconfig/lib dependency/SDL/include \
			"$XMATH" "$XMATH/xMath/includes" "$DEPS/vulkan-headers/include" "$WORK/sdk" "$WORK/sdk/vma" "$DEPS/fmt/include" \
			"$DEPS/spdlog/include" "$DEPS/portable-file-dialogs" "$DEPS/stb"; do
			echo "-I$dir"
		done
		for definition in "$@" NOMINMAX _USE_MATH_DEFINES RENDERDOC_ENABLED RENDERDOC_TOOLING_ENABLED APPCORE SPDLOG_USE_STD_FORMAT \
			SPDLOG_FMT_EXTERNAL VK_NO_PROTOTYPES VK_USE_64_BIT_NON_DISPATCHABLE_HANDLES CURL_STATICLIB LIBCONFIG_STATIC LIBCONFIGXX_STATIC \
			VMA_CALL_PRE= VMA_CALL_POST=; do
			echo "-D$definition"
		done
		echo '"-DIMGUI_USER_CONFIG=\"SceneryEditorX/renderer/ui/imgui_config.h\""'
		if [ "$CONFIG" = Debug ]; then
			echo "-DSEDX_DEBUG"
		else
			echo "-DSEDX_RELEASE"
			echo "-DNDEBUG"
		fi
		case "$PLATFORM" in
			linux)
				echo "-DSEDX_PLATFORM_LINUX"
				;;
			macos)
				echo "-mmacosx-version-min=$MACOSX_DEPLOYMENT_TARGET"
				echo "-DSEDX_PLATFORM_APPLE"
				echo "-DVK_USE_PLATFORM_METAL_EXT"
				echo "-DVK_USE_PLATFORM_MACOS_MVK"
				;;
			windows)
				echo "-DSEDX_PLATFORM_WINDOWS"
				echo "-DVK_USE_PLATFORM_WIN32_KHR"
				echo "-DUNICODE"
				echo "-D_UNICODE"
				# MinGW-w64 alone: Windows 10, which the Windows SDK defaults to; its <intrin.h> before the <cpuid.h>
				# nlohmann/json includes, whose __cpuid macro breaks it; and its <tchar.h> before <strsafe.h>
				echo "-D_WIN32_WINNT=0x0A00"
				echo "-DWINVER=0x0A00"
				echo "-include tchar.h"
				echo "-include intrin.h"
				;;
		esac
		if [ "$COMPILER" = gcc ]; then
			echo "-fmax-errors=0"
		else
			echo "-ferror-limit=0"
		fi
	} > "$file"
}

# ----------------------------------------------------
# The check
# ----------------------------------------------------

check_source() {
	local options=$1 pch=$2 source=$3
	local log
	log="$WORK/logs/$(printf '%s' "${source#"$SOURCE"/}" | tr '/' '_').log"
	# CXX may hold a launcher ("ccache g++"); pch is the two words of one option
	# shellcheck disable=SC2086
	if $CXX "@$options" $pch -fsyntax-only "$source" > "$log" 2>&1; then
		rm -f "$log"
	else
		echo "  FAILED ${source#"$SOURCE"/}"
	fi
}
export -f check_source
export CXX WORK SOURCE

mkdir -p "$WORK/logs"
status=0
total=0
# check_target <target> <its folder> <its precompiled header> <its own definitions, comma separated> [<part of a path> ...]
check_target() {
	local target=$1 folder=$2 header=$3 definitions=$4
	shift 4
	list_sources "$folder" "$@" > "$WORK/$target.txt"
	local count
	count=$(wc -l < "$WORK/$target.txt" | tr -d ' ')
	total=$((total + count))
	if [ "$count" -eq 0 ]; then
		return
	fi
	# shellcheck disable=SC2086
	write_options "$WORK/$target.rsp" $(printf '%s' "$definitions" | tr ',' ' ')
	mkdir -p "$WORK/$target"
	echo "#include <$header>" > "$WORK/$target/pch.h"
	local output="$WORK/$target/pch.h.gch" pch="-include $WORK/$target/pch.h"
	if [ "$COMPILER" = clang ]; then
		output="$WORK/$target/pch.h.pch"
		pch="-include-pch $output"
	fi
	echo "$target: $count sources"
	# shellcheck disable=SC2086
	if ! $CXX "@$WORK/$target.rsp" -x c++-header "$WORK/$target/pch.h" -o "$output" > "$WORK/logs/$target.pch.log" 2>&1; then
		echo "  FAILED $header (included in every source of $target, which were not checked)"
		return
	fi
	rm -f "$WORK/logs/$target.pch.log"
	tr '\n' '\0' < "$WORK/$target.txt" |
		xargs -0 -P "$JOBS" -I '{}' bash -c 'check_source "$@"' _ "$WORK/$target.rsp" "$pch" '{}'
}

check_target AppCore SceneryEditorX SceneryEditorX/app_pch.h "" "$@"
check_target SceneryEditorX Editor Editor/xpeditor_pch.h EDITOR "$@"

if [ "$total" -eq 0 ]; then
	echo "No source matches: $*"
	exit 1
fi

failed=$(find "$WORK/logs" -name '*.log' | wc -l | tr -d ' ')
if [ "$failed" -gt 0 ]; then
	status=1
	echo
	echo "Errors, with the number of sources each is in (all of them, with the lines around them, in $WORK/logs):"
	cat "$WORK"/logs/*.log | grep -E '(^|[ :])(fatal )?error:' | sed "s#^$SOURCE/#source/#" | sort | uniq -c | sort -rn | head -100 || true
	echo
	echo "$failed of $total sources failed ($COMPILER, $CONFIG)"
else
	echo "All $total sources pass ($COMPILER, $CONFIG)"
fi
exit "$status"
