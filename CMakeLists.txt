cmake_minimum_required(VERSION 3.20)
project(VictorExtreme LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CORE_SOURCES
    src/core/save_system.cpp
    src/core/audio_synth.cpp
    src/render/gl_loader.cpp
    src/render/renderer.cpp
    src/game/game_world.cpp
    src/game/game_hud.cpp
)

if(ANDROID)
    # Build shared library loaded by NativeActivity + android_native_app_glue
    set(GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
    add_library(native_app_glue STATIC "${GLUE_DIR}/android_native_app_glue.c")
    target_include_directories(native_app_glue PUBLIC "${GLUE_DIR}")

    add_library(victorextreme SHARED
        ${CORE_SOURCES}
        src/platform/android/android_main.cpp
    )
    target_include_directories(victorextreme PRIVATE "${GLUE_DIR}")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -u ANativeActivity_onCreate -Wl,-z,max-page-size=16384")
    target_compile_options(victorextreme PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(victorextreme
        native_app_glue
        android
        EGL
        GLESv3
        aaudio
        log
        m
    )
else()
    # Windows Desktop Build + Unit Tests
    add_executable(VictorExtreme
        ${CORE_SOURCES}
        src/platform/windows/win_main.cpp
    )
    target_compile_options(VictorExtreme PRIVATE /W4 /EHsc /permissive- $<$<CONFIG:Release>:/O2>)
    target_link_libraries(VictorExtreme opengl32 winmm gdi32 user32)

    add_executable(VictorExtremeTests
        src/core/save_system.cpp
        src/core/audio_synth.cpp
        src/render/gl_loader.cpp
        src/render/renderer.cpp
        src/game/game_world.cpp
        src/game/game_hud.cpp
        tests/unit_tests.cpp
    )
    target_compile_options(VictorExtremeTests PRIVATE /W4 /EHsc /permissive- $<$<CONFIG:Release>:/O2>)
    target_link_libraries(VictorExtremeTests opengl32 gdi32 user32)
endif()
