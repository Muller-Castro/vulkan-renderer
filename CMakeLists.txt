cmake_minimum_required(VERSION 3.24)
project(vulkan_renderer VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

option(VR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(VR_BUILD_TESTS "Build unit tests" ON)

if(MSVC)
    # Link the MSVC runtime statically so the executable runs on Windows machines without the
    # Visual C++ Redistributable installed (important for the prebuilt release archive).
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(cmake/Dependencies.cmake)
include(cmake/CompileShaders.cmake)

# Vendored implementations live in their own target so vendor warnings stay quiet and our
# warnings-as-errors policy applies only to first-party code.
add_library(vr_deps STATIC
    third_party/volk/volk.c
    src/core/vendor_impl.cpp
)
target_include_directories(vr_deps PUBLIC
    ${CMAKE_SOURCE_DIR}/third_party/volk
    ${CMAKE_SOURCE_DIR}/third_party/vma
    ${CMAKE_SOURCE_DIR}/third_party/cgltf
    ${CMAKE_SOURCE_DIR}/third_party/stb
    ${CMAKE_SOURCE_DIR}/third_party/glm
    ${VR_VULKAN_INCLUDE_DIR}
)
target_compile_definitions(vr_deps PUBLIC VK_NO_PROTOTYPES)
if(MSVC)
    target_compile_options(vr_deps PRIVATE /w)
else()
    target_compile_options(vr_deps PRIVATE -w)
endif()

file(GLOB_RECURSE VR_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM VR_SOURCES "${CMAKE_SOURCE_DIR}/src/main.cpp" "${CMAKE_SOURCE_DIR}/src/core/vendor_impl.cpp")

add_library(vr STATIC ${VR_SOURCES})
target_include_directories(vr PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_include_directories(vr PRIVATE ${CMAKE_SOURCE_DIR}/third_party/renderdoc)
target_link_libraries(vr PUBLIC vr_deps glfw Threads::Threads ${CMAKE_DL_LIBS})
target_compile_definitions(vr PUBLIC VR_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

function(vr_apply_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        if(VR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor
            -Wno-missing-field-initializers
            $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-nullability-extension -Wno-nullability-completeness>)
        if(VR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

vr_apply_warnings(vr)

add_executable(vulkan_renderer src/main.cpp)
target_link_libraries(vulkan_renderer PRIVATE vr)
vr_apply_warnings(vulkan_renderer)

# Keep runtime data next to the executable (shaders + assets), alongside the source-tree
# fallback compiled into the binary.
add_custom_command(TARGET vulkan_renderer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/shaders/compiled
        $<TARGET_FILE_DIR:vulkan_renderer>/shaders/compiled
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:vulkan_renderer>/assets
    COMMENT "Copying shaders and assets next to the executable"
)

if(VR_BUILD_TESTS)
    enable_testing()
    file(GLOB VR_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/tests/*.cpp")
    if(VR_TEST_SOURCES)
        add_executable(vr_tests ${VR_TEST_SOURCES})
        target_link_libraries(vr_tests PRIVATE vr)
        vr_apply_warnings(vr_tests)
        add_test(NAME vr_tests COMMAND vr_tests)
    endif()
endif()
