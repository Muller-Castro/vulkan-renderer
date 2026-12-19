# HLSL -> SPIR-V build target (optional; DXC required). Compiled SPIR-V is committed in
# shaders/compiled/ and is the default runtime source, so a normal build never needs DXC.
find_program(DXC_EXECUTABLE
    NAMES dxc dxc.exe
    HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin"
)

if(DXC_EXECUTABLE)
    file(GLOB VR_SHADER_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/shaders/*.hlsl")
    file(GLOB VR_SHADER_COMMON CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/shaders/common/*.hlsli")
    set(VR_SHADER_OUTPUTS)
    foreach(src IN LISTS VR_SHADER_SOURCES)
        get_filename_component(filename "${src}" NAME)
        string(REGEX REPLACE "\\.hlsl$" "" stem "${filename}")
        if(stem MATCHES "\\.vert$")
            set(profile vs_6_0)
        elseif(stem MATCHES "\\.frag$")
            set(profile ps_6_0)
        elseif(stem MATCHES "\\.comp$")
            set(profile cs_6_0)
        else()
            message(FATAL_ERROR "Shader ${src} must end in .vert.hlsl, .frag.hlsl, or .comp.hlsl")
        endif()
        set(out "${CMAKE_SOURCE_DIR}/shaders/compiled/${stem}.spv")
        add_custom_command(
            OUTPUT "${out}"
            COMMAND ${DXC_EXECUTABLE} -T ${profile} -E main -spirv -fspv-target-env=vulkan1.3
                    -O3 -I "${CMAKE_SOURCE_DIR}/shaders" -Fo "${out}" "${src}"
            DEPENDS "${src}" ${VR_SHADER_COMMON}
            COMMENT "Compiling ${stem}.spv"
            VERBATIM
        )
        list(APPEND VR_SHADER_OUTPUTS "${out}")
    endforeach()
    add_custom_target(shaders DEPENDS ${VR_SHADER_OUTPUTS})
    message(STATUS "DXC found: ${DXC_EXECUTABLE} (target: shaders)")
else()
    add_custom_target(shaders
        COMMAND ${CMAKE_COMMAND} -E echo "DXC not found; using committed shaders/compiled/*.spv"
    )
    message(STATUS "DXC not found; using committed shaders/compiled/*.spv")
endif()
