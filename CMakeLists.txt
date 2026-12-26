cmake_minimum_required(VERSION 3.20)
# Use release probes with the local MSVC kit, which has no debug PDB service.
set(CMAKE_TRY_COMPILE_CONFIGURATION Release CACHE STRING "Configuration for compiler checks")
project(uni-tool LANGUAGES CXX RC)
include(CTest)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use MSVC x64 on Windows")
endif()
list(APPEND CMAKE_PREFIX_PATH "${CMAKE_SOURCE_DIR}/Qt/6.5.3/msvc2019_64")
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
set(chu_sources
    src/app/launcher.cc
    src/app/startup/startup.cc
    src/app/startup/uni_rig.cc
    src/core/core.cc
    src/core/io.cc
    src/core/store.cc
    src/features/audio/audio.cc
    src/features/audio/music_cue.cc
    src/features/backups/history.cc
    src/features/capture/game_window.cc
    src/features/capture/results.cc
    src/features/catalog/catalog.cc
    src/features/catalog/gallery.cc
    src/features/catalog/library.cc
    src/features/charts/chart.cc
    src/features/charts/preview.cc
    src/features/constants/constants.cc
    src/features/constants/level_overlay.cc
    src/features/mods/mod_host.cc
    src/features/mods/mod_panel.cc
    src/features/mods/mods.cc
    src/features/mods/patches.cc
    src/features/scores/rin.cc
    src/features/scores/scores.cc
    src/features/settings/config.cc
    src/features/settings/driver.cc
    src/features/unlock/panel.cc
    src/features/unlock/unlock.cc
    src/ui/async_task.cc
    src/ui/task_dialog.cc
    src/ui/tray.cc
    src/ui/ui.cc
)
set(chu_tests_sources
    tests/integration/audio_test.cc
    tests/integration/game_test.cc
    tests/integration/runtime_test.cc
    tests/integration/unlock_test.cc
    tests/test_main.cc
    tests/ui/backup_cleanup_test.cc
    tests/ui/pages_test.cc
    tests/ui/preview_test.cc
    tests/ui/screenshot_delete_test.cc
    tests/ui/settings_test.cc
    tests/ui/startup_test.cc
    tests/ui/tray_test.cc
    tests/unit/charts_test.cc
    tests/unit/config_test.cc
    tests/unit/constants_test.cc
    tests/unit/results_test.cc
    tests/unit/rin_test.cc
)
set(runtime_dll "${CMAKE_SOURCE_DIR}/build/runtime/CHURuntime.dll")
find_program(CHU_PS NAMES pwsh powershell REQUIRED)
set(runtime_outputs "${runtime_dll}")
if(BUILD_TESTING)
    set(probe_dir "${CMAKE_SOURCE_DIR}/build/runtime/fixture/bin")
    list(APPEND runtime_outputs "${probe_dir}/OptionProbe.exe" "${probe_dir}/OptionReaderTest.dll")
    set(runtime_test_arg -Test)
    set(runtime_test_source tests/runtime/reader_test.cc)
endif()
add_custom_command(OUTPUT ${runtime_outputs}
    COMMAND "${CHU_PS}" -NoProfile -File "${CMAKE_SOURCE_DIR}/tools/build/build_runtime.ps1" ${runtime_test_arg}
    DEPENDS tools/build/build_runtime.ps1 src/runtime/reader.cc src/runtime/contract.h ${runtime_test_source}
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" VERBATIM)
add_custom_target(chu_runtime DEPENDS ${runtime_outputs})
add_library(chu STATIC ${chu_sources})
# Older Ninja versions can miss localized MSVC /showIncludes messages when the
# console and system code pages differ. Always rebuild consumers of our headers.
if(CMAKE_GENERATOR MATCHES "Ninja")
    file(GLOB_RECURSE chu_headers CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h")
    set_property(SOURCE ${chu_sources} src/app/main.cc ${chu_tests_sources}
        APPEND PROPERTY OBJECT_DEPENDS "${chu_headers}")
    set_property(SOURCE resources/windows/app.rc APPEND PROPERTY OBJECT_DEPENDS "${runtime_dll}"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/artwork/Chu.ico" "${CMAKE_CURRENT_SOURCE_DIR}/resources/windows/app.manifest"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/artwork/UniGreeting.png" "${CMAKE_CURRENT_SOURCE_DIR}/resources/artwork/Wave.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/artwork/XVerseXLogin.png")
endif()
target_include_directories(chu PUBLIC src)
target_compile_features(chu PUBLIC cxx_std_20)
target_compile_options(chu PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/Zc:__cplusplus>")
target_compile_definitions(chu PUBLIC QT_NO_KEYWORDS UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00)
target_link_libraries(chu PUBLIC Qt6::Widgets user32 gdi32 shell32 comdlg32 ole32 uuid bcrypt ws2_32 xmllite shlwapi winhttp)
add_executable(uni-tool WIN32 src/app/main.cc resources/windows/app.rc)
set(gui_targets uni-tool)
if(BUILD_TESTING)
    add_executable(chu_tests ${chu_tests_sources} resources/windows/app.rc)
    target_include_directories(chu_tests PRIVATE tests)
    list(APPEND gui_targets chu_tests)
endif()
foreach(t IN LISTS gui_targets)
    add_dependencies(${t} chu_runtime)
    target_link_libraries(${t} PRIVATE chu)
    target_include_directories(${t} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_options(${t} PRIVATE /MANIFEST:NO)
endforeach()
# Both targets share one output directory. Stage the minimal Qt runtime for each configuration.
set(qt_bin "$<TARGET_FILE_DIR:Qt6::Core>")
set(qt_suffix "$<$<CONFIG:Debug>:d>")
set(chu_out "$<TARGET_FILE_DIR:uni-tool>")
add_custom_command(TARGET uni-tool POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${chu_out}/platforms" "${chu_out}/imageformats"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::Core>" "$<TARGET_FILE:Qt6::Gui>" "$<TARGET_FILE:Qt6::Widgets>" "${chu_out}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${qt_bin}/../plugins/platforms/qwindows${qt_suffix}.dll" "${chu_out}/platforms"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${qt_bin}/../plugins/imageformats/qjpeg${qt_suffix}.dll" "${qt_bin}/../plugins/imageformats/qico${qt_suffix}.dll" "${chu_out}/imageformats"
    VERBATIM)
if(BUILD_TESTING)
    add_dependencies(chu_tests uni-tool)
    add_test(NAME native COMMAND chu_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
