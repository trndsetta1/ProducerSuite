
if(SUITE_ONLY STREQUAL "" OR SUITE_ONLY STREQUAL "LuxeTune")
    add_suite_plugin(LuxeTune "Luxe Tune" LxTn FX)   # vocal pitch correction

    # Luxe Tune has its own premium interface (luxetune/TuneEditor.cpp).
    target_sources(LuxeTune PRIVATE ${CMAKE_SOURCE_DIR}/../luxetune/TuneEditor.cpp)
    target_compile_definitions(LuxeTune PRIVATE SUITE_CUSTOM_EDITOR=1)

    # Let SuiteProcessor hand out the custom editor when SUITE_CUSTOM_EDITOR is set
    # (other plugins keep the shared editor).
    file(READ ${CMAKE_SOURCE_DIR}/shared/juce/SuiteProcessor.cpp _sp)
    string(FIND "${_sp}" "SUITE_CUSTOM_EDITOR" _has)
    if(_has EQUAL -1)
        set(_old "juce::AudioProcessorEditor* SuiteProcessor::createEditor() { return new SuiteEditor (*this); }")
        string(FIND "${_sp}" "${_old}" _at)
        if(_at EQUAL -1)
            message(FATAL_ERROR "Could not find createEditor() in SuiteProcessor.cpp")
        endif()
        string(REPLACE "${_old}" "#ifdef SUITE_CUSTOM_EDITOR
juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor&);
juce::AudioProcessorEditor* SuiteProcessor::createEditor() { return createCustomEditor (*this); }
#else
${_old}
#endif" _sp "${_sp}")
        file(WRITE ${CMAKE_SOURCE_DIR}/shared/juce/SuiteProcessor.cpp "${_sp}")
    endif()

    # Luxe Tune's latency follows the Input Type: tell the host whenever it changes.
    target_compile_definitions(LuxeTune PRIVATE SUITE_DYNAMIC_LATENCY=1)
    file(READ ${CMAKE_SOURCE_DIR}/shared/juce/SuiteProcessor.cpp _sp2)
    string(FIND "${_sp2}" "SUITE_DYNAMIC_LATENCY" _has2)
    if(_has2 EQUAL -1)
        set(_old2 "    engine->process (L, R, n, paramValues.data(), events.data(), (int) events.size(), t);")
        string(FIND "${_sp2}" "${_old2}" _at2)
        if(_at2 EQUAL -1)
            message(FATAL_ERROR "Could not find engine->process in SuiteProcessor.cpp")
        endif()
        string(REPLACE "${_old2}" "${_old2}
#ifdef SUITE_DYNAMIC_LATENCY
    if (engine->latencySamples() != getLatencySamples()) setLatencySamples (engine->latencySamples());
#endif" _sp2 "${_sp2}")
        file(WRITE ${CMAKE_SOURCE_DIR}/shared/juce/SuiteProcessor.cpp "${_sp2}")
    endif()

    # Presets change the sound, never the song: Key, Scale, Input Type, removed/bypassed notes, skin and view
    # stay as the user set them (luxetune/TuneEditor.cpp: suitePresetKeeps).
    target_compile_definitions(LuxeTune PRIVATE SUITE_PRESET_KEEP=1)
    file(READ ${CMAKE_SOURCE_DIR}/shared/juce/SuiteProcessor.cpp _sp3)
    string(FIND "${_sp3}" "SUITE_PRESET_KEEP" _has3)
    if(_has3 EQUAL -1)
        set(_old3 "    for (const auto& p : def.params) all.emplace_back (p.id, p.def);")
        string(FIND "${_sp3}" "${_old3}" _at3)
        if(_at3 EQUAL -1)
            message(FATAL_ERROR "Could not find the preset defaults loop in SuiteProcessor.cpp")
        endif()
        string(REPLACE "${_old3}" "#ifdef SUITE_PRESET_KEEP
    for (const auto& p : def.params) if (! suitePresetKeeps (p.id)) all.emplace_back (p.id, p.def);
#else
${_old3}
#endif" _sp3 "${_sp3}")
        set(_old4 "void SuiteProcessor::setCurrentProgram (int index)")
        string(REPLACE "${_old4}" "#ifdef SUITE_PRESET_KEEP
bool suitePresetKeeps (const std::string& id);
#endif
${_old4}" _sp3 "${_sp3}")
        file(WRITE ${CMAKE_SOURCE_DIR}/shared/juce/SuiteProcessor.cpp "${_sp3}")
    endif()
endif()
