// NOVA ONE - parameter table shared by the engine, the plug-in wrapper and the preset generator.
// Values are kept in "real" units (Hz, seconds, choice index, 0/1 for switches).
#pragma once
#include <string>
#include <vector>
#include <map>
#include <cmath>
#include <algorithm>

namespace nova
{
enum class PType { Float, Bool, Choice, Int };

struct ParamDef
{
    std::string id, name;
    PType type = PType::Float;
    float min = 0, max = 1, def = 0;
    float centre = -1;                 // skew: value that sits in the middle of the knob (<0 = linear)
    std::vector<std::string> choices;
    std::string unit;
};

//------------------------------------------------------------------------------ choice lists
inline const std::vector<std::string>& oscModeNames()   { static std::vector<std::string> v { "Analog", "Wavetable", "One-Shot" }; return v; }
inline const std::vector<std::string>& analogWaveNames(){ static std::vector<std::string> v { "Saw", "Square", "Triangle", "Sine", "Pulse", "Noise" }; return v; }
inline const std::vector<std::string>& wavetableNames() { static std::vector<std::string> v { "Basic Shapes", "PWM Sweep", "Vocal Formant", "Harmonic Sweep", "Digital Bells",
                                                                                               "Sync Sweep", "Drawbar Organ", "FM Sweep", "Glass", "Growl Fold" }; return v; }
inline const std::vector<std::string>& analogFilterNames() { static std::vector<std::string> v { "Ladder", "Soviet Low-Pass", "Soviet Band-Pass", "Vintage" }; return v; }
inline const std::vector<std::string>& utilityFilterNames() { static std::vector<std::string> v { "LP 6", "LP 12", "LP 24", "HP 6", "HP 12", "HP 24", "BP 12", "BP 24", "Notch", "Peak" }; return v; }
inline const std::vector<std::string>& envSelectNames() { static std::vector<std::string> v { "Filter Env", "Mod Env", "Amp Env" }; return v; }
inline const std::vector<std::string>& lfoShapeNames()  { static std::vector<std::string> v { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Sample & Hold", "Smooth Random", "Custom" }; return v; }
inline const std::vector<std::string>& syncDivNames()   { static std::vector<std::string> v { "1/64", "1/32T", "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D",
                                                                                               "1/2T", "1/2", "1/2D", "1 Bar", "2 Bars", "4 Bars", "8 Bars" }; return v; }
// length of each division in quarter notes
inline double syncDivBeats (int i)
{
    static const double b[] = { 1.0/16, 1.0/12, 1.0/8, 1.0/6, 1.0/4, 3.0/8, 1.0/3, 1.0/2, 3.0/4, 2.0/3, 1.0, 1.5, 4.0/3, 2.0, 3.0, 4.0, 8.0, 16.0, 32.0 };
    return b[std::clamp (i, 0, 18)];
}
inline const std::vector<std::string>& voiceModeNames() { static std::vector<std::string> v { "Poly", "Mono", "Legato" }; return v; }
inline const std::vector<std::string>& routingNames()   { static std::vector<std::string> v { "Serial", "Parallel" }; return v; }
inline const std::vector<std::string>& arpModeNames()   { static std::vector<std::string> v { "Up", "Down", "Up/Down", "Down/Up", "Random", "As Played", "Chord" }; return v; }
inline const std::vector<std::string>& moodNames()      { static std::vector<std::string> v { "Dark", "Emotional", "Wavy", "Smooth", "Cinematic" }; return v; }
inline const std::vector<std::string>& scaleNames()     { static std::vector<std::string> v { "Auto (Mood)", "Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian",
                                                                                               "Harmonic Minor", "Minor Pentatonic", "Major Pentatonic" }; return v; }
inline const std::vector<std::string>& oneSpeedNames()  { static std::vector<std::string> v { "Half", "Normal", "Double" }; return v; }
inline const std::vector<std::string>& oneBarsNames()   { static std::vector<std::string> v { "1 Bar", "2 Bars", "4 Bars" }; return v; }

// modulation sources / destinations
inline const std::vector<std::string>& modSourceNames()
{
    static std::vector<std::string> v { "None", "Amp Env", "Filter Env", "Mod Env", "LFO 1", "LFO 2", "LFO 3", "Velocity", "Note", "Mod Wheel",
                                        "Pitch Bend", "Aftertouch", "Macro 1", "Macro 2", "Macro 3", "Macro 4", "Random", "Gate", "Drift" };
    return v;
}
enum ModSrc { MS_None = 0, MS_AmpEnv, MS_FiltEnv, MS_ModEnv, MS_Lfo1, MS_Lfo2, MS_Lfo3, MS_Vel, MS_Note, MS_ModWheel, MS_Bend, MS_AT,
              MS_Macro1, MS_Macro2, MS_Macro3, MS_Macro4, MS_Random, MS_Gate, MS_Drift, MS_Count };

// destination list: built once; index constants below
enum ModDst
{
    MD_None = 0,
    MD_OscBase = 1,                   // 3 oscs x 7: Pitch, Fine, Level, Pan, Position, Detune, Spread
    MD_FltBase = MD_OscBase + 21,     // 3 filters x 4: Cutoff, Resonance, Drive, Env Amount
    MD_EnvBase = MD_FltBase + 12,     // 3 envs x 4: Attack, Decay, Sustain, Release
    MD_LfoBase = MD_EnvBase + 12,     // 3 lfos x 2: Rate, Depth
    MD_VoiceVol = MD_LfoBase + 6, MD_VoicePan, MD_Glide, MD_DriftAmt,
    MD_GlobalBase,                    // everything from here on is global (not per voice)
    MD_SatDrive = MD_GlobalBase, MD_SatMix, MD_FluWow, MD_FluMix, MD_DwRate, MD_DwDepth, MD_DwMix, MD_DubTime, MD_DubFb, MD_DubMix,
    MD_RevSize, MD_RevDecay, MD_RevMix, MD_MasterVol,
    MD_Count
};
inline const std::vector<std::string>& modDestNames()
{
    static std::vector<std::string> v = []
    {
        std::vector<std::string> d { "None" };
        const char* o[] = { "Pitch", "Fine", "Level", "Pan", "Position", "Detune", "Spread" };
        for (int i = 0; i < 3; ++i) for (auto* s : o) d.push_back ("Osc " + std::to_string (i + 1) + " " + s);
        const char* f[] = { "Cutoff", "Resonance", "Drive", "Env Amount" };
        for (int i = 0; i < 3; ++i) for (auto* s : f) d.push_back ("Filter " + std::to_string (i + 1) + " " + s);
        const char* en[] = { "Amp Env", "Filter Env", "Mod Env" };
        const char* e[] = { "Attack", "Decay", "Sustain", "Release" };
        for (auto* n : en) for (auto* s : e) d.push_back (std::string (n) + " " + s);
        for (int i = 0; i < 3; ++i) { d.push_back ("LFO " + std::to_string (i + 1) + " Rate"); d.push_back ("LFO " + std::to_string (i + 1) + " Depth"); }
        for (auto* s : { "Voice Volume", "Voice Pan", "Glide", "Drift Amount",
                         "SAT-77 Drive", "SAT-77 Mix", "FlutterFLX Wow", "FlutterFLX Mix", "DualWave Rate", "DualWave Depth", "DualWave Mix",
                         "DUB-09 Time", "DUB-09 Feedback", "DUB-09 Mix", "Afterglow Size", "Afterglow Decay", "Afterglow Mix", "Master Volume" })
            d.push_back (s);
        return d;
    }();
    return v;
}
static constexpr int kModSlots = 24;

//------------------------------------------------------------------------------ table
inline const std::vector<ParamDef>& paramDefs()
{
    static std::vector<ParamDef> defs = []
    {
        std::vector<ParamDef> p;
        auto F = [&] (std::string id, std::string name, float mn, float mx, float df, float centre = -1, std::string unit = {})
        { ParamDef d; d.id = id; d.name = name; d.type = PType::Float; d.min = mn; d.max = mx; d.def = df; d.centre = centre; d.unit = unit; p.push_back (d); };
        auto B = [&] (std::string id, std::string name, bool df)
        { ParamDef d; d.id = id; d.name = name; d.type = PType::Bool; d.min = 0; d.max = 1; d.def = df ? 1.f : 0.f; p.push_back (d); };
        auto C = [&] (std::string id, std::string name, const std::vector<std::string>& ch, int df)
        { ParamDef d; d.id = id; d.name = name; d.type = PType::Choice; d.choices = ch; d.min = 0; d.max = (float) ch.size() - 1; d.def = (float) df; p.push_back (d); };
        auto I = [&] (std::string id, std::string name, int mn, int mx, int df, std::string unit = {})
        { ParamDef d; d.id = id; d.name = name; d.type = PType::Int; d.min = (float) mn; d.max = (float) mx; d.def = (float) df; d.unit = unit; p.push_back (d); };

        // master / voice
        F ("master_vol", "Master Volume", -48.f, 6.f, -6.f, -12.f, "dB");
        B ("hq", "HQ Mode", false);
        C ("voice_mode", "Voice Mode", voiceModeNames(), 0);
        I ("polyphony", "Polyphony", 1, 16, 12);
        F ("glide", "Glide", 0.f, 2.f, 0.f, 0.25f, "s");
        F ("drift", "Analog Drift", 0.f, 1.f, 0.25f);
        F ("drift_rate", "Drift Rate", 0.f, 1.f, 0.35f);
        I ("bend_range", "Pitch Bend Range", 0, 24, 2, "st");
        C ("flt_routing", "Filter Routing", routingNames(), 0);

        // oscillators
        for (int i = 1; i <= 3; ++i)
        {
            const std::string o = "osc" + std::to_string (i) + "_", n = "Osc " + std::to_string (i) + " ";
            B (o + "on", n + "On", i == 1);
            C (o + "mode", n + "Mode", oscModeNames(), 0);
            C (o + "wave", n + "Analog Wave", analogWaveNames(), i == 2 ? 1 : 0);
            C (o + "table", n + "Wavetable", wavetableNames(), 0);
            I (o + "sample", n + "One-Shot", 0, 127, 0);
            I (o + "oct", n + "Octave", -3, 3, 0);
            I (o + "semi", n + "Semitone", -12, 12, 0, "st");
            F (o + "fine", n + "Fine", -100.f, 100.f, 0.f, -1, "ct");
            I (o + "voices", n + "Unison Voices", 1, 8, 1);
            F (o + "detune", n + "Detune", 0.f, 1.f, 0.2f);
            F (o + "spread", n + "Stereo Spread", 0.f, 1.f, 0.5f);
            F (o + "pan", n + "Pan", -1.f, 1.f, 0.f);
            F (o + "level", n + "Level", 0.f, 1.f, 0.75f);
            F (o + "pos", n + "Position", 0.f, 1.f, 0.f);
            F (o + "fbal", n + "Filter Balance", 0.f, 1.f, 0.5f);
            F (o + "smp_start", n + "Sample Start", 0.f, 0.99f, 0.f);
            F (o + "smp_end", n + "Sample End", 0.01f, 1.f, 1.f);
            B (o + "smp_rev", n + "Sample Reverse", false);
            B (o + "smp_loop", n + "Sample Loop", false);
            I (o + "smp_root", n + "Sample Root", 24, 96, 60);
        }
        // filters
        for (int i = 1; i <= 3; ++i)
        {
            const std::string f = "flt" + std::to_string (i) + "_", n = "Filter " + std::to_string (i) + " ";
            B (f + "on", n + "On", i == 1);
            C (f + "type", n + "Type", i < 3 ? analogFilterNames() : utilityFilterNames(), i < 3 ? 0 : 1);
            F (f + "cutoff", n + "Cutoff", 20.f, 20000.f, i == 3 ? 12000.f : 9000.f, 1000.f, "Hz");
            F (f + "res", n + "Resonance", 0.f, 1.f, 0.15f);
            F (f + "drive", n + "Drive", 0.f, 1.f, 0.1f);
            F (f + "env", n + "Env Amount", -1.f, 1.f, 0.f);
            C (f + "envsel", n + "Env Select", envSelectNames(), 0);
            F (f + "key", n + "Key Track", 0.f, 1.f, 0.3f);
        }
        // envelopes
        const char* envId[] = { "amp", "fenv", "menv" }; const char* envNm[] = { "Amp Env", "Filter Env", "Mod Env" };
        for (int i = 0; i < 3; ++i)
        {
            const std::string e = std::string (envId[i]) + "_", n = std::string (envNm[i]) + " ";
            F (e + "a", n + "Attack", 0.0005f, 10.f, i == 0 ? 0.003f : 0.005f, 0.5f, "s");
            F (e + "d", n + "Decay", 0.001f, 10.f, i == 0 ? 0.6f : 0.4f, 0.8f, "s");
            F (e + "s", n + "Sustain", 0.f, 1.f, i == 0 ? 0.8f : 0.2f);
            F (e + "r", n + "Release", 0.001f, 12.f, i == 0 ? 0.25f : 0.3f, 1.f, "s");
            F (e + "curve", n + "Curve", -1.f, 1.f, 0.3f);
            F (e + "vel", n + "Velocity", 0.f, 1.f, i == 0 ? 0.5f : 0.f);
        }
        // lfos
        for (int i = 1; i <= 3; ++i)
        {
            const std::string l = "lfo" + std::to_string (i) + "_", n = "LFO " + std::to_string (i) + " ";
            C (l + "shape", n + "Shape", lfoShapeNames(), 0);
            F (l + "rate", n + "Rate", 0.02f, 40.f, 2.f, 2.f, "Hz");
            B (l + "sync", n + "Sync", false);
            C (l + "div", n + "Division", syncDivNames(), 10);
            C (l + "mode", n + "Mode", { "Retrig", "Free" }, 0);
            F (l + "depth", n + "Depth", 0.f, 1.f, 1.f);
            F (l + "fade", n + "Fade In", 0.f, 5.f, 0.f, 1.f, "s");
            F (l + "phase", n + "Start Phase", 0.f, 1.f, 0.f);
            C (l + "polarity", n + "Polarity", { "Bipolar", "Unipolar" }, 0);
        }
        // matrix
        for (int k = 1; k <= kModSlots; ++k)
        {
            const std::string m = "mod" + std::to_string (k) + "_", n = "Mod " + std::to_string (k) + " ";
            C (m + "src", n + "Source", modSourceNames(), 0);
            C (m + "dst", n + "Destination", modDestNames(), 0);
            F (m + "amt", n + "Amount", -1.f, 1.f, 0.f);
        }
        for (int k = 1; k <= 4; ++k) F ("macro" + std::to_string (k), "Macro " + std::to_string (k), 0.f, 1.f, 0.f);

        // arpeggiator
        B ("arp_on", "Arp On", false);
        C ("arp_mode", "Arp Direction", arpModeNames(), 0);
        C ("arp_rate", "Arp Rate", syncDivNames(), 4);
        I ("arp_oct", "Arp Octaves", 1, 4, 1);
        F ("arp_gate", "Arp Gate", 0.05f, 1.f, 0.6f);
        F ("arp_swing", "Arp Swing", 0.f, 0.6f, 0.f);
        B ("arp_latch", "Arp Latch", false);

        // one note engine
        B ("one_on", "One Note Engine", false);
        C ("one_mood", "Mood", moodNames(), 0);
        C ("one_scale", "Scale", scaleNames(), 0);
        C ("one_bars", "Pattern Length", oneBarsNames(), 2);
        F ("one_density", "Density", 0.f, 1.f, 0.5f);
        F ("one_variation", "Variation", 0.f, 1.f, 0.5f);
        F ("one_swing", "Swing", 0.f, 0.6f, 0.f);
        I ("one_octave", "Melody Octave", -2, 2, 0);
        C ("one_speed", "Speed", oneSpeedNames(), 1);
        B ("one_mute_mel", "Mute Melody", false);
        B ("one_mute_chd", "Mute Chords", false);
        B ("one_mute_bas", "Mute Bass", false);
        B ("one_mute_arp", "Mute Counter", false);
        I ("one_seed", "Dice Seed", 0, 99999, 1234);
        F ("bpm", "Internal Tempo", 40.f, 220.f, 140.f, -1, "BPM");

        // FX pedals
        B ("sat_on", "SAT-77 On", false);  C ("sat_mode", "SAT-77 Mode", { "Tape", "Tube" }, 0);
        F ("sat_drive", "SAT-77 Drive", 0.f, 1.f, 0.35f); F ("sat_tone", "SAT-77 Tone", -1.f, 1.f, 0.f);
        F ("sat_mix", "SAT-77 Mix", 0.f, 1.f, 1.f);       F ("sat_out", "SAT-77 Output", -18.f, 6.f, 0.f, -1, "dB");

        B ("flu_on", "FlutterFLX On", false);
        F ("flu_wow", "FlutterFLX Wow", 0.f, 1.f, 0.3f);  F ("flu_flutter", "FlutterFLX Flutter", 0.f, 1.f, 0.2f);
        F ("flu_detune", "FlutterFLX Detune", 0.f, 1.f, 0.2f); F ("flu_lofi", "FlutterFLX Lo-Fi", 0.f, 1.f, 0.f);
        F ("flu_noise", "FlutterFLX Noise", 0.f, 1.f, 0.1f); F ("flu_tone", "FlutterFLX Tone", 0.f, 1.f, 0.7f);
        F ("flu_mix", "FlutterFLX Mix", 0.f, 1.f, 1.f);

        B ("dw_on", "DualWave On", false); C ("dw_mode", "DualWave Mode", { "Chorus", "Phaser" }, 0);
        F ("dw_rate", "DualWave Rate", 0.02f, 8.f, 0.6f, 1.f, "Hz"); F ("dw_depth", "DualWave Depth", 0.f, 1.f, 0.5f);
        F ("dw_fb", "DualWave Feedback", 0.f, 0.95f, 0.2f); F ("dw_width", "DualWave Width", 0.f, 1.f, 0.8f);
        F ("dw_mix", "DualWave Mix", 0.f, 1.f, 0.5f);

        B ("dub_on", "DUB-09 On", false); B ("dub_sync", "DUB-09 Sync", true);
        C ("dub_div", "DUB-09 Division", syncDivNames(), 8);
        F ("dub_time", "DUB-09 Time", 10.f, 2000.f, 375.f, 300.f, "ms");
        F ("dub_fb", "DUB-09 Feedback", 0.f, 1.1f, 0.4f); F ("dub_tone", "DUB-09 Tone", 0.f, 1.f, 0.55f);
        F ("dub_wow", "DUB-09 Wow", 0.f, 1.f, 0.2f); F ("dub_sat", "DUB-09 Saturation", 0.f, 1.f, 0.3f);
        B ("dub_pp", "DUB-09 Ping-Pong", true); F ("dub_mix", "DUB-09 Mix", 0.f, 1.f, 0.25f);

        B ("ag_on", "Afterglow On", false);
        F ("ag_size", "Afterglow Size", 0.f, 1.f, 0.6f); F ("ag_decay", "Afterglow Decay", 0.1f, 20.f, 3.f, 2.5f, "s");
        F ("ag_damp", "Afterglow Damping", 0.f, 1.f, 0.4f); F ("ag_pre", "Afterglow Pre-Delay", 0.f, 250.f, 15.f, 40.f, "ms");
        F ("ag_mod", "Afterglow Modulation", 0.f, 1.f, 0.4f); F ("ag_width", "Afterglow Width", 0.f, 1.f, 1.f);
        F ("ag_mix", "Afterglow Mix", 0.f, 1.f, 0.25f);
        return p;
    }();
    return defs;
}

inline int paramIndex (const std::string& id)
{
    static std::map<std::string, int> m = []
    {
        std::map<std::string, int> r; const auto& d = paramDefs();
        for (int i = 0; i < (int) d.size(); ++i) r[d[(size_t) i].id] = i;
        return r;
    }();
    auto it = m.find (id);
    return it == m.end() ? -1 : it->second;
}
inline int numParams() { return (int) paramDefs().size(); }

// a flat snapshot of every parameter, in real units
struct ParamValues
{
    std::vector<float> v;
    ParamValues() { const auto& d = paramDefs(); v.resize (d.size()); for (size_t i = 0; i < d.size(); ++i) v[i] = d[i].def; }
    float operator[] (int i) const { return v[(size_t) i]; }
    float& operator[] (int i) { return v[(size_t) i]; }
    float get (const std::string& id) const { int i = paramIndex (id); return i < 0 ? 0.f : v[(size_t) i]; }
    void set (const std::string& id, float x)
    {
        int i = paramIndex (id); if (i < 0) return;
        const auto& d = paramDefs()[(size_t) i];
        x = std::clamp (x, d.min, d.max);
        if (d.type != PType::Float) x = std::round (x);
        v[(size_t) i] = x;
    }
};

// normalised <-> real (matching the skew the plug-in uses)
inline float skewFor (const ParamDef& d)
{
    if (d.type != PType::Float || d.centre <= d.min || d.centre >= d.max) return 1.f;
    return (float) (std::log (0.5) / std::log ((d.centre - d.min) / (d.max - d.min)));
}
inline float toNorm (const ParamDef& d, float x)
{
    const float p = (std::clamp (x, d.min, d.max) - d.min) / (d.max - d.min);
    return std::pow (p, skewFor (d));
}
inline float fromNorm (const ParamDef& d, float n)
{
    float x = d.min + (d.max - d.min) * std::pow (std::clamp (n, 0.f, 1.f), 1.f / skewFor (d));
    if (d.type != PType::Float) x = std::round (x);
    return x;
}
} // namespace nova
