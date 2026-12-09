// NOVA ONE - factory preset library (500 patches, generated deterministically from sound-design templates)
#pragma once
#include "MidiTools.h"
#include <set>
#include "PresetGains.h"

namespace nova
{
struct PresetData
{
    std::string name, author = "NOVA Factory", bank, type;
    std::vector<std::pair<std::string, float>> values;   // applied on top of the init patch
    std::vector<std::pair<float, float>> lfoPts[3];      // optional custom LFO shapes
    std::string macroNames[4] { "Tone", "Motion", "Space", "Grit" };

    void set (const std::string& id, float v) { for (auto& p : values) if (p.first == id) { p.second = v; return; } values.push_back ({ id, v }); }
    float get (const std::string& id, float def = 0) const { for (auto& p : values) if (p.first == id) return p.second; return def; }
};

namespace presetdetail
{
    struct Builder
    {
        PresetData p;
        Rng& r;
        int modSlot = 0;
        Builder (Rng& rng) : r (rng) {}
        void s (const std::string& id, float v) { p.set (id, v); }
        float rr (float a, float b) { return a + (b - a) * r.uni(); }
        int ri (int a, int b) { return a + r.range (b - a + 1); }
        int srcIdx (const std::string& n) { const auto& v = modSourceNames(); for (int i = 0; i < (int) v.size(); ++i) if (v[(size_t) i] == n) return i; return 0; }
        int dstIdx (const std::string& n) { const auto& v = modDestNames(); for (int i = 0; i < (int) v.size(); ++i) if (v[(size_t) i] == n) return i; return 0; }
        void mod (const std::string& src, const std::string& dst, float amt)
        {
            if (modSlot >= kModSlots) return;
            const int s0 = srcIdx (src), d0 = dstIdx (dst); if (s0 <= 0 || d0 <= 0) return;
            ++modSlot;
            const std::string m = "mod" + std::to_string (modSlot) + "_";
            s (m + "src", (float) s0); s (m + "dst", (float) d0); s (m + "amt", amt);
        }
        void osc (int i, bool on, int mode, int waveOrTable, int oct, int semi, float fine, int voices, float det, float level, float pos = 0)
        {
            const std::string o = "osc" + std::to_string (i) + "_";
            s (o + "on", on ? 1.f : 0.f); s (o + "mode", (float) mode);
            if (mode == 0) s (o + "wave", (float) waveOrTable); else if (mode == 1) s (o + "table", (float) waveOrTable); else s (o + "sample", (float) waveOrTable);
            s (o + "oct", (float) oct); s (o + "semi", (float) semi); s (o + "fine", fine); s (o + "voices", (float) voices);
            if (mode == 2) pos *= 0.12f;          // one-shots: Position is the start offset, keep the attack
            s (o + "detune", det); s (o + "level", level); s (o + "pos", pos);
            s (o + "spread", voices > 1 ? rr (0.5f, 1.f) : 0.f);
        }
        void flt (int i, bool on, int type, float cutoff, float res, float drive, float env, int envsel = 0, float key = 0.3f)
        {
            const std::string f = "flt" + std::to_string (i) + "_";
            if (i < 3 && type == 2) { cutoff = clampf (cutoff, 350.f, 2200.f); res = std::max (res, 0.35f); }   // Soviet BP needs a mid cutoff to speak
            if (i == 3 && (type == 6 || type == 7)) type = 1;                                                // keep the utility slot from thinning the sound
            s (f + "on", on ? 1.f : 0.f); s (f + "type", (float) type); s (f + "cutoff", cutoff); s (f + "res", res); s (f + "drive", drive);
            s (f + "env", env); s (f + "envsel", (float) envsel); s (f + "key", key);
        }
        void env (const std::string& e, float a, float d, float su, float rel, float curve = 0.3f, float vel = -1)
        {
            s (e + "_a", a); s (e + "_d", d); s (e + "_s", su); s (e + "_r", rel); s (e + "_curve", curve);
            if (vel >= 0) s (e + "_vel", vel);
        }
        void lfo (int i, int shape, float rate, float depth, bool sync = false, int div = 10, bool freeRun = false)
        {
            const std::string l = "lfo" + std::to_string (i) + "_";
            s (l + "shape", (float) shape); s (l + "rate", rate); s (l + "depth", depth); s (l + "sync", sync ? 1.f : 0.f); s (l + "div", (float) div);
            s (l + "mode", freeRun ? 1.f : 0.f);
        }
        void macros (const std::string& toneDst = "Filter 1 Cutoff", float toneAmt = 0.5f)
        {
            mod ("Macro 1", toneDst, toneAmt);
            mod ("Macro 2", "LFO 1 Depth", 0.8f);
            mod ("Macro 2", "Osc 1 Position", 0.5f);
            mod ("Macro 3", "Afterglow Mix", 0.5f);
            mod ("Macro 3", "DUB-09 Mix", 0.35f);
            mod ("Macro 4", "SAT-77 Drive", 0.7f);
            mod ("Macro 4", "Filter 1 Drive", 0.6f);
        }
        void fxSat (float drive, int mode = 0, float mix = 1) { s ("sat_on", 1); s ("sat_mode", (float) mode); s ("sat_drive", drive); s ("sat_mix", mix); }
        void fxFlutter (float wow, float flutter, float lofi = 0, float noise = 0.1f) { s ("flu_on", 1); s ("flu_wow", wow); s ("flu_flutter", flutter); s ("flu_lofi", lofi); s ("flu_noise", noise); }
        void fxChorus (float mix, float depth = 0.5f, float rate = 0.6f) { s ("dw_on", 1); s ("dw_mode", 0); s ("dw_mix", mix); s ("dw_depth", depth); s ("dw_rate", rate); }
        void fxPhaser (float mix, float rate = 0.3f, float fb = 0.5f) { s ("dw_on", 1); s ("dw_mode", 1); s ("dw_mix", mix); s ("dw_rate", rate); s ("dw_fb", fb); }
        void fxDelay (float mix, int div = 8, float fb = 0.4f) { s ("dub_on", 1); s ("dub_sync", 1); s ("dub_div", (float) div); s ("dub_mix", mix); s ("dub_fb", fb); }
        void fxVerb (float mix, float decay = 3, float size = 0.6f) { s ("ag_on", 1); s ("ag_mix", mix); s ("ag_decay", decay); s ("ag_size", size); }
    };

    enum Style { Classic, Contemporary, Experimental };

    inline void makeBass (Builder& b, Style st)
    {
        b.s ("voice_mode", b.r.chance (0.6f) ? 2.f : 1.f); b.s ("glide", b.r.chance (0.5f) ? b.rr (0.02f, 0.12f) : 0.f);
        const int v = b.r.range (5);
        if (st == Classic)
        {
            b.osc (1, true, 0, v % 2, -1, 0, 0, 1, 0, 0.8f, b.rr (0, 0.4f));
            b.osc (2, true, 0, b.r.chance (0.5f) ? 1 : 3, -2, 0, b.rr (-6, 6), 1, 0, b.rr (0.4f, 0.7f));
            b.osc (3, b.r.chance (0.4f), 0, 0, -1, 0, 7, 1, 0, 0.35f);
            b.flt (1, true, b.r.chance (0.6f) ? 0 : 3, b.rr (180, 900), b.rr (0.1f, 0.6f), b.rr (0, 0.5f), b.rr (0.25f, 0.6f), 0, 0.4f);
            b.env ("fenv", 0.002f, b.rr (0.15f, 0.6f), b.rr (0, 0.3f), 0.2f, 0.5f);
            b.s ("drift", b.rr (0.2f, 0.5f));
            if (b.r.chance (0.5f)) b.fxSat (b.rr (0.2f, 0.5f), b.r.range (2));
        }
        else if (st == Contemporary)
        {
            if (v < 2) { // 808 style
                b.osc (1, true, 2, 18, -1, 0, 0, 1, 0, 0.9f);
                b.osc (2, true, 0, 3, -2, 0, 0, 1, 0, 0.5f);
                b.osc (3, false, 0, 0, 0, 0, 0, 1, 0, 0);
                b.flt (1, true, 0, b.rr (1200, 5000), 0.05f, b.rr (0.2f, 0.6f), 0.f);
                b.env ("amp", 0.001f, b.rr (1.0f, 3.0f), 0.f, b.rr (0.3f, 0.8f), 0.5f);
                b.fxSat (b.rr (0.3f, 0.7f), 1);
            } else {
                b.osc (1, true, 1, b.r.pick (std::vector<int> { 0, 1, 5, 9 }), -1, 0, 0, b.ri (1, 3), b.rr (0.05f, 0.2f), 0.8f, b.rr (0.1f, 0.7f));
                b.osc (2, true, 0, 3, -2, 0, 0, 1, 0, 0.6f);
                b.flt (1, true, b.ri (0, 3), b.rr (250, 1400), b.rr (0.1f, 0.5f), b.rr (0.1f, 0.5f), b.rr (0.2f, 0.5f));
                b.env ("fenv", 0.001f, b.rr (0.1f, 0.4f), b.rr (0.05f, 0.3f), 0.2f, 0.6f);
                b.fxSat (b.rr (0.2f, 0.45f));
            }
        }
        else
        {
            b.osc (1, true, 1, b.r.pick (std::vector<int> { 5, 7, 9, 3 }), -1, 0, 0, b.ri (1, 4), b.rr (0.1f, 0.3f), 0.8f, b.rr (0, 1));
            b.osc (2, true, 0, b.ri (0, 4), -2, 0, 0, 1, 0, 0.5f, b.rr (0, 1));
            b.flt (1, true, b.ri (0, 3), b.rr (200, 1800), b.rr (0.3f, 0.8f), b.rr (0.2f, 0.8f), b.rr (-0.2f, 0.6f));
            b.lfo (1, b.ri (0, 6), 0, 1, true, b.ri (2, 10));
            b.mod ("LFO 1", "Osc 1 Position", b.rr (0.3f, 0.8f));
            b.mod ("LFO 1", "Filter 1 Cutoff", b.rr (0.1f, 0.4f));
            b.fxSat (b.rr (0.3f, 0.8f), b.r.range (2));
            if (b.r.chance (0.4f)) b.fxFlutter (0.1f, 0.2f, b.rr (0.2f, 0.6f), 0.05f);
        }
        b.env ("amp", 0.001f, b.rr (0.4f, 1.2f), b.rr (0.5f, 0.9f), b.rr (0.08f, 0.25f), 0.4f, 0.4f);
        b.s ("flt3_on", 0);
        b.s ("master_vol", -7.f);
        b.macros();
    }

    inline void makeLead (Builder& b, Style st)
    {
        b.s ("voice_mode", b.r.chance (0.7f) ? 2.f : 0.f); b.s ("glide", b.rr (0.02f, 0.15f));
        if (st == Classic)
        {
            b.osc (1, true, 0, b.r.range (2), 0, 0, 0, b.ri (1, 3), b.rr (0.1f, 0.3f), 0.8f, b.rr (0, 0.5f));
            b.osc (2, true, 0, b.r.range (5), b.r.chance (0.5f) ? 0 : 1, b.r.chance (0.3f) ? 7 : 0, b.rr (-8, 8), 1, 0, 0.6f, b.rr (0, 0.6f));
            b.flt (1, true, b.r.chance (0.5f) ? 0 : 3, b.rr (1200, 5000), b.rr (0.2f, 0.5f), b.rr (0, 0.4f), b.rr (0.1f, 0.4f));
            b.s ("drift", b.rr (0.3f, 0.6f));
            b.fxDelay (b.rr (0.15f, 0.3f), b.r.pick (std::vector<int> { 7, 8, 10 }));
        }
        else if (st == Contemporary)
        {
            b.osc (1, true, 1, b.r.pick (std::vector<int> { 0, 2, 3, 7 }), 0, 0, 0, b.ri (3, 7), b.rr (0.2f, 0.45f), 0.8f, b.rr (0.2f, 0.9f));
            b.osc (2, true, 0, 0, 1, 0, 0, b.ri (1, 5), b.rr (0.2f, 0.4f), 0.5f);
            b.flt (1, true, 0, b.rr (2500, 9000), b.rr (0.1f, 0.35f), 0.2f, b.rr (0.1f, 0.3f));
            b.mod ("Mod Wheel", "Filter 1 Cutoff", 0.25f);
            b.fxDelay (b.rr (0.15f, 0.3f), 8); b.fxVerb (b.rr (0.15f, 0.3f), 2.5f);
        }
        else
        {
            b.osc (1, true, 1, b.r.pick (std::vector<int> { 4, 5, 7, 8, 9 }), 0, 0, 0, b.ri (1, 4), b.rr (0.1f, 0.4f), 0.8f);
            b.osc (2, true, 0, b.ri (0, 4), b.ri (-1, 1), b.r.pick (std::vector<int> { 0, 5, 7, 12 }), 0, 1, 0, 0.5f);
            b.flt (1, true, b.ri (0, 3), b.rr (900, 6000), b.rr (0.3f, 0.8f), b.rr (0.2f, 0.7f), b.rr (-0.3f, 0.5f));
            b.lfo (1, b.ri (0, 7), b.rr (0.3f, 9), 1); b.lfo (2, b.ri (0, 6), b.rr (0.1f, 3), 1);
            b.mod ("LFO 1", "Osc 1 Position", b.rr (0.2f, 0.7f));
            b.mod ("LFO 2", "Filter 1 Cutoff", b.rr (0.1f, 0.4f));
            b.mod ("Mod Env", "Osc 2 Pitch", b.rr (-0.5f, 0.5f));
            b.env ("menv", 0.001f, b.rr (0.05f, 0.4f), 0, 0.2f);
            b.fxDelay (b.rr (0.2f, 0.4f), b.ri (5, 11)); b.fxFlutter (0.3f, 0.3f, b.rr (0, 0.4f));
        }
        b.env ("amp", 0.005f, 0.6f, 0.85f, b.rr (0.1f, 0.4f));
        b.env ("fenv", 0.003f, b.rr (0.2f, 0.8f), b.rr (0.2f, 0.6f), 0.3f);
        if (st != Experimental)
        {
            b.lfo (1, 0, b.rr (4.8f, 6.2f), 0.f);                 // vibrato on the mod wheel
            b.mod ("Mod Wheel", "LFO 1 Depth", 1.f);
            b.mod ("LFO 1", "Osc 1 Pitch", 0.015f); b.mod ("LFO 1", "Osc 2 Pitch", 0.015f);
        }
        b.s ("master_vol", -9.f);
        b.macros();
    }

    inline void makePad (Builder& b, Style st)
    {
        b.s ("voice_mode", 0); b.s ("polyphony", 12);
        if (st == Classic)
        {
            b.osc (1, true, 0, 0, 0, 0, 0, b.ri (2, 4), b.rr (0.15f, 0.3f), 0.7f);
            b.osc (2, true, 0, b.r.chance (0.5f) ? 1 : 2, b.r.chance (0.5f) ? 0 : 1, 0, b.rr (-7, 7), b.ri (1, 3), 0.2f, 0.5f, b.rr (0.2f, 0.7f));
            b.flt (1, true, b.r.chance (0.5f) ? 0 : 1, b.rr (900, 3500), b.rr (0.1f, 0.4f), 0.1f, b.rr (0.05f, 0.3f));
            b.s ("drift", b.rr (0.4f, 0.8f));
            b.fxChorus (b.rr (0.3f, 0.6f)); b.fxVerb (b.rr (0.3f, 0.5f), b.rr (3, 6));
        }
        else if (st == Contemporary)
        {
            b.osc (1, true, 1, b.r.pick (std::vector<int> { 0, 2, 3, 6, 8 }), 0, 0, 0, b.ri (3, 6), b.rr (0.15f, 0.35f), 0.7f, b.rr (0.1f, 0.8f));
            b.osc (2, true, 1, b.r.pick (std::vector<int> { 2, 4, 8 }), 1, b.r.chance (0.3f) ? 7 : 0, 0, b.ri (2, 4), 0.25f, 0.4f, b.rr (0, 1));
            b.osc (3, b.r.chance (0.4f), 2, b.r.pick (std::vector<int> { 8, 2, 13, 9 }), 0, 0, 0, 1, 0, 0.35f);
            b.s ("osc3_smp_loop", 1);
            b.flt (1, true, b.ri (0, 3), b.rr (1500, 7000), b.rr (0.05f, 0.3f), 0.1f, b.rr (0, 0.2f));
            b.lfo (1, 0, b.rr (0.08f, 0.4f), 1);
            b.mod ("LFO 1", "Osc 1 Position", b.rr (0.15f, 0.4f));
            b.fxVerb (b.rr (0.35f, 0.55f), b.rr (4, 9), 0.8f); b.fxDelay (b.rr (0.1f, 0.2f), 11, 0.5f);
        }
        else
        {
            b.osc (1, true, 1, b.ri (0, 9), 0, 0, 0, b.ri (2, 8), b.rr (0.1f, 0.6f), 0.7f, b.rr (0, 1));
            b.osc (2, true, b.r.chance (0.5f) ? 2 : 1, b.ri (0, 23) % 10, b.ri (-1, 1), b.r.pick (std::vector<int> { 0, 5, 7, -5 }), 0, b.ri (1, 4), 0.3f, 0.45f, b.rr (0, 1));
            if (b.r.chance (0.5f)) { b.s ("osc2_mode", 2); b.s ("osc2_sample", (float) b.ri (0, 23)); b.s ("osc2_smp_loop", 1); }
            b.flt (1, true, b.ri (0, 3), b.rr (600, 5000), b.rr (0.2f, 0.7f), b.rr (0, 0.5f), b.rr (-0.2f, 0.4f));
            b.flt (3, b.r.chance (0.5f), b.ri (0, 9), b.rr (300, 8000), b.rr (0.1f, 0.6f), 0, 0);
            b.lfo (1, b.ri (0, 7), b.rr (0.05f, 1.5f), 1); b.lfo (2, b.ri (5, 6), b.rr (0.1f, 2), 1); b.lfo (3, b.ri (0, 3), b.rr (0.02f, 0.3f), 1, false, 10, true);
            b.mod ("LFO 1", "Osc 1 Position", b.rr (0.2f, 0.6f));
            b.mod ("LFO 2", "Filter 1 Cutoff", b.rr (0.1f, 0.35f));
            b.mod ("LFO 3", "Osc 2 Pan", b.rr (0.3f, 0.8f));
            b.mod ("Random", "Osc 1 Fine", 0.2f);
            b.fxVerb (b.rr (0.4f, 0.7f), b.rr (6, 15), 0.9f); b.fxFlutter (b.rr (0.2f, 0.6f), 0.2f, b.rr (0, 0.3f), 0.15f);
            if (b.r.chance (0.5f)) b.fxPhaser (0.5f, b.rr (0.05f, 0.4f));
        }
        b.env ("amp", b.rr (0.3f, 1.8f), 1.5f, b.rr (0.6f, 0.9f), b.rr (1.0f, 3.5f), 0.1f, 0.3f);
        b.env ("fenv", b.rr (0.4f, 2.f), b.rr (1, 3), b.rr (0.3f, 0.7f), 2.f);
        b.s ("master_vol", -11.f);
        b.macros();
    }

    inline void makeKeys (Builder& b, Style st)
    {
        b.s ("voice_mode", 0);
        if (st == Classic)
        {
            b.osc (1, true, 0, b.r.chance (0.5f) ? 1 : 0, 0, 0, 0, 1, 0, 0.7f, b.rr (0, 0.5f));
            b.osc (2, true, 0, 2, 1, 0, b.rr (-5, 5), 1, 0, 0.4f);
            b.flt (1, true, b.r.chance (0.5f) ? 0 : 3, b.rr (600, 2500), b.rr (0.05f, 0.35f), 0.1f, b.rr (0.3f, 0.6f), 0, 0.5f);
            b.env ("fenv", 0.002f, b.rr (0.3f, 1.2f), b.rr (0.1f, 0.3f), 0.4f);
            b.fxChorus (b.rr (0.2f, 0.5f)); b.fxVerb (0.2f, 2);
        }
        else if (st == Contemporary)
        {
            const int smp = b.r.pick (std::vector<int> { 0, 1, 12, 13, 15, 3 });
            b.osc (1, true, 2, smp, 0, 0, 0, 1, 0, 0.85f);
            b.osc (2, b.r.chance (0.6f), 1, b.r.pick (std::vector<int> { 0, 6, 8 }), 0, 0, 0, b.ri (1, 3), 0.15f, 0.3f, b.rr (0, 0.5f));
            b.flt (1, true, 3, b.rr (2500, 9000), 0.1f, 0.1f, b.rr (0.1f, 0.3f), 2, 0.4f);
            b.fxSat (b.rr (0.1f, 0.3f), 0, 0.7f); b.fxFlutter (b.rr (0.1f, 0.3f), 0.15f, 0, b.rr (0.05f, 0.25f)); b.fxVerb (b.rr (0.15f, 0.3f), 2.5f);
        }
        else
        {
            b.osc (1, true, b.r.chance (0.5f) ? 2 : 1, b.ri (0, 9), 0, 0, 0, 1, 0, 0.8f, b.rr (0, 0.6f));
            b.osc (2, true, 1, b.r.pick (std::vector<int> { 4, 7, 8 }), b.ri (0, 1), b.r.pick (std::vector<int> { 0, 7, 12 }), 0, 1, 0, 0.35f, b.rr (0, 1));
            b.flt (1, true, b.ri (0, 3), b.rr (800, 5000), b.rr (0.2f, 0.6f), 0.2f, b.rr (0.1f, 0.5f));
            b.mod ("Velocity", "Osc 2 Position", b.rr (0.3f, 0.7f));
            b.mod ("Mod Env", "Osc 1 Position", b.rr (-0.5f, 0.5f));
            b.env ("menv", 0.001f, b.rr (0.1f, 0.8f), 0, 0.5f);
            b.fxFlutter (b.rr (0.2f, 0.5f), 0.3f, b.rr (0.1f, 0.5f), 0.2f); b.fxVerb (0.3f, 3);
        }
        b.env ("amp", 0.002f, b.rr (1.0f, 3.0f), b.rr (0.0f, 0.4f), b.rr (0.3f, 0.8f), 0.5f, 0.6f);
        b.s ("master_vol", -9.f);
        b.macros();
    }

    inline void makePluck (Builder& b, Style st)
    {
        b.s ("voice_mode", 0);
        if (st == Classic)
        {
            b.osc (1, true, 0, b.r.range (2), 0, 0, 0, b.ri (1, 2), 0.1f, 0.8f, b.rr (0, 0.5f));
            b.osc (2, b.r.chance (0.5f), 0, 1, 1, 0, 0, 1, 0, 0.4f, 0.3f);
            b.flt (1, true, 0, b.rr (300, 1200), b.rr (0.2f, 0.6f), 0.15f, b.rr (0.4f, 0.75f), 0, 0.5f);
        }
        else if (st == Contemporary)
        {
            b.osc (1, true, b.r.chance (0.5f) ? 2 : 1, b.r.chance (0.5f) ? b.r.pick (std::vector<int> { 5, 6, 3, 4, 17, 14 }) : b.r.pick (std::vector<int> { 0, 3, 8 }),
                   0, 0, 0, 1, 0, 0.85f, b.rr (0, 0.6f));
            b.osc (2, true, 0, 0, 1, 0, 0, b.ri (2, 5), 0.25f, 0.4f);
            b.flt (1, true, b.r.chance (0.5f) ? 0 : 2, b.rr (500, 2500), b.rr (0.1f, 0.4f), 0.1f, b.rr (0.3f, 0.6f), 0, 0.5f);
            b.fxDelay (b.rr (0.15f, 0.35f), b.r.pick (std::vector<int> { 5, 7, 8 }), 0.45f); b.fxVerb (0.2f, 2);
        }
        else
        {
            b.osc (1, true, 1, b.ri (0, 9), 0, 0, 0, 1, 0, 0.85f, b.rr (0, 1));
            b.osc (2, true, 0, b.ri (0, 4), b.ri (0, 2), b.r.pick (std::vector<int> { 0, 7, 5 }), 0, 1, 0, 0.4f);
            b.flt (1, true, b.ri (0, 3), b.rr (300, 2500), b.rr (0.3f, 0.8f), b.rr (0, 0.5f), b.rr (0.3f, 0.8f));
            b.mod ("Filter Env", "Osc 1 Position", b.rr (-0.6f, 0.6f));
            b.mod ("Random", "Filter 1 Cutoff", b.rr (0.05f, 0.2f));
            b.fxDelay (b.rr (0.2f, 0.4f), b.ri (3, 9), 0.55f); b.fxFlutter (0.3f, 0.3f, b.rr (0, 0.5f));
        }
        b.env ("amp", 0.001f, b.rr (0.2f, 0.7f), 0, b.rr (0.15f, 0.5f), 0.6f, 0.5f);
        b.env ("fenv", 0.001f, b.rr (0.08f, 0.35f), 0, 0.2f, 0.7f, 0.4f);
        b.s ("master_vol", -8.f);
        b.macros();
    }

    inline void makeArp (Builder& b, Style st)
    {
        makePluck (b, st);
        b.s ("arp_on", 1); b.s ("arp_mode", (float) b.r.pick (std::vector<int> { 0, 2, 4, 5, 2 }));
        b.s ("arp_rate", (float) b.r.pick (std::vector<int> { 4, 4, 2, 7, 3 }));
        b.s ("arp_oct", (float) b.ri (1, 3)); b.s ("arp_gate", b.rr (0.3f, 0.8f));
        if (b.r.chance (0.3f)) b.s ("arp_swing", b.rr (0.1f, 0.3f));
    }

    inline void makeBell (Builder& b, Style st)
    {
        b.s ("voice_mode", 0);
        const int smp = b.r.pick (std::vector<int> { 2, 10, 13, 11, 3, 4 });
        b.osc (1, true, st == Classic ? 1 : 2, st == Classic ? 4 : smp, 0, 0, 0, 1, 0, 0.8f, b.rr (0, 0.6f));
        b.osc (2, true, 1, b.r.pick (std::vector<int> { 4, 8, 7 }), 1, b.r.pick (std::vector<int> { 0, 7, 12 }), 0, b.ri (1, 3), 0.1f, 0.35f, b.rr (0.2f, 1));
        b.flt (1, true, 3, b.rr (3000, 12000), 0.1f, 0.0f, 0.1f);
        b.env ("amp", 0.001f, b.rr (1.5f, 4.f), 0.f, b.rr (1.0f, 3.0f), 0.5f, 0.6f);
        b.mod ("Velocity", "Osc 2 Level", 0.4f);
        b.fxVerb (b.rr (0.3f, 0.5f), b.rr (3, 7), 0.8f);
        if (st != Classic) b.fxDelay (0.15f, 10, 0.4f);
        if (st == Experimental) { b.fxFlutter (0.4f, 0.2f, 0.3f); b.mod ("LFO 1", "Osc 2 Position", 0.5f); b.lfo (1, 6, 0.4f, 1); }
        b.s ("master_vol", -10.f);
        b.macros();
    }

    inline void makeBrass (Builder& b, Style st)
    {
        b.s ("voice_mode", 0);
        b.osc (1, true, st == Contemporary ? 2 : 0, st == Contemporary ? 7 : 0, 0, 0, 0, b.ri (2, 4), b.rr (0.1f, 0.25f), 0.8f);
        b.osc (2, true, 0, 0, 0, 0, b.rr (-9, 9), 1, 0, 0.6f);
        b.flt (1, true, st == Experimental ? b.ri (1, 3) : 0, b.rr (500, 1500), b.rr (0.1f, 0.3f), 0.2f, b.rr (0.35f, 0.6f), 0, 0.5f);
        b.env ("fenv", b.rr (0.03f, 0.12f), b.rr (0.3f, 0.8f), b.rr (0.3f, 0.6f), 0.3f, 0.2f, 0.5f);
        b.env ("amp", b.rr (0.01f, 0.06f), 0.8f, 0.8f, 0.3f);
        b.s ("drift", 0.5f);
        b.fxChorus (0.25f); b.fxVerb (0.25f, 2.5f);
        if (st == Experimental) { b.fxSat (0.6f, 1); b.mod ("LFO 1", "Filter 1 Cutoff", 0.2f); b.lfo (1, 0, b.rr (3, 7), 1); }
        b.s ("master_vol", -10.f);
        b.macros();
    }

    inline void makeFx (Builder& b, Style)
    {
        b.s ("voice_mode", 0);
        b.osc (1, true, b.ri (0, 2), b.ri (0, 9), b.ri (-1, 1), 0, 0, b.ri (1, 6), b.rr (0.2f, 1), 0.7f, b.rr (0, 1));
        b.osc (2, true, 0, b.r.chance (0.5f) ? 5 : b.ri (0, 4), b.ri (-1, 2), b.ri (-12, 12), 0, 1, 0, 0.5f, b.rr (0, 1));
        b.flt (1, true, b.ri (0, 3), b.rr (400, 6000), b.rr (0.4f, 0.9f), b.rr (0.2f, 0.8f), b.rr (-0.6f, 0.6f), b.ri (0, 1));
        b.lfo (1, b.ri (0, 7), b.rr (0.1f, 12), 1); b.lfo (2, b.ri (0, 7), b.rr (0.05f, 4), 1);
        b.mod ("LFO 1", "Osc 1 Pitch", b.rr (-0.5f, 0.5f));
        b.mod ("LFO 2", "Filter 1 Cutoff", b.rr (-0.5f, 0.5f));
        b.mod ("Mod Env", "Osc 2 Pitch", b.rr (-1, 1));
        b.mod ("Random", "Osc 1 Position", b.rr (0, 0.6f));
        b.env ("menv", b.rr (0.001f, 1), b.rr (0.2f, 3), 0, 1);
        b.env ("amp", b.rr (0.001f, 1.5f), 2, b.rr (0.3f, 1), b.rr (0.5f, 4));
        b.fxVerb (b.rr (0.3f, 0.6f), b.rr (4, 12)); b.fxDelay (b.rr (0.2f, 0.4f), b.ri (3, 12), b.rr (0.4f, 0.75f));
        if (b.r.chance (0.5f)) b.fxFlutter (b.rr (0.3f, 1), b.rr (0.2f, 0.8f), b.rr (0, 0.8f), b.rr (0.1f, 0.5f));
        b.s ("master_vol", -12.f);
        b.macros();
    }

    inline void makeChord (Builder& b, Style st)
    {
        makeKeys (b, st);
        // chord memory via unison-style osc copies at chord intervals
        const int third = b.r.chance (0.5f) ? 3 : 4;
        b.osc (2, true, (int) b.p.get ("osc1_mode"), (int) (b.p.get ("osc1_mode") == 2 ? b.p.get ("osc1_sample") : (b.p.get ("osc1_mode") == 1 ? b.p.get ("osc1_table") : b.p.get ("osc1_wave"))),
               0, third, 0, 1, 0, 0.6f, b.p.get ("osc1_pos"));
        b.osc (3, true, (int) b.p.get ("osc1_mode"), (int) (b.p.get ("osc1_mode") == 2 ? b.p.get ("osc1_sample") : (b.p.get ("osc1_mode") == 1 ? b.p.get ("osc1_table") : b.p.get ("osc1_wave"))),
               0, 7, 0, 1, 0, 0.55f, b.p.get ("osc1_pos"));
        b.s ("master_vol", -12.f);
    }

    inline std::vector<std::string> words (int set)
    {
        static const std::vector<std::vector<std::string>> w {
            { "HEIGHTS", "INDUSTRIAL", "UNSTABLE", "SOVIETZ", "TENS 205", "HUSTLE", "DEEP END", "MIDNIGHT", "VELVET", "CHROME", "GRAVITY", "PRESSURE", "SUNSET", "NEON",
              "DUSK", "ORBIT", "PRISM", "FLUX", "SAPPHIRE", "MIRAGE", "EMBER", "GLACIER", "HALO", "PHANTOM", "RIOT", "SILK", "STATIC", "THUNDER", "VAPOR", "WAVES",
              "AURORA", "BLOOM", "CANYON", "DRIFT", "ECHOES", "FABLE", "GOLDEN HOUR", "HAZE", "ICON", "JADE", "KARMA", "LUNAR", "MOSAIC", "NOVA", "OASIS", "PULSE",
              "QUARTZ", "RAINFALL", "SOLACE", "TIDAL", "UTOPIA", "VIVID", "WANDER", "ZENITH", "AFTERHOURS", "BACKSEAT", "CITY LIGHTS", "DAYDREAM", "EUPHORIA",
              "FAR AWAY", "GHOST", "HEATWAVE", "INFRARED", "JETSTREAM", "KALEIDO", "LAST CALL", "MOONLIT", "NIGHTFALL", "OVERDRIVE", "PARADISE", "REVERIE",
              "SKYLINE", "TWILIGHT", "UNDERTOW", "VOLTAGE", "WILDFIRE", "XENON", "YESTERDAY", "ZERO G", "ASTRAL", "BURN", "COSMIC", "DOPAMINE", "ENIGMA",
              "FREQUENCY", "GLOW", "HORIZON", "IGNITE", "JUNGLE", "KINETIC", "LIQUID", "MAGNETIC", "NEBULA", "ODYSSEY", "PLASMA", "RADIANT", "SPECTRUM", "TEMPEST" },
            { "DARK", "BRUTAL", "SOFT", "WARM", "COLD", "DIRTY", "GLASS", "HOLLOW", "VINTAGE", "MODERN", "WIDE", "TINY", "HEAVY", "BRIGHT", "DUSTY", "LUSH", "RAW",
              "SMOOTH", "WOBBLY", "BROKEN", "ANALOG", "DIGITAL", "TAPE", "VELVET", "ROYAL", "ELECTRIC", "FADED", "GOLDEN", "SILVER", "CRYSTAL" },
            { "DREAM", "SIGNAL", "MACHINE", "ENGINE", "GARDEN", "TEMPLE", "CIRCUIT", "MEMORY", "RITUAL", "STORM", "MOTION", "VISION", "THEORY", "CHAMBER", "SIREN",
              "MONOLITH", "PATTERN", "SEQUENCE", "SPIRAL", "VORTEX", "WHISPER", "CATHEDRAL", "FRACTURE", "LULLABY", "MANTRA" } };
        return w[(size_t) set];
    }
}

inline const std::vector<PresetData>& factoryPresets()
{
    static std::vector<PresetData> all = []
    {
        using namespace presetdetail;
        std::vector<PresetData> out;
        std::set<std::string> used;
        const std::vector<std::string> types { "BASS", "LEAD", "PAD", "KEYS", "PLUCK", "ARP", "BELL", "BRASS", "FX", "CHORD" };
        auto build = [&] (Rng& r, const std::string& type, Style st) -> PresetData
        {
            Builder b (r);
            if (type == "BASS") makeBass (b, st);
            else if (type == "LEAD") makeLead (b, st);
            else if (type == "PAD") makePad (b, st);
            else if (type == "KEYS") makeKeys (b, st);
            else if (type == "PLUCK") makePluck (b, st);
            else if (type == "ARP") makeArp (b, st);
            else if (type == "BELL") makeBell (b, st);
            else if (type == "BRASS") makeBrass (b, st);
            else if (type == "CHORD") makeChord (b, st);
            else makeFx (b, st);
            return b.p;
        };
        auto uniqueName = [&] (Rng& r, const std::string& type)
        {
            const auto w0 = words (0), w1 = words (1), w2 = words (2);
            for (int attempt = 0; attempt < 200; ++attempt)
            {
                std::string nm;
                const int form = r.range (3);
                if (form == 0) nm = r.pick (w0);
                else if (form == 1) nm = r.pick (w1) + " " + r.pick (w2);
                else nm = r.pick (w1) + " " + r.pick (w0);
                std::string full = type + " - " + nm;
                if (! used.count (full)) { used.insert (full); return full; }
            }
            std::string full = type + " - " + std::to_string (used.size()); used.insert (full); return full;
        };
        struct BankPlan { std::string bank; Style style; int count; uint32_t seed; };
        const std::vector<BankPlan> plan { { "Signature", Contemporary, 40, 1001 }, { "Classic Analog", Classic, 150, 2002 },
                                           { "Contemporary", Contemporary, 150, 3003 }, { "Experimental", Experimental, 120, 4004 } };
        for (const auto& bp : plan)
        {
            Rng r (bp.seed);
            for (int i = 0; i < bp.count; ++i)
            {
                const std::string type = types[(size_t) (i % (int) types.size())];
                PresetData p = build (r, type, bp.style);
                p.name = uniqueName (r, type); p.bank = bp.bank; p.type = type;
                if (bp.bank == "Signature") p.author = "NOVA Signature";
                out.push_back (std::move (p));
            }
        }
        // One Note Engine starters: a playable sound plus a mood, ready to go
        {
            Rng r (5005);
            const std::vector<std::string> moods { "DARK", "EMOTIONAL", "WAVY", "SMOOTH", "CINEMATIC" };
            for (int i = 0; i < 40; ++i)
            {
                const int mood = i % 5;
                const std::string type = mood == 2 ? (r.chance (0.5f) ? "PLUCK" : "KEYS") : (mood == 4 ? (r.chance (0.5f) ? "PAD" : "BELL") : (r.chance (0.5f) ? "KEYS" : "PLUCK"));
                PresetData p = build (r, type, mood == 4 ? Experimental : Contemporary);
                p.set ("arp_on", 0); p.set ("one_on", 1); p.set ("one_mood", (float) mood);
                p.set ("one_seed", (float) (r.range (99000) + 1)); p.set ("one_bars", 2); p.set ("one_density", 0.35f + 0.4f * r.uni());
                p.set ("voice_mode", 0); p.set ("polyphony", 16); p.set ("master_vol", p.get ("master_vol", -9) - 3.f);
                p.name = moods[(size_t) mood] + " ONE NOTE " + std::to_string (i / 5 + 1);
                p.bank = "One Note Engine"; p.type = "ONE NOTE"; p.author = "NOVA Factory";
                out.push_back (std::move (p));
            }
        }
        // loudness calibration (measured offline with tests/calibrate.cpp)
        for (auto& p : out)
        {
            const float corr = presetGainCorrection (p.name);
            p.set ("master_vol", clampf (p.get ("master_vol", -6.f) + corr, -40.f, 6.f));
        }
        return out;
    }();
    return all;
}

// apply a preset to a parameter set (starting from the init patch)
inline void applyPreset (const PresetData& p, ParamValues& pv, LfoShape* shapes = nullptr)
{
    pv = ParamValues();
    for (const auto& kv : p.values) pv.set (kv.first, kv.second);
    if (shapes) for (int i = 0; i < 3; ++i) if (! p.lfoPts[i].empty()) shapes[i].pts = p.lfoPts[i];
}
} // namespace nova
