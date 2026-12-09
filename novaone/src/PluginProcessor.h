#pragma once
#include <JuceHeader.h>
#include "core/Presets.h"

// one entry in the preset browser (factory or user)
struct PresetEntry
{
    juce::String name, author, bank, type;
    int factoryIndex = -1;          // >= 0: factory preset
    juce::File file;                // user preset file
};

class NovaProcessor : public juce::AudioProcessor
{
public:
    NovaProcessor();
    ~NovaProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "NOVA ONE"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return presetName; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    juce::AudioProcessorValueTreeState apvts;
    nova::Synth synth;
    nova::OneNoteEngine oneNote;
    nova::Arpeggiator arp;
    juce::MidiKeyboardState keyboardState;

    // wheels driven by the on-screen controls
    std::atomic<float> uiBend { 0.f }, uiModWheel { 0.f };

    // presets
    juce::String presetName { "INIT" }, presetBank { "Factory" }, presetType { "" };
    const std::vector<PresetEntry>& getPresetList();
    void rescanUserPresets();
    void loadPreset (const PresetEntry& e);
    void loadInitPatch();
    bool saveUserPreset (const juce::String& name, const juce::String& type);
    int currentPresetIndex = -1;           // index in getPresetList()
    void stepPreset (int delta, const std::vector<int>* subset = nullptr);
    static juce::File userPresetFolder();
    static juce::File midiExportFolder();
    static juce::File userSampleFolder();
    std::function<void()> onPresetChanged;          // message thread

    // favourites (global, stored in the settings file)
    bool isFavourite (const juce::String& name) const { return favourites.contains (name); }
    void toggleFavourite (const juce::String& name);

    // macro names
    juce::String macroNames[4] { "Tone", "Motion", "Space", "Grit" };

    // custom LFO shapes
    std::vector<std::pair<float, float>> getLfoPoints (int i) const;
    void setLfoPoints (int i, const std::vector<std::pair<float, float>>& pts);

    // one-shot samples per oscillator (user files)
    bool loadUserSample (int osc, const juce::File& f);
    juce::String getUserSampleName (int osc) const { return userSampleFile[osc].getFileNameWithoutExtension(); }
    juce::File userSampleFile[3];
    const nova::SampleData* getSampleForDisplay (int osc) const;

    // One Note Engine helpers
    void rollDice();
    juce::File exportOneNoteMidi (const juce::File& target = {});
    nova::OneNoteSettings currentOneNoteSettings() const;
    std::vector<nova::PatNote> previewPattern (int& usedScale) const;

    // parameter helpers
    float getParam (const juce::String& id) const;
    void setParam (const juce::String& id, float realValue);

    // learn host tempo for the UI
    std::atomic<double> lastBpm { 120.0 };

private:
    std::vector<std::atomic<float>*> raw;
    std::vector<PresetEntry> presetList;
    bool presetListBuilt = false;
    juce::StringArray favourites;
    std::unique_ptr<juce::PropertiesFile> settings;

    mutable juce::SpinLock shapeLock;
    nova::LfoShape shapes[3];
    std::vector<std::shared_ptr<nova::SampleData>> sampleKeepAlive;
    std::shared_ptr<nova::SampleData> pendingSamples[3];
    mutable juce::SpinLock sampleLock;

    std::vector<nova::MidiEv> evIn, evOne, evArp;
    float lastBendSent = 0.f, lastModSent = 0.f;
    juce::AudioFormatManager formats;

    void applyValues (const nova::ParamValues& pv);
    juce::ValueTree extraState() const;
    void restoreExtra (const juce::ValueTree& t);

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NovaProcessor)
};
