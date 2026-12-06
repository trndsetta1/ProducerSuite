// GOLD STAB - extra things the GOLD STAB editor can ask the engine for. Shared by Def.cpp and StabEditor.cpp.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace suite
{
constexpr int kStabBuiltins = 12;
inline const char* stabBuiltinName (int i)
{
    static const char* n[kStabBuiltins] = { "House Organ", "Garage Stab", "Rave Stab", "Orch Hit", "M1 Piano", "Brass Hit",
                                            "Choir Ahh", "Square Stab", "Dub Chord", "Bell Stab", "String Hit", "Sub Pluck" };
    return i >= 0 && i < kStabBuiltins ? n[i] : "";
}

struct StabLayerView
{
    bool user = false;            // a dropped sample (false = built-in sound)
    std::string name;
    double root = 60;             // MIDI note the sample plays at (fractional = cents)
    bool pitchFound = true;       // false: no clear pitch, treated as C
    double seconds = 0;
    std::vector<float> peaks;     // 0..1, for the waveform
};

struct StabChord
{
    std::vector<int> notes;       // MIDI notes that sound, low to high
    std::string name;             // "Cm9"
};

class StabApi
{
public:
    virtual ~StabApi() = default;
    virtual void previewNote (int note, bool on, float velocity) = 0;
    virtual float outputLevel() const = 0;
    virtual bool loadLayer (int layer, std::vector<float> L, std::vector<float> R, double rate, const std::string& name) = 0;
    virtual void clearLayer (int layer) = 0;                     // back to the built-in sound
    virtual void getLayer (int layer, StabLayerView& out) const = 0;
    virtual int lastTrigger() const = 0;                         // last key played (-1 = none)
    virtual StabChord chordFor (int key) const = 0;              // what that key plays with the current settings
    virtual void getSounding (std::array<bool, 128>& out) const = 0;
};
} // namespace suite
