cmake_minimum_required(VERSION 3.24)
project(toystory2_wrapper C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Diagnostic proxy: logs every DirectDraw / Direct3D call and passes it to the system ddraw.dll.
add_library(ddraw_logger SHARED src/logger_main.c src/hook.c src/log.c src/iat.c src/input.c src/ddraw.def)
set_target_properties(ddraw_logger PROPERTIES OUTPUT_NAME ddraw RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/logger ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/logger)
target_compile_definitions(ddraw_logger PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(ddraw_logger PRIVATE /W3 /utf-8)
target_link_libraries(ddraw_logger PRIVATE dxguid psapi)

# Our own DirectDraw + Direct3D 6 (on Direct3D 11) and the game hooks: the ddraw.dll that goes next to
# toy2_en.exe / toy2_it.exe.
add_library(ddraw SHARED src/dd_main.c src/game.c src/ddraw.c src/surface.c src/d3d.c src/raster.c src/gpu.c
            src/present.c src/input.c src/audio.c src/log.c src/hook.c src/iat.c src/impl.def)
set_target_properties(ddraw PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw)
target_compile_definitions(ddraw PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(ddraw PRIVATE /W3 /utf-8 /fp:fast)
target_link_libraries(ddraw PRIVATE dxguid psapi d3d11 winmm strmiids ole32)

# deskrun.exe (tests): runs the game on a hidden desktop of its own, so tests never cover the screen or take the focus.
add_executable(deskrun ../tools/deskrun.c)
set_target_properties(deskrun PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools)
target_compile_definitions(deskrun PRIVATE _CRT_SECURE_NO_WARNINGS)
target_compile_options(deskrun PRIVATE /W3 /utf-8)
target_link_libraries(deskrun PRIVATE user32 gdi32)

# ToyStory2.exe: the language choice, then toy2_en.exe or toy2_it.exe.
add_executable(launcher WIN32 ../launcher/launcher.c ../launcher/disc.c ../launcher/launcher.manifest)
set_target_properties(launcher PROPERTIES OUTPUT_NAME ToyStory2 RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/launcher)
target_compile_definitions(launcher PRIVATE _CRT_SECURE_NO_WARNINGS)
target_compile_options(launcher PRIVATE /W3 /utf-8)
target_link_libraries(launcher PRIVATE comctl32 comdlg32 shell32 ole32)
