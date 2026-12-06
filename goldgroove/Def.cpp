// GOLD GROOVE - a house & garage drum loop generator.
// Endless new loops per genre (House, Deep, Tech, UK Garage, Speed Garage, Bassline, Afro, UKG Breaks,
// Trap, Hip Hop, R&B, Soul, Gospel),
// a step grid you can edit, LEARN GROOVE (drop a drum loop - its rhythm and swing are copied and adapted),
// a swing engine (swing, grid, groove presets, nudge, humanize), 4 built-in kits or your own samples per
// lane, and drag-out WAV loops, stems and MIDI.
// (Workflow inspired by drum loop generators such as Izo's Drum Boys; original implementation and
// original synthesized kits.)
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "../../../goldgroove/GrooveApi.h"
#include <atomic>
#include <array>
#include <mutex>
#include <memory>
#include <deque>

using namespace suite;

namespace
{
constexpr int L8 = kGrooveLanes;
enum Lane { KICK, CLAP, SNARE, HAT, OHAT, SHAKER, PERC, RIM };
enum P { GENRE, SOURCE, BARS, COMPLEXITY, ENERGY, FILLS, KIT, SWING, SWING_GRID, GROOVE, HUMANIZE, ROOM, GLUE, VOLUME, LANE_BASE };
enum LaneKind { K_LVL, K_PITCH, K_DECAY, K_PAN, K_NUDGE, K_MUTE, K_SOLO, K_NUM };
constexpr int NUM = LANE_BASE + K_NUM * L8;
inline int lp (int kind, int lane) { return LANE_BASE + kind * L8 + lane; }

const char* kGenres[] = { "House", "Deep House", "Tech House", "UK Garage", "Speed Garage", "Bassline", "Afro House", "UKG Breaks",
                          "Trap", "Hip Hop", "R&B", "Soul", "Gospel" };
constexpr int kNumGenres = 13;
enum { G_TRAP = 8, G_HIPHOP = 9, G_RNB = 10, G_SOUL = 11, G_GOSPEL = 12 };
const char* kKits[] = { "Gold 909", "Garage Shine", "Deep Warm", "Raw Club", "Trap 808", "Dusty" };
constexpr int kNumKits = 6;
const char* kGrooves[] = { "None", "2-Step Shuffle", "Lazy Snare", "Pushed Hats", "Drunk", "Tight Club", "MPC Feel" };
constexpr int kNumGrooves = 7;

// 16-step templates: '.' = never, '1'..'9' = chance (9 = always)
const char* kTpl[kNumGenres][L8] = {
    // House
    { "9...9...9...9...", "....9.......9...", "...........2...1", "2.9.2.9.2.9.2.9.", "..3...3...3...3.", "5353535353535353", "...3..4...3...5.", "..2....3.2....3." },
    // Deep House
    { "9...9...9...9...", "....9.......9...", "..1.......1.....", "..9...9...9...9.", "..2...2...2...2.", "6464646464646464", "3..2..3...3..2..", "...4..2....4.2.." },
    // Tech House
    { "9...9...9...9...", "....9.......9...", ".........1....2.", "7797779777977797", "..4...4...4...4.", "3.3.3.3.3.3.3.3.", "..5..4..5...4.3.", ".3...3.5..3...4." },
    // UK Garage (2-step)
    { "9.....3..29..2..", "....9.......9...", "..2...3.1..2..43", "3.9.3.9.3.9.3.9.", "......4.......4.", "7575757575757575", "...4.3.....4..3.", ".4..3..4.3..4..." },
    // Speed Garage
    { "9...9...9...9...", "....9.......9...", "......2.....3.43", "3.3.3.3.3.3.3.3.", "..9...9...9...9.", "4444444444444444", "...3...4..3...3.", "..3...3...3...3." },
    // Bassline
    { "9...9...9...9...", "....9.......9...", "..........2...3.", "5.9.5.9.5.9.5.9.", "......3.......4.", "6.6.6.6.6.6.6.6.", ".3..3..3..3..3..", "...3...3...3..4." },
    // Afro House
    { "9...9...9...9...", "............7...", "........2.......", "..7...7...7...7.", "......3.......3.", "8686868686868686", "9..6..9...9.6..5", "..6..5...6..5..." },
    // UKG Breaks
    { "9.........9..3..", "....5.......5...", "....9..3.2..9..4", "7797779777977797", "..........3.....", "5.5.5.5.5.5.5.5.", "..3.....3....3..", ".3....3....3...." },
    // Trap (half-time: clap on beat 3, rolling hats)
    { "9..2..6...7..3..", "........9.......", "........4.....2.", "9797979797979797", "......3.......3.", "2...2...2...2...", "...3......3.....", ".......2.......3" },
    // Hip Hop (boom bap)
    { "9......6.38.....", "....3.......3...", "....9.......9...", "9.7.9.7.9.7.9.7.", "..............3.", "1.1.1.1.1.1.1.1.", "......3......3..", "...2......2....2" },
    // R&B
    { "9.....6...5..3..", "....9.......9...", "..2...2.3..2..3.", "7353735373537353", "......3.......4.", "5.5.5.5.5.5.5.5.", "..3.....4......3", "...4..3....4..3." },
    // Soul
    { "9.......7.5.....", "....3.......3...", "..2.9..2.3..9.2.", "9.7.9.7.9.7.9.7.", "......4.......4.", "....9.......9...", "3.....3...3.....", "..2.....2......." },
    // Gospel
    { "9.....4.6.7.....", "....9.......9...", "....9..3....9.33", "9797979797979797", "..3.......3.....", "6.6.6.6.6.6.6.6.", "...3.......3....", "..3...3...3...3." },
};


//------------------------------------------------------------------------------ sounds
struct Sound
{
    std::vector<float> L, R;
    double rate = 48000;
    std::string name;
    std::vector<float> peaks;
    int len() const { return (int) L.size(); }
};

void makePeaks (Sound& s, int bins = 120)
{
    s.peaks.assign ((size_t) bins, 0.0f);
    const int n = s.len(); if (n == 0) return;
    float mx = 1e-6f;
    for (int i = 0; i < n; ++i) mx = std::max (mx, std::max (std::fabs (s.L[(size_t) i]), std::fabs (s.R[(size_t) i])));
    for (int k = 0; k < bins; ++k)
    {
        const int a = (int) ((long long) n * k / bins), e = std::max (a + 1, (int) ((long long) n * (k + 1) / bins));
        float m = 0;
        for (int i = a; i < e && i < n; ++i) m = std::max (m, std::max (std::fabs (s.L[(size_t) i]), std::fabs (s.R[(size_t) i])));
        s.peaks[(size_t) k] = m / mx;
    }
}
void normalise (Sound& s, float target)
{
    float mx = 1e-6f;
    for (size_t i = 0; i < s.L.size(); ++i) mx = std::max (mx, std::max (std::fabs (s.L[i]), std::fabs (s.R[i])));
    const float g = target / mx;
    for (size_t i = 0; i < s.L.size(); ++i) { s.L[i] *= g; s.R[i] *= g; }
}

Sound synthDrum (int kit, int lane)
{
    Sound s; s.rate = 48000; s.name = std::string (kKits[kit]) + " " + grooveLaneName (lane);
    const double sr = s.rate;
    dsp::Rng rng (777u + (uint32_t) (kit * 31 + lane * 7));
    double secs = 0.5;
    switch (lane) { case KICK: secs = kit == 4 ? 1.6 : 0.7; break; case CLAP: secs = 0.5; break; case SNARE: secs = 0.4; break; case HAT: secs = 0.15; break;
                    case OHAT: secs = 0.7; break; case SHAKER: secs = 0.2; break; case PERC: secs = 0.45; break; default: secs = 0.12; break; }
    const int n = (int) (secs * sr);
    s.L.assign ((size_t) n, 0.0f); s.R.assign ((size_t) n, 0.0f);
    // per-kit flavour
    const float kickF[kNumKits] = { 52, 56, 47, 54, 44, 58 }, kickSweep[kNumKits] = { 4.0f, 3.0f, 2.6f, 5.0f, 2.2f, 3.5f }, kickDec[kNumKits] = { 0.38f, 0.30f, 0.50f, 0.32f, 1.1f, 0.28f }, kickDrive[kNumKits] = { 0.4f, 0.25f, 0.15f, 0.9f, 0.3f, 0.6f };
    const float clapBp[kNumKits] = { 1150, 1400, 1000, 1250, 1300, 1000 }, clapTail[kNumKits] = { 0.16f, 0.12f, 0.22f, 0.14f, 0.18f, 0.10f };
    const float snTone[kNumKits] = { 190, 220, 175, 205, 200, 180 }, snNoise[kNumKits] = { 0.7f, 0.8f, 0.55f, 0.9f, 0.85f, 0.75f };
    const float hatHp[kNumKits] = { 7500, 8500, 6500, 8000, 9000, 6000 }, hatDec[kNumKits] = { 0.045f, 0.035f, 0.06f, 0.04f, 0.03f, 0.05f }, ohDec[kNumKits] = { 0.32f, 0.26f, 0.42f, 0.30f, 0.25f, 0.35f };
    const float percF[kNumKits] = { 340, 520, 260, 800, 650, 300 };
    static const double metal[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
    dsp::SVF f1, f2;
    dsp::Biquad hp1, hp2;
    std::array<double, 6> mph {};
    double ph = 0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        float x = 0;
        switch (lane)
        {
            case KICK:
            {
                const double f = kickF[kit] * (1.0 + kickSweep[kit] * std::exp (-t / 0.035));
                ph += f / sr; ph -= std::floor (ph);
                x = (float) std::sin (dsp::TWO_PI * ph) * (float) std::exp (-t / kickDec[kit]);
                if (t < 0.004) x += rng.bi() * 0.35f * (float) (1.0 - t / 0.004);
                x = std::tanh (x * (1.0f + kickDrive[kit] * 3.0f)) / std::tanh (1.0f + kickDrive[kit] * 3.0f);
                x *= (float) std::min (1.0, t / 0.0008);
                break;
            }
            case CLAP:
            {
                if (i == 0) f1.set (clapBp[kit], 1.6, sr);
                const float nz = rng.bi();
                f1.process (nz);
                double env = 0;
                for (int k = 0; k < 3; ++k) { const double tk = t - k * 0.0105; if (tk >= 0) env = std::max (env, std::exp (-tk / 0.006)); }
                const double tl = t - 0.021; if (tl >= 0) env = std::max (env, 0.8 * std::exp (-tl / clapTail[kit]));
                x = f1.bp * (float) env * 2.2f;
                break;
            }
            case SNARE:
            {
                if (i == 0) { f1.set (3500, 0.7, sr); }
                ph += snTone[kit] * (1.0 + 0.4 * std::exp (-t / 0.01)) / sr; ph -= std::floor (ph);
                const float tone = (float) std::sin (dsp::TWO_PI * ph) * (float) std::exp (-t / 0.06);
                f1.process (rng.bi());
                const float nz = (f1.bp + f1.hp * 0.4f) * (float) std::exp (-t / 0.13);
                x = tone * (1.0f - snNoise[kit] * 0.5f) + nz * snNoise[kit] * 1.4f;
                x *= (float) std::min (1.0, t / 0.0006);
                break;
            }
            case HAT: case OHAT:
            {
                if (i == 0) { hp1.highpass (hatHp[kit], 0.7, sr); hp2.highpass (hatHp[kit], 0.7, sr); f1.set (10000, 1.2, sr); }
                float m = 0;
                for (int k = 0; k < 6; ++k) { mph[(size_t) k] += metal[k] * 1.4 / sr; mph[(size_t) k] -= std::floor (mph[(size_t) k]); m += mph[(size_t) k] < 0.5 ? 1.0f : -1.0f; }
                const float src = m * 0.12f + rng.bi() * (kit == 2 ? 0.8f : 0.55f);
                f1.process (src);
                float y = hp2.process (hp1.process (f1.bp + src * 0.3f));
                const double dec = lane == HAT ? hatDec[kit] : ohDec[kit];
                x = y * (float) std::exp (-t / dec) * (float) std::min (1.0, t / 0.0005) * 2.0f;
                break;
            }
            case SHAKER:
            {
                if (i == 0) { f1.set (kit == 1 ? 9000 : 7000, 0.9, sr); hp1.highpass (4500, 0.7, sr); }
                f1.process (rng.bi());
                const double env = std::min (1.0, t / 0.009) * std::exp (-std::max (0.0, t - 0.009) / 0.045);
                x = hp1.process (f1.bp) * (float) env * 2.0f;
                break;
            }
            case PERC:
            {
                const double f = percF[kit] * (1.0 + 0.25 * std::exp (-t / 0.02));
                ph += f / sr; ph -= std::floor (ph);
                if (kit == 3) // cowbell-ish
                {
                    mph[0] += 587.0 / sr; mph[0] -= std::floor (mph[0]); mph[1] += 845.0 / sr; mph[1] -= std::floor (mph[1]);
                    if (i == 0) f1.set (900, 2.0, sr);
                    f1.process ((mph[0] < 0.5 ? 1.0f : -1.0f) + (mph[1] < 0.5 ? 1.0f : -1.0f));
                    x = f1.bp * (float) std::exp (-t / 0.09) * 1.2f;
                }
                else
                {
                    x = (float) std::sin (dsp::TWO_PI * ph) * (float) std::exp (-t / (kit == 1 ? 0.07 : 0.14));
                    x += rng.bi() * 0.25f * (float) std::exp (-t / 0.004);
                }
                x *= (float) std::min (1.0, t / 0.0006);
                break;
            }
            case RIM: default:
            {
                if (i == 0) f1.set (kit == 2 ? 1500 : 1900, 4.0, sr);
                ph += 1700.0 / sr; ph -= std::floor (ph);
                const float nz = rng.bi() * (float) std::exp (-t / 0.003);
                f1.process (nz + (float) std::sin (dsp::TWO_PI * ph) * 0.3f);
                x = f1.bp * (float) std::exp (-t / 0.025) * 3.0f;
                break;
            }
        }
        s.L[(size_t) i] = x;
    }
    // a touch of stereo for hats / shakers / percs, mono for kick / snare / clap
    if (lane == HAT || lane == OHAT || lane == SHAKER || lane == PERC)
    {
        const int d = (int) (sr * 0.0004);
        for (int i = n - 1; i >= 0; --i) s.R[(size_t) i] = i >= d ? s.L[(size_t) (i - d)] : 0.0f;
    }
    else s.R = s.L;
    if (kit == 5)   // "Dusty": darker and a little crunchy, like an old sampler
    {
        dsp::OnePole lpL, lpR; lpL.setLP (7000, sr); lpR.setLP (7000, sr);
        float mx = 1e-6f; for (int i = 0; i < n; ++i) mx = std::max (mx, std::fabs (s.L[(size_t) i]));
        const float q = mx / 512.0f;
        for (int i = 0; i < n; ++i)
        {
            s.L[(size_t) i] = std::round (lpL.lp (s.L[(size_t) i]) / q) * q;
            s.R[(size_t) i] = std::round (lpR.lp (s.R[(size_t) i]) / q) * q;
        }
    }
    for (int i = 0; i < 300 && i < n; ++i) { const float g = (float) i / 300.0f; s.L[(size_t) (n - 1 - i)] *= g; s.R[(size_t) (n - 1 - i)] *= g; }
    const float target[L8] = { 0.95f, 0.7f, 0.7f, 0.45f, 0.42f, 0.35f, 0.55f, 0.5f };
    normalise (s, target[lane]);
    makePeaks (s);
    return s;
}

const std::array<std::array<Sound, L8>, kNumKits>& kits()
{
    static const auto all = []
    {
        std::array<std::array<Sound, L8>, kNumKits> a;
        for (int k = 0; k < kNumKits; ++k) for (int l = 0; l < L8; ++l) a[(size_t) k][(size_t) l] = synthDrum (k, l);
        return a;
    }();
    return all;
}

//------------------------------------------------------------------------------ base64 for saving samples
const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
std::string b64enc (const std::vector<uint8_t>& in)
{
    std::string out; out.reserve ((in.size() + 2) / 3 * 4);
    for (size_t i = 0; i < in.size(); i += 3)
    {
        uint32_t v = (uint32_t) in[i] << 16;
        if (i + 1 < in.size()) v |= (uint32_t) in[i + 1] << 8;
        if (i + 2 < in.size()) v |= in[i + 2];
        out += kB64[(v >> 18) & 63]; out += kB64[(v >> 12) & 63];
        out += i + 1 < in.size() ? kB64[(v >> 6) & 63] : '=';
        out += i + 2 < in.size() ? kB64[v & 63] : '=';
    }
    return out;
}
std::vector<uint8_t> b64dec (const std::string& s)
{
    int T[256]; for (auto& t : T) t = -1;
    for (int i = 0; i < 64; ++i) T[(unsigned char) kB64[i]] = i;
    std::vector<uint8_t> out; out.reserve (s.size() * 3 / 4);
    uint32_t v = 0; int bits = 0;
    for (unsigned char c : s)
    {
        if (T[c] < 0) continue;
        v = (v << 6) | (uint32_t) T[c]; bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back ((uint8_t) ((v >> bits) & 0xff)); }
    }
    return out;
}

//------------------------------------------------------------------------------ timing
struct Timing
{
    float swing = 0.5f; int grid = 0;   // 0 = 1/16, 1 = 1/8
    int groove = 0;
    std::array<float, L8> nudgeSteps {};  // lane nudge, in steps (from ms at the current tempo)
};

// where step s (with offset) lands, in steps, after swing
double warp (double pos, const Timing& tm)
{
    const double pair = tm.grid == 0 ? 2.0 : 4.0;
    const double base = std::floor (pos / pair) * pair, f = pos - base, mid = pair * tm.swing;
    const double w = f < pair * 0.5 ? f / (pair * 0.5) * mid : mid + (f - pair * 0.5) / (pair * 0.5) * (pair - mid);
    return base + w;
}

// groove preset: per lane offset (in steps) and velocity accent per 16th position
void grooveShape (int groove, int lane, int step, double& offset, float& velMul)
{
    offset = 0; velMul = 1;
    const int q = step & 3;
    switch (groove)
    {
        case 1: // 2-step shuffle
            if (lane == SNARE || lane == CLAP) offset = 0.06;
            if (lane == HAT || lane == SHAKER) velMul = q == 2 ? 1.0f : q == 0 ? 0.8f : 0.62f;
            break;
        case 2: // lazy snare
            if (lane == SNARE || lane == CLAP || lane == RIM) offset = 0.12;
            break;
        case 3: // pushed hats
            if (lane == HAT || lane == OHAT || lane == SHAKER) offset = -0.07;
            break;
        case 4: // drunk
        {
            static const double dr[16] = { 0, .05, -.04, .09, .02, -.06, .07, .03, -.02, .08, -.05, .04, .06, -.03, .02, .1 };
            offset = dr[step & 15] * (lane == KICK ? 0.3 : 1.0);
            break;
        }
        case 5: // tight club
            if (lane == HAT || lane == SHAKER) velMul = q == 2 ? 1.0f : 0.7f;
            break;
        case 6: // MPC feel
            if (lane != KICK) offset = (step & 1) ? 0.03 : 0.0;
            velMul = q == 0 ? 1.0f : q == 2 ? 0.9f : 0.75f;
            break;
        default: break;
    }
}

//------------------------------------------------------------------------------ player (used live and for offline renders)
struct SoundSet { std::array<const Sound*, L8> s {}; };

struct LaneParams { float lvl = 0.8f, pitch = 0, decay = 1, pan = 0; bool on = true; };

struct Player
{
    struct V { bool on = false; double pos = 0, inc = 1; float gain = 0, env = 1, envCoef = 1, fade = 1, fadeStep = 0, pl = 1, pr = 1; int lane = 0; uint32_t age = 0; };
    std::array<V, 32> v;
    double sr = 44100;
    uint32_t age = 0;
    dsp::FDNReverb verb;
    dsp::Compressor comp;
    dsp::Rng rng { 99u };
    std::array<float, L8> hitLevel {};

    void prepare (double s) { sr = s; verb.prepare (s); verb.setParams (0.3f, 0.55f, 7000.0f, 0.005f, 0.2f, false); comp.prepare (s); for (auto& x : v) x.on = false; }
    void reset() { for (auto& x : v) x.on = false; verb.reset(); }

    void trigger (int lane, float vel, const SoundSet& ss, const std::array<LaneParams, L8>& lpar)
    {
        const Sound* snd = ss.s[(size_t) lane];
        if (snd == nullptr || snd->len() == 0 || vel <= 0) return;
        const auto& P = lpar[(size_t) lane];
        // monophonic lanes and the hat choke
        const float quick = (float) (1.0 / (0.004 * sr));
        for (auto& x : v)
            if (x.on && (x.lane == lane && (lane == KICK || lane == OHAT || lane == HAT || lane == SNARE || lane == CLAP))) x.fadeStep = quick;
        if (lane == HAT) for (auto& x : v) if (x.on && x.lane == OHAT) x.fadeStep = quick;
        V* pick = nullptr;
        for (auto& x : v) if (! x.on) { pick = &x; break; }
        if (pick == nullptr) { pick = &v[0]; for (auto& x : v) if (x.age < pick->age) pick = &x; }
        V& x = *pick;
        x.on = true; x.lane = lane; x.pos = 0; x.age = ++age;
        x.inc = snd->rate / sr * std::pow (2.0, P.pitch / 12.0);
        const float vg = vel * vel * 0.7f + vel * 0.3f;
        x.gain = P.lvl * P.lvl * 1.25f * vg;
        x.env = 1; x.fade = 1; x.fadeStep = 0;
        x.envCoef = P.decay >= 0.995f ? 1.0f : (float) std::exp (-1.0 / ((0.015 + P.decay * P.decay * 0.9) * sr));
        const float pan = std::clamp (P.pan, -1.0f, 1.0f);
        x.pl = std::sqrt (0.5f * (1.0f - pan)) * 1.4142f; x.pr = std::sqrt (0.5f * (1.0f + pan)) * 1.4142f;
        hitLevel[(size_t) lane] = std::max (hitLevel[(size_t) lane], vel);
    }

    void render (float* L, float* R, int n, const SoundSet& ss, float* sendL, float* sendR)
    {
        for (auto& x : v)
        {
            if (! x.on) continue;
            const Sound* snd = ss.s[(size_t) x.lane];
            if (snd == nullptr) { x.on = false; continue; }
            const int len = snd->len();
            const float* dl = snd->L.data(); const float* dr = snd->R.data();
            const float send = x.lane == KICK ? 0.08f : x.lane == CLAP || x.lane == SNARE || x.lane == RIM ? 0.6f : 0.35f;
            for (int i = 0; i < n; ++i)
            {
                const int ip = (int) x.pos;
                if (ip + 1 >= len) { x.on = false; break; }
                const float f = (float) (x.pos - ip);
                const float a = dl[ip] + (dl[ip + 1] - dl[ip]) * f, b = dr[ip] + (dr[ip + 1] - dr[ip]) * f;
                const float g = x.gain * x.env * x.fade;
                const float ol = a * g * x.pl, orr = b * g * x.pr;
                L[i] += ol; R[i] += orr;
                if (sendL) { sendL[i] += ol * send; sendR[i] += orr * send; }
                x.env *= x.envCoef;
                if (x.fadeStep > 0) { x.fade -= x.fadeStep; if (x.fade <= 0) { x.on = false; break; } }
                if (x.env < 1e-4f) { x.on = false; break; }
                x.pos += x.inc;
            }
        }
    }

    // room + glue on the whole mix
    void master (float* L, float* R, const float* sL, const float* sR, int n, float room, float glue, float vol, float& peak)
    {
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            if (room > 0.001f) { float vl, vr; verb.process (sL[i], sR[i], vl, vr); l += vl * room * 1.4f; r += vr * room * 1.4f; }
            if (glue > 0.001f)
            {
                const float g = comp.gain (std::max (std::fabs (l), std::fabs (r)), -6.0f - glue * 16.0f, 2.0f + glue * 2.5f, 8.0f, 120.0f);
                const float mk = 1.0f + glue * 0.9f;
                l *= g * mk; r *= g * mk;
            }
            l *= vol; r *= vol;
            l = std::tanh (l * 0.9f) / 0.9f; r = std::tanh (r * 0.9f) / 0.9f;
            L[i] = l; R[i] = r;
            peak = std::max (peak, std::max (std::fabs (l), std::fabs (r)));
        }
    }
};

struct Hit { double t; int lane; float vel; };

// All hits of the pattern whose time (in steps, loop repeated) falls in [a, b)
void collectHits (const GroovePattern& pat, const Timing& tm, double a, double b, std::vector<Hit>& out, float humanize, dsp::Rng& rng)
{
    const double Ls = std::max (1, pat.steps);
    for (int l = 0; l < L8; ++l)
        for (int s = 0; s < pat.steps; ++s)
        {
            const auto& st = pat.lane[(size_t) l][(size_t) s];
            if (st.vel == 0) continue;
            const int rat = std::clamp ((int) st.ratchet, 1, 4);
            double gOff; float gVel;
            grooveShape (tm.groove, l, s, gOff, gVel);
            for (int r = 0; r < rat; ++r)
            {
                const double raw = s + st.offset / 100.0 + (double) r / rat;
                const double tb = warp (raw, tm) + gOff + tm.nudgeSteps[(size_t) l];
                const double k = std::ceil ((a - tb) / Ls);
                for (double t = tb + k * Ls; t < b; t += Ls)
                {
                    float vel = st.vel / 127.0f * gVel * (r == 0 ? 1.0f : 0.55f + 0.12f * (float) r);
                    double tt = t;
                    if (humanize > 0.001f) { tt += rng.bi() * humanize * 0.06; vel *= 1.0f - humanize * 0.3f * rng.uni(); }
                    out.push_back ({ tt, l, std::clamp (vel, 0.0f, 1.0f) });
                }
            }
        }
    std::sort (out.begin(), out.end(), [] (const Hit& x, const Hit& y) { return x.t < y.t; });
}

//------------------------------------------------------------------------------ generator
struct GenSettings { int genre = 0; bool learned = false; int bars = 2; float complexity = 0.4f, energy = 0.6f; bool fills = true; };

float templateChance (char c) { return c == '.' ? 0.0f : c == '9' ? 1.0f : (float) (c - '0') / 9.0f; }

float baseVel (int lane, int step, float chance, dsp::Rng& rng)
{
    const int q = step & 3;
    float v = 0.8f;
    switch (lane)
    {
        case KICK: v = q == 0 ? 1.0f : 0.85f; break;
        case CLAP: v = 0.95f; break;
        case SNARE: v = chance < 0.6f ? 0.42f : 0.9f; break;
        case HAT: v = q == 2 ? 0.88f : q == 0 ? 0.62f : 0.5f; break;
        case OHAT: v = 0.8f; break;
        case SHAKER: { static const float a[4] = { 0.62f, 0.42f, 0.8f, 0.48f }; v = a[q]; break; }
        case PERC: v = 0.72f; break;
        default: v = 0.66f; break;
    }
    return std::clamp (v * (0.86f + 0.14f * rng.uni()), 0.05f, 1.0f);
}

void generatePattern (const GenSettings& g, const GroovePattern* learned, uint32_t seed, GroovePattern& out, int onlyLane = -1)
{
    dsp::Rng rng (seed ? seed : 1u);
    const int bars = g.bars, steps = bars * 16;
    GroovePattern p = out;
    p.steps = steps;
    const int genre = std::clamp (g.genre, 0, kNumGenres - 1);
    const float c = g.complexity, e = g.energy;
    for (int l = 0; l < L8; ++l)
    {
        if (onlyLane >= 0 && l != onlyLane) { for (int r = 0; r < rng.range (1, 3); ++r) rng.next(); continue; }
        auto& lane = p.lane[(size_t) l];
        for (auto& st : lane) st = {};
        // optional lanes can sit out at low energy
        if ((l == PERC || l == RIM || l == OHAT) && rng.uni() > 0.3f + e * 0.9f) continue;
        std::array<GrooveStep, 16> bar0 {};
        auto chanceAt = [&] (int bar, int s) -> float
        {
            float base = templateChance (kTpl[genre][l][s]);
            if (g.learned && learned != nullptr && learned->steps > 0)
            {
                const int ls = (bar * 16 + s) % learned->steps;
                const auto& lst = learned->lane[(size_t) l][(size_t) ls];
                base = lst.vel > 0 ? 0.93f : base * 0.25f * c;
            }
            return base;
        };
        for (int s = 0; s < 16; ++s)
        {
            float pc = chanceAt (0, s);
            if (pc < 0.99f && pc > 0) pc = std::clamp (pc * (0.35f + 1.3f * e), 0.0f, 0.97f);
            if (pc == 0 && l != KICK && l != CLAP) pc = c * c * 0.08f * ((s & 1) ? 0.5f : 1.0f);   // complexity adds surprise hits
            if (rng.uni() < pc)
            {
                auto& st = bar0[(size_t) s];
                st.vel = (uint8_t) std::clamp ((int) (127 * baseVel (l, s, pc, rng)), 1, 127);
                st.ratchet = 1;
                if (genre == G_TRAP && l == HAT)
                {
                    // trap hat rolls: 1/32 (2), triplets (3) and 1/64 bursts (4), more with complexity
                    if (rng.uni() < 0.1f + c * 0.3f) { const float r = rng.uni(); st.ratchet = (uint8_t) (r < 0.45f ? 2 : r < 0.85f ? 3 : 4); }
                }
                else if ((l == HAT || l == SHAKER || l == SNARE) && rng.uni() < c * 0.14f) st.ratchet = (uint8_t) (c > 0.7f && rng.uni() < 0.4f ? 3 : 2);
                if (g.learned && learned != nullptr)
                {
                    const auto& lst = learned->lane[(size_t) l][(size_t) (s % std::max (1, learned->steps))];
                    if (lst.vel > 0) { st.vel = (uint8_t) std::clamp ((int) lst.vel + rng.range (-8, 8), 1, 127); st.offset = lst.offset; }
                }
            }
        }
        // make sure the backbone is there
        if (l == KICK && ! g.learned) bar0[0].vel = std::max<uint8_t> (bar0[0].vel, 120);
        for (int b = 0; b < bars; ++b)
            for (int s = 0; s < 16; ++s)
            {
                GrooveStep st = bar0[(size_t) s];
                if (b > 0)
                {
                    if (g.learned && learned != nullptr && learned->steps > 16)
                    {
                        const float pc = chanceAt (b, s);
                        st = {};
                        if (rng.uni() < pc)
                        {
                            const auto& lst = learned->lane[(size_t) l][(size_t) ((b * 16 + s) % learned->steps)];
                            st.vel = lst.vel > 0 ? lst.vel : (uint8_t) (127 * baseVel (l, s, pc, rng));
                            st.offset = lst.offset; st.ratchet = 1;
                        }
                    }
                    else if (l != KICK || genre == 3 || genre >= 7)
                    {
                        // later bars: a few changes, more with complexity
                        const float tchance = templateChance (kTpl[genre][l][s]);
                        if (tchance < 0.99f && rng.uni() < c * 0.16f)
                        {
                            if (st.vel) st.vel = 0;
                            else if (tchance > 0 || rng.uni() < 0.3f) { st.vel = (uint8_t) (127 * baseVel (l, s, 0.4f, rng)); st.ratchet = 1; }
                        }
                    }
                }
                lane[(size_t) (b * 16 + s)] = st;
            }
    }
    // open hat replaces a closed hat on the same step
    for (int s = 0; s < steps; ++s)
        if (p.lane[OHAT][(size_t) s].vel && p.lane[HAT][(size_t) s].vel) p.lane[HAT][(size_t) s].vel = 0;
    // fill at the end of the loop
    if (g.fills && (onlyLane < 0 || onlyLane == SNARE || onlyLane == CLAP || onlyLane == KICK) && rng.uni() < 0.5f + c * 0.5f)
    {
        const int end = steps;
        const int type = rng.range (0, 3);
        if (type == 0 && (onlyLane < 0 || onlyLane == SNARE))       // snare roll
        {
            const int from = end - (c > 0.6f ? 8 : 4);
            for (int s = from; s < end; ++s) { auto& st = p.lane[SNARE][(size_t) s]; st.vel = (uint8_t) (55 + 70 * (s - from) / std::max (1, end - from - 1)); st.ratchet = (uint8_t) (s >= end - 2 && c > 0.5f ? 2 : 1); st.offset = 0; }
        }
        else if (type == 1 && (onlyLane < 0 || onlyLane == CLAP))  // clap pickup
        {
            for (int s : { end - 3, end - 2, end - 1 }) { auto& st = p.lane[CLAP][(size_t) s]; st.vel = (uint8_t) (70 + 15 * (s - end + 3)); st.ratchet = 1; st.offset = 0; }
        }
        else if (type == 2 && (onlyLane < 0 || onlyLane == KICK))  // kick drop on the last beat
        {
            for (int s = end - 4; s < end; ++s) p.lane[KICK][(size_t) s].vel = 0;
            if (onlyLane < 0) { auto& st = p.lane[SNARE][(size_t) (end - 2)]; st.vel = 110; st.ratchet = 2; }
        }
        else if (onlyLane < 0)                                        // hat lift
        {
            auto& st = p.lane[OHAT][(size_t) (end - 2)]; st.vel = 112; st.ratchet = 1;
            p.lane[HAT][(size_t) (end - 2)].vel = 0;
            auto& h = p.lane[HAT][(size_t) (end - 1)]; h.vel = 90; h.ratchet = 3;
        }
    }
    if (onlyLane >= 0) { out.lane[(size_t) onlyLane] = p.lane[(size_t) onlyLane]; out.steps = steps; if (onlyLane == HAT || onlyLane == OHAT) out.lane[HAT] = p.lane[HAT]; }
    else out = p;
}

//------------------------------------------------------------------------------ learn groove: drum loop -> pattern
struct Onset { double t; float strength; float tail; };

std::vector<Onset> bandOnsets (const std::vector<float>& x, double sr, int band)
{
    // band: 0 low (< ~120 Hz), 1 mid (body of snares / claps), 2 high (hats)
    std::vector<float> y (x.size());
    dsp::Biquad a, b;
    if (band == 0) { a.lowpass (120, 0.7, sr); b.lowpass (120, 0.7, sr); }
    else if (band == 1) { a.highpass (400, 0.7, sr); b.lowpass (3500, 0.7, sr); }
    else { a.highpass (7000, 0.7, sr); b.highpass (7000, 0.7, sr); }
    for (size_t i = 0; i < x.size(); ++i) y[i] = b.process (a.process (x[i]));
    const int hop = std::max (64, (int) (sr / 344.0));   // ~2.9 ms
    const int frames = (int) (y.size() / (size_t) hop);
    if (frames < 8) return {};
    // smoothed energy (long enough to ride over a kick's own cycles)
    const double tau = band == 0 ? 0.012 : band == 1 ? 0.004 : 0.002;
    const float c = (float) (1.0 - std::exp (-1.0 / (tau * sr)));
    std::vector<float> env ((size_t) frames, 0.0f);
    float z = 0, gmax = 1e-12f;
    for (int f = 0; f < frames; ++f)
    {
        for (int i = 0; i < hop; ++i) { const float v = y[(size_t) (f * hop + i)]; z += c * (v * v - z); }
        env[(size_t) f] = std::sqrt (std::max (0.0f, z));
        gmax = std::max (gmax, env[(size_t) f]);
    }
    // rise in dB over the last ~25 ms
    const int W = std::max (2, (int) (0.025 * sr / hop));
    std::vector<float> rise ((size_t) frames, 0.0f);
    for (int f = 1; f < frames; ++f)
    {
        float mn = env[(size_t) f - 1];
        for (int k = std::max (0, f - W); k < f; ++k) mn = std::min (mn, env[(size_t) k]);
        if (env[(size_t) f] < gmax * 0.06f) continue;
        rise[(size_t) f] = 20.0f * std::log10 ((env[(size_t) f] + gmax * 1e-3f) / (mn + gmax * 1e-3f));
    }
    std::vector<Onset> out;
    const float need = band == 0 ? 3.5f : 6.0f;   // kicks ride on the last kick's tail
    const int sep = (int) ((band == 0 ? 0.09 : 0.045) * sr / hop);
    int f = 1;
    while (f < frames)
    {
        if (rise[(size_t) f] < need) { ++f; continue; }
        // onset found: take the start of the rise, then the peak level over the next ~30 ms
        int st = f; while (st > 0 && env[(size_t) st - 1] < env[(size_t) st] && f - st < 4) --st;
        int end = std::min (frames - 1, f + (int) ((band == 0 ? 0.06 : 0.03) * sr / hop));
        float pk = 0; int pkAt = f;
        for (int k = f; k <= end; ++k) if (env[(size_t) k] > pk) { pk = env[(size_t) k]; pkAt = k; }
        const int later = std::min (frames - 1, pkAt + (int) (0.06 * sr / hop));
        out.push_back ({ (double) st * hop / sr, pk / gmax, env[(size_t) later] / std::max (1e-12f, pk) });
        f = std::max (f + sep, pkAt + 1);
        // wait for the rise to end before looking again
        while (f < frames && rise[(size_t) f] >= need) ++f;
    }
    return out;
}

//------------------------------------------------------------------------------
class GrooveEngine : public Engine, public GrooveApi
{
public:
    GrooveEngine()
    {
        const auto& d = getPluginDef();
        for (int i = 0; i < NUM; ++i) pcopy[(size_t) i].store (d.params[(size_t) i].def);
        kits();
        // a first loop so there is something to hear straight away
        GenSettings g = settings();
        seed = 20260;
        generatePattern (g, nullptr, seed, pat);
        history.push_back ({ pat, seed }); histPos = 0;
        ++version;
    }

    void prepare (double s, int maxBlock) override
    {
        sr = s; player.prepare (s);
        sendL.assign ((size_t) std::max (maxBlock, 4096), 0.0f); sendR = sendL;
        hitsBuf.reserve (4096); midiHits.reserve (512);
    }
    void reset() override { player.reset(); }
    double tailSeconds() const override { return 1.0; }

    // ---------------------------------------------------------------- GrooveApi
    void getPattern (GroovePattern& p, GrooveInfo& info) const override
    {
        std::lock_guard<std::mutex> g (lock);
        p = pat;
        info.playStep = playStep.load();
        info.hostBpm = hostBpm.load();
        info.previewing = preview.load();
        info.historyPos = histPos; info.historySize = (int) history.size();
        info.seed = seed;
        info.canUndo = ! undoStack.empty();
        info.hasLearned = hasLearned; info.learnedName = learnedName; info.learnedBpm = learnedBpm; info.learnedSwing = learnedSwing;
        info.learnedHits = learnedHits;
        for (int l = 0; l < L8; ++l) info.laneLevel[(size_t) l] = laneLight[(size_t) l].load();
    }
    void beginEdit() override
    {
        std::lock_guard<std::mutex> g (lock);
        undoStack.push_back (pat);
        if (undoStack.size() > 60) undoStack.pop_front();
    }
    void setStep (int lane, int step, const GrooveStep& s) override
    {
        if (lane < 0 || lane >= L8 || step < 0 || step >= kGrooveMaxSteps) return;
        std::lock_guard<std::mutex> g (lock);
        pat.lane[(size_t) lane][(size_t) step] = s;
        ++version;
    }
    void undo() override
    {
        std::lock_guard<std::mutex> g (lock);
        if (undoStack.empty()) return;
        pat = undoStack.back(); undoStack.pop_back();
        ++version;
    }
    void setGenParams (int genre, bool learnedSrc, int bars, float complexity, float energy, bool fills) override
    {
        pcopy[GENRE].store ((float) genre); pcopy[SOURCE].store (learnedSrc ? 1.0f : 0.0f);
        pcopy[BARS].store (bars >= 4 ? 2.0f : bars >= 2 ? 1.0f : 0.0f);
        pcopy[COMPLEXITY].store (complexity); pcopy[ENERGY].store (energy); pcopy[FILLS].store (fills ? 1.0f : 0.0f);
    }
    void generate() override
    {
        const GenSettings gs = settings();
        std::lock_guard<std::mutex> g (lock);
        undoStack.push_back (pat); if (undoStack.size() > 60) undoStack.pop_front();
        seed = seedRng.next() % 900000u + 1000u;
        generatePattern (gs, hasLearned ? &learned : nullptr, seed, pat);
        while ((int) history.size() > histPos + 1) history.pop_back();
        history.push_back ({ pat, seed });
        if (history.size() > 40) history.pop_front();
        histPos = (int) history.size() - 1;
        ++version;
    }
    void regenerateLane (int lane) override
    {
        if (lane < 0 || lane >= L8) return;
        const GenSettings gs = settings();
        std::lock_guard<std::mutex> g (lock);
        undoStack.push_back (pat); if (undoStack.size() > 60) undoStack.pop_front();
        GenSettings g2 = gs; g2.bars = std::max (1, pat.steps / 16);
        generatePattern (g2, hasLearned ? &learned : nullptr, seedRng.next() | 1u, pat, lane);
        ++version;
    }
    void clearLane (int lane) override
    {
        if (lane < 0 || lane >= L8) return;
        std::lock_guard<std::mutex> g (lock);
        undoStack.push_back (pat);
        for (auto& st : pat.lane[(size_t) lane]) st = {};
        ++version;
    }
    void historyStep (int dir) override
    {
        std::lock_guard<std::mutex> g (lock);
        const int np = std::clamp (histPos + dir, 0, (int) history.size() - 1);
        if (np == histPos || history.empty()) return;
        histPos = np; pat = history[(size_t) histPos].first; seed = history[(size_t) histPos].second;
        ++version;
    }
    void setBars (int bars) override
    {
        bars = bars >= 4 ? 4 : bars >= 2 ? 2 : 1;
        std::lock_guard<std::mutex> g (lock);
        const int ns = bars * 16;
        if (ns == pat.steps) return;
        undoStack.push_back (pat);
        for (int l = 0; l < L8; ++l)
            for (int s = pat.steps; s < ns; ++s) pat.lane[(size_t) l][(size_t) s] = pat.lane[(size_t) l][(size_t) (s % std::max (1, pat.steps))];
        for (int l = 0; l < L8; ++l) for (int s = ns; s < kGrooveMaxSteps; ++s) pat.lane[(size_t) l][(size_t) s] = {};
        pat.steps = ns;
        ++version;
    }

    GrooveLearnResult learnGroove (std::vector<float> L, std::vector<float> R, double rate, double bpmHint, const std::string& name) override
    {
        GrooveLearnResult res;
        if (L.empty() || rate < 4000) return res;
        if (R.size() != L.size()) R = L;
        std::vector<float> m (L.size());
        float mx = 0;
        for (size_t i = 0; i < L.size(); ++i) { m[i] = 0.5f * (L[i] + R[i]); mx = std::max (mx, std::fabs (m[i])); }
        if (mx < 1e-4f) return res;
        size_t first = 0; while (first < m.size() && std::fabs (m[first]) < mx * 0.03f) ++first;
        first = first > (size_t) (rate * 0.003) ? first - (size_t) (rate * 0.003) : 0;
        m.erase (m.begin(), m.begin() + (long) first);
        const double len = m.size() / rate;
        if (len < 0.4) return res;
        // tempo: from the file name if given, else from the loop length (whole bars)
        double bpm = bpmHint;
        if (bpm < 60 || bpm > 200)
        {
            double best = 0, bestErr = 1e9;
            for (int nb : { 1, 2, 4, 8 })
            {
                const double b = nb * 240.0 / len;
                const double err = (b >= 95 && b <= 160 ? 0.0 : 1000.0) + std::fabs (b - 126.0);
                if (err < bestErr) { bestErr = err; best = b; }
            }
            bpm = best;
        }
        int bars = (int) std::lround (len * bpm / 240.0);
        bars = bars >= 3 ? 4 : bars >= 2 ? 2 : 1;
        const int steps = bars * 16;
        const double stepSec = 60.0 / bpm / 4.0;

        GroovePattern lp; lp.steps = steps;
        auto place = [&] (int lane, double t, float strength01, int& count)
        {
            const double p = t / stepSec;
            int s = (int) std::lround (p);
            const double off = p - s;
            if (s >= steps) { if (s - steps < 1) s = 0; else return; }
            if (s < 0) return;
            auto& st = lp.lane[(size_t) lane][(size_t) s];
            const int v = std::clamp ((int) (35 + 92 * strength01), 1, 127);
            if (v <= st.vel) return;
            st.vel = (uint8_t) v; st.offset = (int8_t) std::clamp ((int) std::lround (off * 100), -45, 45); st.ratchet = 1;
            ++count;
        };
        auto lo = bandOnsets (m, rate, 0);
        const auto mid = bandOnsets (m, rate, 1), hi = bandOnsets (m, rate, 2);
        // the low band reacts late: find the kick's real start in the full signal
        for (auto& o : lo)
        {
            const long a0 = std::max (0L, (long) ((o.t - 0.025) * rate)), a1 = std::min ((long) m.size() - 1, (long) ((o.t + 0.035) * rate));
            float pk = 0; for (long i = a0; i <= a1; ++i) pk = std::max (pk, std::fabs (m[(size_t) i]));
            for (long i = a0; i <= a1; ++i) if (std::fabs (m[(size_t) i]) > pk * 0.3f) { o.t = (double) i / rate; break; }
        }
        auto maxOf = [] (const std::vector<Onset>& v) { float x = 1e-9f; for (auto& o : v) x = std::max (x, o.strength); return x; };
        const float mlo = maxOf (lo), mmid = maxOf (mid), mhi = maxOf (hi);
        int hits = 0;
        for (auto& o : lo) if (o.strength > mlo * 0.3f) place (KICK, o.t, o.strength / mlo, hits);
        for (auto& o : mid)
        {
            const double p = o.t / stepSec; const int s = (int) std::lround (p) % steps;
            const bool kickHere = s >= 0 && lp.lane[KICK][(size_t) s].vel > 0;
            const float rel = o.strength / mmid;
            if (kickHere && (o.tail < 0.3f || rel < 0.4f)) continue;   // that's the kick's click, not a clap
            if (rel > 0.55f) place (CLAP, o.t, rel, hits);
            else if (rel > 0.18f) place (SNARE, o.t, rel * 0.8f, hits);
        }
        for (auto& o : hi)
        {
            const float rel = o.strength / mhi;
            if (rel < 0.12f) continue;
            const double p = o.t / stepSec; const int s = (int) std::lround (p) % steps;
            if (s >= 0 && lp.lane[KICK][(size_t) s].vel > 0 && o.tail < 0.12f) continue;   // kick click
            place (o.tail > 0.42f ? OHAT : HAT, o.t, std::min (1.0f, 0.3f + rel), hits);
        }
        if (hits < 3) return res;
        // swing: how much later the in-between 16ths sit than the on-beat ones (cancels detector bias)
        auto median = [] (std::vector<double> v) { if (v.empty()) return 0.0; std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
        std::vector<double> odd, even;
        for (int l : { HAT, OHAT })
            for (int s = 0; s < steps; ++s) { const auto& st = lp.lane[(size_t) l][(size_t) s]; if (st.vel) ((s & 1) ? odd : even).push_back (st.offset / 100.0); }
        if (odd.size() < 2) for (int l : { SNARE, CLAP }) for (int s = 1; s < steps; s += 2) { const auto& st = lp.lane[(size_t) l][(size_t) s]; if (st.vel) odd.push_back (st.offset / 100.0); }
        const double bias = even.size() >= 2 ? median (even) : 0.0;
        for (auto& x : even) x -= bias;
        double sw = odd.size() >= 2 ? 0.5 + std::clamp (median (odd) - bias, 0.0, 0.5) * 0.5 : 0.5;
        sw = std::clamp (sw, 0.5, 0.75);
        for (int l = 1; l < L8; ++l)
            for (int s = 0; s < steps; ++s) { auto& st = lp.lane[(size_t) l][(size_t) s]; if (st.vel) st.offset = (int8_t) std::clamp ((int) st.offset - (int) std::lround (bias * 100.0), -45, 45); }
        // keep only what swing doesn't explain as the learned micro-timing
        for (int l = 0; l < L8; ++l)
            for (int s = 1; s < steps; s += 2)
            {
                auto& st = lp.lane[(size_t) l][(size_t) s];
                if (st.vel) st.offset = (int8_t) std::clamp ((int) st.offset - (int) std::lround ((sw - 0.5) * 2.0 * 100.0), -45, 45);
            }
        {
            std::lock_guard<std::mutex> g (lock);
            learned = lp; hasLearned = true; learnedName = name; learnedBpm = bpm; learnedSwing = sw; learnedHits = hits;
            undoStack.push_back (pat);
            pat = lp;
            while ((int) history.size() > histPos + 1) history.pop_back();
            history.push_back ({ pat, 0u }); histPos = (int) history.size() - 1;
            ++version;
        }
        res.ok = true; res.bpm = bpm; res.swing = sw; res.bars = bars; res.hits = hits;
        return res;
    }

    bool loadLaneSample (int lane, std::vector<float> L, std::vector<float> R, double rate, const std::string& name) override
    {
        if (lane < 0 || lane >= L8 || L.empty() || rate < 4000) return false;
        if (R.size() != L.size()) R = L;
        auto s = std::make_shared<Sound>();
        s->rate = rate; s->name = name;
        float mx = 0; for (size_t i = 0; i < L.size(); ++i) mx = std::max (mx, std::max (std::fabs (L[i]), std::fabs (R[i])));
        if (mx < 1e-5f) return false;
        size_t first = 0; while (first < L.size() && std::fabs (L[first]) < mx * 0.02f && std::fabs (R[first]) < mx * 0.02f) ++first;
        first = first > (size_t) (rate * 0.001) ? first - (size_t) (rate * 0.001) : 0;
        const size_t len = std::min (L.size() - first, (size_t) (rate * 4.0));
        s->L.assign (L.begin() + (long) first, L.begin() + (long) (first + len));
        s->R.assign (R.begin() + (long) first, R.begin() + (long) (first + len));
        const float target[L8] = { 0.95f, 0.7f, 0.7f, 0.45f, 0.42f, 0.35f, 0.55f, 0.5f };
        normalise (*s, target[lane]);
        makePeaks (*s);
        install (lane, s);
        return true;
    }
    void clearLaneSample (int lane) override { if (lane >= 0 && lane < L8) install (lane, nullptr); }
    void getLane (int lane, GrooveLaneView& out) const override
    {
        out = {};
        if (lane < 0 || lane >= L8) return;
        std::shared_ptr<const Sound> u;
        { std::lock_guard<std::mutex> g (uiLock); u = uiSample[(size_t) lane]; }
        const Sound* s = u ? u.get() : &kits()[(size_t) kitIndex()][(size_t) lane];
        out.user = u != nullptr; out.name = s->name; out.peaks = s->peaks;
    }
    void auditionLane (int lane, float velocity) override
    {
        if (lane < 0 || lane >= L8) return;
        const int w = qWrite.load();
        queue[(size_t) (w & 31)].store ((lane << 8) | std::clamp ((int) (velocity * 127), 1, 127));
        qWrite.store (w + 1);
    }
    void setPreview (bool on) override { preview.store (on); }

    bool renderLoop (int lane, double bpm, double rate, std::vector<float>& L, std::vector<float>& R) override
    {
        if (bpm < 40 || rate < 8000) return false;
        GroovePattern p;
        { std::lock_guard<std::mutex> g (lock); p = pat; }
        std::array<float, NUM> prm {}; for (int i = 0; i < NUM; ++i) prm[(size_t) i] = pcopy[(size_t) i].load();
        SoundSet ss;
        std::array<std::shared_ptr<const Sound>, L8> keep;
        { std::lock_guard<std::mutex> g (uiLock); keep = uiSample; }
        const int kit = std::clamp ((int) (prm[KIT] + 0.5f), 0, kNumKits - 1);
        for (int l = 0; l < L8; ++l) ss.s[(size_t) l] = keep[(size_t) l] ? keep[(size_t) l].get() : &kits()[(size_t) kit][(size_t) l];
        auto lpar = laneParams (prm.data());
        if (lane >= 0) for (int l = 0; l < L8; ++l) lpar[(size_t) l].on = l == lane;
        Timing tm = timing (prm.data(), bpm);
        Player pl; pl.prepare (rate);
        const double sps = bpm / 60.0 * 4.0 / rate;            // steps per sample
        const int loopLen = (int) std::lround (p.steps / sps);
        if (loopLen <= 0) return false;
        const int total = loopLen * 2;
        std::vector<float> l2 ((size_t) total, 0.0f), r2 ((size_t) total, 0.0f), sl ((size_t) total, 0.0f), sr2 ((size_t) total, 0.0f);
        dsp::Rng rr (seed | 1u);
        const float hum = prm[HUMANIZE];
        const int B = 256;
        std::vector<Hit> hits;
        for (int pos = 0; pos < total; pos += B)
        {
            const int n = std::min (B, total - pos);
            const double a = pos * sps, b = (pos + n) * sps;
            hits.clear();
            collectHits (p, tm, a, b, hits, hum, rr);
            int cur = 0;
            for (auto& h : hits)
            {
                const int off = std::clamp ((int) ((h.t - a) / sps), 0, n - 1);
                if (off > cur) { pl.render (l2.data() + pos + cur, r2.data() + pos + cur, off - cur, ss, sl.data() + pos + cur, sr2.data() + pos + cur); cur = off; }
                if (lpar[(size_t) h.lane].on) pl.trigger (h.lane, h.vel, ss, lpar);
            }
            if (cur < n) pl.render (l2.data() + pos + cur, r2.data() + pos + cur, n - cur, ss, sl.data() + pos + cur, sr2.data() + pos + cur);
            float pk = 0;
            pl.master (l2.data() + pos, r2.data() + pos, sl.data() + pos, sr2.data() + pos, n, prm[ROOM], lane >= 0 ? 0.0f : prm[GLUE], dsp::dbToGain (prm[VOLUME]), pk);
        }
        L.assign (l2.begin() + loopLen, l2.end());
        R.assign (r2.begin() + loopLen, r2.end());
        return true;
    }

    // ---------------------------------------------------------------- MIDI export (one note per lane, GM-ish drum notes)
    bool getMidiExport (std::vector<MidiNoteOut>& out) const override
    {
        out.clear();
        GroovePattern p;
        { std::lock_guard<std::mutex> g (lock); p = pat; }
        std::array<float, NUM> prm {}; for (int i = 0; i < NUM; ++i) prm[(size_t) i] = pcopy[(size_t) i].load();
        Timing tm = timing (prm.data(), 120.0);
        for (auto& x : tm.nudgeSteps) x = 0;
        static const int notes[L8] = { 36, 39, 38, 42, 46, 70, 64, 37 };
        dsp::Rng rr (1);
        std::vector<Hit> hits;
        collectHits (p, tm, 0, p.steps, hits, 0.0f, rr);
        for (auto& h : hits)
        {
            MidiNoteOut n; n.startBeat = std::max (0.0, h.t) / 4.0; n.lengthBeats = 0.125; n.pitch = notes[h.lane]; n.velocity = h.vel;
            out.push_back (n);
        }
        return ! out.empty();
    }

    // ---------------------------------------------------------------- audio
    void process (float* L, float* R, int n, const float* p, const MidiEvent* ev, int nev, const Transport& t) override
    {
        for (int i = 0; i < NUM; ++i) pcopy[(size_t) i].store (p[i]);
        takePending();
        if (version.load() != seenVersion)
        {
            std::unique_lock<std::mutex> g (lock, std::try_to_lock);
            if (g.owns_lock()) { live = pat; seenVersion = version.load(); }
        }
        const int kit = std::clamp (pint (p, KIT), 0, kNumKits - 1);
        SoundSet ss;
        for (int l = 0; l < L8; ++l) ss.s[(size_t) l] = active[(size_t) l] ? active[(size_t) l].get() : &kits()[(size_t) kit][(size_t) l];
        const auto lpar = laneParams (p);
        const double bpm = t.bpm > 20 ? t.bpm : 120.0;
        hostBpm.store (bpm);
        const Timing tm = timing (p, bpm);
        const double sps = bpm / 60.0 * 4.0 / sr;
        if ((int) sendL.size() < n) { sendL.resize ((size_t) n); sendR.resize ((size_t) n); }
        std::fill (sendL.begin(), sendL.begin() + n, 0.0f); std::fill (sendR.begin(), sendR.begin() + n, 0.0f);

        // where are we?
        bool running = false; double a = 0;
        if (t.playing && t.hasPpq) { running = true; a = t.ppq * 4.0; previewPos = -1; }
        else if (preview.load())
        {
            if (previewPos < 0) previewPos = 0;
            running = true; a = previewPos;
        }
        else previewPos = -1;

        hitsBuf.clear();
        if (running && live.steps > 0)
        {
            // after a jump, don't fire hits from before the jump
            collectHits (live, tm, a, a + n * sps, hitsBuf, pv (p, HUMANIZE), rng);
        }
        // MIDI in plays the lanes: C1.. (36..43) or C5.. (60..67), and the audition queue
        midiHits.clear();
        for (int i = 0; i < nev; ++i)
            if (ev[i].type == MidiEvent::NoteOn)
            {
                int lane = -1;
                if (ev[i].note >= 36 && ev[i].note < 36 + L8) lane = ev[i].note - 36;
                else if (ev[i].note >= 60 && ev[i].note < 60 + L8) lane = ev[i].note - 60;
                if (lane >= 0) midiHits.push_back ({ a + ev[i].offset * sps, lane, ev[i].value });
            }
        while (qRead != qWrite.load())
        {
            const int m = queue[(size_t) (qRead & 31)].load(); ++qRead;
            midiHits.push_back ({ a, (m >> 8) & 7, (m & 127) / 127.0f });
        }
        for (auto& h : midiHits) hitsBuf.push_back (h);
        std::sort (hitsBuf.begin(), hitsBuf.end(), [] (const Hit& x, const Hit& y) { return x.t < y.t; });

        int cur = 0;
        for (auto& h : hitsBuf)
        {
            const int off = std::clamp ((int) ((h.t - a) / sps), 0, n - 1);
            if (off > cur) { player.render (L + cur, R + cur, off - cur, ss, sendL.data() + cur, sendR.data() + cur); cur = off; }
            if (lpar[(size_t) h.lane].on) player.trigger (h.lane, h.vel, ss, lpar);
        }
        if (cur < n) player.render (L + cur, R + cur, n - cur, ss, sendL.data() + cur, sendR.data() + cur);
        float pk = 0;
        player.master (L, R, sendL.data(), sendR.data(), n, pv (p, ROOM), pv (p, GLUE), dsp::dbToGain (pv (p, VOLUME)), pk);

        if (running)
        {
            const double Ls = std::max (1, live.steps);
            double ps = std::fmod (a, Ls); if (ps < 0) ps += Ls;
            playStep.store (ps);
            if (previewPos >= 0) previewPos += n * sps;
        }
        else playStep.store (-1);
        for (int l = 0; l < L8; ++l)
        {
            const float lv = laneLight[(size_t) l].load() * 0.88f;
            laneLight[(size_t) l].store (std::max (lv, player.hitLevel[(size_t) l]));
            player.hitLevel[(size_t) l] = 0;
        }
    }

    // ---------------------------------------------------------------- state
    std::string getExtraState() const override
    {
        std::string s = "goldgroove1\n";
        {
            std::lock_guard<std::mutex> g (lock);
            s += patternToString (pat) + "\n";
            s += (hasLearned ? patternToString (learned) : std::string ("-")) + "\n";
            std::string nm = learnedName; for (auto& c : nm) if (c == '|' || c == '\n') c = ' ';
            s += nm + "|" + std::to_string (learnedBpm) + "|" + std::to_string (learnedSwing) + "|" + std::to_string (learnedHits) + "|" + std::to_string (seed) + "\n";
        }
        std::lock_guard<std::mutex> g (uiLock);
        for (int l = 0; l < L8; ++l)
        {
            const auto& b = uiSample[(size_t) l];
            if (b == nullptr) { s += "-\n"; continue; }
            std::vector<uint8_t> bytes; bytes.reserve (b->L.size() * 4);
            auto put = [&] (float x) { const int v = std::clamp ((int) std::lround (x * 32767.0f), -32768, 32767); bytes.push_back ((uint8_t) (v & 0xff)); bytes.push_back ((uint8_t) ((v >> 8) & 0xff)); };
            for (size_t i = 0; i < b->L.size(); ++i) { put (b->L[i]); put (b->R[i]); }
            std::string nm = b->name; for (auto& c : nm) if (c == '|' || c == '\n') c = ' ';
            s += nm + "|" + std::to_string (b->rate) + "|" + b64enc (bytes) + "\n";
        }
        return s;
    }
    void setExtraState (const std::string& s) override
    {
        std::vector<std::string> lines;
        size_t a = 0;
        while (a <= s.size()) { const size_t e = s.find ('\n', a); lines.push_back (s.substr (a, e == std::string::npos ? std::string::npos : e - a)); if (e == std::string::npos) break; a = e + 1; }
        if (lines.size() < 4 || lines[0] != "goldgroove1") return;
        {
            std::lock_guard<std::mutex> g (lock);
            GroovePattern p;
            if (patternFromString (lines[1], p)) { pat = p; history.clear(); history.push_back ({ pat, seed }); histPos = 0; }
            hasLearned = lines[2] != "-" && patternFromString (lines[2], learned);
            auto f = split (lines[3], '|');
            if (f.size() >= 5) { learnedName = f[0]; learnedBpm = std::atof (f[1].c_str()); learnedSwing = std::atof (f[2].c_str()); learnedHits = std::atoi (f[3].c_str()); seed = (uint32_t) std::strtoul (f[4].c_str(), nullptr, 10); }
            undoStack.clear();
            ++version;
        }
        for (int l = 0; l < L8; ++l)
        {
            const size_t li = 4 + (size_t) l;
            if (li >= lines.size() || lines[li] == "-" || lines[li].empty()) { install (l, nullptr); continue; }
            auto f = split (lines[li], '|');
            if (f.size() < 3) continue;
            auto snd = std::make_shared<Sound>();
            snd->name = f[0]; snd->rate = std::atof (f[1].c_str());
            const auto bytes = b64dec (f[2]);
            const size_t frames = bytes.size() / 4;
            if (frames == 0 || snd->rate < 4000) continue;
            snd->L.resize (frames); snd->R.resize (frames);
            for (size_t i = 0; i < frames; ++i)
            {
                snd->L[i] = (int16_t) (bytes[i * 4] | (bytes[i * 4 + 1] << 8)) / 32767.0f;
                snd->R[i] = (int16_t) (bytes[i * 4 + 2] | (bytes[i * 4 + 3] << 8)) / 32767.0f;
            }
            makePeaks (*snd);
            install (l, snd);
        }
    }

private:
    static std::vector<std::string> split (const std::string& s, char c)
    {
        std::vector<std::string> out; size_t a = 0;
        while (true) { const size_t e = s.find (c, a); out.push_back (s.substr (a, e == std::string::npos ? std::string::npos : e - a)); if (e == std::string::npos) break; a = e + 1; }
        return out;
    }
    static std::string patternToString (const GroovePattern& p)
    {
        std::string s = std::to_string (p.steps) + ":";
        static const char* hx = "0123456789abcdef";
        for (int l = 0; l < L8; ++l)
            for (int st = 0; st < p.steps; ++st)
            {
                const auto& x = p.lane[(size_t) l][(size_t) st];
                const uint8_t o = (uint8_t) (x.offset + 64);
                for (uint8_t b : { x.vel, o, x.ratchet }) { s += hx[b >> 4]; s += hx[b & 15]; }
            }
        return s;
    }
    static bool patternFromString (const std::string& s, GroovePattern& p)
    {
        const size_t c = s.find (':'); if (c == std::string::npos) return false;
        const int steps = std::atoi (s.substr (0, c).c_str());
        if (steps != 16 && steps != 32 && steps != 64) return false;
        if (s.size() < c + 1 + (size_t) (steps * L8 * 6)) return false;
        auto hv = [] (char ch) { return ch >= 'a' ? ch - 'a' + 10 : ch - '0'; };
        p = {}; p.steps = steps;
        size_t k = c + 1;
        for (int l = 0; l < L8; ++l)
            for (int st = 0; st < steps; ++st)
            {
                uint8_t b[3];
                for (int j = 0; j < 3; ++j) { b[j] = (uint8_t) (hv (s[k]) * 16 + hv (s[k + 1])); k += 2; }
                auto& x = p.lane[(size_t) l][(size_t) st];
                x.vel = std::min<uint8_t> (b[0], 127); x.offset = (int8_t) std::clamp ((int) b[1] - 64, -50, 50); x.ratchet = (uint8_t) std::clamp ((int) b[2], 1, 4);
            }
        return true;
    }

    GenSettings settings() const
    {
        GenSettings g;
        g.genre = (int) (pcopy[GENRE].load() + 0.5f);
        g.learned = pcopy[SOURCE].load() > 0.5f;
        const int b = (int) (pcopy[BARS].load() + 0.5f);
        g.bars = b == 0 ? 1 : b == 1 ? 2 : 4;
        g.complexity = pcopy[COMPLEXITY].load(); g.energy = pcopy[ENERGY].load(); g.fills = pcopy[FILLS].load() > 0.5f;
        return g;
    }
    int kitIndex() const { return std::clamp ((int) (pcopy[KIT].load() + 0.5f), 0, kNumKits - 1); }
    static std::array<LaneParams, L8> laneParams (const float* p)
    {
        std::array<LaneParams, L8> o;
        bool anySolo = false; for (int l = 0; l < L8; ++l) anySolo = anySolo || pbool (p, lp (K_SOLO, l));
        for (int l = 0; l < L8; ++l)
        {
            auto& x = o[(size_t) l];
            x.lvl = pv (p, lp (K_LVL, l)); x.pitch = pv (p, lp (K_PITCH, l)); x.decay = pv (p, lp (K_DECAY, l)); x.pan = pv (p, lp (K_PAN, l));
            x.on = ! pbool (p, lp (K_MUTE, l)) && (! anySolo || pbool (p, lp (K_SOLO, l)));
        }
        return o;
    }
    static Timing timing (const float* p, double bpm)
    {
        Timing tm;
        tm.swing = std::clamp (pv (p, SWING) / 100.0f, 0.5f, 0.75f);
        tm.grid = pint (p, SWING_GRID);
        tm.groove = std::clamp (pint (p, GROOVE), 0, kNumGrooves - 1);
        const double stepMs = 60000.0 / bpm / 4.0;
        for (int l = 0; l < L8; ++l) tm.nudgeSteps[(size_t) l] = (float) (pv (p, lp (K_NUDGE, l)) / stepMs);
        return tm;
    }

    void install (int lane, std::shared_ptr<const Sound> s)
    {
        { std::lock_guard<std::mutex> g (uiLock); uiSample[(size_t) lane] = s; }
        std::lock_guard<std::mutex> g (swapLock);
        pending[(size_t) lane] = std::move (s);
        hasPending[(size_t) lane].store (true);
    }
    void takePending()
    {
        bool any = false; for (auto& h : hasPending) any = any || h.load();
        if (! any) return;
        std::unique_lock<std::mutex> g (swapLock, std::try_to_lock);
        if (! g.owns_lock()) return;
        for (int l = 0; l < L8; ++l)
            if (hasPending[(size_t) l].load())
            {
                std::swap (active[(size_t) l], pending[(size_t) l]);
                hasPending[(size_t) l].store (false);
                for (auto& v : player.v) if (v.on && v.lane == l) v.on = false;   // never read a sample that is going away
            }
    }

    double sr = 44100;
    Player player;
    std::vector<float> sendL, sendR;
    std::vector<Hit> hitsBuf, midiHits;
    dsp::Rng rng { 4242u };
    GroovePattern live;
    unsigned seenVersion = 0;
    double previewPos = -1;

    mutable std::mutex lock;
    GroovePattern pat, learned;
    bool hasLearned = false;
    std::string learnedName;
    double learnedBpm = 0, learnedSwing = 0.5;
    int learnedHits = 0;
    std::deque<GroovePattern> undoStack;
    std::deque<std::pair<GroovePattern, uint32_t>> history;
    int histPos = 0;
    uint32_t seed = 0;
    dsp::Rng seedRng { 0x5EEDu };
    std::atomic<unsigned> version { 1 };

    std::array<std::shared_ptr<const Sound>, L8> active, pending;
    std::array<std::atomic<bool>, L8> hasPending {};
    std::mutex swapLock;
    mutable std::mutex uiLock;
    std::array<std::shared_ptr<const Sound>, L8> uiSample;

    std::array<std::atomic<float>, NUM> pcopy {};
    std::atomic<double> playStep { -1.0 }, hostBpm { 120.0 };
    std::atomic<bool> preview { false };
    std::array<std::atomic<float>, L8> laneLight {};
    std::array<std::atomic<int>, 32> queue {};
    std::atomic<int> qWrite { 0 };
    int qRead = 0;
};

PluginDef makeDef()
{
    PluginDef d;
    d.name = "Gold Groove";
    d.tagline = "House & garage drum loop generator";
    d.isSynth = true;
    d.accent = 0xfff0c766; d.accent2 = 0xffb9852a; d.background = 0xff121114;
    d.canExportMidi = true;
    std::vector<std::string> genres (kGenres, kGenres + kNumGenres), kitsN (kKits, kKits + kNumKits), grooves (kGrooves, kGrooves + kNumGrooves);
    d.params.resize (NUM);
    d.params[GENRE]      = choice ("genre", "Genre", genres, 3);
    d.params[SOURCE]     = choice ("source", "Source", { "Genre", "Learned Groove" }, 0);
    d.params[BARS]       = choice ("bars", "Bars", { "1", "2", "4" }, 1);
    d.params[COMPLEXITY] = pct ("complexity", "Complexity", 0.4f);
    d.params[ENERGY]     = pct ("energy", "Energy", 0.6f);
    d.params[FILLS]      = toggle ("fills", "Fills", true);
    d.params[KIT]        = choice ("kit", "Kit", kitsN, 1);
    d.params[SWING]      = flt ("swing", "Swing", 50.0f, 75.0f, 60.0f, "%");
    d.params[SWING_GRID] = choice ("swinggrid", "Swing Grid", { "1/16", "1/8" }, 0);
    d.params[GROOVE]     = choice ("groove", "Groove", grooves, 1);
    d.params[HUMANIZE]   = pct ("humanize", "Humanize", 0.12f);
    d.params[ROOM]       = pct ("room", "Room", 0.12f);
    d.params[GLUE]       = pct ("glue", "Glue", 0.3f);
    d.params[VOLUME]     = flt ("volume", "Volume", -24.0f, 6.0f, 0.0f, "dB");
    const float panDef[L8] = { 0, 0, 0.05f, 0.15f, -0.15f, 0.3f, -0.3f, 0.2f };
    for (int l = 0; l < L8; ++l)
    {
        const std::string n = std::to_string (l), nm = grooveLaneName (l);
        d.params[(size_t) lp (K_LVL, l)]   = pct ("lvl" + n, nm + " Level", l == KICK ? 0.85f : 0.75f);
        d.params[(size_t) lp (K_PITCH, l)] = flt ("pitch" + n, nm + " Pitch", -12.0f, 12.0f, 0.0f, "st");
        d.params[(size_t) lp (K_DECAY, l)] = pct ("decay" + n, nm + " Decay", 1.0f);
        d.params[(size_t) lp (K_PAN, l)]   = flt ("pan" + n, nm + " Pan", -1.0f, 1.0f, panDef[l]);
        d.params[(size_t) lp (K_NUDGE, l)] = flt ("nudge" + n, nm + " Nudge", -30.0f, 30.0f, 0.0f, "ms");
        d.params[(size_t) lp (K_MUTE, l)]  = toggle ("mute" + n, nm + " Mute", false);
        d.params[(size_t) lp (K_SOLO, l)]  = toggle ("solo" + n, nm + " Solo", false);
    }
    d.presets = {
        { "Trap Rolling Hats", { { "genre", 8 }, { "swing", 50.0f }, { "groove", 0 }, { "kit", 4 }, { "complexity", 0.55f }, { "room", 0.08f } } },
        { "Boom Bap Hip Hop",  { { "genre", 9 }, { "swing", 58.0f }, { "groove", 6 }, { "kit", 5 }, { "humanize", 0.2f } } },
        { "R&B Pocket",        { { "genre", 10 }, { "swing", 56.0f }, { "groove", 2 }, { "kit", 2 }, { "room", 0.2f } } },
        { "Vintage Soul",      { { "genre", 11 }, { "swing", 57.0f }, { "groove", 2 }, { "kit", 5 }, { "room", 0.22f }, { "humanize", 0.25f } } },
        { "Gospel Shuffle",    { { "genre", 12 }, { "swing", 64.0f }, { "groove", 0 }, { "kit", 0 }, { "room", 0.3f }, { "complexity", 0.5f } } },
        { "UK Garage 2-Step",  { { "genre", 3 }, { "swing", 60.0f }, { "groove", 1 }, { "kit", 1 } } },
        { "Classic House",     { { "genre", 0 }, { "swing", 54.0f }, { "groove", 6 }, { "kit", 0 } } },
        { "Deep House Late Night", { { "genre", 1 }, { "swing", 56.0f }, { "groove", 2 }, { "kit", 2 }, { "room", 0.25f } } },
        { "Tech House Tool",   { { "genre", 2 }, { "swing", 52.0f }, { "groove", 5 }, { "kit", 3 }, { "glue", 0.5f } } },
        { "Speed Garage",      { { "genre", 4 }, { "swing", 56.0f }, { "groove", 1 }, { "kit", 1 } } },
        { "Bassline Bounce",   { { "genre", 5 }, { "swing", 55.0f }, { "groove", 3 }, { "kit", 3 } } },
        { "Afro House Rolling",{ { "genre", 6 }, { "swing", 55.0f }, { "groove", 4 }, { "kit", 2 }, { "complexity", 0.55f } } },
        { "UKG Breaks",        { { "genre", 7 }, { "swing", 58.0f }, { "groove", 1 }, { "kit", 1 }, { "complexity", 0.6f } } },
        { "Minimal & Dry",     { { "genre", 0 }, { "energy", 0.3f }, { "complexity", 0.2f }, { "room", 0.0f }, { "kit", 3 } } },
        { "Busy & Swung",      { { "genre", 3 }, { "energy", 0.9f }, { "complexity", 0.8f }, { "swing", 64.0f }, { "groove", 4 } } },
    };
    d.makeEngine = [] { return std::make_unique<GrooveEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
