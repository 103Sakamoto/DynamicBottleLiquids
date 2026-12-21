cmake_minimum_required(VERSION 4.2)
# Fallout 4 VR build. The flat Fallout 4 build stays in xmake.lua; both builds share
# native/src and shaders/, and each runtime keeps its engine glue in its own folder.
project(DynamicBottleLiquids VERSION 2.3.2.0 LANGUAGES CXX)

set(COMMON_LIB_F4VR_PATH "" CACHE PATH "CommonLibF4VR source checkout")
if(NOT EXISTS "${COMMON_LIB_F4VR_PATH}/CommonLibF4/include/F4SE/F4SE.h")
  message(FATAL_ERROR "Set COMMON_LIB_F4VR_PATH to the local CommonLibF4VR checkout")
endif()
set(ENABLE_FALLOUT_F4 OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_NG OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_VR ON CACHE BOOL "" FORCE)
set(F4SE_SUPPORT_XBYAK OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMON_LIB_F4VR_PATH}/CommonLibF4" CommonLibF4 EXCLUDE_FROM_ALL)
set_property(TARGET CommonLibF4 PROPERTY INTERPROCEDURAL_OPTIMIZATION OFF)
target_compile_options(CommonLibF4 PRIVATE /wd4715)
find_package(minhook CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
add_library(nlohmann_json INTERFACE)
add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
set(NLOHMANN_JSON_INCLUDE_DIR "" CACHE PATH "Directory containing nlohmann/json.hpp")
if(NOT EXISTS "${NLOHMANN_JSON_INCLUDE_DIR}/nlohmann/json.hpp")
 message(FATAL_ERROR "Set NLOHMANN_JSON_INCLUDE_DIR (nlohmann/json 3.12.0)")
endif()
target_include_directories(nlohmann_json INTERFACE "${NLOHMANN_JSON_INCLUDE_DIR}")

set(SHARED_SOURCES
  native/src/BottleFrame.cpp
  native/src/NativeOptics.cpp
  native/src/Profiles.cpp
  native/src/RegionComposer.cpp
  native/src/Renderer.cpp
  native/src/Simulation.cpp
  native/src/SurfaceWaves.cpp
  native/src/Performance.cpp)

configure_file(cmake/version.rc.in version.rc @ONLY)
add_library(DynamicBottleLiquids SHARED
  ${SHARED_SOURCES}
  vr/src/VrHooks.cpp
  vr/src/VrPlugin.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
option(DBL_DEVELOPMENT_BUILD "Default to extensive logging" OFF)
if(DBL_DEVELOPMENT_BUILD)
 target_compile_definitions(DynamicBottleLiquids PRIVATE DBL_DEVELOPMENT_BUILD)
endif()
target_compile_features(DynamicBottleLiquids PRIVATE cxx_std_23)
target_compile_definitions(DynamicBottleLiquids PRIVATE DBL_FALLOUT_VR WIN32_LEAN_AND_MEAN NOMINMAX NOMMNOSOUND UNICODE _UNICODE)
target_compile_options(DynamicBottleLiquids PRIVATE /W4 /wd4715 /utf-8 /Z7 /permissive- /bigobj)
target_link_options(DynamicBottleLiquids PRIVATE /DEBUG:FULL)
target_include_directories(DynamicBottleLiquids PRIVATE vr/src native/src)
target_link_libraries(DynamicBottleLiquids PRIVATE CommonLibF4::CommonLibF4 minhook::minhook nlohmann_json::nlohmann_json
  d3d11.lib d3dcompiler.lib dxgi.lib shell32.lib)
target_precompile_headers(DynamicBottleLiquids PRIVATE native/src/PCH.h)

# Shaders: the same sources as the flat build, compiled with the Fallout 4 VR stereo
# defines (instanced per-eye producer, packed side-by-side composition).
find_program(FXC_EXECUTABLE fxc
  PATHS "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
  REQUIRED)
set(SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
file(GLOB SHADER_INCLUDES CONFIGURE_DEPENDS shaders/*.hlsli shaders/*.inc)
set(SHADER_BINARIES)
function(dbl_shader source stage entry output)
  set(binary "${SHADER_OUTPUT_DIR}/${output}.cso")
  set(defines)
  foreach(define IN LISTS ARGN)
    list(APPEND defines /D ${define})
  endforeach()
  add_custom_command(OUTPUT "${binary}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHADER_OUTPUT_DIR}"
    COMMAND "${FXC_EXECUTABLE}" /nologo /WX /O3 /T ${stage}_5_0 /E ${entry} ${defines}
      /Fo "${binary}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${source}.hlsl"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${source}.hlsl" ${SHADER_INCLUDES}
    COMMENT "Compiling shader ${output}" VERBATIM)
  set(SHADER_BINARIES ${SHADER_BINARIES} "${binary}" PARENT_SCOPE)
endfunction()
dbl_shader(OpticalParts ps PSMain OpticalParts.preview.ps STEREO_INSTANCED=1 DIRECT_DISTANT=1 INVENTORY_PREVIEW=1 DBL_CYLINDER_TRACE=1 DBL_REUSE_RING_ENDPOINTS=1 DBL_REUSE_NORMAL_SAMPLE=1)
dbl_shader(OpticalParts vs VSMain OpticalParts.vs STEREO_INSTANCED=1)
dbl_shader(OpticalParts ps PSMain OpticalParts.ps STEREO_INSTANCED=1 DBL_CYLINDER_TRACE=1 DBL_REUSE_RING_ENDPOINTS=1 DBL_REUSE_NORMAL_SAMPLE=1)
dbl_shader(OpticalParts ps PSMain OpticalParts.zero-wave.ps STEREO_INSTANCED=1 DBL_ZERO_WAVE=1 DBL_CYLINDER_TRACE=1 DBL_REUSE_RING_ENDPOINTS=1 DBL_REUSE_NORMAL_SAMPLE=1)
dbl_shader(OpticalParts ps PSMain OpticalParts.depth-bypass.ps STEREO_INSTANCED=1 ENB_DEPTH_BYPASS=1 DBL_CYLINDER_TRACE=1 DBL_REUSE_RING_ENDPOINTS=1 DBL_REUSE_NORMAL_SAMPLE=1)
dbl_shader(OpticalCompose ps PS OpticalCompose.probe.ps STEREO_PACKED=1 COMPOSITION_PROBE=1)
dbl_shader(OpticalCompose ps PS OpticalCompose.probe-scaled.ps STEREO_PACKED=1 COMPOSITION_PROBE=1 UPSCALED_VIEWPORT=1)
dbl_shader(OpticalParts ps PSMain OpticalParts.direct.ps STEREO_INSTANCED=1 DIRECT_DISTANT=1 DBL_REUSE_NORMAL_SAMPLE=1)
dbl_shader(OpticalCompose vs VS OpticalCompose.vs STEREO_PACKED=1)
dbl_shader(OpticalCompose ps PS OpticalCompose.ps STEREO_PACKED=1)
dbl_shader(OpticalCompose ps PS OpticalCompose.scaled.ps STEREO_PACKED=1 UPSCALED_VIEWPORT=1)
dbl_shader(OpticalCompose cs CS OpticalCompose.region.cs STEREO_PACKED=1 REGION_COMPOSE=1)
dbl_shader(OpticalCompose cs CS OpticalCompose.region-scaled.cs STEREO_PACKED=1 REGION_COMPOSE=1 UPSCALED_VIEWPORT=1)
dbl_shader(RegionBounds cs CS RegionBounds.reduce.cs REDUCE=1)
dbl_shader(RegionBounds cs CS RegionBounds.finish.cs FINISH=1)
dbl_shader(RegionBounds cs CS RegionBounds.copy.cs)
add_custom_target(DynamicBottleLiquidsShaders ALL DEPENDS ${SHADER_BINARIES})
add_dependencies(DynamicBottleLiquids DynamicBottleLiquidsShaders)

# Profiles and simulation are engine-free; linking CommonLibF4VR would run its module
# initialization, which requires the game process.
add_executable(ProfileTests tests/ProfileTests.cpp native/src/Profiles.cpp native/src/Simulation.cpp native/src/SurfaceWaves.cpp)
target_link_libraries(ProfileTests PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog)

target_compile_features(ProfileTests PRIVATE cxx_std_23)
target_compile_definitions(ProfileTests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(ProfileTests PRIVATE /utf-8 /permissive- /bigobj)
target_include_directories(ProfileTests PRIVATE vr/src native/src)
target_precompile_headers(ProfileTests PRIVATE native/src/PCH.h)

enable_testing()
set(TEST_PROFILE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/test-profiles")
add_test(NAME ProfileTests COMMAND ProfileTests "${TEST_PROFILE_ROOT}")

option(POST_BUILD_COPY_PLUGIN "Deploy the DLL, PDB and shaders" OFF)
set(COPY_PLUGIN_BASE_PATH "" CACHE PATH "MO2 mod root for this plugin")
if(POST_BUILD_COPY_PLUGIN)
  if(COPY_PLUGIN_BASE_PATH STREQUAL "")
    message(FATAL_ERROR "COPY_PLUGIN_BASE_PATH is required for deployment")
  endif()
  set(DEPLOY_PLUGINS "${COPY_PLUGIN_BASE_PATH}/F4SE/Plugins")
  add_custom_command(TARGET DynamicBottleLiquids POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${DEPLOY_PLUGINS}/DynamicBottleLiquids/shaders"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:DynamicBottleLiquids>" "${DEPLOY_PLUGINS}/"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_PDB_FILE:DynamicBottleLiquids>" "${DEPLOY_PLUGINS}/"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${SHADER_BINARIES} "${DEPLOY_PLUGINS}/DynamicBottleLiquids/shaders/"
    COMMENT "Deploying DynamicBottleLiquids DLL, PDB and shaders")
endif()

# Tests share build-fast but stay out of the default build, so building and deploying the
# plugin never compiles them. Build them with `--target build_tests`, then run ctest.
function(fo4dev_collect_targets directory result)
  get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  get_property(children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(child IN LISTS children)
    cmake_path(IS_PREFIX CMAKE_SOURCE_DIR "${child}" NORMALIZE child_is_ours)
    if(child_is_ours)
      fo4dev_collect_targets("${child}" child_targets)
      list(APPEND targets ${child_targets})
    endif()
  endforeach()
  set(${result} ${targets} PARENT_SCOPE)
endfunction()
fo4dev_collect_targets("${CMAKE_SOURCE_DIR}" fo4dev_targets)
add_custom_target(build_tests)
foreach(fo4dev_target IN LISTS fo4dev_targets)
  get_target_property(fo4dev_target_type ${fo4dev_target} TYPE)
  string(TOLOWER "${fo4dev_target}" fo4dev_target_name)
  if(fo4dev_target_name MATCHES "test" AND fo4dev_target_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|OBJECT_LIBRARY)$")
    set_target_properties(${fo4dev_target} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    if(fo4dev_target_type STREQUAL "EXECUTABLE")
      add_dependencies(build_tests ${fo4dev_target})
    endif()
  endif()
endforeach()

add_executable(DeferredGeometryReleasesTests EXCLUDE_FROM_ALL tests/DeferredGeometryReleasesTests.cpp)
target_compile_features(DeferredGeometryReleasesTests PRIVATE cxx_std_20)
target_include_directories(DeferredGeometryReleasesTests PRIVATE vr/src)
add_dependencies(build_tests DeferredGeometryReleasesTests)
add_test(NAME DeferredGeometryReleasesTests COMMAND DeferredGeometryReleasesTests)

add_executable(Budget256Tests EXCLUDE_FROM_ALL tests/Budget256Tests.cpp native/src/Profiles.cpp native/src/Simulation.cpp native/src/SurfaceWaves.cpp)
target_compile_features(Budget256Tests PRIVATE cxx_std_23)
target_compile_definitions(Budget256Tests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(Budget256Tests PRIVATE /utf-8 /permissive- /bigobj)
target_include_directories(Budget256Tests PRIVATE vr/src native/src)
target_link_libraries(Budget256Tests PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog d3dcompiler.lib)
add_dependencies(build_tests Budget256Tests)
add_test(NAME Budget256Tests COMMAND Budget256Tests "${TEST_PROFILE_ROOT}" "${SHADER_OUTPUT_DIR}")

add_executable(MaterialRulesTests EXCLUDE_FROM_ALL tests/MaterialRulesTests.cpp native/src/Profiles.cpp native/src/Simulation.cpp native/src/SurfaceWaves.cpp)
target_compile_features(MaterialRulesTests PRIVATE cxx_std_23)
target_compile_definitions(MaterialRulesTests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(MaterialRulesTests PRIVATE /utf-8 /permissive- /bigobj)
target_include_directories(MaterialRulesTests PRIVATE vr/src native/src)
target_link_libraries(MaterialRulesTests PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog d3dcompiler.lib)
add_dependencies(build_tests MaterialRulesTests)
add_test(NAME MaterialRulesTests COMMAND MaterialRulesTests "${TEST_PROFILE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/test-output")

add_executable(TiltLodTests EXCLUDE_FROM_ALL tests/TiltLodTests.cpp native/src/Profiles.cpp native/src/Simulation.cpp native/src/SurfaceWaves.cpp)
target_compile_features(TiltLodTests PRIVATE cxx_std_23)
target_compile_definitions(TiltLodTests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(TiltLodTests PRIVATE /utf-8 /permissive- /bigobj)
target_include_directories(TiltLodTests PRIVATE vr/src native/src)
target_link_libraries(TiltLodTests PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog d3dcompiler.lib)
add_dependencies(build_tests TiltLodTests)
add_test(NAME TiltLodTests COMMAND TiltLodTests "${TEST_PROFILE_ROOT}")

add_executable(StaticLiquidExclusionTests EXCLUDE_FROM_ALL tests/StaticLiquidExclusionTests.cpp native/src/Profiles.cpp native/src/Simulation.cpp native/src/SurfaceWaves.cpp)
target_compile_features(StaticLiquidExclusionTests PRIVATE cxx_std_23)
target_compile_definitions(StaticLiquidExclusionTests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(StaticLiquidExclusionTests PRIVATE /utf-8 /permissive- /bigobj)
target_include_directories(StaticLiquidExclusionTests PRIVATE vr/src native/src)
target_link_libraries(StaticLiquidExclusionTests PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog d3dcompiler.lib)
add_dependencies(build_tests StaticLiquidExclusionTests)
add_test(NAME StaticLiquidExclusionTests COMMAND StaticLiquidExclusionTests )

add_executable(FrostQueueTests EXCLUDE_FROM_ALL tests/FrostQueueTests.cpp)
target_compile_features(FrostQueueTests PRIVATE cxx_std_23)
target_compile_definitions(FrostQueueTests PRIVATE NOMINMAX)
target_include_directories(FrostQueueTests PRIVATE native/src)
target_link_libraries(FrostQueueTests PRIVATE d3d11.lib d3dcompiler.lib)
add_dependencies(build_tests FrostQueueTests)
add_test(NAME FrostQueueTests COMMAND FrostQueueTests)

add_executable(WetFilmTests EXCLUDE_FROM_ALL tests/WetFilmTests.cpp native/src/Simulation.cpp native/src/SurfaceWaves.cpp)
target_compile_features(WetFilmTests PRIVATE cxx_std_23)
target_compile_options(WetFilmTests PRIVATE /utf-8)
target_include_directories(WetFilmTests PRIVATE native/src)
target_link_libraries(WetFilmTests PRIVATE nlohmann_json::nlohmann_json d3d11.lib d3dcompiler.lib)
add_dependencies(build_tests WetFilmTests)
add_test(NAME WetFilmTests COMMAND WetFilmTests "${CMAKE_CURRENT_SOURCE_DIR}/shaders/OpticalParts.hlsl")

add_executable(PerformanceModeTests EXCLUDE_FROM_ALL tests/PerformanceModeTests.cpp native/src/Performance.cpp)
target_compile_features(PerformanceModeTests PRIVATE cxx_std_23)
target_compile_definitions(PerformanceModeTests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE NOMINMAX UNICODE _UNICODE)
target_compile_options(PerformanceModeTests PRIVATE /utf-8)
target_include_directories(PerformanceModeTests PRIVATE vr/src native/src)
target_link_libraries(PerformanceModeTests PRIVATE spdlog::spdlog d3d11.lib user32.lib gdi32.lib)
add_dependencies(build_tests PerformanceModeTests)
add_test(NAME PerformanceModeTests COMMAND PerformanceModeTests)


add_executable(PreviewAlphaTests EXCLUDE_FROM_ALL tests/PreviewAlphaTests.cpp)
target_compile_features(PreviewAlphaTests PRIVATE cxx_std_20)
target_include_directories(PreviewAlphaTests PRIVATE native/src)
target_link_libraries(PreviewAlphaTests PRIVATE d3d11.lib d3dcompiler.lib)
add_dependencies(build_tests PreviewAlphaTests)
add_test(NAME PreviewAlphaTests COMMAND PreviewAlphaTests)
add_test(NAME PreviewAlphaBaselineRejects COMMAND PreviewAlphaTests baseline)
set_tests_properties(PreviewAlphaTests PreviewAlphaBaselineRejects PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests")
set_tests_properties(PreviewAlphaBaselineRejects PROPERTIES WILL_FAIL TRUE)

add_executable(GroupManagementTests EXCLUDE_FROM_ALL tests/GroupManagementTests.cpp native/src/Profiles.cpp native/src/Simulation.cpp native/src/SurfaceWaves.cpp)
target_compile_features(GroupManagementTests PRIVATE cxx_std_23)
target_compile_definitions(GroupManagementTests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(GroupManagementTests PRIVATE /utf-8 /permissive- /bigobj)
target_include_directories(GroupManagementTests PRIVATE vr/src native/src)
target_link_libraries(GroupManagementTests PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog d3dcompiler.lib)
add_dependencies(build_tests GroupManagementTests)
add_test(NAME GroupManagementTests COMMAND GroupManagementTests "${TEST_PROFILE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/test-output")

# Desktop editor tests use this engine-free harness; no VR UI integration is implied.
set(DBL_DESKTOP "${CMAKE_CURRENT_SOURCE_DIR}/../desktop")
if(EXISTS "${DBL_DESKTOP}/native/src/AppearanceEditorModel.h" AND EXISTS "${DBL_DESKTOP}/vendor/imgui/imgui.cpp")
 add_executable(EditorModelTests EXCLUDE_FROM_ALL tests/EditorModelTests.cpp
  "${DBL_DESKTOP}/native/src/Tuning.cpp" "${DBL_DESKTOP}/native/src/Profiles.cpp"
  "${DBL_DESKTOP}/native/src/Simulation.cpp" "${DBL_DESKTOP}/native/src/SurfaceWaves.cpp" "${DBL_DESKTOP}/native/src/Performance.cpp"
  "${DBL_DESKTOP}/vendor/imgui/imgui.cpp" "${DBL_DESKTOP}/vendor/imgui/imgui_draw.cpp"
  "${DBL_DESKTOP}/vendor/imgui/imgui_tables.cpp" "${DBL_DESKTOP}/vendor/imgui/imgui_widgets.cpp")
 target_compile_features(EditorModelTests PRIVATE cxx_std_23)
 target_compile_definitions(EditorModelTests PRIVATE DBL_FALLOUT_VR DBL_ENGINE_FREE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
 target_compile_options(EditorModelTests PRIVATE /utf-8 /permissive- /bigobj)
 target_include_directories(EditorModelTests PRIVATE "${DBL_DESKTOP}/native/src" "${DBL_DESKTOP}/vendor/imgui" vr/src)
 target_link_libraries(EditorModelTests PRIVATE nlohmann_json::nlohmann_json spdlog::spdlog d3d11.lib d3dcompiler.lib user32.lib gdi32.lib)
 add_dependencies(build_tests EditorModelTests)
 add_test(NAME EditorModelTests COMMAND EditorModelTests "${TEST_PROFILE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/test-output")
endif()
