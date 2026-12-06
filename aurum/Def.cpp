// AURUM - a one-shot style instrument: 48 ready-to-play sounds (keys, bells, plucks, leads,
// synths, pads), shaped with four big knobs (Attack, Release, Tone, Space) and three effects
// (Delay, Chorus, Phaser). Every sound is synthesized - no samples.
// (Workflow modelled on free one-shot instruments such as Godlike Loops' ONE; original
// implementation and original sounds.)
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "../../../aurum/AurumApi.h"
#include <atomic>
#include <array>

using namespace suite;

namespace
{
enum P { SOUND, ATTACK, RELEASE, TONE, SPACE,
         DELAY_ON, DELAY, DELAY_TIME, DELAY_FB, CHORUS_ON, CHORUS, PHASER_ON, PHASER,
         OCTAVE, VELOCITY, VOLUME, NUM };

enum Eng { VA, FM, KS, ADD, ORGAN };

// One sound. Everything not set keeps these defaults.
struct Recipe
{
    const char* name = "";
    int eng = VA;
    // VA
    int sh1 = 1, sh2 = 1; float mix2 = 0.0f, detune = 0.0f, ratio2 = 1.0f, sub = 0.0f, noise = 0.0f;
    int uni = 1; float spread = 0.0f;
    // FM: carrier 1, modulator ratio mr, index idx decaying to idxSus over idxDec; plus an extra sine partial
    float mr = 1.0f, idx = 0.0f, idxSus = 0.0f, idxDec = 0.5f, part2 = 0.0f, part2Amp = 0.0f, part2Dec = 0.3f;
    // KS
    float bright = 0.5f, ksDecay = 1.5f, body = 0.0f;
    // ADD / ORGAN table
    int table = 0;
    // filter
    float cut = 18000.0f, reso = 0.7f, envAmt = 0.0f, envDec = 0.3f, keytrack = 0.0f, velBright = 0.5f;
    bool vowel = false;
    // amp
    float a = 0.002f, d = 1.0f, s = 1.0f, r = 0.3f;
    // movement
    float vib = 0.0f, vibDelay = 0.3f, trem = 0.0f, pitchEnv = 0.0f, pitchDec = 0.05f, drive = 0.0f, gain = 1.0f;
};

const std::array<Recipe, 48>& sounds()
{
    static const std::array<Recipe, 48> table = []
    {
        std::array<Recipe, 48> t {};
        int i = 0;
        auto add = [&] (const char* name, int eng) -> Recipe& { auto& r = t[(size_t) i++]; r = Recipe(); r.name = name; r.eng = eng; return r; };
        // ---------------- KEYS
        { auto& r = add ("Velvet EP", FM);     r.mr = 1; r.idx = 1.6f; r.idxSus = 0.1f; r.idxDec = 0.5f; r.part2 = 14.0f; r.part2Amp = 0.12f; r.part2Dec = 0.08f; r.d = 3.5f; r.s = 0.0f; r.r = 0.4f; r.cut = 9000; r.drive = 0.15f; }
        { auto& r = add ("Felt Piano", FM);    r.mr = 1; r.idx = 0.9f; r.idxSus = 0.05f; r.idxDec = 0.25f; r.part2 = 2.0f; r.part2Amp = 0.25f; r.part2Dec = 0.6f; r.d = 2.6f; r.s = 0.0f; r.r = 0.35f; r.cut = 2600; r.keytrack = 0.6f; r.gain = 1.2f; }
        { auto& r = add ("Lofi Keys", FM);     r.mr = 1; r.idx = 1.2f; r.idxSus = 0.1f; r.idxDec = 0.4f; r.part2 = 3.0f; r.part2Amp = 0.08f; r.d = 3.0f; r.s = 0.0f; r.r = 0.4f; r.cut = 3200; r.vib = 0.12f; r.vibDelay = 0.0f; r.drive = 0.2f; }
        { auto& r = add ("Wurly Bark", FM);    r.mr = 1; r.idx = 2.2f; r.idxSus = 0.3f; r.idxDec = 0.3f; r.d = 2.2f; r.s = 0.0f; r.r = 0.25f; r.cut = 7000; r.drive = 0.6f; r.trem = 0.15f; r.gain = 0.9f; }
        { auto& r = add ("Grand Glow", FM);    r.mr = 1; r.idx = 1.3f; r.idxSus = 0.15f; r.idxDec = 0.7f; r.part2 = 2.0f; r.part2Amp = 0.35f; r.part2Dec = 1.2f; r.d = 4.5f; r.s = 0.0f; r.r = 0.6f; r.cut = 6000; r.keytrack = 0.5f; }
        { auto& r = add ("Toy Piano", ADD);    r.table = 8; r.d = 1.2f; r.s = 0.0f; r.r = 0.2f; r.gain = 1.4f; }
        { auto& r = add ("Drawbar Organ", ORGAN); r.table = 0; r.a = 0.004f; r.r = 0.08f; r.trem = 0.08f; r.gain = 0.8f; }
        { auto& r = add ("Gospel Organ", ORGAN);  r.table = 1; r.a = 0.004f; r.r = 0.12f; r.trem = 0.12f; r.drive = 0.35f; r.gain = 0.75f; }
        // ---------------- BELLS
        { auto& r = add ("Glass Bell", FM);    r.mr = 3.5f; r.idx = 2.0f; r.idxSus = 0.2f; r.idxDec = 0.6f; r.d = 3.5f; r.s = 0.0f; r.r = 1.2f; }
        { auto& r = add ("Music Box", ADD);    r.table = 1; r.d = 2.5f; r.s = 0.0f; r.r = 0.8f; }
        { auto& r = add ("Glockenspiel", ADD); r.table = 0; r.d = 2.0f; r.s = 0.0f; r.r = 0.8f; }
        { auto& r = add ("Celesta", ADD);      r.table = 6; r.d = 1.8f; r.s = 0.0f; r.r = 0.5f; r.gain = 1.3f; }
        { auto& r = add ("Tubular Bell", ADD); r.table = 2; r.d = 5.0f; r.s = 0.0f; r.r = 2.0f; r.gain = 0.9f; }
        { auto& r = add ("Kalimba", ADD);      r.table = 4; r.d = 1.4f; r.s = 0.0f; r.r = 0.3f; r.gain = 1.4f; }
        { auto& r = add ("Vibes", ADD);        r.table = 7; r.d = 3.0f; r.s = 0.0f; r.r = 0.8f; r.trem = 0.35f; r.gain = 1.3f; }
        { auto& r = add ("Crystal Chime", FM); r.mr = 7.1f; r.idx = 1.4f; r.idxSus = 0.4f; r.idxDec = 1.0f; r.part2 = 2.0f; r.part2Amp = 0.3f; r.part2Dec = 2.0f; r.d = 5.0f; r.s = 0.0f; r.r = 2.0f; r.gain = 0.8f; }
        // ---------------- PLUCKS
        { auto& r = add ("Nylon Pluck", KS);   r.bright = 0.45f; r.ksDecay = 1.8f; r.body = 0.3f; r.r = 0.3f; r.gain = 1.6f; }
        { auto& r = add ("Harp", KS);          r.bright = 0.6f; r.ksDecay = 3.5f; r.r = 1.0f; r.gain = 1.3f; }
        { auto& r = add ("Koto", KS);          r.bright = 0.85f; r.ksDecay = 1.4f; r.pitchEnv = 0.6f; r.pitchDec = 0.04f; r.r = 0.3f; r.gain = 1.1f; }
        { auto& r = add ("Pizzicato", KS);     r.bright = 0.3f; r.ksDecay = 0.45f; r.body = 0.5f; r.r = 0.15f; r.gain = 2.2f; }
        { auto& r = add ("Synth Pluck", VA);   r.sh1 = 1; r.sh2 = 1; r.mix2 = 0.6f; r.detune = 9; r.cut = 400; r.reso = 1.2f; r.envAmt = 5.0f; r.envDec = 0.18f; r.keytrack = 0.5f; r.d = 0.6f; r.s = 0.0f; r.r = 0.25f; }
        { auto& r = add ("Mallet Pluck", FM);  r.mr = 4.0f; r.idx = 3.0f; r.idxSus = 0.0f; r.idxDec = 0.06f; r.d = 0.9f; r.s = 0.0f; r.r = 0.2f; }
        { auto& r = add ("Bright Pluck", VA);  r.sh1 = 2; r.sh2 = 1; r.mix2 = 0.5f; r.detune = 6; r.ratio2 = 2.0f; r.cut = 900; r.reso = 1.5f; r.envAmt = 4.5f; r.envDec = 0.12f; r.keytrack = 0.6f; r.d = 0.45f; r.s = 0.0f; r.r = 0.2f; }
        { auto& r = add ("Dark Pluck", VA);    r.sh1 = 1; r.sub = 0.4f; r.cut = 250; r.reso = 0.9f; r.envAmt = 3.5f; r.envDec = 0.25f; r.keytrack = 0.4f; r.d = 0.9f; r.s = 0.0f; r.r = 0.3f; r.gain = 1.2f; }
        // ---------------- LEADS
        { auto& r = add ("Saw Lead", VA);      r.sh1 = 1; r.sh2 = 1; r.mix2 = 0.7f; r.detune = 12; r.cut = 3500; r.reso = 1.0f; r.envAmt = 1.0f; r.envDec = 0.3f; r.keytrack = 0.5f; r.vib = 0.25f; r.r = 0.2f; r.gain = 0.8f; }
        { auto& r = add ("Square Lead", VA);   r.sh1 = 2; r.sub = 0.3f; r.cut = 2500; r.reso = 0.8f; r.keytrack = 0.5f; r.vib = 0.25f; r.r = 0.15f; r.gain = 0.6f; }
        { auto& r = add ("Sine Whistle", VA);  r.sh1 = 0; r.noise = 0.02f; r.vib = 0.35f; r.vibDelay = 0.2f; r.a = 0.02f; r.r = 0.25f; r.gain = 0.8f; }
        { auto& r = add ("Flute Air", VA);     r.sh1 = 3; r.noise = 0.12f; r.cut = 2600; r.keytrack = 0.8f; r.vib = 0.2f; r.a = 0.05f; r.r = 0.25f; r.gain = 0.9f; }
        { auto& r = add ("Supersaw Lead", VA); r.sh1 = 1; r.uni = 5; r.spread = 22; r.cut = 6000; r.reso = 0.8f; r.keytrack = 0.3f; r.r = 0.25f; r.gain = 0.7f; }
        { auto& r = add ("Sync Lead", FM);     r.mr = 2.0f; r.idx = 2.6f; r.idxSus = 1.6f; r.idxDec = 0.3f; r.cut = 5000; r.vib = 0.2f; r.r = 0.2f; r.drive = 0.3f; r.gain = 0.8f; }
        { auto& r = add ("Chip Lead", VA);     r.sh1 = 2; r.sh2 = 2; r.mix2 = 0.3f; r.ratio2 = 2.0f; r.vib = 0.3f; r.vibDelay = 0.15f; r.r = 0.1f; r.gain = 0.6f; }
        { auto& r = add ("Smooth Lead", VA);   r.sh1 = 3; r.sh2 = 1; r.mix2 = 0.35f; r.detune = 5; r.cut = 1800; r.keytrack = 0.6f; r.vib = 0.2f; r.a = 0.015f; r.r = 0.3f; }
        // ---------------- SYNTHS
        { auto& r = add ("Juno Poly", VA);     r.sh1 = 1; r.sub = 0.35f; r.cut = 1400; r.reso = 1.0f; r.envAmt = 1.8f; r.envDec = 0.5f; r.keytrack = 0.5f; r.d = 1.5f; r.s = 0.7f; r.r = 0.4f; }
        { auto& r = add ("Brass Stab", VA);    r.sh1 = 1; r.uni = 3; r.spread = 10; r.cut = 600; r.reso = 0.8f; r.envAmt = 3.0f; r.envDec = 0.35f; r.a = 0.03f; r.d = 0.8f; r.s = 0.6f; r.r = 0.2f; r.gain = 0.8f; }
        { auto& r = add ("Analog Strings", VA); r.sh1 = 1; r.uni = 3; r.spread = 14; r.cut = 2200; r.keytrack = 0.4f; r.a = 0.35f; r.s = 1.0f; r.r = 0.9f; r.vib = 0.06f; r.vibDelay = 0.0f; r.gain = 0.8f; }
        { auto& r = add ("Chord Stab", VA);    r.sh1 = 2; r.sh2 = 1; r.mix2 = 0.6f; r.detune = 8; r.cut = 1200; r.reso = 1.2f; r.envAmt = 3.0f; r.envDec = 0.1f; r.d = 0.35f; r.s = 0.0f; r.r = 0.15f; }
        { auto& r = add ("Retro Poly", VA);    r.sh1 = 3; r.sh2 = 1; r.mix2 = 0.5f; r.detune = 7; r.cut = 2000; r.envAmt = 1.2f; r.envDec = 0.4f; r.keytrack = 0.5f; r.d = 1.2f; r.s = 0.5f; r.r = 0.35f; }
        { auto& r = add ("Dark Saw", VA);      r.sh1 = 1; r.uni = 5; r.spread = 30; r.sub = 0.4f; r.cut = 700; r.reso = 0.9f; r.pitchEnv = -1.5f; r.pitchDec = 0.15f; r.r = 0.3f; r.gain = 0.7f; }
        { auto& r = add ("Digital Keys", FM);  r.mr = 1.0f; r.idx = 3.0f; r.idxSus = 0.4f; r.idxDec = 0.25f; r.part2 = 4.0f; r.part2Amp = 0.1f; r.part2Dec = 0.1f; r.d = 1.8f; r.s = 0.2f; r.r = 0.3f; }
        { auto& r = add ("Acid Synth", VA);    r.sh1 = 1; r.cut = 300; r.reso = 4.0f; r.envAmt = 4.0f; r.envDec = 0.2f; r.keytrack = 0.4f; r.d = 0.8f; r.s = 0.6f; r.r = 0.12f; r.drive = 0.4f; r.gain = 0.8f; }
        // ---------------- PADS
        { auto& r = add ("Warm Pad", VA);      r.sh1 = 1; r.uni = 3; r.spread = 12; r.cut = 1200; r.keytrack = 0.4f; r.a = 0.6f; r.r = 1.6f; r.gain = 0.8f; }
        { auto& r = add ("String Pad", VA);    r.sh1 = 1; r.uni = 5; r.spread = 18; r.cut = 2600; r.keytrack = 0.3f; r.a = 0.8f; r.r = 1.8f; r.vib = 0.05f; r.vibDelay = 0.0f; r.gain = 0.75f; }
        { auto& r = add ("Choir Pad", VA);     r.sh1 = 1; r.uni = 3; r.spread = 10; r.vowel = true; r.a = 0.5f; r.r = 1.5f; r.vib = 0.08f; r.vibDelay = 0.2f; r.gain = 1.1f; }
        { auto& r = add ("Glass Pad", FM);     r.mr = 2.0f; r.idx = 0.9f; r.idxSus = 0.6f; r.idxDec = 1.5f; r.part2 = 3.0f; r.part2Amp = 0.15f; r.part2Dec = 4.0f; r.a = 0.7f; r.r = 2.0f; r.trem = 0.1f; r.gain = 0.7f; }
        { auto& r = add ("Dark Pad", VA);      r.sh1 = 3; r.sh2 = 1; r.mix2 = 0.4f; r.detune = 10; r.cut = 500; r.keytrack = 0.3f; r.a = 0.9f; r.r = 2.0f; r.gain = 1.1f; }
        { auto& r = add ("Air Pad", VA);       r.sh1 = 0; r.noise = 0.5f; r.cut = 1.0f; r.reso = 6.0f; r.keytrack = 1.0f; r.a = 1.0f; r.r = 2.2f; r.gain = 0.9f; }
        { auto& r = add ("Sweep Pad", VA);     r.sh1 = 1; r.uni = 3; r.spread = 16; r.cut = 300; r.reso = 1.6f; r.envAmt = 3.0f; r.envDec = 2.5f; r.a = 0.6f; r.r = 1.8f; r.gain = 0.8f; }
        { auto& r = add ("Dream Pad", FM);     r.mr = 3.0f; r.idx = 1.1f; r.idxSus = 0.5f; r.idxDec = 2.0f; r.part2 = 0.5f; r.part2Amp = 0.3f; r.part2Dec = 8.0f; r.a = 0.9f; r.r = 2.4f; r.vib = 0.08f; r.vibDelay = 0.0f; r.gain = 0.7f; }
        return t;
    }();
    return table;
}

// partial ratio / level / relative decay tables for ADD (bells) and ORGAN
struct Partials { int n; float ratio[8]; float amp[8]; float dec[8]; };
const Partials& addTable (int t)
{
    static const Partials tab[9] = {
        { 4, { 1, 2.76f, 5.40f, 8.93f }, { 1, 0.5f, 0.25f, 0.12f }, { 1, 0.6f, 0.4f, 0.3f } },                         // 0 glockenspiel
        { 4, { 1, 3.0f, 4.2f, 6.1f }, { 1, 0.35f, 0.15f, 0.1f }, { 1, 0.5f, 0.35f, 0.25f } },                         // 1 music box
        { 6, { 0.5f, 1, 1.5f, 2.0f, 2.51f, 3.0f }, { 0.5f, 1, 0.6f, 0.4f, 0.3f, 0.15f }, { 1.2f, 1, 0.8f, 0.6f, 0.5f, 0.4f } }, // 2 tubular
        { 3, { 1, 4.0f, 9.9f }, { 1, 0.3f, 0.1f }, { 1, 0.3f, 0.15f } },                                               // 3 marimba
        { 3, { 1, 5.9f, 11.8f }, { 1, 0.25f, 0.08f }, { 1, 0.25f, 0.12f } },                                           // 4 kalimba
        { 5, { 1, 2.0f, 3.01f, 4.0f, 5.02f }, { 1, 0.5f, 0.3f, 0.2f, 0.1f }, { 1, 0.9f, 0.8f, 0.7f, 0.6f } },             // 5 crystal
        { 4, { 1, 2.0f, 3.0f, 4.1f }, { 1, 0.3f, 0.12f, 0.06f }, { 1, 0.5f, 0.3f, 0.2f } },                            // 6 celesta
        { 3, { 1, 4.0f, 10.0f }, { 1, 0.2f, 0.05f }, { 1, 0.6f, 0.3f } },                                              // 7 vibes
        { 4, { 1, 2.0f, 4.6f, 7.2f }, { 1, 0.4f, 0.3f, 0.15f }, { 1, 0.5f, 0.2f, 0.12f } },                            // 8 toy piano
    };
    return tab[std::clamp (t, 0, 8)];
}
const Partials& organTable (int t)
{
    static const Partials tab[2] = {
        { 6, { 0.5f, 1, 2, 3, 4, 6 }, { 0.6f, 1, 0.7f, 0.3f, 0.3f, 0.15f }, {} },         // drawbar 888000-ish
        { 8, { 0.5f, 1, 1.5f, 2, 3, 4, 5, 6 }, { 0.8f, 1, 0.6f, 0.8f, 0.5f, 0.5f, 0.3f, 0.3f }, {} }, // gospel, all out
    };
    return tab[std::clamp (t, 0, 1)];
}

//------------------------------------------------------------------------------
struct Voice : dsp::VoiceBase
{
    double sr = 44100, f = 220;
    float vel = 0.8f, fenv = 1, idxEnv = 1, pitchEnvV = 0, vibRamp = 0, part2Env = 1, glideSemi = 0;
    std::array<double, 8> ph {};
    std::array<float, 8> pAmp {};
    double modPh = 0, subPh = 0, trPh = 0, vibPh = 0;
    dsp::ADSR env;
    dsp::SVF filt, f1, f2;
    dsp::KSString ks;
    dsp::OnePole bodyLP;
    dsp::Rng rng { 7 };
    const Recipe* rc = nullptr;
    int counter = 0, clickN = 0;
    float panL = 1, panR = 1;
    // set per block by the engine
    float attackK = 0, releaseK = 0.5f, toneK = 0.5f, velK = 0.7f;
    int octave = 0;

    void prepare (double s) { sr = s; env.prepare (s); ks.prepare (s); }
    bool active() const { return env.active(); }
    void release() { env.noteOff(); }

    void start (int n, float v)
    {
        const auto& R = *rc;
        f = dsp::mtof (n + 12 * octave);
        vel = 1.0f - velK + velK * v;
        env.set (R.a + attackK * attackK * (R.eng == KS || R.eng == ADD ? 0.25f : 3.0f), R.d, R.s, R.r * std::pow (2.0f, (releaseK - 0.5f) * 5.0f));
        if (! env.active()) { ph.fill (0); modPh = subPh = 0; filt.reset(); f1.reset(); f2.reset(); }
        for (size_t k = 0; k < ph.size(); ++k) ph[k] = rng.uni() * (R.eng == VA ? 1.0 : 0.0);
        env.noteOn();
        fenv = 1; idxEnv = 1; part2Env = 1; pitchEnvV = R.pitchEnv; vibRamp = 0; counter = 0;
        clickN = R.eng == ORGAN ? (int) (sr * 0.004) : 0;
        if (R.eng == KS) ks.pluck (f, std::min (0.98f, R.bright * (0.6f + 0.5f * vel)), R.ksDecay * std::pow (2.0f, (releaseK - 0.5f) * 2.0f), rng, 0.13f, R.bright);
        if (R.eng == ADD) { const auto& T = addTable (R.table); for (int k = 0; k < T.n; ++k) pAmp[(size_t) k] = T.amp[k]; }
        const float pan = std::clamp ((n - 60) / 48.0f, -0.5f, 0.5f);
        panL = 1.0f - pan; panR = 1.0f + pan;
    }

    void render (float* L, float* R_, int n, const float*)
    {
        const auto& R = *rc;
        const float toneOct = (toneK - 0.5f) * 4.0f;
        const float kt = (float) std::pow (f / 261.63, R.keytrack);
        const float fdec = (float) std::exp (-1.0 / (std::max (0.01f, R.envDec) * sr));
        const float idec = (float) std::exp (-1.0 / (std::max (0.01f, R.idxDec) * sr));
        const float p2dec = (float) std::exp (-1.0 / (std::max (0.01f, R.part2Dec) * sr));
        const float pdec = (float) std::exp (-1.0 / (std::max (0.005f, R.pitchDec) * sr));
        const double vibInc = 5.6 / sr, trInc = 4.5 / sr;
        const auto& AT = addTable (R.table);
        const auto& OT = organTable (R.table);
        std::array<float, 8> adec {};
        if (R.eng == ADD)
            for (int k = 0; k < AT.n; ++k)
            {
                const double T = std::max (0.05, (double) R.d * AT.dec[k] * std::pow (2.0, (releaseK - 0.5) * 2.0) * std::pow (440.0 / std::max (110.0, f), 0.3));
                adec[(size_t) k] = (float) std::exp (-6.91 / (T * sr));
            }
        for (int i = 0; i < n; ++i)
        {
            // pitch: vibrato (delayed), pitch envelope
            vibRamp = std::min (1.0f, vibRamp + (float) (1.0 / (std::max (0.01f, R.vibDelay + 0.05f) * sr)));
            vibPh += vibInc; if (vibPh >= 1) vibPh -= 1;
            pitchEnvV *= pdec;
            const double semis = R.vib * vibRamp * std::sin (dsp::TWO_PI * vibPh) + pitchEnvV;
            const double fr = f * std::pow (2.0, semis / 12.0);
            const float e = env.next();
            float x = 0;
            switch (R.eng)
            {
                case VA:
                {
                    if (R.uni > 1)
                    {
                        for (int u = 0; u < R.uni && u < 8; ++u)
                        {
                            const double c = (R.uni == 1 ? 0.0 : ((double) u / (R.uni - 1) - 0.5) * 2.0) * R.spread;
                            const double fu = fr * std::pow (2.0, c / 1200.0);
                            ph[(size_t) u] += fu / sr; if (ph[(size_t) u] >= 1) ph[(size_t) u] -= 1;
                            const double t = ph[(size_t) u];
                            float v = R.sh1 == 0 ? (float) std::sin (dsp::TWO_PI * t) : R.sh1 == 3 ? (float) (t < 0.5 ? 4 * t - 1 : 3 - 4 * t)
                                    : R.sh1 == 2 ? (t < 0.5 ? 1.0f : -1.0f) : (float) (2 * t - 1) - dsp::polyBlep (t, fu / sr);
                            x += v;
                        }
                        x /= std::sqrt ((float) R.uni);
                    }
                    else
                    {
                        auto osc = [&] (size_t k, double fq, int sh)
                        {
                            const double dt = std::min (fq / sr, 0.49);
                            ph[k] += dt; if (ph[k] >= 1) ph[k] -= 1;
                            const double t = ph[k];
                            switch (sh)
                            {
                                case 0: return (float) std::sin (dsp::TWO_PI * t);
                                case 2: { float v = t < 0.5 ? 1.0f : -1.0f; v += dsp::polyBlep (t, dt); v -= dsp::polyBlep (std::fmod (t + 0.5, 1.0), dt); return v; }
                                case 3: return (float) (t < 0.5 ? 4 * t - 1 : 3 - 4 * t);
                                default: return (float) (2 * t - 1) - dsp::polyBlep (t, dt);
                            }
                        };
                        x = osc (0, fr, R.sh1);
                        if (R.mix2 > 0) x = x * (1.0f - R.mix2 * 0.5f) + osc (1, fr * R.ratio2 * std::pow (2.0, R.detune / 1200.0), R.sh2) * R.mix2;
                    }
                    if (R.sub > 0) { subPh += fr * 0.5 / sr; if (subPh >= 1) subPh -= 1; x += (float) std::sin (dsp::TWO_PI * subPh) * R.sub; }
                    if (R.noise > 0) x += rng.bi() * R.noise;
                    break;
                }
                case FM:
                {
                    idxEnv *= idec; part2Env *= p2dec;
                    const float idx = (R.idxSus + (R.idx - R.idxSus) * idxEnv) * (0.6f + 0.6f * vel);
                    modPh += fr * R.mr / sr; if (modPh >= 1) modPh -= 1;
                    ph[0] += fr / sr; if (ph[0] >= 1) ph[0] -= 1;
                    x = (float) std::sin (dsp::TWO_PI * ph[0] + idx * std::sin (dsp::TWO_PI * modPh));
                    if (R.part2Amp > 0)
                    {
                        ph[1] += fr * R.part2 / sr; if (ph[1] >= 1) ph[1] -= 1;
                        x += (float) std::sin (dsp::TWO_PI * ph[1]) * R.part2Amp * part2Env;
                    }
                    break;
                }
                case KS:
                {
                    x = ks.process() * 1.6f;
                    if (R.body > 0) x = x * (1.0f - R.body) + bodyLP.lp (x) * R.body * 2.0f;
                    break;
                }
                case ADD:
                {
                    for (int k = 0; k < AT.n; ++k)
                    {
                        ph[(size_t) k] += fr * AT.ratio[k] / sr; if (ph[(size_t) k] >= 1) ph[(size_t) k] -= 1;
                        pAmp[(size_t) k] *= adec[(size_t) k];
                        if (fr * AT.ratio[k] < sr * 0.45) x += (float) std::sin (dsp::TWO_PI * ph[(size_t) k]) * pAmp[(size_t) k];
                    }
                    x *= 0.7f;
                    break;
                }
                case ORGAN:
                {
                    for (int k = 0; k < OT.n; ++k)
                    {
                        ph[(size_t) k] += fr * OT.ratio[k] / sr; if (ph[(size_t) k] >= 1) ph[(size_t) k] -= 1;
                        if (fr * OT.ratio[k] < sr * 0.45) x += (float) std::sin (dsp::TWO_PI * ph[(size_t) k]) * OT.amp[k];
                    }
                    x *= 0.3f;
                    if (clickN > 0) { x += rng.bi() * 0.15f * vel; --clickN; }
                    break;
                }
                default: break;
            }
            // tremolo
            if (R.trem > 0) { trPh += trInc; if (trPh >= 1) trPh -= 1; x *= 1.0f - R.trem * 0.5f * (1.0f + (float) std::sin (dsp::TWO_PI * trPh)); }
            // filter (cutoff updated every 16 samples)
            fenv *= fdec;
            if ((counter++ & 15) == 0)
            {
                double fc = (R.eng == VA && R.cut <= 2.0f ? fr * 2.0 * R.cut : R.cut * kt)
                          * std::pow (2.0, R.envAmt * fenv + toneOct + R.velBright * (vel - 0.7f) * 2.0);
                filt.set (std::min (fc, sr * 0.45), R.reso, sr);
                if (R.vowel) { f1.set (700.0 * std::pow (2.0, toneOct * 0.25), 6.0, sr); f2.set (1150.0 * std::pow (2.0, toneOct * 0.25), 7.0, sr); }
            }
            if (R.vowel) { f1.process (x); f2.process (x); x = f1.bp * 0.6f + f2.bp * 0.45f + x * 0.05f; }
            else if (R.eng == VA || R.cut < 17000.0f || std::fabs (toneOct) > 0.05f) x = filt.process (x);
            if (R.drive > 0) x = std::tanh (x * (1.0f + R.drive * 4.0f)) / (1.0f + R.drive);
            const float out = x * e * vel * R.gain * 0.22f;
            L[i] += out * panL; R_[i] += out * panR;
        }
    }
};

//------------------------------------------------------------------------------
class AurumEngine : public Engine, public AurumApi
{
public:
    AurumEngine() { for (auto& q : queue) q.store (0); }
    void prepare (double s, int) override
    {
        sr = s; pool.prepare (s);
        verb.prepare (s); chorus.prepare (s);
        dl.prepare ((int) (s * 2.1)); dr.prepare ((int) (s * 2.1));
    }
    void reset() override { pool.allOff(); verb.reset(); chorus.reset(); dl.reset(); dr.reset(); }
    double tailSeconds() const override { return 6.0; }

    void previewNote (int note, bool on, float v) override
    {
        const int w = qWrite.load();
        queue[(size_t) (w & 63)].store ((on ? 0x10000 : 0) | (std::clamp ((int) (v * 127), 1, 127) << 8) | (note & 0x7f));
        qWrite.store (w + 1);
    }
    float outputLevel() const override { return level.load(); }
    int activeVoices() const override { return voicesNow.load(); }

    void process (float* L, float* R, int n, const float* p, const MidiEvent* ev, int nev, const Transport& t) override
    {
        const int soundIdx = std::clamp (pint (p, SOUND), 0, 47);
        const Recipe* rc = &sounds()[(size_t) soundIdx];
        if (rc != lastRecipe)
        {
            // new sound: let old notes finish with their own sound only if they are releasing; simplest is to swap all
            for (auto& v : pool.voices) v.rc = rc;
            lastRecipe = rc;
        }
        for (auto& v : pool.voices)
        {
            v.rc = rc; v.attackK = pv (p, ATTACK); v.releaseK = pv (p, RELEASE); v.toneK = pv (p, TONE);
            v.velK = pv (p, VELOCITY); v.octave = pint (p, OCTAVE);
        }
        // on-screen keyboard notes
        while (qRead != qWrite.load())
        {
            const int m = queue[(size_t) (qRead & 63)].load(); ++qRead;
            if (m & 0x10000) pool.noteOn (m & 0x7f, ((m >> 8) & 0x7f) / 127.0f);
            else pool.noteOff (m & 0x7f, sustain);
        }
        runBlock (n, ev, nev,
            [&] (const MidiEvent& e)
            {
                if (e.type == MidiEvent::NoteOn) pool.noteOn (e.note, e.value);
                else if (e.type == MidiEvent::NoteOff) pool.noteOff (e.note, sustain);
                else if (e.type == MidiEvent::CC && e.note == 64) { sustain = e.value >= 0.5f; if (! sustain) pool.pedalUp(); }
                else if (e.type == MidiEvent::AllOff) pool.allOff();
            },
            [&] (int start, int count) { pool.render (L + start, R + start, count, p); });
        voicesNow.store (pool.activeCount());

        // ---- effects: tone shelf -> phaser -> chorus -> delay -> space
        const float tone = pv (p, TONE);
        shelfL.highShelf (3000, (tone - 0.5f) * 10.0f, sr); shelfR.copyCoeffsFrom (shelfL);
        const bool phOn = pbool (p, PHASER_ON), chOn = pbool (p, CHORUS_ON), dlOn = pbool (p, DELAY_ON);
        const float phA = pv (p, PHASER), chA = pv (p, CHORUS), dlA = pv (p, DELAY), fb = pv (p, DELAY_FB) * 0.85f, space = pv (p, SPACE);
        static const float divs[6] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };   // 1/16 1/8 1/8D 1/4 1/4D 1/2
        const double beat = 60.0 / std::max (40.0, t.bpm > 0 ? t.bpm : 120.0);
        const float dSamp = (float) (divs[std::clamp (pint (p, DELAY_TIME), 0, 5)] * beat * sr);
        verb.setParams (0.45f + space * 0.5f, 1.2f + space * 4.5f, 7500.0f - space * 2500.0f, 0.02f, 0.5f, false);
        phLfo.set (0.3 + phA * 0.6, sr);
        dlLP.setLP (5500, sr); drLP.a = dlLP.a;
        const float vol = dsp::dbToGain (pv (p, VOLUME));
        float peak = 0;
        for (int i = 0; i < n; ++i)
        {
            float l = shelfL.process (L[i]), r = shelfR.process (R[i]);
            if (phOn)
            {
                const float m = 0.5f + 0.5f * phLfo.sine();
                const float c = -0.15f - 0.8f * m;
                float xl = l + phFbL * 0.5f * phA, xr = r + phFbR * 0.5f * phA;
                for (int k = 0; k < 6; ++k)
                {
                    const float yl = c * xl + apl[(size_t) k] - c * apyl[(size_t) k]; apl[(size_t) k] = xl; apyl[(size_t) k] = yl; xl = yl;
                    const float yr = c * xr + apr[(size_t) k] - c * apyr[(size_t) k]; apr[(size_t) k] = xr; apyr[(size_t) k] = yr; xr = yr;
                }
                phFbL = xl; phFbR = xr;
                l = l * (1.0f - 0.4f * phA) + xl * phA * 0.8f; r = r * (1.0f - 0.4f * phA) + xr * phA * 0.8f;
            }
            if (chOn) chorus.process (l, r, 9.0f, 3.5f + chA * 2.5f, 0.45f + chA * 0.5f, 0.1f, 0.35f + chA * 0.65f);
            if (dlOn)
            {
                const float el = dlLP.lp (dl.read (dSamp)), er = drLP.lp (dr.read (dSamp));
                dl.push (l + er * fb);          // ping-pong
                dr.push (r * 0.6f + el * fb);
                l += el * dlA; r += er * dlA;
            }
            if (space > 0.001f) { float vl, vr; verb.process (l, r, vl, vr); l = l * (1.0f - space * 0.3f) + vl * space * 0.9f; r = r * (1.0f - space * 0.3f) + vr * space * 0.9f; }
            l *= vol; r *= vol;
            l = std::tanh (l * 0.9f) / 0.9f; r = std::tanh (r * 0.9f) / 0.9f;
            L[i] = l; R[i] = r;
            peak = std::max (peak, std::max (std::fabs (l), std::fabs (r)));
        }
        const float lv = level.load();
        level.store (std::max (std::min (1.0f, peak), lv * 0.85f));
    }

private:
    double sr = 44100;
    dsp::VoicePool<Voice, 16> pool;
    const Recipe* lastRecipe = nullptr;
    dsp::FDNReverb verb;
    dsp::Chorus chorus;
    dsp::DelayLine dl, dr;
    dsp::OnePole dlLP, drLP;
    dsp::Biquad shelfL, shelfR;
    dsp::LFO phLfo;
    std::array<float, 6> apl {}, apr {}, apyl {}, apyr {};
    float phFbL = 0, phFbR = 0;
    bool sustain = false;
    std::array<std::atomic<int>, 64> queue;
    std::atomic<int> qWrite { 0 };
    int qRead = 0;
    std::atomic<float> level { 0.0f };
    std::atomic<int> voicesNow { 0 };
};

PluginDef makeDef()
{
    PluginDef d;
    d.name = "Aurum";
    d.tagline = "48 golden sounds - keys, bells, plucks, leads, synths, pads";
    d.isSynth = true;
    d.accent = 0xfff0c766; d.accent2 = 0xffb9852a; d.background = 0xff121114;
    std::vector<std::string> names; for (auto& r : sounds()) names.push_back (r.name);
    d.params.resize (NUM);
    d.params[SOUND]      = choice ("sound", "Sound", names, 0);
    d.params[ATTACK]     = pct ("attack", "Attack", 0.0f);
    d.params[RELEASE]    = pct ("release", "Release", 0.5f);
    d.params[TONE]       = pct ("tone", "Tone", 0.5f);
    d.params[SPACE]      = pct ("space", "Space", 0.25f);
    d.params[DELAY_ON]   = toggle ("delayon", "Delay", false);
    d.params[DELAY]      = pct ("delay", "Delay Mix", 0.3f);
    d.params[DELAY_TIME] = choice ("delaytime", "Delay Time", { "1/16", "1/8", "1/8 dot", "1/4", "1/4 dot", "1/2" }, 2);
    d.params[DELAY_FB]   = pct ("delayfb", "Feedback", 0.4f);
    d.params[CHORUS_ON]  = toggle ("choruson", "Chorus", false);
    d.params[CHORUS]     = pct ("chorus", "Chorus Amt", 0.5f);
    d.params[PHASER_ON]  = toggle ("phaseron", "Phaser", false);
    d.params[PHASER]     = pct ("phaser", "Phaser Amt", 0.5f);
    d.params[OCTAVE]     = integer ("octave", "Octave", -2, 2, 0);
    d.params[VELOCITY]   = pct ("velocity", "Velocity", 0.7f);
    d.params[VOLUME]     = flt ("volume", "Volume", -24.0f, 6.0f, 0.0f, "dB");
    d.presets = {
        { "Velvet EP",         { { "sound", 0 } } },
        { "Night Bells",       { { "sound", 8 }, { "space", 0.55f }, { "delayon", 1 }, { "delay", 0.25f } } },
        { "Music Box Dream",   { { "sound", 9 }, { "space", 0.6f }, { "choruson", 1 }, { "tone", 0.6f } } },
        { "Trap Pluck",        { { "sound", 20 }, { "space", 0.35f }, { "delayon", 1 }, { "delay", 0.3f }, { "delaytime", 2 } } },
        { "Dark Lead",         { { "sound", 24 }, { "tone", 0.35f }, { "space", 0.3f }, { "phaseron", 1 } } },
        { "Juno Chords",       { { "sound", 32 }, { "choruson", 1 }, { "chorus", 0.7f }, { "space", 0.3f } } },
        { "Lush Pad",          { { "sound", 41 }, { "space", 0.7f }, { "choruson", 1 }, { "attack", 0.2f } } },
        { "Lofi Keys Tape",    { { "sound", 2 }, { "tone", 0.35f }, { "choruson", 1 }, { "chorus", 0.4f }, { "space", 0.35f } } },
        { "Harp Echoes",       { { "sound", 17 }, { "delayon", 1 }, { "delay", 0.35f }, { "delayfb", 0.55f }, { "space", 0.45f } } },
        { "Phased Organ",      { { "sound", 7 }, { "phaseron", 1 }, { "phaser", 0.7f }, { "space", 0.25f } } },
    };
    d.makeEngine = [] { return std::make_unique<AurumEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
