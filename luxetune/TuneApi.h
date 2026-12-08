// LUXE TUNE - things the editor can ask the engine for. Shared by Def.cpp and TuneEditor.cpp.
#pragma once
#include <array>

namespace suite
{
struct TuneDisplay
{
    bool voiced = false;
    float inNote = 0;        // detected pitch as a MIDI note (fractional)
    float outNote = 0;       // pitch after correction
    int target = -1;         // target note (MIDI), -1 = none
    float cents = 0;         // input vs target, cents
    float correction = 0;    // semitones being applied by the tuning (without transpose)
    float level = 0;         // input level 0..1
    float outLevel = 0;
    bool learning = false;
    float learnSeconds = 0;
    bool learnReady = false; int learnKey = 0, learnScale = 1; float learnConfidence = 0;
    int latencyMs = 0;
    std::array<float, 128> inTrail {}, outTrail {};   // recent pitch history (MIDI, 0 = silence) for the scope
    int trailPos = 0;
};

class TuneApi
{
public:
    virtual ~TuneApi() = default;
    virtual void getDisplay (TuneDisplay& d) const = 0;
    virtual void startLearn() = 0;           // listen to the vocal to find its key
    virtual void stopLearn() = 0;            // stop; result in TuneDisplay (learnReady)
    virtual void clearLearn() = 0;
};
} // namespace suite
