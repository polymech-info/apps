# Skeleton for a native sample app.
# UI is CUI. Capture, levels and the WAV file stay in packages/audio.cpp.
# The next app copies this file: turn the CUI examples and tests off, leave the
# audio speech clients off, and compile miniaudio_impl.cpp into the executable
# (the library calls ma_* and does not define them).
cmake_minimum_required(VERSION 3.20)
project(voice-recorder VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CUI_D3D12 OFF CACHE BOOL "" FORCE)
set(CUI_VULKAN OFF CACHE BOOL "" FORCE)
set(CUI_METAL OFF CACHE BOOL "" FORCE)

set(PM_AUDIO_SPEECH_CLIENTS OFF CACHE BOOL "" FORCE)
set(PM_AUDIO_SOUND_TRIGGER OFF CACHE BOOL "" FORCE)
set(PM_AUDIO_ANALYSIS ON CACHE BOOL "" FORCE)
set(PM_AUDIO_FILTER OFF CACHE BOOL "" FORCE)
set(PM_AUDIO_AEC3_LAB OFF CACHE BOOL "" FORCE)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../packages/CUI
                 ${CMAKE_CURRENT_BINARY_DIR}/cui EXCLUDE_FROM_ALL)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../packages/audio.cpp
                 ${CMAKE_CURRENT_BINARY_DIR}/pm-audio EXCLUDE_FROM_ALL)

add_executable(voice-recorder
    src/main.c
    src/app_settings.c
    src/analysis_limits.c
    src/i18n.c
    src/session.cpp
    src/analysis_session.cpp
    src/analysis_view.c
    src/wav_playback.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../native/chrome.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../packages/audio.cpp/src/miniaudio_impl.cpp)
target_include_directories(voice-recorder PRIVATE src ${CMAKE_CURRENT_SOURCE_DIR}/../native)
target_link_libraries(voice-recorder PRIVATE cui::cui pm-audio-lib)
target_compile_features(voice-recorder PRIVATE cxx_std_20)
if(MSVC)
    target_compile_definitions(voice-recorder PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    target_compile_options(voice-recorder PRIVATE /utf-8 /W3)
else()
    target_compile_options(voice-recorder PRIVATE -Wall -Wextra)
    find_package(Threads REQUIRED)
    target_link_libraries(voice-recorder PRIVATE Threads::Threads)
endif()
if(WIN32)
    target_link_libraries(voice-recorder PRIVATE ole32 uuid avrt)
endif()
