
if(SUITE_ONLY STREQUAL "" OR SUITE_ONLY STREQUAL "PrismDrums")
    add_suite_plugin(PrismDrums "Prism Drums" PrDr SYNTH)   # colourful drum machine

    # Prism Drums has its own colourful interface (prismdrums/PrismEditor.cpp).
    target_sources(PrismDrums PRIVATE ${CMAKE_SOURCE_DIR}/../prismdrums/PrismEditor.cpp)
    target_compile_definitions(PrismDrums PRIVATE SUITE_CUSTOM_EDITOR=1)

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
endif()
