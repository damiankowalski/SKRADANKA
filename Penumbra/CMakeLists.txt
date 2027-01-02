file(GLOB_RECURSE PENUMBRA_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")
file(GLOB PENUMBRA_SHADER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.hlsl"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.hlsli")

if(PENUMBRA_SERVER_ONLY)
    # The simulation alone: no window, no renderer, no editor's tools, no automation.
    list(FILTER PENUMBRA_SOURCES EXCLUDE REGEX "/Penumbra/(Renderer|ImGui|Debug|Automation)/")
    list(FILTER PENUMBRA_SOURCES EXCLUDE REGEX "/Penumbra/Core/(Application|Window)\\.")
    list(APPEND PENUMBRA_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/Penumbra/Renderer/RenderCamera.cpp") # where a point is on a screen: scripts ask
    set(PENUMBRA_SHADER_SOURCES)
endif()

add_library(Penumbra STATIC ${PENUMBRA_SOURCES} ${PENUMBRA_SHADER_SOURCES})
if(PENUMBRA_SHADER_SOURCES)
    set_source_files_properties(${PENUMBRA_SHADER_SOURCES} PROPERTIES HEADER_FILE_ONLY TRUE)
endif()
penumbra_configure_target(Penumbra)

target_include_directories(Penumbra PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
# Environment presets (Scene/EnvironmentPresets.h): one JSON file, read by the engine and by Tools/BuildDemoProject.py.
set(PENUMBRA_PRESETS_JSON "${CMAKE_CURRENT_SOURCE_DIR}/presets/EnvironmentPresets.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PENUMBRA_PRESETS_JSON}")
file(READ "${PENUMBRA_PRESETS_JSON}" PENUMBRA_ENVIRONMENT_PRESETS)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/presets/EnvironmentPresetsData.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Penumbra/Generated/EnvironmentPresetsData.h" @ONLY)
target_include_directories(Penumbra PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(Penumbra PRIVATE PN_VERSION_STRING="${PROJECT_VERSION}")
target_precompile_headers(Penumbra PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/pnpch.h")

if(PENUMBRA_SERVER_ONLY)
    find_package(Threads REQUIRED)
    target_link_libraries(Penumbra PUBLIC glm::glm EnTT::EnTT Jolt pn_sol2 pn_json pn_miniaudio pn_cgltf pn_stb pn_bc7enc pn_recast pn_fonts Threads::Threads ${CMAKE_DL_LIBS})
    target_link_libraries(Penumbra PRIVATE pn_enet)
    if(WIN32)
        target_link_libraries(Penumbra PUBLIC dbghelp ws2_32)
    elseif(APPLE)
        target_link_libraries(Penumbra PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
    endif()
    return()
endif()

target_link_libraries(Penumbra PUBLIC
    glfw
    glm::glm
    EnTT::EnTT
    nvrhi
    nvrhi_vk
    Jolt
    pn_sol2
    pn_json
    pn_miniaudio
    pn_cgltf
    pn_stb
    pn_bc7enc
    pn_recast
    pn_imgui
    pn_fonts)
# The Vulkan device is created by RenderDevice (vulkan.hpp, loader opened at run time).
target_link_libraries(Penumbra PRIVATE pn_enet)
target_link_libraries(Penumbra PRIVATE Vulkan::Headers ${CMAKE_DL_LIBS})
target_compile_definitions(Penumbra PRIVATE VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1)
if(WIN32)
    target_link_libraries(Penumbra PUBLIC nvrhi_d3d12 d3d12 dxgi dxguid dbghelp ws2_32)
elseif(APPLE)
    # miniaudio's Core Audio backend.
    target_link_libraries(Penumbra PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
endif()

# Shader permutations: "<Name>|<file>|<entry>|<profile>[|DEFINE=1,DEFINE2=1]"
include(${CMAKE_CURRENT_SOURCE_DIR}/shaders/ShaderList.cmake)
penumbra_compile_shaders(
    TARGET Penumbra
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
    SHADERS ${PENUMBRA_SHADERS})
