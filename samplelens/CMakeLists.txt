cmake_minimum_required(VERSION 3.22)
project(SampleLens VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(SampleLens
    COMPANY_NAME              "SampleLens"
    PRODUCT_NAME              "SampleLens"
    BUNDLE_ID                 com.samplelens.app
    PLUGIN_MANUFACTURER_CODE  Slns
    PLUGIN_CODE               Slns
    IS_SYNTH                  TRUE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD   FALSE
    VST3_CATEGORIES           Instrument Sampler
    ICON_BIG                  ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png
    ICON_SMALL                ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png
    FORMATS                   Standalone VST3)

juce_generate_juce_header(SampleLens)

target_sources(SampleLens PRIVATE
    src/Processor.cpp
    src/Editor.cpp
    src/FileTools.cpp
    src/StandaloneApp.cpp
    src/WinShell.cpp)

target_include_directories(SampleLens PRIVATE src)

target_compile_definitions(SampleLens PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

# MP3 encoding (LAME). Optional: without it, everything else still builds and MP3 export is greyed out.
set(LAME_ROOT "" CACHE PATH "Folder with include/lame/lame.h and lib/")
find_path(LAME_INCLUDE_DIR lame/lame.h HINTS ${LAME_ROOT}/include)
find_library(LAME_LIBRARY NAMES mp3lame libmp3lame libmp3lame-static mp3lame-static HINTS ${LAME_ROOT}/lib)
if(LAME_INCLUDE_DIR AND LAME_LIBRARY)
    message(STATUS "MP3 export: LAME found (${LAME_LIBRARY})")
    target_include_directories(SampleLens PRIVATE ${LAME_INCLUDE_DIR})
    target_link_libraries(SampleLens PRIVATE ${LAME_LIBRARY})
    # vcpkg's static LAME is split: the mp3 decoder half (InitMP3, decodeMP3...) lives in mpghip.
    find_library(MPGHIP_LIBRARY NAMES mpghip libmpghip libmpghip-static mpghip-static HINTS ${LAME_ROOT}/lib)
    if(MPGHIP_LIBRARY)
        message(STATUS "MP3 export: mpghip found (${MPGHIP_LIBRARY})")
        target_link_libraries(SampleLens PRIVATE ${MPGHIP_LIBRARY})
    endif()
    target_compile_definitions(SampleLens PUBLIC SL_HAVE_LAME=1)
else()
    message(WARNING "MP3 export: LAME not found, building without MP3 export")
    target_compile_definitions(SampleLens PUBLIC SL_HAVE_LAME=0)
endif()

if(WIN32)
    target_link_libraries(SampleLens PRIVATE ole32 oleaut32 shell32 shlwapi uuid user32 advapi32)
endif()

target_link_libraries(SampleLens
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_audio_devices
    PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
