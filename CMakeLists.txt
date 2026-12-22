cmake_minimum_required(VERSION 3.21)
project(CopilotReel VERSION 0.3.18 LANGUAGES CXX RC)
if(NOT WIN32)
  message(FATAL_ERROR "Copilot Reel requires Windows 11 and a Windows SDK.")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# ARM64 unit tests are compiled with the app. This x64 host cannot execute them.
set(REEL_EXECUTE_TESTS ON)
if(CMAKE_VS_PLATFORM_NAME STREQUAL "ARM64" OR CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|aarch64|AARCH64")
  set(REEL_EXECUTE_TESTS OFF)
  message(STATUS "ARM64 target: unit tests are compiled and not executed on this host.")
endif()
# src/vi_tokens.h is committed and regenerated from design/vi/tokens.json. A stamp is the
# output so that a clean never deletes the header; the generator rewrites it only on change.
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vi_tokens.stamp"
  COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen-vi-tokens.ps1"
    -TokensPath "${CMAKE_CURRENT_SOURCE_DIR}/design/vi/tokens.json"
    -OutputPath "${CMAKE_CURRENT_SOURCE_DIR}/src/vi_tokens.h"
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_CURRENT_BINARY_DIR}/vi_tokens.stamp"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/design/vi/tokens.json" "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen-vi-tokens.ps1"
  COMMENT "Generating src/vi_tokens.h from design/vi/tokens.json"
  VERBATIM)
add_custom_target(vi_tokens DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/vi_tokens.stamp")
# Every source but wWinMain is compiled once, for the application and its tests, as tools/build.ps1 does.
add_library(reel OBJECT src/appearance.cpp src/renderer.cpp src/settings.cpp src/localization.cpp src/iconography.cpp src/osd.cpp
  src/behavior.cpp src/presets.cpp src/official_icons.cpp src/local_launch.cpp src/installed_apps.cpp src/list_viewport.cpp src/updates.cpp
  src/artwork.cpp src/acrylic.cpp src/test_input.cpp src/tray_menu.cpp src/typography.cpp src/editor_layout.cpp src/vi_tokens.h)
add_dependencies(reel vi_tokens)
target_include_directories(reel PUBLIC src)
target_compile_definitions(reel PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_link_libraries(reel PUBLIC d3d11 d2d1 dwrite dxgi dxguid dwmapi windowsapp CoreMessaging user32 gdi32 shell32 ole32 oleaut32
  propsys shlwapi comdlg32 comctl32 advapi32 wtsapi32 windowscodecs uuid imm32 uxtheme shcore wintrust crypt32 bcrypt version userenv)
if(MSVC)
  # Reproducible Release images: one source tree, one SHA-256.
  target_compile_options(reel PUBLIC /utf-8 /EHsc /W4 $<$<CONFIG:Release>:/Brepro>)
  # packaging/app.rc carries the manifest, so the linker must not add another.
  target_link_options(reel PUBLIC /MANIFEST:NO $<$<CONFIG:Release>:/Brepro>)
endif()
add_executable(CopilotReel WIN32 src/main.cpp packaging/app.rc)
add_executable(unit_tests tests/unit_tests.cpp tests/input_tests.cpp tests/menu_tests.cpp tests/data_tests.cpp tests/launch_tests.cpp
  tests/updates_tests.cpp tests/look_tests.cpp tests/editor_tests.cpp packaging/app.rc)
add_executable(launch_probe WIN32 tests/launch_probe.cpp)
target_compile_definitions(launch_probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(launch_probe PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8 /EHsc /W4>)
add_dependencies(unit_tests launch_probe)
foreach(target CopilotReel unit_tests)
  target_link_libraries(${target} PRIVATE reel)
  target_include_directories(${target} PRIVATE packaging)
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/brands" "$<TARGET_FILE_DIR:${target}>/assets/brands"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts" "$<TARGET_FILE_DIR:${target}>/assets/fonts"
    COMMENT "Copying the brand artwork and the bundled Chinese and Japanese fonts")
endforeach()
enable_testing()
if(REEL_EXECUTE_TESTS)
  add_test(NAME unit COMMAND unit_tests)
endif()
