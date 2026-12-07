// PRISM DRUMS - extra things the PRISM DRUMS editor can ask the engine for. Shared by Def.cpp and PrismEditor.cpp.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace suite
{
constexpr int kPads = 12, kMaxSteps = 64;
inline const char* padName (int i)
{
    static const char* n[kPads] = { "KICK", "808", "SNARE", "CLAP", "HI HAT", "OPEN HAT", "RIM", "SNAP", "PERC", "TOM", "SHAKER", "CRASH" };
    return i >= 0 && i < kPads ? n[i] : "";
}

struct PrismStep
{
    uint8_t vel = 0;        // 0 = off, 1..127
    int8_t offset = 0;      // timing, in 1/100 of a step (-50..50)
    uint8_t ratchet = 1;    // 1..4 hits in the step
};

struct PrismPattern
{
    int steps = 32;         // 16 per bar
    std::array<std::array<PrismStep, kMaxSteps>, kPads> lane {};
};

struct PrismInfo
{
    double playStep = -1;   // where playback is (in steps, -1 = stopped)
    double hostBpm = 120;   // the song's tempo (last seen)
    bool previewing = false;
    int historyPos = 0, historySize = 0;
    uint32_t seed = 0;
    bool canUndo = false;
    float outLevel = 0;                               // output peak (for the meter)
    std::array<float, kPads> padLevel {};             // recent hit level per pad (for the lights)
};

struct PrismPadView
{
    bool user = false;
    std::string name;
    std::vector<float> peaks;
};

class PrismApi
{
public:
    virtual ~PrismApi() = default;
    virtual void getPattern (PrismPattern& p, PrismInfo& info) const = 0;
    virtual void beginEdit() = 0;                                        // saves an undo step
    virtual void setStep (int lane, int step, const PrismStep& s) = 0;
    virtual void undo() = 0;
    // generator settings straight from the editor (so a new loop never uses settings from before a click)
    virtual void setGenParams (int genre, int bars, float complexity, float energy, bool fills) = 0;
    virtual void generate() = 0;                                         // brand-new loop with the current settings
    virtual void regenerateLane (int lane) = 0;                          // new pattern for one pad only
    virtual void clearLane (int lane) = 0;
    virtual void historyStep (int dir) = 0;                              // back / forward through generated loops
    virtual void setBars (int bars) = 0;                                 // 1, 2 or 4 - longer repeats what is there
    virtual bool loadPadSample (int pad, std::vector<float> L, std::vector<float> R, double rate, const std::string& name) = 0;
    virtual void clearPadSample (int pad) = 0;
    virtual void getPad (int pad, PrismPadView& out) const = 0;
    virtual void hitPad (int pad, float velocity) = 0;                   // play a pad from the screen
    virtual void setPreview (bool on) = 0;                               // play the loop without the DAW
    // Offline render of the loop (lane = -1: full mix, else that pad alone), seamless (tails wrap round).
    virtual bool renderLoop (int lane, double bpm, double sampleRate, std::vector<float>& L, std::vector<float>& R) = 0;
};
} // namespace suite
