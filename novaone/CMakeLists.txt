cmake_minimum_required(VERSION 3.22)
project(NovaOne VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

set(NOVA_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_MP3AUDIOFORMAT=1)

#------------------------------------------------------------------ the synth
juce_add_plugin(NovaOne
    COMPANY_NAME              "NOVA Audio"
    PRODUCT_NAME              "NOVA ONE"
    BUNDLE_ID                 com.nova.one
    PLUGIN_MANUFACTURER_CODE  Nova
    PLUGIN_CODE               Nov1
    IS_SYNTH                  TRUE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD   FALSE
    VST3_CATEGORIES           Instrument Synth
    ICON_BIG                  ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png
    ICON_SMALL                ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png
    FORMATS                   Standalone VST3)

juce_generate_juce_header(NovaOne)
target_sources(NovaOne PRIVATE src/PluginProcessor.cpp src/PluginEditor.cpp)
target_include_directories(NovaOne PRIVATE src)
target_compile_definitions(NovaOne PUBLIC ${NOVA_DEFS})
target_link_libraries(NovaOne
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_audio_devices
    PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
if(MSVC)
    target_compile_options(NovaOne PRIVATE /bigobj /utf-8)
endif()

#------------------------------------------------------------------ the five FX pedals as their own plug-ins
set(FX_TARGETS  Sat Flutter DualWave Dub Afterglow)
set(FX_NAMES    "NOVA SAT-77" "NOVA FlutterFLX" "NOVA DualWave" "NOVA DUB-09" "NOVA Afterglow")
set(FX_CODES    NvSt NvFl NvDw NvDb NvAg)
set(FX_CATS     "Fx Distortion" "Fx Modulation" "Fx Modulation" "Fx Delay" "Fx Reverb")
list(LENGTH FX_TARGETS fxCount)
math(EXPR fxLast "${fxCount} - 1")
foreach(k RANGE ${fxLast})
    list(GET FX_TARGETS ${k} fxT)
    list(GET FX_NAMES ${k} fxN)
    list(GET FX_CODES ${k} fxC)
    list(GET FX_CATS ${k} fxCat)
    set(tgt NovaFx_${fxT})
    juce_add_plugin(${tgt}
        COMPANY_NAME              "NOVA Audio"
        PRODUCT_NAME              "${fxN}"
        BUNDLE_ID                 com.nova.fx.${fxT}
        PLUGIN_MANUFACTURER_CODE  Nova
        PLUGIN_CODE               ${fxC}
        IS_SYNTH                  FALSE
        NEEDS_MIDI_INPUT          FALSE
        NEEDS_MIDI_OUTPUT         FALSE
        COPY_PLUGIN_AFTER_BUILD   FALSE
        VST3_CATEGORIES           ${fxCat}
        FORMATS                   VST3)
    juce_generate_juce_header(${tgt})
    target_sources(${tgt} PRIVATE src/FxPlugin.cpp)
    target_include_directories(${tgt} PRIVATE src)
    target_compile_definitions(${tgt} PUBLIC ${NOVA_DEFS} NOVA_FX_KIND=${k})
    target_link_libraries(${tgt}
        PRIVATE juce::juce_audio_utils
        PUBLIC  juce::juce_recommended_config_flags)
    if(MSVC)
        target_compile_options(${tgt} PRIVATE /bigobj /utf-8)
    endif()
endforeach()
