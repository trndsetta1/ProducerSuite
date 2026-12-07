// PRISM DRUMS - a colourful drum machine: 12 pads you play from MIDI or the screen (ONE SHOT),
// a DRUM LOOP mode with an endless loop generator (Trap, Drill, Rage, Hip Hop, Boom Bap, R&B, Afrobeats,
// Pop, Gospel, Jersey Club) and an editable step grid, 6 built-in kits or your own samples on any pad,
// and three SOUND MODES with their own processing:
//   MODERN   Boost, Punch, Analog EQ, Grit, Shine, Tighten, Noise
//   VINTAGE  Drive, Punch, Tape, Sampler, Record, Tighten, Noise
//   TEXTURE  Resample, Instability, Delay, Gated Verb, Drive, Shine, Noise
// (Workflow inspired by free drum machines such as DRUMFLX; original implementation and original
// synthesized kits.)
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "../../../prismdrums/PrismApi.h"
#include <atomic>
#include <array>
#include <mutex>
#include <memory>
#include <deque>

using namespace suite;

namespace
{
constexpr int L8 = kPads;
enum Lane { KICK, BASS, SNARE, CLAP, HAT, OHAT, RIM, SNAP, PERC, TOM, SHAKER, CRASH };
enum P { PLAYMODE, GENRE, BARS, COMPLEXITY, ENERGY, FILLS, KIT, SWING, SWING_GRID, GROOVE, HUMANIZE,
         MODE,
         M_BOOST, M_PUNCH, M_EQ, M_GRIT, M_SHINE, M_TIGHTEN, M_NOISE,
         V_DRIVE, V_PUNCH, V_TAPE, V_SAMPLER, V_RECORD, V_TIGHTEN, V_NOISE,
         T_RESAMPLE, T_INSTAB, T_DELAY, T_GATED, T_DRIVE, T_SHINE, T_NOISE,
         GLUE, VOLUME, LANE_BASE };
enum LaneKind { K_LVL, K_PITCH, K_DECAY, K_PAN, K_NUDGE, K_MUTE, K_SOLO, K_NUM };
constexpr int NUM = LANE_BASE + K_NUM * L8;
inline int lp (int kind, int lane) { return LANE_BASE + kind * L8 + lane; }

const char* kGenres[] = { "Trap", "Drill", "Rage", "Hip Hop", "Boom Bap", "R&B", "Afrobeats", "Pop", "Gospel", "Jersey Club" };
constexpr int kNumGenres = 10;
enum { G_TRAP, G_DRILL, G_RAGE, G_HIPHOP, G_BOOMBAP, G_RNB, G_AFRO, G_POP, G_GOSPEL, G_JERSEY };
// how often the 808 follows the kick, per genre
const float k808Follow[kNumGenres] = { 0.9f, 0.9f, 0.95f, 0.6f, 0.0f, 0.7f, 0.3f, 0.2f, 0.0f, 0.0f };
const char* kKits[] = { "Neon Trap", "Ice Drill", "Candy Pop", "Dusty Soul", "Afro Sun", "Club Laser" };
constexpr int kNumKits = 6;
const char* kGrooves[] = { "None", "2-Step Shuffle", "Lazy Snare", "Pushed Hats", "Drunk", "Tight Club", "MPC Feel" };
constexpr int kNumGrooves = 7;

// 16-step templates: '.' = never, '1'..'9' = chance (9 = always)
// lanes: KICK, 808 (extra hits - it also follows the kick), SNARE, CLAP, HAT, OPEN HAT, RIM, SNAP, PERC, TOM, SHAKER, CRASH
const char* kTpl[kNumGenres][L8] = {
    // Trap
    { "9..2..6...7..3..", "...............2", "........6.....2.", "........9.......", "9797979797979797", "......2.......3.",
      ".......2......2.", "................", "...3......3.....", "..............2.", "2...2...2...2...", "3..............." },
    // Drill
    { "9......5..6....3", "......3......3..", "........9.....6.", "........4.......", "9.79.79.9.79.7.9", "................",
      "...3.......3....", "................", "..3.....3.......", ".............3..", "................", "2..............." },
    // Rage
    { "9..5..9...9..6..", "..............4.", "........6.......", "........9.......", "9.9.9.9.9.9.9.9.", "..3.......3.....",
      "................", "....3.......3...", ".....3.....3....", "...............3", "................", "4..............." },
    // Hip Hop
    { "9......6.38.....", "................", "....9.......9...", "....5.......5...", "9.7.9.7.9.7.9.7.", "..............3.",
      "......3......3..", "................", "...2......2....2", "................", "1.1.1.1.1.1.1.1.", "2..............." },
    // Boom Bap
    { "9......69.4....3", "................", "....9.......9...", "....2.......2...", "9.8.9.8.9.8.9.8.", "..............4.",
      "..2......2......", "................", "......2.......2.", "................", "3.3.3.3.3.3.3.3.", "................" },
    // R&B
    { "9.....6...5..3..", "..........3.....", "..2...2.3..2..3.", "....9.......9...", "7353735373537353", "......3.......4.",
      "..3.....4......3", "....6.......6...", "...4..3....4..3.", "................", "5.5.5.5.5.5.5.5.", "2..............." },
    // Afrobeats
    { "9...6..39...6..3", "................", "..............2.", "....9.......9...", "..9...9...9...9.", "......3.......3.",
      "...7..7...7..7..", "................", "9..6..9...9.6..5", ".......3......3.", "8686868686868686", "................" },
    // Pop
    { "9.......9.5.....", "................", "....9.......9...", "....9.......9...", "9.9.9.9.9.9.9.9.", "..............5.",
      "................", "....4.......4...", "................", "..............3.", "5353535353535353", "5..............." },
    // Gospel
    { "9.....4.6.7.....", "................", "....9..3....9.33", "....9.......9...", "9797979797979797", "..3.......3.....",
      "..3...3...3...3.", "................", "...3.......3....", "............3.33", "6.6.6.6.6.6.6.6.", "3..............." },
    // Jersey Club
    { "9...9...9.9.9...", "................", "................", "....9.......9...", "..9...9...9...9.", "................",
      "................", "................", "...3...3..3.....", "................", "................", "3..............." },
};
const float kTarget[L8] = { 0.95f, 0.9f, 0.7f, 0.7f, 0.45f, 0.42f, 0.5f, 0.55f, 0.55f, 0.6f, 0.35f, 0.38f };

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
    Sound s; s.rate = 48000; s.name = std::string (kKits[kit]) + " " + padName (lane);
    const double sr = s.rate;
    dsp::Rng rng (777u + (uint32_t) (kit * 31 + lane * 7));
    static const double secsL[L8] = { 0.75, 2.0, 0.4, 0.5, 0.15, 0.7, 0.12, 0.25, 0.45, 0.6, 0.2, 2.2 };
    const double secs = secsL[lane];
    const int n = (int) (secs * sr);
    s.L.assign ((size_t) n, 0.0f); s.R.assign ((size_t) n, 0.0f);
    // per-kit flavour:          Neon Trap, Ice Drill, Candy Pop, Dusty Soul, Afro Sun, Club Laser
    const float kickF[kNumKits] = { 50, 55, 58, 52, 54, 60 }, kickSweep[kNumKits] = { 4.5f, 3.5f, 5.0f, 3.0f, 3.2f, 5.5f },
                kickDec[kNumKits] = { 0.35f, 0.30f, 0.25f, 0.32f, 0.30f, 0.22f }, kickDrive[kNumKits] = { 0.5f, 0.4f, 0.6f, 0.5f, 0.3f, 0.9f };
    const float bassF[kNumKits] = { 43.65f, 46.25f, 49.0f, 41.2f, 49.0f, 55.0f }, bassDec[kNumKits] = { 1.4f, 1.1f, 0.7f, 0.9f, 0.8f, 0.6f },
                bassDrive[kNumKits] = { 0.35f, 0.55f, 0.2f, 0.3f, 0.2f, 0.7f };
    const float clapBp[kNumKits] = { 1300, 1150, 1500, 1000, 1250, 1400 }, clapTail[kNumKits] = { 0.16f, 0.12f, 0.10f, 0.2f, 0.14f, 0.18f };
    const float snTone[kNumKits] = { 200, 240, 210, 180, 220, 195 }, snNoise[kNumKits] = { 0.8f, 0.7f, 0.85f, 0.6f, 0.75f, 0.9f };
    const float hatHp[kNumKits] = { 8500, 9000, 8000, 6500, 7500, 9500 }, hatDec[kNumKits] = { 0.035f, 0.03f, 0.04f, 0.055f, 0.045f, 0.03f },
                ohDec[kNumKits] = { 0.28f, 0.24f, 0.30f, 0.40f, 0.35f, 0.26f };
    const float percF[kNumKits] = { 420, 600, 520, 300, 260, 800 };
    const float tomF[kNumKits] = { 130, 110, 150, 120, 140, 100 };
    const float snapBp[kNumKits] = { 2300, 2600, 2400, 2000, 2200, 2800 };
    const float crashHp[kNumKits] = { 5000, 5500, 6000, 4000, 4500, 6500 }, crashDec[kNumKits] = { 1.2f, 1.0f, 0.9f, 1.4f, 1.1f, 0.8f };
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
            case BASS:   // 808: a long tuned sine with a pitch drop and some drive
            {
                const double f = bassF[kit] * (1.0 + 1.2 * std::exp (-t / 0.05));
                ph += f / sr; ph -= std::floor (ph);
                const double env = t < 0.05 ? 1.0 : std::exp (-(t - 0.05) / bassDec[kit]);
                x = (float) (std::sin (dsp::TWO_PI * ph) * env);
                if (t < 0.003) x += rng.bi() * 0.2f * (float) (1.0 - t / 0.003);
                x = std::tanh (x * (1.0f + bassDrive[kit] * 4.0f)) / std::tanh (1.0f + bassDrive[kit] * 4.0f);
                x *= (float) std::min (1.0, t / 0.0015);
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
            case HAT: case OHAT: case CRASH:
            {
                const double hpF = lane == CRASH ? crashHp[kit] : hatHp[kit];
                if (i == 0) { hp1.highpass (hpF, 0.7, sr); hp2.highpass (hpF, 0.7, sr); f1.set (lane == CRASH ? 7000 : 10000, lane == CRASH ? 0.6 : 1.2, sr); }
                float m = 0;
                const double mul = lane == CRASH ? 2.1 : 1.4;
                for (int k = 0; k < 6; ++k) { mph[(size_t) k] += metal[k] * mul / sr; mph[(size_t) k] -= std::floor (mph[(size_t) k]); m += mph[(size_t) k] < 0.5 ? 1.0f : -1.0f; }
                const float src = m * (lane == CRASH ? 0.2f : 0.12f) + rng.bi() * (kit == 3 ? 0.8f : 0.55f);
                f1.process (src);
                float y = hp2.process (hp1.process (f1.bp + src * 0.3f));
                const double dec = lane == HAT ? hatDec[kit] : lane == OHAT ? ohDec[kit] : crashDec[kit];
                x = y * (float) std::exp (-t / dec) * (float) std::min (1.0, t / (lane == CRASH ? 0.002 : 0.0005)) * 2.0f;
                break;
            }
            case SHAKER:
            {
                if (i == 0) { f1.set (kit == 2 ? 9000 : 7000, 0.9, sr); hp1.highpass (4500, 0.7, sr); }
                f1.process (rng.bi());
                const double env = std::min (1.0, t / 0.009) * std::exp (-std::max (0.0, t - 0.009) / 0.045);
                x = hp1.process (f1.bp) * (float) env * 2.0f;
                break;
            }
            case PERC:
            {
                const double f = percF[kit] * (1.0 + 0.25 * std::exp (-t / 0.02));
                ph += f / sr; ph -= std::floor (ph);
                if (kit == 5) // cowbell-ish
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
            case TOM:
            {
                if (i == 0) f1.set (900, 1.0, sr);
                const double f = tomF[kit] * (1.0 + 0.5 * std::exp (-t / 0.04));
                ph += f / sr; ph -= std::floor (ph);
                f1.process (rng.bi());
                x = (float) std::sin (dsp::TWO_PI * ph) * (float) std::exp (-t / 0.22) + f1.bp * 0.5f * (float) std::exp (-t / 0.012);
                x *= (float) std::min (1.0, t / 0.0008);
                break;
            }
            case SNAP:   // finger snap: a short, bright burst
            {
                if (i == 0) { f1.set (snapBp[kit], 2.5, sr); f2.set (1100, 1.5, sr); }
                const float nz = rng.bi();
                f1.process (nz); f2.process (nz);
                const double env = std::min (1.0, t / 0.0008) * std::exp (-t / 0.028);
                x = f1.bp * (float) env * 3.0f + f2.bp * (float) std::exp (-t / 0.01) * 1.2f;
                break;
            }
            case RIM: default:
            {
                if (i == 0) f1.set (kit == 3 ? 1500 : 1900, 4.0, sr);
                ph += 1700.0 / sr; ph -= std::floor (ph);
                const float nz = rng.bi() * (float) std::exp (-t / 0.003);
                f1.process (nz + (float) std::sin (dsp::TWO_PI * ph) * 0.3f);
                x = f1.bp * (float) std::exp (-t / 0.025) * 3.0f;
                break;
            }
        }
        s.L[(size_t) i] = x;
    }
    // a touch of stereo for hats / shakers / percs / toms / crash, mono for the rest
    if (lane == HAT || lane == OHAT || lane == SHAKER || lane == PERC || lane == TOM || lane == CRASH)
    {
        const int d = (int) (sr * (lane == CRASH ? 0.0007 : 0.0004));
        for (int i = n - 1; i >= 0; --i) s.R[(size_t) i] = i >= d ? s.L[(size_t) (i - d)] : 0.0f;
    }
    else s.R = s.L;
    if (kit == 3)   // "Dusty Soul": darker and a little crunchy, like an old sampler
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
    normalise (s, kTarget[lane]);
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

//------------------------------------------------------------------------------ SOUND MODES (the processing on the whole drum mix)
struct FxSettings
{
    int mode = 0;            // 0 Modern, 1 Vintage, 2 Texture
    std::array<float, 7> k {};
    float glue = 0.3f, vol = 1.0f;
    double bpm = 120;
};

struct ModeFX
{
    double sr = 44100;
    // transient shaper (punch / tighten)
    float envF = 0, envS = 0, gSm = 1, aF = 0, rF = 0, aS = 0, rS = 0;
    // noise / crackle follower
    float envN = 0, aN = 0, rN = 0;
    dsp::Rng rng { 0x51A7u };
    dsp::Biquad nzHp, nzLp, crk;
    // modern
    std::array<dsp::Biquad, 2> boostLs, eq1, eq2, eq3, shineHs, excHp;
    // vintage
    std::array<dsp::Biquad, 2> tapeBump, tapeLp, recHp, recLp;
    std::array<dsp::DelayLine, 2> wow;
    float wowBase = 0; double wowPh = 0, flutPh = 0; float walk = 0;
    // sampler / resample (sample-and-hold + bit depth)
    struct Crush
    {
        std::array<dsp::Biquad, 2> pre, post;
        double acc = 0; float hl = 0, hr = 0; float lastS = -1;
        void config (float rate, double sr)
        {
            const double fc = std::min ((double) rate * 0.45, sr * 0.45);
            for (auto& b : pre) b.lowpass (std::min ((double) rate * 0.5, sr * 0.45), 0.6, sr);
            for (auto& b : post) b.lowpass (fc, 0.7, sr);
        }
    } sampler, resamp;
    dsp::PitchShifter octL, octR;
    // texture
    std::array<dsp::DelayLine, 2> echo;
    dsp::OnePole echoLpL, echoLpR;
    dsp::FDNReverb verb;
    float gateEnv = 0, gateGain = 0; int gateHold = 0;
    std::array<float, 32> last {};

    void prepare (double s)
    {
        sr = s;
        aF = dsp::timeCoeff (0.0003, sr); rF = dsp::timeCoeff (0.03, sr);
        aS = dsp::timeCoeff (0.012, sr);  rS = dsp::timeCoeff (0.15, sr);
        aN = dsp::timeCoeff (0.005, sr);  rN = dsp::timeCoeff (0.8, sr);
        nzHp.highpass (1500, 0.7, sr); nzLp.lowpass (10000, 0.7, sr); crk.lowpass (3000, 0.7, sr);
        for (auto& b : excHp) b.highpass (3000, 0.7, sr);
        for (auto& w : wow) w.prepare ((int) (sr * 0.03));
        for (auto& e : echo) e.prepare ((int) (sr * 1.6));
        echoLpL.setLP (4500, sr); echoLpR.setLP (4500, sr);
        octL.prepare (sr, 0.04f); octR.prepare (sr, 0.04f);
        verb.prepare (sr); verb.setParams (0.85f, 2.2f, 7000.0f, 0.004f, 0.15f, false);
        for (auto& x : last) x = -99.0f;
        reset();
    }
    void reset()
    {
        envF = envS = envN = 0; gSm = 1;
        for (auto* arr : { &boostLs, &eq1, &eq2, &eq3, &shineHs, &excHp, &tapeBump, &tapeLp, &recHp, &recLp })
            for (auto& b : *arr) b.reset();
        for (auto& w : wow) w.reset();
        for (auto& e : echo) e.reset();
        echoLpL.reset(); echoLpR.reset();
        verb.reset(); octL.reset(); octR.reset();
        gateEnv = gateGain = 0; gateHold = 0;
        sampler.acc = resamp.acc = 0;
    }

    static float drive (float x, float d)
    {
        if (d < 0.001f) return x;
        const float k = 1.0f + d * 5.0f, b = 0.15f * d;
        return (std::tanh (x * k + b) - std::tanh (b)) / (1.0f + 0.3f * d);
    }
    bool changed (int slot, float v) { if (std::fabs (last[(size_t) slot] - v) < 1e-4f) return false; last[(size_t) slot] = v; return true; }

    // recompute filters only when a control moved
    void configure (const FxSettings& f)
    {
        if (changed (0, f.mode == 0 ? f.k[0] : -5.0f)) for (auto& b : boostLs) b.lowShelf (60, f.k[0] * 6.0, sr);
        if (changed (1, f.mode == 0 ? f.k[2] : -5.0f))
        {
            const float e = f.k[2];
            for (int c = 0; c < 2; ++c)
            {
                if (e >= 0) { eq1[(size_t) c].lowShelf (70, 3.0 * e, sr); eq2[(size_t) c].highShelf (5000, 7.0 * e, sr); eq3[(size_t) c].peak (400, 0.8, -2.0 * e, sr); }
                else        { eq1[(size_t) c].lowShelf (180, -4.0 * e, sr); eq2[(size_t) c].highShelf (4000, 8.0 * e, sr); eq3[(size_t) c].peak (2500, 0.8, 2.0 * e, sr); }
            }
        }
        const float shine = f.mode == 0 ? f.k[4] : f.mode == 2 ? f.k[5] : 0.0f;
        if (changed (2, shine)) for (auto& b : shineHs) b.highShelf (9000, shine * 8.0, sr);
        if (f.mode == 1 && changed (3, f.k[2]))
            for (int c = 0; c < 2; ++c) { tapeBump[(size_t) c].lowShelf (90, 3.0 * f.k[2], sr); tapeLp[(size_t) c].lowpass (20000.0 - f.k[2] * 12000.0, 0.707, sr); }
        if (f.mode == 1 && changed (4, f.k[4]))
            for (int c = 0; c < 2; ++c) { recHp[(size_t) c].highpass (20.0 + f.k[4] * 100.0, 0.707, sr); recLp[(size_t) c].lowpass (18000.0 - f.k[4] * 12500.0, 0.707, sr); }
        if (f.mode == 1 && changed (5, f.k[3])) sampler.config (crushRate (f.k[3], 9000.0f), sr);
        if (f.mode == 2 && changed (6, f.k[0])) resamp.config (crushRate (f.k[0] * 0.85f, 6000.0f), sr);
    }
    float crushRate (float amt, float lowest) const { return (float) std::min (sr, 48000.0) * std::pow (lowest / 48000.0f, std::pow (amt, 0.7f)); }

    void crush (Crush& c, float& l, float& r, float amt, float lowest, float bitsLost)
    {
        if (amt < 0.001f) return;
        const float rate = crushRate (amt, lowest);
        const float bits = 16.0f - bitsLost * amt;
        const float q = std::pow (2.0f, 1.0f - bits);
        const float pl = c.pre[0].process (l), pr = c.pre[1].process (r);
        c.acc += rate / sr;
        if (c.acc >= 1.0) { c.acc -= std::floor (c.acc); c.hl = std::round (pl / q) * q; c.hr = std::round (pr / q) * q; }
        l = c.post[0].process (c.hl); r = c.post[1].process (c.hr);
    }

    float noiseSample (float amt, float crackle)
    {
        float y = nzLp.process (nzHp.process (rng.bi())) * amt * 0.05f;
        if (crackle > 0.0f && rng.uni() < crackle * 0.0006f) y += crk.process (rng.bi() * crackle * 0.6f);
        else y += crk.process (0.0f);
        return y * std::min (1.0f, envN * 8.0f);
    }

    void process (float* L, float* R, const float* sL, const float* sR, int n, const FxSettings& f, float& peak)
    {
        configure (f);
        const auto& k = f.k;
        const float punch = f.mode == 0 ? k[1] : f.mode == 1 ? k[1] : 0.0f;
        const float tight = f.mode == 0 ? k[5] : f.mode == 1 ? k[5] : 0.0f;
        const float noise = k[6];
        const double beat = 60.0 / std::max (40.0, f.bpm);
        const float echoT = (float) std::min (sr * 1.5, beat * 0.75 * sr);
        dsp::Compressor& c = comp;
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            const float det = std::max (std::fabs (l), std::fabs (r));
            envN += (det > envN ? aN : rN) * (det - envN);
            // punch / tighten
            if (punch > 0.001f || tight > 0.001f)
            {
                envF += (det > envF ? aF : rF) * (det - envF);
                envS += (det > envS ? aS : rS) * (det - envS);
                const float ratio = (envF + 1e-5f) / (envS + 1e-5f);
                float g = ratio > 1.0f ? std::pow (ratio, punch * 1.5f) : std::pow (ratio, tight * 3.0f);
                g = std::clamp (g, 0.05f, 4.0f);
                gSm += 0.03f * (g - gSm);
                l *= gSm; r *= gSm;
            }
            if (f.mode == 0)        // MODERN
            {
                if (k[0] > 0.001f)
                {
                    l = boostLs[0].process (l) * (1.0f + k[0] * 1.5f); r = boostLs[1].process (r) * (1.0f + k[0] * 1.5f);
                    l += k[0] * (std::tanh (l) - l); r += k[0] * (std::tanh (r) - r);
                }
                if (std::fabs (k[2]) > 0.001f)
                {
                    l = eq3[0].process (eq2[0].process (eq1[0].process (l)));
                    r = eq3[1].process (eq2[1].process (eq1[1].process (r)));
                }
                if (k[3] > 0.001f)
                {
                    const float g = k[3], q = std::pow (2.0f, 1.0f - (16.0f - 10.0f * g));
                    auto grit = [&] (float x) { float w = std::tanh (x * (1.0f + g * 10.0f)) * 0.6f; w = std::round (w / q) * q; return x + std::min (1.0f, g * 1.5f) * (w - x); };
                    l = grit (l); r = grit (r);
                }
                if (k[4] > 0.001f)
                {
                    l = shineHs[0].process (l); r = shineHs[1].process (r);
                    l += std::tanh (excHp[0].process (l) * 4.0f) * 0.25f * k[4];
                    r += std::tanh (excHp[1].process (r) * 4.0f) * 0.25f * k[4];
                }
                const float nz = noise > 0.001f ? noiseSample (noise, noise * 0.5f) : 0.0f;
                l += nz; r += nz;
            }
            else if (f.mode == 1)   // VINTAGE
            {
                l = drive (l, k[0]); r = drive (r, k[0]);
                if (k[2] > 0.001f)
                {
                    wowBase += 0.0005f * (k[2] * 1.0f - wowBase);
                    wowPh += 0.7 / sr; if (wowPh >= 1) wowPh -= 1;
                    const float d = (float) ((1.0 + wowBase + k[2] * 0.5 * std::sin (dsp::TWO_PI * wowPh)) * 0.001 * sr);
                    wow[0].push (l); wow[1].push (r);
                    l = wow[0].readCubic (d); r = wow[1].readCubic (d);
                    l = std::tanh (l * (1.0f + k[2] * 2.0f)) / (1.0f + k[2] * 0.6f); r = std::tanh (r * (1.0f + k[2] * 2.0f)) / (1.0f + k[2] * 0.6f);
                    l = tapeLp[0].process (tapeBump[0].process (l)); r = tapeLp[1].process (tapeBump[1].process (r));
                }
                crush (sampler, l, r, k[3], 9000.0f, 4.0f);
                if (k[4] > 0.001f)
                {
                    l = recLp[0].process (recHp[0].process (l)); r = recLp[1].process (recHp[1].process (r));
                    l += k[4] * 0.3f * (std::tanh (l) - l); r += k[4] * 0.3f * (std::tanh (r) - r);
                    l *= 1.0f + k[4] * 0.5f; r *= 1.0f + k[4] * 0.5f;
                }
                const float nz = (noise > 0.001f || k[4] > 0.001f) ? noiseSample (noise, k[4] + noise * 0.3f) : 0.0f;
                l += nz; r += nz;
            }
            else                    // TEXTURE
            {
                if (k[0] > 0.001f)
                {
                    const float ol = octL.process (l, 0.5f), orr = octR.process (r, 0.5f);
                    l += k[0] * 0.5f * ol; r += k[0] * 0.5f * orr;
                    crush (resamp, l, r, k[0] * 0.85f, 6000.0f, 6.0f);
                }
                if (k[1] > 0.001f)
                {
                    wowBase += 0.0005f * (k[1] * 4.5f - wowBase);
                    wowPh += 0.5 / sr; if (wowPh >= 1) wowPh -= 1;
                    flutPh += 6.0 / sr; if (flutPh >= 1) flutPh -= 1;
                    walk += (rng.bi() * 0.02f - walk * 0.0005f) * 0.05f;
                    walk = std::clamp (walk, -1.0f, 1.0f);
                    const double mod = k[1] * (4.0 * (0.6 * std::sin (dsp::TWO_PI * wowPh) + 0.4 * walk) + 0.3 * std::sin (dsp::TWO_PI * flutPh));
                    const float d = (float) ((1.0 + wowBase + mod) * 0.001 * sr);
                    wow[0].push (l); wow[1].push (r);
                    l = wow[0].readCubic (std::max (1.0f, d)); r = wow[1].readCubic (std::max (1.0f, d));
                    const float am = 1.0f - k[1] * 0.12f * (0.5f + 0.5f * (float) std::sin (dsp::TWO_PI * wowPh * 3.0));
                    l *= am; r *= am;
                }
                {
                    const float yl = echo[0].read (echoT), yr = echo[1].read (echoT);
                    const float fb = 0.25f + k[2] * 0.35f;
                    const float in = k[2] > 0.001f ? 0.5f * (l + r) : 0.0f;
                    echo[0].push (in + echoLpR.lp (yr) * fb);
                    echo[1].push (echoLpL.lp (yl) * fb);
                    l += yl * k[2] * 0.6f; r += yr * k[2] * 0.6f;
                }
                if (k[3] > 0.001f)
                {
                    const float sdet = std::max (std::fabs (sL[i]), std::fabs (sR[i]));
                    gateEnv += (sdet > gateEnv ? 0.3f : 0.002f) * (sdet - gateEnv);
                    if (gateEnv > 0.02f) gateHold = (int) (0.18 * sr);
                    else if (gateHold > 0) --gateHold;
                    gateGain += (gateHold > 0 ? 0.01f : 0.0009f) * ((gateHold > 0 ? 1.0f : 0.0f) - gateGain);
                    float vl, vr; verb.process (sL[i], sR[i], vl, vr);
                    l += vl * gateGain * k[3] * 1.8f; r += vr * gateGain * k[3] * 1.8f;
                }
                l = drive (l, k[4]); r = drive (r, k[4]);
                if (k[5] > 0.001f)
                {
                    l = shineHs[0].process (l); r = shineHs[1].process (r);
                    l += std::tanh (excHp[0].process (l) * 4.0f) * 0.25f * k[5];
                    r += std::tanh (excHp[1].process (r) * 4.0f) * 0.25f * k[5];
                }
                const float nz = noise > 0.001f ? noiseSample (noise, noise * 0.4f) : 0.0f;
                l += nz; r += nz;
            }
            // glue + volume + a soft safety clip
            if (f.glue > 0.001f)
            {
                const float g = c.gain (std::max (std::fabs (l), std::fabs (r)), -6.0f - f.glue * 16.0f, 2.0f + f.glue * 2.5f, 8.0f, 120.0f);
                const float mk = 1.0f + f.glue * 0.9f;
                l *= g * mk; r *= g * mk;
            }
            l *= f.vol; r *= f.vol;
            l = std::tanh (l * 0.9f) / 0.9f; r = std::tanh (r * 0.9f) / 0.9f;
            if (! std::isfinite (l) || ! std::isfinite (r)) { l = r = 0; reset(); }
            L[i] = l; R[i] = r;
            peak = std::max (peak, std::max (std::fabs (l), std::fabs (r)));
        }
    }
    dsp::Compressor comp;
};

//------------------------------------------------------------------------------ player (used live and for offline renders)
struct SoundSet { std::array<const Sound*, L8> s {}; };

struct LaneParams { float lvl = 0.8f, pitch = 0, decay = 1, pan = 0; bool on = true; };

struct Player
{
    struct V { bool on = false; double pos = 0, inc = 1; float gain = 0, env = 1, envCoef = 1, fade = 1, fadeStep = 0, pl = 1, pr = 1; int lane = 0; uint32_t age = 0; };
    std::array<V, 32> v;
    double sr = 44100;
    uint32_t age = 0;
    ModeFX fx;
    std::array<float, L8> hitLevel {};

    void prepare (double s) { sr = s; fx.prepare (s); fx.comp.prepare (s); for (auto& x : v) x.on = false; }
    void reset() { for (auto& x : v) x.on = false; fx.reset(); }

    static bool mono (int lane) { return lane == KICK || lane == BASS || lane == OHAT || lane == HAT || lane == SNARE || lane == CLAP || lane == CRASH; }

    void trigger (int lane, float vel, const SoundSet& ss, const std::array<LaneParams, L8>& lpar)
    {
        const Sound* snd = ss.s[(size_t) lane];
        if (snd == nullptr || snd->len() == 0 || vel <= 0) return;
        const auto& P = lpar[(size_t) lane];
        // monophonic pads and the hat choke
        const float quick = (float) (1.0 / (0.004 * sr));
        if (mono (lane)) for (auto& x : v) if (x.on && x.lane == lane) x.fadeStep = quick;
        if (lane == HAT) for (auto& x : v) if (x.on && x.lane == OHAT) x.fadeStep = quick;
        V* pick = nullptr;
        for (auto& x : v) if (! x.on) { pick = &x; break; }
        if (pick == nullptr) { pick = &v[0]; for (auto& x : v) if (x.age < pick->age) pick = &x; }
        V& x = *pick;
        x.on = true; x.lane = lane; x.pos = 0; x.age = ++age;
        x.inc = snd->rate / sr * std::pow (2.0, P.pitch / 12.0);
        const float vg = vel * vel * 0.7f + vel * 0.3f;
        x.gain = P.lvl * P.lvl * 0.6f * vg;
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
            const float send = x.lane == KICK || x.lane == BASS ? 0.05f : x.lane == CLAP || x.lane == SNARE || x.lane == RIM || x.lane == SNAP ? 0.6f : 0.35f;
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
};

struct Hit { double t; int lane; float vel; };

// All hits of the pattern whose time (in steps, loop repeated) falls in [a, b)
void collectHits (const PrismPattern& pat, const Timing& tm, double a, double b, std::vector<Hit>& out, float humanize, dsp::Rng& rng)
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
struct GenSettings { int genre = 0; int bars = 2; float complexity = 0.4f, energy = 0.6f; bool fills = true; };

float templateChance (char c) { return c == '.' ? 0.0f : c == '9' ? 1.0f : (float) (c - '0') / 9.0f; }

float baseVel (int lane, int step, float chance, dsp::Rng& rng)
{
    const int q = step & 3;
    float v = 0.8f;
    switch (lane)
    {
        case KICK: v = q == 0 ? 1.0f : 0.85f; break;
        case BASS: v = 0.95f; break;
        case CLAP: v = 0.95f; break;
        case SNARE: v = chance < 0.6f ? 0.42f : 0.9f; break;
        case HAT: v = q == 2 ? 0.88f : q == 0 ? 0.62f : 0.5f; break;
        case OHAT: v = 0.8f; break;
        case SHAKER: { static const float a[4] = { 0.62f, 0.42f, 0.8f, 0.48f }; v = a[q]; break; }
        case PERC: v = 0.72f; break;
        case SNAP: v = 0.85f; break;
        case TOM: v = 0.8f; break;
        case CRASH: v = 0.8f; break;
        default: v = 0.66f; break;
    }
    return std::clamp (v * (0.86f + 0.14f * rng.uni()), 0.05f, 1.0f);
}

bool optionalLane (int l) { return l == PERC || l == RIM || l == OHAT || l == SNAP || l == TOM || l == SHAKER || l == CRASH; }

void generatePattern (const GenSettings& g, uint32_t seed, PrismPattern& out, int onlyLane = -1)
{
    dsp::Rng rng (seed ? seed : 1u);
    const int bars = g.bars, steps = bars * 16;
    PrismPattern p = out;
    p.steps = steps;
    const int genre = std::clamp (g.genre, 0, kNumGenres - 1);
    const float c = g.complexity, e = g.energy;
    const bool rolls = genre == G_TRAP || genre == G_DRILL || genre == G_RAGE;
    for (int l = 0; l < L8; ++l)
    {
        if (onlyLane >= 0 && l != onlyLane && ! (onlyLane == KICK && l == BASS)) { for (int r = 0; r < rng.range (1, 3); ++r) rng.next(); continue; }
        auto& lane = p.lane[(size_t) l];
        for (auto& st : lane) st = {};
        // optional pads can sit out at low energy
        if (optionalLane (l) && onlyLane != l && rng.uni() > 0.3f + e * 0.9f) continue;
        std::array<PrismStep, 16> bar0 {};
        for (int s = 0; s < 16; ++s)
        {
            float pc = templateChance (kTpl[genre][l][s]);
            if (pc < 0.99f && pc > 0) pc = std::clamp (pc * (0.35f + 1.3f * e), 0.0f, 0.97f);
            if (pc == 0 && l != KICK && l != CLAP && l != BASS && l != CRASH && l != TOM) pc = c * c * 0.06f * ((s & 1) ? 0.5f : 1.0f);   // complexity adds surprise hits
            if (rng.uni() < pc)
            {
                auto& st = bar0[(size_t) s];
                st.vel = (uint8_t) std::clamp ((int) (127 * baseVel (l, s, pc, rng)), 1, 127);
                st.ratchet = 1;
                if (rolls && l == HAT)
                {
                    // trap / drill hat rolls: 1/32 (2), triplets (3) and 1/64 bursts (4), more with complexity
                    if (rng.uni() < 0.1f + c * 0.3f) { const float r = rng.uni(); st.ratchet = (uint8_t) (r < 0.45f ? 2 : r < 0.85f ? 3 : 4); }
                }
                else if ((l == HAT || l == SHAKER || l == SNARE) && rng.uni() < c * 0.14f) st.ratchet = (uint8_t) (c > 0.7f && rng.uni() < 0.4f ? 3 : 2);
            }
        }
        if (l == KICK) bar0[0].vel = std::max<uint8_t> (bar0[0].vel, 120);   // the backbone
        for (int b = 0; b < bars; ++b)
            for (int s = 0; s < 16; ++s)
            {
                PrismStep st = bar0[(size_t) s];
                if (b > 0 && l != CRASH && (l != KICK || genre != G_JERSEY))
                {
                    // later bars: a few changes, more with complexity
                    const float tchance = templateChance (kTpl[genre][l][s]);
                    if (tchance < 0.99f && rng.uni() < c * 0.16f)
                    {
                        if (st.vel) st.vel = 0;
                        else if (tchance > 0 || rng.uni() < 0.3f) { st.vel = (uint8_t) (127 * baseVel (l, s, 0.4f, rng)); st.ratchet = 1; }
                    }
                }
                if (b > 0 && l == CRASH) st = {};   // the crash only marks the top of the loop
                lane[(size_t) (b * 16 + s)] = st;
            }
    }
    // the 808 rides with the kick (plus its own extra hits)
    if (onlyLane < 0 || onlyLane == BASS || onlyLane == KICK)
    {
        const float follow = k808Follow[genre];
        for (int s = 0; s < steps; ++s)
        {
            const auto& k = p.lane[KICK][(size_t) s];
            auto& b = p.lane[BASS][(size_t) s];
            if (k.vel > 0 && rng.uni() < follow * (0.8f + 0.2f * e)) { b.vel = (uint8_t) std::clamp ((int) k.vel, 90, 127); b.ratchet = 1; b.offset = k.offset; }
        }
    }
    // open hat replaces a closed hat on the same step
    for (int s = 0; s < steps; ++s)
        if (p.lane[OHAT][(size_t) s].vel && p.lane[HAT][(size_t) s].vel) p.lane[HAT][(size_t) s].vel = 0;
    // fill at the end of the loop
    if (g.fills && (onlyLane < 0 || onlyLane == SNARE || onlyLane == CLAP || onlyLane == KICK || onlyLane == TOM) && rng.uni() < 0.5f + c * 0.5f)
    {
        const int end = steps;
        const int type = rng.range (0, 4);
        if (type == 0 && (onlyLane < 0 || onlyLane == SNARE))       // snare roll
        {
            const int from = end - (c > 0.6f ? 8 : 4);
            for (int s = from; s < end; ++s) { auto& st = p.lane[SNARE][(size_t) s]; st.vel = (uint8_t) (55 + 70 * (s - from) / std::max (1, end - from - 1)); st.ratchet = (uint8_t) (s >= end - 2 && c > 0.5f ? 2 : 1); st.offset = 0; }
        }
        else if (type == 1 && (onlyLane < 0 || onlyLane == CLAP))  // clap pickup
        {
            for (int s : { end - 3, end - 2, end - 1 }) { auto& st = p.lane[CLAP][(size_t) s]; st.vel = (uint8_t) (70 + 15 * (s - end + 3)); st.ratchet = 1; st.offset = 0; }
        }
        else if (type == 2 && (onlyLane < 0 || onlyLane == KICK))  // kick (and 808) drop on the last beat
        {
            for (int s = end - 4; s < end; ++s) { p.lane[KICK][(size_t) s].vel = 0; p.lane[BASS][(size_t) s].vel = 0; }
            if (onlyLane < 0) { auto& st = p.lane[SNARE][(size_t) (end - 2)]; st.vel = 110; st.ratchet = 2; }
        }
        else if (type == 3 && (onlyLane < 0 || onlyLane == TOM))   // tom run down
        {
            for (int s = end - 4; s < end; ++s) { auto& st = p.lane[TOM][(size_t) s]; st.vel = (uint8_t) (120 - 12 * (s - end + 4)); st.ratchet = 1; st.offset = 0; }
        }
        else if (onlyLane < 0)                                        // hat lift
        {
            auto& st = p.lane[OHAT][(size_t) (end - 2)]; st.vel = 112; st.ratchet = 1;
            p.lane[HAT][(size_t) (end - 2)].vel = 0;
            auto& h = p.lane[HAT][(size_t) (end - 1)]; h.vel = 90; h.ratchet = 3;
        }
    }
    if (onlyLane >= 0)
    {
        out.lane[(size_t) onlyLane] = p.lane[(size_t) onlyLane]; out.steps = steps;
        if (onlyLane == HAT || onlyLane == OHAT) { out.lane[HAT] = p.lane[HAT]; out.lane[OHAT] = p.lane[OHAT]; }
        if (onlyLane == KICK) out.lane[BASS] = p.lane[BASS];
    }
    else out = p;
}
class PrismEngine : public Engine, public PrismApi
{
public:
    PrismEngine()
    {
        const auto& d = getPluginDef();
        for (int i = 0; i < NUM; ++i) pcopy[(size_t) i].store (d.params[(size_t) i].def);
        kits();
        // a first loop so there is something to hear straight away
        GenSettings g = settings();
        seed = 20260;
        generatePattern (g, seed, pat);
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

    // ---------------------------------------------------------------- PrismApi
    void getPattern (PrismPattern& p, PrismInfo& info) const override
    {
        std::lock_guard<std::mutex> g (lock);
        p = pat;
        info.playStep = playStep.load();
        info.hostBpm = hostBpm.load();
        info.previewing = preview.load();
        info.historyPos = histPos; info.historySize = (int) history.size();
        info.seed = seed;
        info.canUndo = ! undoStack.empty();
        info.outLevel = outLight.load();
        for (int l = 0; l < L8; ++l) info.padLevel[(size_t) l] = laneLight[(size_t) l].load();
    }
    void beginEdit() override
    {
        std::lock_guard<std::mutex> g (lock);
        undoStack.push_back (pat);
        if (undoStack.size() > 60) undoStack.pop_front();
    }
    void setStep (int lane, int step, const PrismStep& s) override
    {
        if (lane < 0 || lane >= L8 || step < 0 || step >= kMaxSteps) return;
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
    void setGenParams (int genre, int bars, float complexity, float energy, bool fills) override
    {
        pcopy[GENRE].store ((float) genre);
        pcopy[BARS].store (bars >= 4 ? 2.0f : bars >= 2 ? 1.0f : 0.0f);
        pcopy[COMPLEXITY].store (complexity); pcopy[ENERGY].store (energy); pcopy[FILLS].store (fills ? 1.0f : 0.0f);
    }
    void generate() override
    {
        const GenSettings gs = settings();
        std::lock_guard<std::mutex> g (lock);
        undoStack.push_back (pat); if (undoStack.size() > 60) undoStack.pop_front();
        seed = seedRng.next() % 900000u + 1000u;
        generatePattern (gs, seed, pat);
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
        generatePattern (g2, seedRng.next() | 1u, pat, lane);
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
        for (int l = 0; l < L8; ++l) for (int s = ns; s < kMaxSteps; ++s) pat.lane[(size_t) l][(size_t) s] = {};
        pat.steps = ns;
        ++version;
    }

    bool loadPadSample (int lane, std::vector<float> L, std::vector<float> R, double rate, const std::string& name) override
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
        normalise (*s, kTarget[lane]);
        makePeaks (*s);
        install (lane, s);
        return true;
    }
    void clearPadSample (int lane) override { if (lane >= 0 && lane < L8) install (lane, nullptr); }
    void getPad (int lane, PrismPadView& out) const override
    {
        out = {};
        if (lane < 0 || lane >= L8) return;
        std::shared_ptr<const Sound> u;
        { std::lock_guard<std::mutex> g (uiLock); u = uiSample[(size_t) lane]; }
        const Sound* s = u ? u.get() : &kits()[(size_t) kitIndex()][(size_t) lane];
        out.user = u != nullptr; out.name = s->name; out.peaks = s->peaks;
    }
    void hitPad (int lane, float velocity) override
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
        PrismPattern p;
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
        const FxSettings fs = fxSettings (prm.data(), bpm, lane >= 0);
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
            pl.fx.process (l2.data() + pos, r2.data() + pos, sl.data() + pos, sr2.data() + pos, n, fs, pk);
        }
        L.assign (l2.begin() + loopLen, l2.end());
        R.assign (r2.begin() + loopLen, r2.end());
        return true;
    }

    // ---------------------------------------------------------------- MIDI export (one note per lane, GM-ish drum notes)
    bool getMidiExport (std::vector<MidiNoteOut>& out) const override
    {
        out.clear();
        PrismPattern p;
        { std::lock_guard<std::mutex> g (lock); p = pat; }
        std::array<float, NUM> prm {}; for (int i = 0; i < NUM; ++i) prm[(size_t) i] = pcopy[(size_t) i].load();
        Timing tm = timing (prm.data(), 120.0);
        for (auto& x : tm.nudgeSteps) x = 0;

        dsp::Rng rr (1);
        std::vector<Hit> hits;
        collectHits (p, tm, 0, p.steps, hits, 0.0f, rr);
        for (auto& h : hits)
        {
            MidiNoteOut n; n.startBeat = std::max (0.0, h.t) / 4.0; n.lengthBeats = 0.125; n.pitch = 36 + h.lane; n.velocity = h.vel;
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
        const bool loopMode = pint (p, PLAYMODE) == 1;
        if (loopMode && t.playing && t.hasPpq) { running = true; a = t.ppq * 4.0; previewPos = -1; }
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
        // MIDI in plays the pads: 36..47 or 60..71, and the pads clicked on screen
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
            midiHits.push_back ({ a, std::min ((m >> 8) & 15, L8 - 1), (m & 127) / 127.0f });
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
        player.fx.process (L, R, sendL.data(), sendR.data(), n, fxSettings (p, bpm, false), pk);
        outLight.store (std::max (outLight.load() * 0.9f, pk));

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
        std::string s = "prismdrums1\n";
        {
            std::lock_guard<std::mutex> g (lock);
            s += patternToString (pat) + "\n";
            s += std::to_string (seed) + "\n";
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
        if (lines.size() < 3 || lines[0] != "prismdrums1") return;
        {
            std::lock_guard<std::mutex> g (lock);
            seed = (uint32_t) std::strtoul (lines[2].c_str(), nullptr, 10);
            PrismPattern p;
            if (patternFromString (lines[1], p)) { pat = p; history.clear(); history.push_back ({ pat, seed }); histPos = 0; }
            undoStack.clear();
            ++version;
        }
        for (int l = 0; l < L8; ++l)
        {
            const size_t li = 3 + (size_t) l;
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
    static std::string patternToString (const PrismPattern& p)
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
    static bool patternFromString (const std::string& s, PrismPattern& p)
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
    static FxSettings fxSettings (const float* p, double bpm, bool stem)
    {
        FxSettings f;
        f.mode = std::clamp (pint (p, MODE), 0, 2);
        const int base = f.mode == 0 ? M_BOOST : f.mode == 1 ? V_DRIVE : T_RESAMPLE;
        for (int i = 0; i < 7; ++i) f.k[(size_t) i] = pv (p, base + i);
        f.glue = stem ? 0.0f : pv (p, GLUE);
        f.vol = dsp::dbToGain (pv (p, VOLUME));
        f.bpm = bpm;
        return f;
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
    PrismPattern live;
    unsigned seenVersion = 0;
    double previewPos = -1;

    mutable std::mutex lock;
    PrismPattern pat;
    std::deque<PrismPattern> undoStack;
    std::deque<std::pair<PrismPattern, uint32_t>> history;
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
    std::atomic<float> outLight { 0.0f };
    std::array<std::atomic<int>, 32> queue {};
    std::atomic<int> qWrite { 0 };
    int qRead = 0;
};

PluginDef makeDef()
{
    PluginDef d;
    d.name = "Prism Drums";
    d.tagline = "Colourful drum machine: pads, loops and sound modes";
    d.isSynth = true;
    d.accent = 0xff2ee6ff; d.accent2 = 0xffff3d9a; d.background = 0xff0d0820;
    d.canExportMidi = true;
    std::vector<std::string> genres (kGenres, kGenres + kNumGenres), kitsN (kKits, kKits + kNumKits), grooves (kGrooves, kGrooves + kNumGrooves);
    d.params.resize (NUM);
    d.params[PLAYMODE]   = choice ("playmode", "Play Mode", { "One Shot", "Drum Loop" }, 0);
    d.params[GENRE]      = choice ("genre", "Genre", genres, 0);
    d.params[BARS]       = choice ("bars", "Bars", { "1", "2", "4" }, 1);
    d.params[COMPLEXITY] = pct ("complexity", "Complexity", 0.4f);
    d.params[ENERGY]     = pct ("energy", "Energy", 0.6f);
    d.params[FILLS]      = toggle ("fills", "Fills", true);
    d.params[KIT]        = choice ("kit", "Kit", kitsN, 0);
    d.params[SWING]      = flt ("swing", "Swing", 50.0f, 75.0f, 50.0f, "%");
    d.params[SWING_GRID] = choice ("swinggrid", "Swing Grid", { "1/16", "1/8" }, 0);
    d.params[GROOVE]     = choice ("groove", "Groove", grooves, 0);
    d.params[HUMANIZE]   = pct ("humanize", "Humanize", 0.08f);
    d.params[MODE]       = choice ("mode", "Sound Mode", { "Modern", "Vintage", "Texture" }, 0);
    d.params[M_BOOST]    = pct ("m_boost", "Modern Boost", 0.1f);
    d.params[M_PUNCH]    = pct ("m_punch", "Modern Punch", 0.15f);
    d.params[M_EQ]       = flt ("m_eq", "Modern Analog EQ", -1.0f, 1.0f, 0.15f);
    d.params[M_GRIT]     = pct ("m_grit", "Modern Grit", 0.0f);
    d.params[M_SHINE]    = pct ("m_shine", "Modern Shine", 0.2f);
    d.params[M_TIGHTEN]  = pct ("m_tighten", "Modern Tighten", 0.0f);
    d.params[M_NOISE]    = pct ("m_noise", "Modern Noise", 0.0f);
    d.params[V_DRIVE]    = pct ("v_drive", "Vintage Drive", 0.3f);
    d.params[V_PUNCH]    = pct ("v_punch", "Vintage Punch", 0.2f);
    d.params[V_TAPE]     = pct ("v_tape", "Vintage Tape", 0.35f);
    d.params[V_SAMPLER]  = pct ("v_sampler", "Vintage Sampler", 0.3f);
    d.params[V_RECORD]   = pct ("v_record", "Vintage Record", 0.25f);
    d.params[V_TIGHTEN]  = pct ("v_tighten", "Vintage Tighten", 0.0f);
    d.params[V_NOISE]    = pct ("v_noise", "Vintage Noise", 0.15f);
    d.params[T_RESAMPLE] = pct ("t_resample", "Texture Resample", 0.2f);
    d.params[T_INSTAB]   = pct ("t_instab", "Texture Instability", 0.2f);
    d.params[T_DELAY]    = pct ("t_delay", "Texture Delay", 0.15f);
    d.params[T_GATED]    = pct ("t_gated", "Texture Gated Verb", 0.3f);
    d.params[T_DRIVE]    = pct ("t_drive", "Texture Drive", 0.2f);
    d.params[T_SHINE]    = pct ("t_shine", "Texture Shine", 0.1f);
    d.params[T_NOISE]    = pct ("t_noise", "Texture Noise", 0.1f);
    d.params[GLUE]       = pct ("glue", "Glue", 0.3f);
    d.params[VOLUME]     = flt ("volume", "Volume", -24.0f, 6.0f, 0.0f, "dB");
    const float panDef[L8] = { 0, 0, 0.03f, -0.03f, 0.15f, -0.15f, 0.2f, -0.2f, -0.3f, 0.25f, 0.3f, -0.1f };
    for (int l = 0; l < L8; ++l)
    {
        const std::string n = std::to_string (l), nm = padName (l);
        d.params[(size_t) lp (K_LVL, l)]   = pct ("lvl" + n, nm + " Level", l == KICK || l == BASS ? 0.85f : 0.75f);
        d.params[(size_t) lp (K_PITCH, l)] = flt ("pitch" + n, nm + " Pitch", -12.0f, 12.0f, 0.0f, "st");
        d.params[(size_t) lp (K_DECAY, l)] = pct ("decay" + n, nm + " Decay", 1.0f);
        d.params[(size_t) lp (K_PAN, l)]   = flt ("pan" + n, nm + " Pan", -1.0f, 1.0f, panDef[l]);
        d.params[(size_t) lp (K_NUDGE, l)] = flt ("nudge" + n, nm + " Nudge", -30.0f, 30.0f, 0.0f, "ms");
        d.params[(size_t) lp (K_MUTE, l)]  = toggle ("mute" + n, nm + " Mute", false);
        d.params[(size_t) lp (K_SOLO, l)]  = toggle ("solo" + n, nm + " Solo", false);
    }
    d.presets = {
        { "Neon Trap (Modern)",     { { "genre", 0 }, { "kit", 0 }, { "mode", 0 }, { "swing", 50.0f }, { "groove", 0 }, { "m_punch", 0.35f }, { "m_boost", 0.3f }, { "complexity", 0.5f } } },
        { "Ice Drill",              { { "genre", 1 }, { "kit", 1 }, { "mode", 0 }, { "swing", 50.0f }, { "groove", 0 }, { "m_shine", 0.35f }, { "m_tighten", 0.2f }, { "complexity", 0.55f } } },
        { "Rage Distorted",         { { "genre", 2 }, { "kit", 5 }, { "mode", 0 }, { "m_grit", 0.45f }, { "m_boost", 0.5f }, { "m_punch", 0.4f } } },
        { "Hip Hop Knock",          { { "genre", 3 }, { "kit", 0 }, { "mode", 0 }, { "swing", 54.0f }, { "groove", 6 }, { "m_punch", 0.5f } } },
        { "Boom Bap Dusty (Vintage)",{ { "genre", 4 }, { "kit", 3 }, { "mode", 1 }, { "swing", 58.0f }, { "groove", 6 }, { "v_sampler", 0.55f }, { "v_record", 0.4f }, { "humanize", 0.2f } } },
        { "R&B Silk",               { { "genre", 5 }, { "kit", 2 }, { "mode", 0 }, { "swing", 56.0f }, { "groove", 2 }, { "m_eq", -0.2f }, { "m_shine", 0.15f } } },
        { "Afrobeats Sun",          { { "genre", 6 }, { "kit", 4 }, { "mode", 0 }, { "swing", 55.0f }, { "groove", 4 }, { "complexity", 0.5f } } },
        { "Pop Sparkle",            { { "genre", 7 }, { "kit", 2 }, { "mode", 0 }, { "m_shine", 0.45f }, { "m_eq", 0.4f } } },
        { "Gospel Chops",           { { "genre", 8 }, { "kit", 0 }, { "mode", 0 }, { "swing", 62.0f }, { "groove", 1 }, { "complexity", 0.55f } } },
        { "Jersey Club Bounce",     { { "genre", 9 }, { "kit", 5 }, { "mode", 0 }, { "m_punch", 0.4f }, { "m_boost", 0.35f } } },
        { "Tape Soul (Vintage)",    { { "genre", 5 }, { "kit", 3 }, { "mode", 1 }, { "v_tape", 0.6f }, { "v_drive", 0.35f }, { "swing", 57.0f } } },
        { "SP Grit (Vintage)",      { { "genre", 4 }, { "kit", 3 }, { "mode", 1 }, { "v_sampler", 0.8f }, { "v_drive", 0.5f }, { "v_noise", 0.3f } } },
        { "Lo-Fi Wobble (Texture)", { { "genre", 3 }, { "kit", 3 }, { "mode", 2 }, { "t_instab", 0.55f }, { "t_resample", 0.4f }, { "t_noise", 0.35f }, { "swing", 58.0f } } },
        { "80s Gated (Texture)",    { { "genre", 7 }, { "kit", 5 }, { "mode", 2 }, { "t_gated", 0.7f }, { "t_delay", 0.0f }, { "t_drive", 0.3f } } },
        { "Dub Echo (Texture)",     { { "genre", 6 }, { "kit", 4 }, { "mode", 2 }, { "t_delay", 0.55f }, { "t_gated", 0.15f } } },
    };
    d.makeEngine = [] { return std::make_unique<PrismEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
