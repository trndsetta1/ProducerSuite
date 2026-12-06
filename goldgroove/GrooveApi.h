// GOLD GROOVE - extra things the GOLD GROOVE editor can ask the engine for. Shared by Def.cpp and GrooveEditor.cpp.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace suite
{
constexpr int kGrooveLanes = 8, kGrooveMaxSteps = 64;
inline const char* grooveLaneName (int i)
{
    static const char* n[kGrooveLanes] = { "KICK", "CLAP", "SNARE", "HAT", "OPEN HAT", "SHAKER", "PERC", "RIM" };
    return i >= 0 && i < kGrooveLanes ? n[i] : "";
}

struct GrooveStep
{
    uint8_t vel = 0;        // 0 = off, 1..127
    int8_t offset = 0;      // timing, in 1/100 of a step (-50..50)
    uint8_t ratchet = 1;    // 1..4 hits in the step
};

struct GroovePattern
{
    int steps = 32;         // 16 per bar
    std::array<std::array<GrooveStep, kGrooveMaxSteps>, kGrooveLanes> lane {};
};

struct GrooveInfo
{
    double playStep = -1;   // where playback is (in steps, -1 = stopped)
    double hostBpm = 120;   // the song's tempo (last seen)
    bool previewing = false;
    int historyPos = 0, historySize = 0;
    uint32_t seed = 0;
    bool canUndo = false;
    bool hasLearned = false;
    std::string learnedName;
    double learnedBpm = 0, learnedSwing = 0.5;
    int learnedHits = 0;
    std::array<float, kGrooveLanes> laneLevel {};   // recent hit level per lane (for the lights)
};

struct GrooveLaneView
{
    bool user = false;
    std::string name;
    std::vector<float> peaks;
};

struct GrooveLearnResult
{
    bool ok = false;
    double bpm = 0, swing = 0.5;
    int bars = 0, hits = 0;
};

class GrooveApi
{
public:
    virtual ~GrooveApi() = default;
    virtual void getPattern (GroovePattern& p, GrooveInfo& info) const = 0;
    virtual void beginEdit() = 0;                                        // saves an undo step
    virtual void setStep (int lane, int step, const GrooveStep& s) = 0;
    virtual void undo() = 0;
    // generator settings straight from the editor (so a new loop never uses settings from before a click)
    virtual void setGenParams (int genre, bool learned, int bars, float complexity, float energy, bool fills) = 0;
    virtual void generate() = 0;                                         // brand-new loop with the current settings
    virtual void regenerateLane (int lane) = 0;                          // new pattern for one lane only
    virtual void clearLane (int lane) = 0;
    virtual void historyStep (int dir) = 0;                              // back / forward through generated loops
    virtual void setBars (int bars) = 0;                                 // 1, 2 or 4 - longer repeats what is there
    virtual GrooveLearnResult learnGroove (std::vector<float> L, std::vector<float> R, double rate, double bpmHint, const std::string& name) = 0;
    virtual bool loadLaneSample (int lane, std::vector<float> L, std::vector<float> R, double rate, const std::string& name) = 0;
    virtual void clearLaneSample (int lane) = 0;
    virtual void getLane (int lane, GrooveLaneView& out) const = 0;
    virtual void auditionLane (int lane, float velocity) = 0;
    virtual void setPreview (bool on) = 0;                               // play the loop without the DAW
    // Offline render of the loop (lane = -1: full mix, else that lane alone), seamless (tails wrap round).
    virtual bool renderLoop (int lane, double bpm, double sampleRate, std::vector<float>& L, std::vector<float>& R) = 0;
};
} // namespace suite
