// GOLD STAB - a chord stab sampler for garage, house, rave and dance music.
// Two layers (A and B) - each a built-in stab sound or any one-shot you drop in - are blended
// and played as a chord from a single key. Chord shapes, "in key" chords, voicings, inversions,
// strum, humanize, stereo width, choke, envelope, filter, vintage sampler grit, delay and ambience.
// (Workflow inspired by chord-stab samplers such as Izo's Chord Kid; original implementation
// and original built-in sounds.)
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "../../../goldstab/StabApi.h"
#include <atomic>
#include <array>
#include <mutex>
#include <memory>
#include <cstring>

using namespace suite;

namespace
{
enum P { SRC_A, SRC_B, LEVEL_A, LEVEL_B, TUNE_A, TUNE_B, FINE_A, FINE_B, START_A, START_B, REV_A, REV_B, BLEND,
         MODE, CHORD, KEY, SCALE, SIZE, VOICING, INVERSION, OCTAVE,
         STRUM, HUMANIZE, WIDTH, CHOKE, VELOCITY,
         ATTACK, DECAY, SUSTAIN, RELEASE, PUNCH,
         CUTOFF, RESO, SNAP, DRIVE,
         AMB, AMBSIZE, VINTAGE, DELAY_ON, DELAY, DELAY_TIME, DELAY_FB,
         VOLUME, NUM };

constexpr int kVoices = 56, kMaxChord = 7;
constexpr double kMaxSeconds = 8.0;

//------------------------------------------------------------------------------ chords
struct ChordType { const char* name; const char* suffix; int n; int iv[6]; };
const ChordType kChords[] = {
    { "Minor 9",     "m9",     5, { 0, 3, 7, 10, 14 } },
    { "Minor 7",     "m7",     4, { 0, 3, 7, 10 } },
    { "Minor 11",    "m11",    6, { 0, 3, 7, 10, 14, 17 } },
    { "Minor",       "m",      3, { 0, 3, 7 } },
    { "Minor 6",     "m6",     4, { 0, 3, 7, 9 } },
    { "Major",       "",       3, { 0, 4, 7 } },
    { "Major 7",     "maj7",   4, { 0, 4, 7, 11 } },
    { "Major 9",     "maj9",   5, { 0, 4, 7, 11, 14 } },
    { "Add 9",       "add9",   4, { 0, 4, 7, 14 } },
    { "6/9",         "6/9",    5, { 0, 4, 7, 9, 14 } },
    { "Dominant 7",  "7",      4, { 0, 4, 7, 10 } },
    { "Dominant 9",  "9",      5, { 0, 4, 7, 10, 14 } },
    { "Sus 2",       "sus2",   3, { 0, 2, 7 } },
    { "Sus 4",       "sus4",   3, { 0, 5, 7 } },
    { "7 Sus 4",     "7sus4",  4, { 0, 5, 7, 10 } },
    { "Diminished 7","dim7",   4, { 0, 3, 6, 9 } },
    { "Power (5th)", "5",      3, { 0, 7, 12 } },
    { "Octave",      " oct",   2, { 0, 12 } },
    { "Single note", "",       1, { 0 } },
};
constexpr int kNumChords = (int) (sizeof (kChords) / sizeof (kChords[0]));

struct ScaleT { const char* name; int st[7]; };
const ScaleT kScales[] = {
    { "Minor",          { 0, 2, 3, 5, 7, 8, 10 } },
    { "Major",          { 0, 2, 4, 5, 7, 9, 11 } },
    { "Dorian",         { 0, 2, 3, 5, 7, 9, 10 } },
    { "Mixolydian",     { 0, 2, 4, 5, 7, 9, 10 } },
    { "Harmonic Minor", { 0, 2, 3, 5, 7, 8, 11 } },
    { "Phrygian",       { 0, 1, 3, 5, 7, 8, 10 } },
};
constexpr int kNumScales = 6;
const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

std::string qualityName (const std::vector<int>& ivIn)
{
    // ivIn: intervals from the root (any octave) - name the chord built by stacking thirds
    auto has = [&] (int s) { for (int v : ivIn) if (((v % 12) + 12) % 12 == s) return true; return false; };
    const bool m3 = has (3), M3 = has (4), d5 = has (6), P5 = has (7), a5 = has (8);
    const bool b7 = has (10), M7 = has (11), d7 = has (9) && d5 && m3 && ! P5;
    const int n = (int) ivIn.size();
    std::string q;
    if (n <= 1) return "";
    if (m3 && d5 && ! P5) q = d7 ? "dim7" : b7 ? "m7b5" : "dim";
    else if (M3 && a5 && ! P5) q = "aug";
    else if (m3) q = M7 ? "m(maj7)" : b7 ? "m7" : "m";
    else q = M7 ? "maj7" : b7 ? "7" : "";
    if (n >= 5 && (has (2) || has (1)))
    {
        const bool flat9 = has (1) && ! has (2);
        if (flat9) q += "(b9)";
        else if (q == "m7") q = "m9";
        else if (q == "maj7") q = "maj9";
        else if (q == "7") q = "9";
        else q += "(add9)";
    }
    if (n >= 6 && (has (5) || has (6)))
    {
        if (q == "m9") q = "m11";
        else if (q == "9") q = "11";
        else q += has (6) && ! d5 ? "(#11)" : "(11)";
    }
    return q;
}

//------------------------------------------------------------------------------ built-in stab sounds
constexpr double kBuiltinRate = 48000.0;
constexpr double kBuiltinRoot = 60.0;

struct Buffer
{
    std::vector<float> L, R;
    double rate = 44100, root = 60;
    bool pitchFound = true;
    std::string name;
    std::vector<float> peaks;
    int len() const { return (int) L.size(); }
};

void makePeaks (Buffer& b, int bins = 240)
{
    b.peaks.assign ((size_t) bins, 0.0f);
    const int n = b.len(); if (n == 0) return;
    float mx = 1e-6f;
    for (int i = 0; i < n; ++i) mx = std::max (mx, std::max (std::fabs (b.L[(size_t) i]), std::fabs (b.R[(size_t) i])));
    for (int k = 0; k < bins; ++k)
    {
        const int a = (int) ((long long) n * k / bins), e = std::max (a + 1, (int) ((long long) n * (k + 1) / bins));
        float m = 0;
        for (int i = a; i < e && i < n; ++i) m = std::max (m, std::max (std::fabs (b.L[(size_t) i]), std::fabs (b.R[(size_t) i])));
        b.peaks[(size_t) k] = m / mx;
    }
}

void normalise (Buffer& b, float target = 0.8f)
{
    float mx = 1e-6f;
    for (size_t i = 0; i < b.L.size(); ++i) mx = std::max (mx, std::max (std::fabs (b.L[i]), std::fabs (b.R[i])));
    const float g = target / mx;
    for (size_t i = 0; i < b.L.size(); ++i) { b.L[i] *= g; b.R[i] *= g; }
}

Buffer renderBuiltin (int idx)
{
    Buffer b;
    b.rate = kBuiltinRate; b.root = kBuiltinRoot; b.name = stabBuiltinName (idx);
    const double sr = kBuiltinRate, f0 = dsp::mtof (kBuiltinRoot);
    const double secs = (idx == 6 || idx == 8 || idx == 9) ? 2.6 : 2.0;
    const int n = (int) (secs * sr);
    b.L.assign ((size_t) n, 0.0f); b.R.assign ((size_t) n, 0.0f);
    dsp::Rng rng (1234u + (uint32_t) idx * 77u);

    // a little toolkit
    auto saw = [] (double t) { return (float) (2.0 * t - 1.0); };
    auto blsaw = [] (double t, double dt) { return (float) (2.0 * t - 1.0) - dsp::polyBlep (t, dt); };
    auto blsq = [] (double t, double dt) { float v = t < 0.5 ? 1.0f : -1.0f; v += dsp::polyBlep (t, dt); v -= dsp::polyBlep (std::fmod (t + 0.5, 1.0), dt); return v; };
    (void) saw;

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& out = ch == 0 ? b.L : b.R;
        const double side = ch == 0 ? -1.0 : 1.0;
        std::array<double, 8> ph {};
        for (auto& p : ph) p = rng.uni();
        double mph = 0;
        dsp::SVF f, f2, f3;
        dsp::OnePole lp;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            float x = 0;
            switch (idx)
            {
                case 0: // House Organ - bright drawbar organ with percussion and key click
                {
                    const double ratios[6] = { 0.5, 1, 2, 3, 4, 6 };
                    const float amps[6] = { 0.55f, 1.0f, 0.9f, 0.45f, 0.5f, 0.25f };
                    for (int k = 0; k < 6; ++k) { ph[(size_t) k] += f0 * ratios[k] * (1.0 + side * 0.0007 * k) / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]); x += (float) std::sin (dsp::TWO_PI * ph[(size_t) k]) * amps[k]; }
                    x += (float) std::sin (dsp::TWO_PI * ph[3] * 1.0) * 0.6f * (float) std::exp (-t / 0.18);   // percussion (3rd)
                    if (t < 0.004) x += rng.bi() * 0.5f * (float) (1.0 - t / 0.004);
                    x *= 0.3f * (float) (0.55 + 0.45 * std::exp (-t / 0.4)) * (float) std::min (1.0, t / 0.002);
                    break;
                }
                case 1: // Garage Stab - detuned saws + square, snappy filter
                {
                    const double dts[3] = { -9, 0, 8 };
                    for (int k = 0; k < 3; ++k) { const double fq = f0 * std::pow (2.0, (dts[k] + side * 3) / 1200.0); ph[(size_t) k] += fq / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]); x += blsaw (ph[(size_t) k], fq / sr) * 0.5f; }
                    ph[3] += f0 / sr; ph[3] -= std::floor (ph[3]); x += blsq (ph[3], f0 / sr) * 0.35f;
                    if ((i & 15) == 0) f.set (900.0 + 7000.0 * std::exp (-t / 0.09), 1.3, sr);
                    x = f.process (x) * (float) std::exp (-t / 0.55) * (float) std::min (1.0, t / 0.001);
                    break;
                }
                case 2: // Rave Stab - big detuned saw stack with a pitch dip
                {
                    const double pd = 1.0 * std::exp (-t / 0.03);
                    for (int k = 0; k < 6; ++k)
                    {
                        const double c = (k - 2.5) * 7.0 + side * 4.0;
                        const double fq = f0 * std::pow (2.0, (c + pd * 100.0) / 1200.0) * (k == 5 ? 0.5 : 1.0);
                        ph[(size_t) k] += fq / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]);
                        x += blsaw (ph[(size_t) k], fq / sr) * 0.33f;
                    }
                    if ((i & 15) == 0) f.set (1500.0 + 9000.0 * std::exp (-t / 0.15), 1.0, sr);
                    x = std::tanh (f.process (x) * 1.6f) * (float) std::exp (-t / 0.8) * (float) std::min (1.0, t / 0.001);
                    break;
                }
                case 3: // Orch Hit - brass + strings + noise burst, falling a touch
                {
                    const double fall = std::pow (2.0, -0.4 * (1.0 - std::exp (-t / 0.3)) / 12.0);
                    const double mults[5] = { 0.5, 1.0, 1.0, 2.0, 1.5 };
                    const double cents[5] = { 0, -6, 6, 3, -2 };
                    for (int k = 0; k < 5; ++k)
                    {
                        const double fq = f0 * mults[k] * fall * std::pow (2.0, (cents[k] + side * 2.0) / 1200.0);
                        ph[(size_t) k] += fq / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]);
                        x += blsaw (ph[(size_t) k], fq / sr) * (k == 4 ? 0.2f : 0.35f);
                    }
                    if ((i & 15) == 0) { f.set (2500.0 + 5000.0 * std::exp (-t / 0.06), 0.8, sr); f2.set (1800.0, 0.6, sr); }
                    x = f.process (x);
                    const float nz = rng.bi(); f2.process (nz);
                    x += f2.bp * 0.9f * (float) std::exp (-t / 0.04);
                    x *= (float) std::exp (-t / 0.35) * (float) std::min (1.0, t / 0.0015);
                    break;
                }
                case 4: // M1 Piano - bright FM house piano
                {
                    const double fq = f0 * (1.0 + side * 0.0012);
                    mph += fq / sr; mph -= std::floor (mph);
                    ph[0] += fq / sr; ph[0] -= std::floor (ph[0]);
                    ph[1] += fq * 4.0 / sr; ph[1] -= std::floor (ph[1]);
                    ph[2] += fq * 2.0 / sr; ph[2] -= std::floor (ph[2]);
                    const double idxE = 0.4 + 2.6 * std::exp (-t / 0.12);
                    x = (float) std::sin (dsp::TWO_PI * ph[0] + idxE * std::sin (dsp::TWO_PI * mph));
                    x += (float) std::sin (dsp::TWO_PI * ph[1]) * 0.35f * (float) std::exp (-t / 0.05);
                    x += (float) std::sin (dsp::TWO_PI * ph[2]) * 0.3f * (float) std::exp (-t / 0.6);
                    if (t < 0.003) x += rng.bi() * 0.3f;
                    x *= (float) (0.75 * std::exp (-t / 0.55) + 0.25 * std::exp (-t / 2.0)) * (float) std::min (1.0, t / 0.001);
                    break;
                }
                case 5: // Brass Hit
                {
                    const double dts[3] = { -7, 0, 7 };
                    for (int k = 0; k < 3; ++k) { const double fq = f0 * std::pow (2.0, (dts[k] + side * 3) / 1200.0); ph[(size_t) k] += fq / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]); x += blsaw (ph[(size_t) k], fq / sr) * 0.45f; }
                    const double env = std::min (1.0, t / 0.012);
                    if ((i & 15) == 0) f.set (500.0 + 3500.0 * env * std::exp (-t / 0.25) + 600.0 * env, 0.9, sr);
                    x = f.process (x) * (float) (env * (0.4 + 0.6 * std::exp (-t / 0.3)) * std::exp (-t / 1.2));
                    break;
                }
                case 6: // Choir Ahh - formant-filtered saws
                {
                    const double vib = 0.08 * std::sin (dsp::TWO_PI * 5.2 * t + side) * std::min (1.0, t / 0.4);
                    for (int k = 0; k < 3; ++k)
                    {
                        const double fq = f0 * std::pow (2.0, ((k - 1) * 9.0 + side * 3.0 + vib * 100.0) / 1200.0);
                        ph[(size_t) k] += fq / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]);
                        x += blsaw (ph[(size_t) k], fq / sr) * 0.4f;
                    }
                    x += rng.bi() * 0.04f;
                    if (i == 0) { f.set (730, 7.0, sr); f2.set (1090, 8.0, sr); f3.set (2440, 9.0, sr); }
                    f.process (x); f2.process (x); f3.process (x);
                    x = f.bp * 1.0f + f2.bp * 0.6f + f3.bp * 0.25f;
                    x *= (float) (std::min (1.0, t / 0.04) * (0.7 + 0.3 * std::exp (-t / 0.3)) * std::exp (-t / 2.5)) * 1.6f;
                    break;
                }
                case 7: // Square Stab - 90s square + octave square
                {
                    const double fq = f0 * (1.0 + side * 0.002);
                    ph[0] += fq / sr; ph[0] -= std::floor (ph[0]);
                    ph[1] += fq * 2.0 * 1.003 / sr; ph[1] -= std::floor (ph[1]);
                    x = blsq (ph[0], fq / sr) * 0.5f + blsq (ph[1], fq * 2 / sr) * 0.25f;
                    if ((i & 15) == 0) f.set (1200.0 + 4000.0 * std::exp (-t / 0.05), 1.1, sr);
                    x = f.process (x) * (float) std::exp (-t / 0.35) * (float) std::min (1.0, t / 0.001);
                    break;
                }
                case 8: // Dub Chord - dark, resonant, long
                {
                    for (int k = 0; k < 2; ++k) { const double fq = f0 * std::pow (2.0, ((k ? 6 : -6) + side * 2) / 1200.0); ph[(size_t) k] += fq / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]); x += blsaw (ph[(size_t) k], fq / sr) * 0.45f; }
                    ph[2] += f0 / sr; ph[2] -= std::floor (ph[2]); x += blsq (ph[2], f0 / sr) * 0.25f;
                    if ((i & 15) == 0) f.set (450.0 + 900.0 * std::exp (-t / 0.2), 2.6, sr);
                    x = f.process (x) * (float) std::exp (-t / 1.1) * (float) std::min (1.0, t / 0.002) * 1.4f;
                    break;
                }
                case 9: // Bell Stab - FM bell
                {
                    const double fq = f0 * (1.0 + side * 0.001);
                    mph += fq * 3.5 / sr; mph -= std::floor (mph);
                    ph[0] += fq / sr; ph[0] -= std::floor (ph[0]);
                    ph[1] += fq * 2.0 / sr; ph[1] -= std::floor (ph[1]);
                    const double idxE = 0.3 + 2.2 * std::exp (-t / 0.4);
                    x = (float) std::sin (dsp::TWO_PI * ph[0] + idxE * std::sin (dsp::TWO_PI * mph)) + (float) std::sin (dsp::TWO_PI * ph[1]) * 0.25f;
                    x *= (float) std::exp (-t / 0.9) * (float) std::min (1.0, t / 0.001);
                    break;
                }
                case 10: // String Hit - ensemble saws, quick attack, short decay
                {
                    for (int k = 0; k < 5; ++k)
                    {
                        const double fq = f0 * std::pow (2.0, ((k - 2) * 6.0 + side * 4.0) / 1200.0) * (k == 4 ? 2.0 : 1.0);
                        ph[(size_t) k] += fq / sr; ph[(size_t) k] -= std::floor (ph[(size_t) k]);
                        x += blsaw (ph[(size_t) k], fq / sr) * (k == 4 ? 0.15f : 0.3f);
                    }
                    if ((i & 15) == 0) f.set (3800.0 + 2000.0 * std::exp (-t / 0.1), 0.7, sr);
                    x = f.process (x) * (float) (std::min (1.0, t / 0.006) * (0.3 + 0.7 * std::exp (-t / 0.25)) * std::exp (-t / 1.0));
                    break;
                }
                case 11: // Sub Pluck - sine + triangle body, short
                default:
                {
                    ph[0] += f0 / sr; ph[0] -= std::floor (ph[0]);
                    ph[1] += f0 * 2.0 / sr; ph[1] -= std::floor (ph[1]);
                    const double tri = ph[1] < 0.5 ? 4 * ph[1] - 1 : 3 - 4 * ph[1];
                    x = (float) std::sin (dsp::TWO_PI * ph[0]) + (float) tri * 0.25f * (float) std::exp (-t / 0.08);
                    x *= (float) std::exp (-t / 0.4) * (float) std::min (1.0, t / 0.0015);
                    break;
                }
            }
            out[(size_t) i] = x;
        }
        // short fade at the very end
        for (int i = 0; i < 2000 && i < n; ++i) out[(size_t) (n - 1 - i)] *= (float) i / 2000.0f;
    }
    normalise (b, 0.8f);
    makePeaks (b);
    return b;
}

const std::array<Buffer, kStabBuiltins>& builtins()
{
    static const std::array<Buffer, kStabBuiltins> all = []
    {
        std::array<Buffer, kStabBuiltins> a;
        for (int i = 0; i < kStabBuiltins; ++i) a[(size_t) i] = renderBuiltin (i);
        return a;
    }();
    return all;
}

//------------------------------------------------------------------------------ pitch of a dropped one-shot (YIN)
double detectRoot (const Buffer& b, bool& found)
{
    found = false;
    const int n = b.len();
    if (n < 4096) return 60;
    std::vector<float> m ((size_t) n);
    for (int i = 0; i < n; ++i) m[(size_t) i] = 0.5f * (b.L[(size_t) i] + b.R[(size_t) i]);
    const double sr = b.rate;
    const int W = sr > 60000 ? 4096 : 2048;
    const int maxTau = W / 2, minTau = std::max (2, (int) (sr / 2000.0));
    std::vector<double> freqs;
    std::vector<float> d ((size_t) maxTau + 1);
    const int hop = W / 2;
    for (int start = (int) (sr * 0.03); start + W + maxTau < n && start < (int) (sr * 0.6); start += hop)
    {
        double e = 0;
        for (int i = 0; i < W; ++i) e += (double) m[(size_t) (start + i)] * m[(size_t) (start + i)];
        if (e / W < 1e-6) continue;
        d[0] = 1;
        double run = 0;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            double s = 0;
            for (int i = 0; i < W - maxTau; ++i) { const double df = m[(size_t) (start + i)] - m[(size_t) (start + i + tau)]; s += df * df; }
            run += s;
            d[(size_t) tau] = run > 0 ? (float) (s * tau / run) : 1.0f;
        }
        int best = -1;
        for (int tau = minTau; tau < maxTau - 1; ++tau)
            if (d[(size_t) tau] < 0.15f)
            {
                while (tau + 1 < maxTau && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau;
                best = tau; break;
            }
        if (best < 0) continue;
        // parabolic interpolation
        const double a = d[(size_t) best - 1], c = d[(size_t) best], e2 = d[(size_t) best + 1];
        const double den = a - 2 * c + e2;
        const double tauF = best + (std::fabs (den) > 1e-12 ? 0.5 * (a - e2) / den : 0.0);
        freqs.push_back (sr / tauF);
    }
    if (freqs.size() < 2) return 60;
    std::sort (freqs.begin(), freqs.end());
    const double f = freqs[freqs.size() / 2];
    if (f < 25 || f > 2000) return 60;
    found = true;
    return dsp::ftom (f);
}

//------------------------------------------------------------------------------ state helpers (base64 of 16-bit audio)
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

//------------------------------------------------------------------------------ voice
struct LayerCtx
{
    const float* L = nullptr; const float* R = nullptr; int len = 0;
    double rate = 48000, root = 60;
    float gain = 0; double tune = 0; bool rev = false; float start = 0;
};

inline float hermite (const float* d, int len, double pos)
{
    const int i = (int) std::floor (pos);
    const float f = (float) (pos - i);
    auto s = [&] (int k) { return (k < 0 || k >= len) ? 0.0f : d[k]; };
    const float y0 = s (i - 1), y1 = s (i), y2 = s (i + 1), y3 = s (i + 2);
    const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}

struct Voice
{
    bool on = false, held = false, sustained = false, started = false;
    int trig = -1, pitchNote = 60;
    double pitch = 60, cents = 0;     // played pitch + humanize detune
    std::array<double, 2> pos {};
    std::array<int, 2> lstate {};   // 0 = waiting to start, 1 = playing, 2 = stopped
    float vel = 0.8f, panL = 1, panR = 1, fenv = 1, punch = 1, choke = 1;
    bool choking = false;
    int delay = 0;
    uint32_t age = 0;
    long long startClock = 0;
    dsp::ADSR env;
    dsp::SVF fL, fR;
    int counter = 0;
};

//------------------------------------------------------------------------------
class StabEngine : public Engine, public StabApi
{
public:
    StabEngine()
    {
        for (auto& q : queue) q.store (0);
        const auto& d = getPluginDef();
        for (int i = 0; i < NUM; ++i) pcopy[(size_t) i].store (d.params[(size_t) i].def);
        builtins();   // render the built-in sounds now, not on the audio thread
    }

    void prepare (double s, int) override
    {
        sr = s;
        for (auto& v : voices) { v.env.prepare (s); v.on = false; }
        verb.prepare (s);
        dl.prepare ((int) (s * 2.1)); dr.prepare ((int) (s * 2.1));
        smoothVol.prepare (s, 0.03);
    }
    void reset() override { for (auto& v : voices) { v.on = false; v.env.kill(); } verb.reset(); dl.reset(); dr.reset(); }
    double tailSeconds() const override { return 8.0; }

    // ---------------------------------------------------------------- StabApi
    void previewNote (int note, bool on, float v) override
    {
        const int w = qWrite.load();
        queue[(size_t) (w & 63)].store ((on ? 0x10000 : 0) | (std::clamp ((int) (v * 127), 1, 127) << 8) | (note & 0x7f));
        qWrite.store (w + 1);
    }
    float outputLevel() const override { return level.load(); }

    bool loadLayer (int layer, std::vector<float> L, std::vector<float> R, double rate, const std::string& name) override
    {
        if (layer < 0 || layer > 1 || L.empty() || rate < 1000) return false;
        if (R.size() != L.size()) R = L;
        auto b = std::make_shared<Buffer>();
        b->rate = rate; b->name = name;
        // trim silence at the start so stabs hit on time
        float mx = 0;
        for (size_t i = 0; i < L.size(); ++i) mx = std::max (mx, std::max (std::fabs (L[i]), std::fabs (R[i])));
        if (mx < 1e-5f) return false;
        size_t first = 0;
        while (first < L.size() && std::fabs (L[first]) < mx * 0.02f && std::fabs (R[first]) < mx * 0.02f) ++first;
        first = first > (size_t) (rate * 0.002) ? first - (size_t) (rate * 0.002) : 0;
        const size_t len = std::min (L.size() - first, (size_t) (rate * kMaxSeconds));
        b->L.assign (L.begin() + (long) first, L.begin() + (long) (first + len));
        b->R.assign (R.begin() + (long) first, R.begin() + (long) (first + len));
        // trim silence at the end
        size_t last = b->L.size();
        while (last > 1 && std::fabs (b->L[last - 1]) < mx * 0.0005f && std::fabs (b->R[last - 1]) < mx * 0.0005f) --last;
        b->L.resize (last); b->R.resize (last);
        normalise (*b, 0.85f);
        bool found = false;
        b->root = detectRoot (*b, found);
        b->pitchFound = found;
        makePeaks (*b);
        install (layer, b);
        return true;
    }
    void clearLayer (int layer) override
    {
        if (layer < 0 || layer > 1) return;
        install (layer, nullptr);
    }
    void getLayer (int layer, StabLayerView& out) const override
    {
        out = {};
        if (layer < 0 || layer > 1) return;
        std::shared_ptr<const Buffer> u;
        { std::lock_guard<std::mutex> g (uiLock); u = uiLayer[(size_t) layer]; }
        const Buffer* b = u.get();
        if (b == nullptr)
        {
            const int s = std::clamp ((int) (pcopy[(size_t) (layer == 0 ? SRC_A : SRC_B)].load() + 0.5f), 0, kStabBuiltins - 1);
            b = &builtins()[(size_t) s];
        }
        out.user = u != nullptr;
        out.name = b->name; out.root = b->root; out.pitchFound = b->pitchFound;
        out.seconds = b->len() / b->rate; out.peaks = b->peaks;
    }
    int lastTrigger() const override { return lastTrig.load(); }
    StabChord chordFor (int key) const override
    {
        std::array<float, NUM> p {};
        for (int i = 0; i < NUM; ++i) p[(size_t) i] = pcopy[(size_t) i].load();
        StabChord c;
        int rootNote = key;
        buildChord (key, p.data(), c.notes, rootNote);
        c.name = chordName (key, p.data(), c.notes, rootNote);
        return c;
    }
    void getSounding (std::array<bool, 128>& out) const override
    {
        for (int i = 0; i < 128; ++i) out[(size_t) i] = (sounding[(size_t) (i >> 5)].load() >> (i & 31)) & 1u;
    }

    // ---------------------------------------------------------------- chords
    static void buildChord (int key, const float* p, std::vector<int>& notes, int& rootNote)
    {
        notes.clear();
        std::vector<int> iv;
        rootNote = key;
        if (pint (p, MODE) == 1)
        {
            // IN KEY: snap the key to the scale, stack thirds from that degree
            const auto& sc = kScales[std::clamp (pint (p, SCALE), 0, kNumScales - 1)];
            const int tonic = std::clamp (pint (p, KEY), 0, 11);
            const int rel = ((key - tonic) % 12 + 12) % 12;
            int deg = 0;
            for (int k = 0; k < 7; ++k) if (sc.st[k] <= rel) deg = k;
            rootNote = key - (rel - sc.st[deg]);
            const int size = 3 + std::clamp (pint (p, SIZE), 0, 3);
            for (int k = 0; k < size; ++k)
            {
                const int dd = deg + 2 * k;
                iv.push_back (sc.st[dd % 7] + 12 * (dd / 7) - sc.st[deg]);
            }
        }
        else
        {
            const auto& c = kChords[std::clamp (pint (p, CHORD), 0, kNumChords - 1)];
            for (int k = 0; k < c.n; ++k) iv.push_back (c.iv[k]);
        }
        for (int v : iv) notes.push_back (rootNote + v);
        std::sort (notes.begin(), notes.end());
        // inversion
        const int inv = std::clamp (pint (p, INVERSION), 0, 3);
        if (notes.size() > 1)
            for (int k = 0; k < inv; ++k) { notes.front() += 12; std::sort (notes.begin(), notes.end()); }
        // voicing
        const int voicing = pint (p, VOICING);
        const size_t n = notes.size();
        if (voicing == 1 && n >= 3) { notes[1] += 12; }                                   // open
        else if (voicing == 2 && n >= 3) { notes[n - 2] -= 12; }                          // drop 2
        else if (voicing == 3 && n >= 3) { for (size_t k = 1; k < n; k += 2) notes[k] += 12; } // spread
        else if (voicing == 4) { notes.push_back (rootNote - 12); }                       // bass + chord
        std::sort (notes.begin(), notes.end());
        notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
        const int oct = 12 * pint (p, OCTAVE);
        for (auto& x : notes) x = std::clamp (x + oct, 0, 127);
        notes.erase (std::unique (notes.begin(), notes.end()), notes.end());
        if ((int) notes.size() > kMaxChord) notes.resize ((size_t) kMaxChord);
    }
    static std::string chordName (int key, const float* p, const std::vector<int>& notes, int rootNote)
    {
        (void) key;
        const std::string root = kNoteNames[((rootNote % 12) + 12) % 12];
        if (notes.size() <= 1) return root;
        std::string q;
        if (pint (p, MODE) == 1)
        {
            std::vector<int> iv; for (int x : notes) iv.push_back (x - rootNote);
            q = qualityName (iv);
        }
        else q = kChords[std::clamp (pint (p, CHORD), 0, kNumChords - 1)].suffix;
        std::string s = root + q;
        // slash chord when the lowest note isn't the root
        const int low = ((notes.front() % 12) + 12) % 12;
        if (low != ((rootNote % 12) + 12) % 12) s += std::string ("/") + kNoteNames[low];
        return s;
    }

    // ---------------------------------------------------------------- audio
    void process (float* L, float* R, int n, const float* p, const MidiEvent* ev, int nev, const Transport& t) override
    {
        for (int i = 0; i < NUM; ++i) pcopy[(size_t) i].store (p[i]);
        takePendingLayers();

        // layer views for this block
        for (int l = 0; l < 2; ++l)
        {
            auto& c = ctx[(size_t) l];
            const Buffer* b = active[(size_t) l].get();
            if (b == nullptr) b = &builtins()[(size_t) std::clamp (pint (p, l == 0 ? SRC_A : SRC_B), 0, kStabBuiltins - 1)];
            c.L = b->L.data(); c.R = b->R.data(); c.len = b->len(); c.rate = b->rate; c.root = b->root;
            const float blend = pv (p, BLEND);
            const float bl = l == 0 ? std::min (1.0f, 2.0f * (1.0f - blend)) : std::min (1.0f, 2.0f * blend);
            c.gain = pv (p, l == 0 ? LEVEL_A : LEVEL_B) * bl;
            c.tune = pv (p, l == 0 ? TUNE_A : TUNE_B) + pv (p, l == 0 ? FINE_A : FINE_B) / 100.0;
            c.rev = pbool (p, l == 0 ? REV_A : REV_B);
            c.start = pv (p, l == 0 ? START_A : START_B);
        }
        // on-screen keyboard
        while (qRead != qWrite.load())
        {
            const int m = queue[(size_t) (qRead & 63)].load(); ++qRead;
            if (m & 0x10000) keyOn (m & 0x7f, ((m >> 8) & 0x7f) / 127.0f, p);
            else keyOff (m & 0x7f);
        }
        runBlock (n, ev, nev,
            [&] (const MidiEvent& e)
            {
                if (e.type == MidiEvent::NoteOn) keyOn (e.note, e.value, p);
                else if (e.type == MidiEvent::NoteOff) keyOff (e.note);
                else if (e.type == MidiEvent::CC && e.note == 64) { sustain = e.value >= 0.5f; if (! sustain) for (auto& v : voices) if (v.sustained) { v.sustained = false; v.env.noteOff(); } }
                else if (e.type == MidiEvent::AllOff) for (auto& v : voices) { v.held = v.sustained = false; v.env.noteOff(); }
            },
            [&] (int start, int count) { renderVoices (L + start, R + start, count, p); clock += count; });

        // sounding notes for the keyboard display
        uint32_t bits[4] = { 0, 0, 0, 0 };
        for (auto& v : voices) if (v.on && v.started && ! v.choking && v.env.stage != dsp::ADSR::Release) bits[v.pitchNote >> 5] |= 1u << (v.pitchNote & 31);
        for (int k = 0; k < 4; ++k) sounding[(size_t) k].store (bits[k]);

        // ---- bus: drive -> vintage -> delay -> ambience -> volume
        const float drive = pv (p, DRIVE), vint = pv (p, VINTAGE), amb = pv (p, AMB), ambSize = pv (p, AMBSIZE);
        const bool dlOn = pbool (p, DELAY_ON);
        const float dlA = pv (p, DELAY), fb = pv (p, DELAY_FB) * 0.85f;
        static const float divs[6] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
        const double beat = 60.0 / std::max (40.0, t.bpm > 0 ? t.bpm : 120.0);
        const float dSamp = (float) (divs[std::clamp (pint (p, DELAY_TIME), 0, 5)] * beat * sr);
        verb.setParams (0.3f + ambSize * 0.65f, 0.5f + ambSize * 4.0f, 9000.0f - ambSize * 4000.0f, 0.01f + ambSize * 0.02f, 0.4f, false);
        dlLP.setLP (5000, sr); drLP.a = dlLP.a;
        const float k = 1.0f + drive * 7.0f, kComp = 1.0f / std::pow (k, 0.65f);
        const double holdRate = 44100.0 * (1.0 - vint) + 9000.0 * vint;
        const float levels = std::pow (2.0f, 15.0f - vint * 9.0f);
        crushLP.setLP (std::min (sr * 0.45, holdRate * 0.45), sr); crushLPR.a = crushLP.a;
        smoothVol.setTarget (dsp::dbToGain (pv (p, VOLUME)));
        float peak = 0;
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            if (drive > 0.001f) { l = std::tanh (l * k) * kComp; r = std::tanh (r * k) * kComp; }
            if (vint > 0.005f)
            {
                holdPh += holdRate / sr;
                if (holdPh >= 1.0) { holdPh -= 1.0; holdL = std::round (l * levels) / levels; holdR = std::round (r * levels) / levels; }
                const float cl = crushLP.lp (holdL), cr = crushLPR.lp (holdR);
                l = l * (1.0f - vint) + cl * vint; r = r * (1.0f - vint) + cr * vint;
            }
            if (dlOn)
            {
                const float el = dlLP.lp (dl.read (dSamp)), er = drLP.lp (dr.read (dSamp));
                dl.push (l + er * fb);
                dr.push (r * 0.6f + el * fb);
                l += el * dlA; r += er * dlA;
            }
            else { dl.push (0); dr.push (0); }
            if (amb > 0.001f) { float vl, vr; verb.process (l, r, vl, vr); l = l * (1.0f - amb * 0.25f) + vl * amb; r = r * (1.0f - amb * 0.25f) + vr * amb; }
            const float g = smoothVol.next();
            l *= g; r *= g;
            l = std::tanh (l * 0.85f) / 0.85f; r = std::tanh (r * 0.85f) / 0.85f;
            L[i] = l; R[i] = r;
            peak = std::max (peak, std::max (std::fabs (l), std::fabs (r)));
        }
        const float lv = level.load();
        level.store (std::max (std::min (1.0f, peak), lv * 0.85f));
    }

    // ---------------------------------------------------------------- state
    std::string getExtraState() const override
    {
        std::string s = "goldstab1";
        std::lock_guard<std::mutex> g (uiLock);
        for (int l = 0; l < 2; ++l)
        {
            const auto& b = uiLayer[(size_t) l];
            s += "\n";
            if (b == nullptr) { s += "-"; continue; }
            std::vector<uint8_t> bytes; bytes.reserve (b->L.size() * 4);
            auto put = [&] (float x) { const int v = std::clamp ((int) std::lround (x * 32767.0f), -32768, 32767); bytes.push_back ((uint8_t) (v & 0xff)); bytes.push_back ((uint8_t) ((v >> 8) & 0xff)); };
            for (size_t i = 0; i < b->L.size(); ++i) { put (b->L[i]); put (b->R[i]); }
            std::string nm = b->name; for (auto& c : nm) if (c == '|' || c == '\n') c = ' ';
            s += nm + "|" + std::to_string (b->rate) + "|" + std::to_string (b->root) + "|" + (b->pitchFound ? "1" : "0") + "|" + b64enc (bytes);
        }
        return s;
    }
    void setExtraState (const std::string& s) override
    {
        std::vector<std::string> lines;
        size_t a = 0;
        while (a <= s.size()) { const size_t e = s.find ('\n', a); lines.push_back (s.substr (a, e == std::string::npos ? std::string::npos : e - a)); if (e == std::string::npos) break; a = e + 1; }
        if (lines.empty() || lines[0] != "goldstab1") return;
        for (int l = 0; l < 2; ++l)
        {
            if ((size_t) l + 1 >= lines.size() || lines[(size_t) l + 1] == "-") { install (l, nullptr); continue; }
            const auto& ln = lines[(size_t) l + 1];
            std::vector<std::string> f; size_t q = 0;
            for (int k = 0; k < 4; ++k) { const size_t e = ln.find ('|', q); if (e == std::string::npos) break; f.push_back (ln.substr (q, e - q)); q = e + 1; }
            if (f.size() < 4) continue;
            auto b = std::make_shared<Buffer>();
            b->name = f[0]; b->rate = std::atof (f[1].c_str()); b->root = std::atof (f[2].c_str()); b->pitchFound = f[3] == "1";
            const auto bytes = b64dec (ln.substr (q));
            const size_t frames = bytes.size() / 4;
            if (frames == 0 || b->rate < 1000) continue;
            b->L.resize (frames); b->R.resize (frames);
            for (size_t i = 0; i < frames; ++i)
            {
                const int16_t vl = (int16_t) (bytes[i * 4] | (bytes[i * 4 + 1] << 8)), vr = (int16_t) (bytes[i * 4 + 2] | (bytes[i * 4 + 3] << 8));
                b->L[i] = vl / 32767.0f; b->R[i] = vr / 32767.0f;
            }
            makePeaks (*b);
            install (l, b);
        }
    }

private:
    // ---- layer hand-over: message thread -> audio thread, no allocation/free on the audio thread
    void install (int layer, std::shared_ptr<const Buffer> b)
    {
        {
            std::lock_guard<std::mutex> g (uiLock);
            uiLayer[(size_t) layer] = b;
        }
        std::lock_guard<std::mutex> g (swapLock);
        pending[(size_t) layer] = std::move (b);      // frees whatever the audio thread handed back last time
        hasPending[(size_t) layer].store (true);
    }
    void takePendingLayers()
    {
        if (! hasPending[0].load() && ! hasPending[1].load()) return;
        std::unique_lock<std::mutex> g (swapLock, std::try_to_lock);
        if (! g.owns_lock()) return;
        for (int l = 0; l < 2; ++l)
            if (hasPending[(size_t) l].load())
            {
                std::swap (active[(size_t) l], pending[(size_t) l]);   // old one goes back to be freed by the message thread
                hasPending[(size_t) l].store (false);
                for (auto& v : voices) if (v.on && v.started) v.lstate[(size_t) l] = 2;   // running notes stop the old sample
            }
    }

    void keyOn (int key, float velocity, const float* p)
    {
        lastTrig.store (key);
        // choke: earlier stabs fade out quickly (notes pressed at the same moment stay)
        if (pbool (p, CHOKE))
            for (auto& v : voices)
                if (v.on && ! v.choking && clock - v.startClock > (long long) (sr * 0.012)) { v.choking = true; }
        // a key that is re-pressed retriggers its own chord
        for (auto& v : voices) if (v.on && v.trig == key && ! v.choking) v.choking = true;

        std::vector<int> notes; int rootNote = key;
        buildChord (key, p, notes, rootNote);
        const int cn = (int) notes.size();
        const float velK = pv (p, VELOCITY);
        const float strumMs = pv (p, STRUM), hum = pv (p, HUMANIZE), width = pv (p, WIDTH);
        const float vel0 = 1.0f - velK + velK * velocity;
        for (int k = 0; k < cn; ++k)
        {
            Voice& v = grab();
            v.on = true; v.held = true; v.sustained = false; v.started = false; v.choking = false; v.choke = 1;
            v.trig = key; v.pitchNote = notes[(size_t) k]; v.pitch = notes[(size_t) k];
            v.cents = hum * rng.bi() * 9.0;
            v.vel = vel0 * (1.0f - hum * 0.35f * rng.uni());
            double delayMs = strumMs * k + hum * 22.0 * rng.uni();
            v.delay = (int) (delayMs * 0.001 * sr);
            // stereo: alternate sides, wider for the outer notes
            float pan = 0;
            if (cn > 1) pan = ((k % 2) ? 1.0f : -1.0f) * width * (0.35f + 0.65f * (float) k / (float) (cn - 1));
            v.panL = std::sqrt (0.5f * (1.0f - pan)) * 1.4142f; v.panR = std::sqrt (0.5f * (1.0f + pan)) * 1.4142f;
            v.fenv = 1; v.punch = 1; v.counter = 0;
            v.age = ++ageCounter; v.startClock = clock;
            v.fL.reset(); v.fR.reset();
            const float atk = pv (p, ATTACK) * 0.001f;
            v.env.set (std::max (0.0008f, atk), pv (p, DECAY), pv (p, SUSTAIN), pv (p, RELEASE));
            v.env.kill();
            v.lstate = { 0, 0 };
        }
    }
    void keyOff (int key)
    {
        for (auto& v : voices)
            if (v.on && v.trig == key && v.held)
            {
                v.held = false;
                if (sustain) v.sustained = true;
                else if (v.started) v.env.noteOff();
            }
    }
    Voice& grab()
    {
        for (auto& v : voices) if (! v.on) return v;
        Voice* best = &voices[0];
        uint32_t bestScore = UINT32_MAX;
        for (auto& v : voices)
        {
            const uint32_t score = v.age + (v.held ? 0x40000000u : 0u) + (v.choking ? 0u : 0x20000000u);
            if (score < bestScore) { bestScore = score; best = &v; }
        }
        return *best;
    }

    void renderVoices (float* L, float* R, int n, const float* p)
    {
        const double cutBase = pv (p, CUTOFF);
        const float reso = pv (p, RESO), snap = pv (p, SNAP), punchAmt = pv (p, PUNCH);
        const float fdec = (float) std::exp (-1.0 / (0.12 * sr));
        const float pdec = (float) std::exp (-1.0 / (0.025 * sr));
        const float chokeStep = (float) (1.0 / (0.03 * sr));
        const bool filterOn = cutBase < 19500.0 || snap > 0.001f;
        for (auto& v : voices)
        {
            if (! v.on) continue;
            // live pitch for each layer (tune/fine can move while the note plays)
            double inc[2];
            for (int l = 0; l < 2; ++l)
            {
                const auto& c = ctx[(size_t) l];
                inc[l] = c.rate / sr * std::pow (2.0, (v.pitch + v.cents / 100.0 - c.root + c.tune) / 12.0);
            }
            for (int i = 0; i < n; ++i)
            {
                if (v.delay > 0) { --v.delay; continue; }
                if (! v.started)
                {
                    v.started = true; v.env.noteOn();
                    if (! v.held && ! v.sustained) v.env.noteOff();
                }
                float sl = 0, srr = 0;
                bool any = false;
                for (int l = 0; l < 2; ++l)
                {
                    const auto& c = ctx[(size_t) l];
                    if (v.lstate[(size_t) l] == 2) continue;
                    if (v.lstate[(size_t) l] == 0)
                    {
                        v.lstate[(size_t) l] = 1;
                        const double st = c.start * 0.5 * c.len;
                        v.pos[(size_t) l] = c.rev ? (c.len - 1 - st) : st;
                    }
                    double& ps = v.pos[(size_t) l];
                    if (ps < 0 || ps >= c.len || c.len == 0) continue;
                    any = true;
                    if (c.gain > 0.0001f)
                    {
                        sl += hermite (c.L, c.len, ps) * c.gain;
                        srr += hermite (c.R, c.len, ps) * c.gain;
                    }
                    ps += c.rev ? -inc[l] : inc[l];
                }
                if (filterOn)
                {
                    if ((v.counter & 15) == 0)
                    {
                        const double kt = std::pow (2.0, (v.pitch - 60.0) / 12.0 * 0.3);
                        const double fc = cutBase * kt * std::pow (2.0, snap * 5.0 * v.fenv + (v.vel - 0.7) * 0.8);
                        v.fL.set (std::min (fc, sr * 0.45), reso, sr); v.fR = copyCoeffs (v.fR, v.fL);
                    }
                    sl = v.fL.process (sl); srr = v.fR.process (srr);
                }
                v.fenv *= fdec;
                const float e = v.env.next();
                const float pg = 1.0f + punchAmt * 1.8f * v.punch;
                v.punch *= pdec;
                if (v.choking) { v.choke -= chokeStep; if (v.choke <= 0) { v.on = false; v.env.kill(); break; } }
                const float g = e * v.vel * pg * v.choke * 0.32f;
                L[i] += sl * g * v.panL; R[i] += srr * g * v.panR;
                ++v.counter;
                if (! v.env.active() || (! any && v.counter > 64)) { v.on = false; v.env.kill(); break; }
            }
        }
    }
    static dsp::SVF copyCoeffs (dsp::SVF dst, const dsp::SVF& src)
    {
        dst.g = src.g; dst.k = src.k; dst.a1 = src.a1; dst.a2 = src.a2; dst.a3 = src.a3;
        return dst;
    }

    double sr = 44100;
    std::array<Voice, kVoices> voices;
    std::array<LayerCtx, 2> ctx;
    uint32_t ageCounter = 0;
    long long clock = 0;
    bool sustain = false;
    dsp::Rng rng { 0xC0FFEEu };

    std::array<std::shared_ptr<const Buffer>, 2> active, pending;
    std::array<std::atomic<bool>, 2> hasPending { { false, false } };
    std::mutex swapLock;
    mutable std::mutex uiLock;
    std::array<std::shared_ptr<const Buffer>, 2> uiLayer;

    std::array<std::atomic<float>, NUM> pcopy {};
    std::atomic<int> lastTrig { -1 };
    std::array<std::atomic<uint32_t>, 4> sounding {};

    dsp::FDNReverb verb;
    dsp::DelayLine dl, dr;
    dsp::OnePole dlLP, drLP, crushLP, crushLPR;
    dsp::Smoother smoothVol;
    double holdPh = 0;
    float holdL = 0, holdR = 0;

    std::array<std::atomic<int>, 64> queue;
    std::atomic<int> qWrite { 0 };
    int qRead = 0;
    std::atomic<float> level { 0.0f };
};

PluginDef makeDef()
{
    PluginDef d;
    d.name = "Gold Stab";
    d.tagline = "Chord stab sampler - drop two one-shots, play chords";
    d.isSynth = true;
    d.accent = 0xfff0c766; d.accent2 = 0xffb9852a; d.background = 0xff121114;
    std::vector<std::string> src; for (int i = 0; i < kStabBuiltins; ++i) src.push_back (stabBuiltinName (i));
    std::vector<std::string> chords; for (auto& c : kChords) chords.push_back (c.name);
    std::vector<std::string> keys; for (auto* k : kNoteNames) keys.push_back (k);
    std::vector<std::string> scales; for (auto& s : kScales) scales.push_back (s.name);
    d.params.resize (NUM);
    d.params[SRC_A]     = choice ("srca", "Layer A Sound", src, 1);
    d.params[SRC_B]     = choice ("srcb", "Layer B Sound", src, 0);
    d.params[LEVEL_A]   = pct ("levela", "Layer A Level", 0.9f);
    d.params[LEVEL_B]   = pct ("levelb", "Layer B Level", 0.7f);
    d.params[TUNE_A]    = integer ("tunea", "Layer A Tune", -24, 24, 0);
    d.params[TUNE_B]    = integer ("tuneb", "Layer B Tune", -24, 24, 0);
    d.params[FINE_A]    = flt ("finea", "Layer A Fine", -100.0f, 100.0f, 0.0f, "ct");
    d.params[FINE_B]    = flt ("fineb", "Layer B Fine", -100.0f, 100.0f, 0.0f, "ct");
    d.params[START_A]   = pct ("starta", "Layer A Start", 0.0f);
    d.params[START_B]   = pct ("startb", "Layer B Start", 0.0f);
    d.params[REV_A]     = toggle ("reva", "Layer A Reverse", false);
    d.params[REV_B]     = toggle ("revb", "Layer B Reverse", false);
    d.params[BLEND]     = pct ("blend", "Blend A/B", 0.5f);
    d.params[MODE]      = choice ("mode", "Chord Mode", { "Fixed Shape", "In Key" }, 0);
    d.params[CHORD]     = choice ("chord", "Chord", chords, 0);
    d.params[KEY]       = choice ("key", "Key", keys, 9);
    d.params[SCALE]     = choice ("scale", "Scale", scales, 0);
    d.params[SIZE]      = choice ("size", "Chord Size", { "Triads", "7ths", "9ths", "11ths" }, 1);
    d.params[VOICING]   = choice ("voicing", "Voicing", { "Close", "Open", "Drop 2", "Spread", "Bass + Chord" }, 0);
    d.params[INVERSION] = integer ("inversion", "Inversion", 0, 3, 0);
    d.params[OCTAVE]    = integer ("octave", "Octave", -2, 2, 0);
    d.params[STRUM]     = flt ("strum", "Strum", 0.0f, 150.0f, 0.0f, "ms", 30.0f);
    d.params[HUMANIZE]  = pct ("humanize", "Humanize", 0.15f);
    d.params[WIDTH]     = pct ("width", "Width", 0.45f);
    d.params[CHOKE]     = toggle ("choke", "Choke", true);
    d.params[VELOCITY]  = pct ("velocity", "Velocity", 0.6f);
    d.params[ATTACK]    = flt ("attack", "Attack", 0.0f, 2000.0f, 1.0f, "ms", 80.0f);
    d.params[DECAY]     = flt ("decay", "Decay", 0.02f, 6.0f, 1.2f, "s", 0.8f);
    d.params[SUSTAIN]   = pct ("sustain", "Sustain", 0.6f);
    d.params[RELEASE]   = flt ("release", "Release", 0.01f, 6.0f, 0.25f, "s", 0.5f);
    d.params[PUNCH]     = pct ("punch", "Punch", 0.2f);
    d.params[CUTOFF]    = flt ("cutoff", "Cutoff", 60.0f, 20000.0f, 20000.0f, "Hz", 1500.0f);
    d.params[RESO]      = flt ("reso", "Resonance", 0.5f, 8.0f, 0.7f, "", 1.5f);
    d.params[SNAP]      = pct ("snap", "Filter Snap", 0.0f);
    d.params[DRIVE]     = pct ("drive", "Drive", 0.1f);
    d.params[AMB]       = pct ("amb", "Ambience", 0.25f);
    d.params[AMBSIZE]   = pct ("ambsize", "Room Size", 0.45f);
    d.params[VINTAGE]   = pct ("vintage", "Vintage", 0.0f);
    d.params[DELAY_ON]  = toggle ("delayon", "Delay", false);
    d.params[DELAY]     = pct ("delay", "Delay Mix", 0.25f);
    d.params[DELAY_TIME]= choice ("delaytime", "Delay Time", { "1/16", "1/8", "1/8 dot", "1/4", "1/4 dot", "1/2" }, 2);
    d.params[DELAY_FB]  = pct ("delayfb", "Feedback", 0.35f);
    d.params[VOLUME]    = flt ("volume", "Volume", -24.0f, 6.0f, 0.0f, "dB");
    // presets: built-in indices  0 House Organ 1 Garage Stab 2 Rave Stab 3 Orch Hit 4 M1 Piano 5 Brass Hit
    //                            6 Choir Ahh 7 Square Stab 8 Dub Chord 9 Bell Stab 10 String Hit 11 Sub Pluck
    d.presets = {
        { "Classic Garage m9",  { { "srca", 1 }, { "srcb", 0 } } },
        { "Speed Garage Organ", { { "srca", 0 }, { "srcb", 11 }, { "chord", 1 }, { "voicing", 4 }, { "decay", 0.5f }, { "sustain", 0.2f }, { "punch", 0.4f } } },
        { "Rave Hit",           { { "srca", 2 }, { "srcb", 3 }, { "chord", 3 }, { "voicing", 1 }, { "drive", 0.35f }, { "amb", 0.35f } } },
        { "M1 House Piano",     { { "srca", 4 }, { "srcb", 0 }, { "blend", 0.25f }, { "chord", 6 }, { "voicing", 2 }, { "decay", 2.0f }, { "sustain", 0.3f } } },
        { "Dub Techno Chord",   { { "srca", 8 }, { "srcb", 11 }, { "blend", 0.3f }, { "chord", 1 }, { "cutoff", 1400.0f }, { "reso", 2.2f }, { "snap", 0.35f }, { "delayon", 1 }, { "delay", 0.4f }, { "delayfb", 0.55f }, { "amb", 0.5f }, { "ambsize", 0.75f } } },
        { "Orchestra Stab",     { { "srca", 3 }, { "srcb", 10 }, { "chord", 5 }, { "voicing", 3 }, { "amb", 0.4f }, { "ambsize", 0.7f } } },
        { "Choir Stab",         { { "srca", 6 }, { "srcb", 10 }, { "chord", 2 }, { "voicing", 1 }, { "amb", 0.45f }, { "width", 0.7f } } },
        { "90s Square Stab",    { { "srca", 7 }, { "srcb", 1 }, { "chord", 1 }, { "vintage", 0.35f } } },
        { "Deep House m7",      { { "srca", 0 }, { "srcb", 8 }, { "chord", 1 }, { "voicing", 2 }, { "cutoff", 3500.0f }, { "amb", 0.35f } } },
        { "Strummed Strings",   { { "srca", 10 }, { "srcb", 6 }, { "chord", 7 }, { "strum", 35.0f }, { "attack", 15.0f }, { "amb", 0.4f }, { "width", 0.8f } } },
        { "Bell Keys",          { { "srca", 9 }, { "srcb", 4 }, { "chord", 8 }, { "voicing", 1 }, { "delayon", 1 }, { "amb", 0.4f } } },
        { "Lo-fi Sampler",      { { "srca", 4 }, { "srcb", 8 }, { "chord", 0 }, { "vintage", 0.6f }, { "cutoff", 5000.0f }, { "humanize", 0.35f } } },
        { "In Key (A minor)",   { { "srca", 1 }, { "srcb", 0 }, { "mode", 1 }, { "key", 9 }, { "scale", 0 }, { "size", 2 } } },
    };
    d.makeEngine = [] { return std::make_unique<StabEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
