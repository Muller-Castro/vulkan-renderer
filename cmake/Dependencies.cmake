include(FetchContent)
find_package(Threads REQUIRED)

# Vulkan headers: use a system or Vulkan SDK installation when available, otherwise fetch the
# pinned header set (volk, VMA and the renderer only need the C API headers).
find_path(VR_VULKAN_INCLUDE_DIR
    NAMES vulkan/vulkan_core.h
    HINTS ENV VULKAN_SDK
    PATH_SUFFIXES Include include)
if(NOT VR_VULKAN_INCLUDE_DIR)
    set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
    set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    set(VULKAN_HEADERS_ENABLE_MODULE OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        vulkan_headers
        GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
        GIT_TAG vulkan-sdk-1.4.370.0
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(vulkan_headers)
    set(VR_VULKAN_INCLUDE_DIR "${vulkan_headers_SOURCE_DIR}/include")
else()
    message(STATUS "Using Vulkan headers from ${VR_VULKAN_INCLUDE_DIR}")
endif()

# GLFW: prefer a system package if it is at least 3.5; otherwise fetch the pinned release.
find_package(glfw3 3.5 QUIET)
if(NOT TARGET glfw)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.5.1
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(glfw)
endif()
