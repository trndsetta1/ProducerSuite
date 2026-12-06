// GOLD MASTER - extra things the GOLD MASTER editor can ask the engine for. Shared by Def.cpp and MasterEditor.cpp.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace suite
{
struct MasterMeters
{
    float inShort = -70, inInteg = -70;              // LUFS before processing
    float momentary = -70, shortTerm = -70, integ = -70;   // LUFS after processing
    float truePeak = -70, rms = -70, plr = 0, crest = 0;   // dBTP / dBFS / dB
    float autoGainDb = 0, unityDb = 0;
    float grLimit = 0, grGlue = 0, grLow = 0, grMid = 0, grHigh = 0;   // dB of gain reduction (positive)
    float liftDb = 0, tameDb = 0, clearDb = 0;        // how much those are doing right now (dB)
    int zone = 0;                                     // 0 safe, 1 optimal, 2 crush
    bool hasReference = false, listeningRef = false;
    std::string refName;
    float refInteg = -70, refPeak = -70;
};

// one point of the gain-reduction history (newest last)
struct MasterHistPoint { float limit = 0, glue = 0, low = 0, mid = 0, high = 0, shortTerm = -70; };

class MasterApi
{
public:
    virtual ~MasterApi() = default;
    virtual void getMeters (MasterMeters& m) const = 0;
    virtual void getHistory (std::vector<MasterHistPoint>& out) const = 0;               // ~20 s, oldest first
    // magnitude spectrum of the output (or the reference's average spectrum), in dB per FFT bin (4096-point)
    virtual bool getSpectrum (std::vector<float>& db, double& sampleRate, bool reference) const = 0;
    // total static EQ response (EQ, tape, vintage colour, current tame/clear cuts) at the given frequencies
    virtual void getCurve (const std::vector<double>& freqs, std::vector<float>& db) const = 0;
    virtual void resetIntegrated() = 0;
    virtual bool loadReference (std::vector<float> L, std::vector<float> R, double rate, const std::string& name, const std::string& path) = 0;
    virtual void clearReference() = 0;
    virtual std::string referencePath() const = 0;
    // A/B/C snapshots: the editor stores the settings as text here (saved with the project)
    virtual std::string getSnapshot (int slot) const = 0;
    virtual void setSnapshot (int slot, const std::string& s) = 0;
    virtual int activeSnapshot() const = 0;
    virtual void setActiveSnapshot (int slot) = 0;
};
} // namespace suite
