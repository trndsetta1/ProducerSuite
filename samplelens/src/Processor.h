#pragma once
#include <JuceHeader.h>
#include "slcore.h"

//==============================================================================
// Everything known about the loaded file. Built on a background thread, then handed to the audio thread.
struct LoadedSample
{
    juce::File file;
    juce::String formatName;
    double sampleRate = 44100;
    int numChannels = 0;
    int bitsPerSample = 0;
    bool usesFloat = false;
    int64_t length = 0;
    int64_t fileSize = 0;
    juce::AudioBuffer<float> original;              // all channels, as decoded
    juce::StringPairArray rawMetadata;
    juce::Array<std::pair<juce::String, juce::String>> info;   // display rows (label, value)
    slcore::LoudnessResult loudness;
    // waveform overview: per channel, min/max per kPeakBlock samples
    static constexpr int kPeakBlock = 256;
    std::vector<std::vector<std::pair<float, float>>> peaks;
    juce::Image spectrogram;                        // time x log-frequency
    std::vector<int64_t> onsets;
};

// Downmixed stereo copies the audio thread plays from (rebuilt when channel mute/solo changes)
struct PlayData
{
    std::vector<float> L, R, revL, revR;
    int64_t length = 0;
    double sampleRate = 44100;
};

//==============================================================================
class SampleLensProcessor : public juce::AudioProcessor,
                            public juce::ChangeBroadcaster
{
public:
    SampleLensProcessor();
    ~SampleLensProcessor() override;

    // AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "SampleLens"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState keyboardState;

    // file
    void loadFile (const juce::File& f, bool autoPlay);
    std::shared_ptr<LoadedSample> getSample() const { const juce::SpinLock::ScopedLockType l (sampleLock); return sample; }
    std::shared_ptr<PlayData> getPlayData() const { return playData; }   // message thread
    bool isLoading() const { return loading.load(); }
    juce::String getLoadError() const { return loadError; }
    juce::AudioFormatManager formatManager;

    // multichannel: mute / solo per source channel
    void setChannelMute (int ch, bool m);
    void setChannelSolo (int ch, bool s);
    bool isChannelMuted (int ch) const { return ch >= 0 && ch < 64 && muted[(size_t) ch]; }
    bool isChannelSoloed (int ch) const { return ch >= 0 && ch < 64 && soloed[(size_t) ch]; }

    // transport (message thread)
    void play();
    void pause();
    void stop();                       // stop and return to the start of the selection / file
    void togglePlay() { if (isPlaying()) pause(); else play(); }
    bool isPlaying() const { return playing.load(); }
    void setCursor (int64_t pos);      // seek; keeps playing if playing
    int64_t getCursor() const { return cursor.load(); }
    double getPlayheadSamples() const { return playheadPos.load(); }
    void setSelection (int64_t start, int64_t end);   // end <= start clears
    int64_t getSelStart() const { return selStart.load(); }
    int64_t getSelEnd() const { return selEnd.load(); }
    bool hasSelection() const { return selEnd.load() > selStart.load(); }

    // effect helpers
    slcore::PlayParams currentPlayParams (double outputSampleRate, double fileSampleRate) const;
    void resetEffects();
    slcore::SamplerSettings currentSamplerSettings() const;
    void rebuildSlices();
    std::vector<int64_t> getSlices() const { const juce::SpinLock::ScopedLockType l (sampleLock); return slicesCopy; }

    // meters
    float getPeakL() const { return peakL.load(); }
    float getPeakR() const { return peakR.load(); }
    double getMomentary() const { return momentary.load(); }
    double getShortTerm() const { return shortTerm.load(); }
    void resetMeterPeaks() { peakL = peakR = 0; }

    // live recording of the output
    bool startRecording();
    void stopRecording();
    bool isRecording() const { return recording.load(); }
    juce::File getLastRecording() const { return lastRecording; }
    double getRecordingSeconds() const { return recSamples.load() / juce::jmax (1.0, currentSr); }

    // computer keyboard octave for note entry
    int keyboardOctave = 4;

    // standalone glue (set by the app)
    bool isStandaloneApp = false;
    juce::AudioDeviceManager* deviceManager = nullptr;
    std::function<void()> onAudioSettings;
    std::function<void (bool)> onPinChanged;
    std::function<void()> onHideRequested;
    bool pinned = false;

    double getOutputSampleRate() const { return currentSr; }

    // target-loudness preview gain (dB) applied after the volume knob, set by the loudness panel
    std::atomic<float> previewGainDb { 0.0f };

private:
    void rebuildPlayData();
    static juce::String noteName (int n);

    std::shared_ptr<LoadedSample> sample;
    std::shared_ptr<PlayData> playData;           // owned here; audio thread uses a raw pointer under lock
    mutable juce::SpinLock sampleLock;
    juce::SpinLock audioLock;                     // guards the audio thread's use of playData
    std::vector<int64_t> slicesCopy;
    std::atomic<bool> loading { false };
    juce::String loadError;
    juce::ThreadPool loader { 1 };
    std::atomic<int> loadGeneration { 0 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    std::array<bool, 64> muted {}, soloed {};

    // transport
    std::atomic<bool> playing { false };
    std::atomic<int64_t> cursor { 0 }, selStart { 0 }, selEnd { 0 };
    std::atomic<double> playheadPos { 0 };
    std::atomic<int> startRequest { 0 }, stopRequest { 0 };
    std::atomic<int64_t> requestedPos { 0 };
    std::atomic<bool> pendingAutoPlay { false };

    // audio-thread state
    slcore::Pipeline transport;
    slcore::Sampler sampler;
    slcore::LoudnessMeter meter;
    PlayData* activeData = nullptr;
    bool activeReverse = false;
    int64_t activeRegionStart = 0, activeRegionEnd = 0;
    std::vector<int64_t> activeSlices;
    std::atomic<bool> slicesDirty { false };
    double currentSr = 44100;
    float smoothedGain = 1.0f;
    std::vector<float> tmpL, tmpR;
    std::atomic<float> peakL { 0 }, peakR { 0 };
    std::atomic<double> momentary { -INFINITY }, shortTerm { -INFINITY };

    // recording
    juce::TimeSliceThread recThread { "SampleLens recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> recWriter;
    juce::CriticalSection recLock;
    std::atomic<bool> recording { false };
    std::atomic<int64_t> recSamples { 0 };
    juce::File lastRecording;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleLensProcessor)
};

// shared settings file (theme, shortcuts, export defaults, app behaviour)
juce::PropertiesFile& slSettings();
