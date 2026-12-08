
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
endif()
