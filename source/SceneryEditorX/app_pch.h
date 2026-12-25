/**
* -------------------------------------------------------
* Scenery Editor X
* -------------------------------------------------------
* Copyright (c) 2025 Thomas Ray
* Copyright (c) 2025 Coalition of Freeware Developers
* -------------------------------------------------------
* xpeditor_pch.h
* -------------------------------------------------------
* Created: 5/2/2025
* -------------------------------------------------------
*/
#pragma once
#include <SceneryEditorX/utils/system_detection.h>

// -------------------------------------------------------

/**
##########################################################
                     C++ 20 INCLUDES
##########################################################
*/
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdarg>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

/**
##########################################################
                        GLM LIBRARY
##########################################################
*/

//#define GLM_FORCE_RADIANS
//#define GLM_ENABLE_EXPERIMENTAL
//#define GLM_FORCE_DEPTH_ZERO_TO_ONE
//
//#include <glm/glm.hpp>
//#include <glm/gtc/matrix_transform.hpp>
//#include <glm/gtc/type_ptr.hpp>
//#include <glm/gtx/hash.hpp>
//#include <glm/gtx/matrix_decompose.hpp>
//#include <glm/gtx/quaternion.hpp>
//#include <glm/gtx/transform.hpp>

/// GLM dependency removed – using internal math system (Vec*, Mat*, Quat, Transforms) defined in <SceneryEditorX/utils/math/math.h>
#include <xMath/includes/xmath.hpp>

/**
##########################################################
                        CONFIG FILE
##########################################################
*/

#include <portable-file-dialogs.h>
#include <stb_image.h>
#include <nlohmann/json.hpp>

/**
##########################################################
                         FMT Library
##########################################################
*/
#include <fmt/core.h>
#include <fmt/format.h>

/**
##########################################################
                     Project Includes
##########################################################
*/

#include <resource.h>
#include <SceneryEditorX/core/base.h>
#include <SceneryEditorX/logging/asserts.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/utils/pointers.h>

/**
##########################################################
					Development Macros
##########################################################
*/

#ifdef SEDX_DEBUG
    extern std::filesystem::path workingDir;
#endif

#if defined(SEDX_DEBUG) && defined(SEDX_PROFILING_ENABLED)
	#include <SceneryEditorX/logging/profiler.hpp>
	#define TRACY_ENABLE
#endif

#define IMGUI_DEFINE_MATH_OPERATORS


// -------------------------------------------------------

/**
 * @brief - A macro to display an error message
 * @tparam T
 * @param errorMessage
 */
template <typename T>
void ErrMsg(const T &errorMessage)
{
    // Use fmt::format to convert errorMessage to a string
    std::string errorStr = fmt::format("{}", errorMessage);

#ifdef SEDX_PLATFORM_WINDOWS
    // Convert to wide string for Windows
    const std::wstring errorWStr(errorStr.begin(), errorStr.end());
    MessageBoxW(nullptr, errorWStr.c_str(), L"Error", MB_OK | MB_ICONERROR);
#endif
#ifdef SEDX_PLATFORM_APPLE
    // No message box: NSAlert needs Objective-C++, and this header is plain C++
    spdlog::error("Error: {}", errorStr);
#endif
#ifdef SEDX_PLATFORM_LINUX
    throw std::runtime_error(errorStr);
#endif
};

/// -------------------------------------------------------
