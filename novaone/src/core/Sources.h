// NOVA ONE - factory wavetables (band-limited mip-mapped) and factory one-shot samples, generated at start-up.
#pragma once
#include "NovaBase.h"
#include <memory>
#include <mutex>
#include <string>

namespace nova
{
//==============================================================================
struct Wavetable
{
    static constexpr int kFrames = 32;
    static constexpr int kLevels = 11;          // level L holds harmonics 1 .. 1024 >> L
    std::string name;
    int len[kLevels] {};
    std::vector<float> data[kLevels];           // kFrames * (len + 1) samples per level (one guard sample)

    static int levelLength (int L) { return std::max (2048 >> L, 32); }
    static int maxHarm (int L) { return std::max (1024 >> L, 1); }

    // choose a mip level for a phase increment (cycles / sample)
    static int levelFor (float inc)
    {
        const float allowed = 0.5f / std::max (inc, 1e-7f);      // highest harmonic below Nyquist
        int L = 0;
        while (L < kLevels - 1 && (float) maxHarm (L) > allowed) ++L;
        return L;
    }
    // frame position 0..1, phase 0..1
    float sample (int L, float framePos, float phase) const
    {
        const int n = len[L];
        const float fp = clampf (framePos, 0.f, 1.f) * (kFrames - 1);
        const int f0 = std::min ((int) fp, kFrames - 2); const float ft = fp - (float) f0;
        const float x = phase * (float) n;
        int i = (int) x; const float t = x - (float) i; i = std::min (i, n - 1);
        const float* a = data[L].data() + (size_t) f0 * (size_t) (n + 1);
        const float* b = a + (n + 1);
        const float va = a[i] + (a[i + 1] - a[i]) * t;
        const float vb = b[i] + (b[i + 1] - b[i]) * t;
        return va + (vb - va) * ft;
    }
};

struct SampleData
{
    std::string name;
    std::vector<float> L, R;                    // R empty = mono
    double sampleRate = 44100.0;
    int rootNote = 60;
    int length() const { return (int) L.size(); }
};

//==============================================================================
namespace detail
{
    using Spectrum = std::vector<std::complex<double>>;   // index = harmonic number (0..1024)

    inline Spectrum fromTimeDomain (const std::vector<double>& x)   // x has 2048 samples, one cycle
    {
        static FFT fft; static std::once_flag once; std::call_once (once, [] { fft.init (2048); });
        std::vector<std::complex<double>> c (2048);
        for (int i = 0; i < 2048; ++i) c[(size_t) i] = x[(size_t) i];
        fft.run (c.data(), false);
        Spectrum s (1025);
        for (int k = 0; k <= 1024; ++k) s[(size_t) k] = c[(size_t) k] / 1024.0;
        s[0] = 0; s[1024] = 0;
        return s;
    }
    // amplitude list -> spectrum of sum a_k sin(2 pi k x)
    inline Spectrum fromSines (const std::vector<double>& amp)
    {
        Spectrum s (1025);
        for (size_t k = 1; k < amp.size() && k < 1024; ++k) s[k] = std::complex<double> (0.0, -amp[k]);
        return s;
    }

    inline void buildTable (Wavetable& wt, const std::vector<Spectrum>& frames)
    {
        std::vector<FFT> ffts ((size_t) Wavetable::kLevels);
        for (int L = 0; L < Wavetable::kLevels; ++L)
        {
            wt.len[L] = Wavetable::levelLength (L);
            ffts[(size_t) L].init (wt.len[L]);
            wt.data[L].assign ((size_t) Wavetable::kFrames * (size_t) (wt.len[L] + 1), 0.f);
        }
        for (int f = 0; f < Wavetable::kFrames; ++f)
        {
            const Spectrum& sp = frames[(size_t) f];
            double peak = 1e-9;
            std::vector<std::vector<double>> lv ((size_t) Wavetable::kLevels);
            for (int L = 0; L < Wavetable::kLevels; ++L)
            {
                const int n = wt.len[L], hmax = std::min (Wavetable::maxHarm (L), n / 2 - 1);
                std::vector<std::complex<double>> c ((size_t) n);
                for (int k = 1; k <= hmax; ++k)
                {
                    // gentle roll-off of the top octave of each level keeps switching between levels inaudible
                    const double top = (double) k / std::max (1, hmax);
                    const double w = top < 0.75 ? 1.0 : 0.5 + 0.5 * std::cos (kPi * (top - 0.75) / 0.25);
                    c[(size_t) k] = sp[(size_t) k] * w;
                    c[(size_t) (n - k)] = std::conj (sp[(size_t) k]) * w;
                }
                ffts[(size_t) L].run (c.data(), true);
                lv[(size_t) L].resize ((size_t) n);
                for (int i = 0; i < n; ++i) lv[(size_t) L][(size_t) i] = c[(size_t) i].real() * 0.5;
                if (L == 0) for (double v : lv[0]) peak = std::max (peak, std::fabs (v));
            }
            const double g = 0.9 / peak;
            for (int L = 0; L < Wavetable::kLevels; ++L)
            {
                const int n = wt.len[L];
                float* d = wt.data[L].data() + (size_t) f * (size_t) (n + 1);
                for (int i = 0; i < n; ++i) d[i] = (float) (lv[(size_t) L][(size_t) i] * g);
                d[n] = d[0];
            }
        }
    }

    inline double fold (double x) { // triangle wavefolder into [-1,1]
        x = std::fmod (x + 1.0, 4.0); if (x < 0) x += 4.0;
        return x < 2.0 ? x - 1.0 : 3.0 - x;
    }

    inline Spectrum frameFor (int table, double t)
    {
        const int H = 1024;
        std::vector<double> amp ((size_t) H + 1, 0.0);
        auto timeDomain = [&] (auto fn)
        {
            std::vector<double> x (2048);
            for (int i = 0; i < 2048; ++i) x[(size_t) i] = fn ((double) i / 2048.0);
            return fromTimeDomain (x);
        };
        switch (table)
        {
            case 0: // Basic Shapes: sine -> triangle -> saw -> square
            {
                const double seg = t * 3.0; const int s = std::min ((int) seg, 2); const double u = seg - s;
                auto shape = [&] (int which, int k) -> double
                {
                    switch (which)
                    {
                        case 0: return k == 1 ? 1.0 : 0.0;
                        case 1: return (k % 2) ? (8.0 / (kPi * kPi)) / (k * k) * (((k - 1) / 2) % 2 ? -1.0 : 1.0) : 0.0;
                        case 2: return 2.0 / (kPi * k);
                        default: return (k % 2) ? 4.0 / (kPi * k) : 0.0;
                    }
                };
                for (int k = 1; k <= H; ++k) amp[(size_t) k] = (1 - u) * shape (s, k) + u * shape (s + 1, k);
                return fromSines (amp);
            }
            case 1: // PWM sweep 50% -> 4%
            {
                const double w = 0.5 - 0.46 * t;
                for (int k = 1; k <= H; ++k) amp[(size_t) k] = 4.0 / (kPi * k) * std::sin (kPi * k * w);
                return fromSines (amp);
            }
            case 2: // vocal formants a - e - i - o - u
            {
                static const double F[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 350, 2300, 3000 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
                static const double Bw[3] = { 80, 90, 120 };
                const double seg = t * 4.0; const int s = std::min ((int) seg, 3); const double u = seg - s;
                const double f0 = 130.0;
                for (int k = 1; k <= H; ++k)
                {
                    const double hz = k * f0; double a = 0;
                    for (int j = 0; j < 3; ++j)
                    {
                        const double fc = (1 - u) * F[s][j] + u * F[s + 1][j];
                        const double bw = Bw[j] * 2.5;
                        a += (j == 0 ? 1.0 : j == 1 ? 0.6 : 0.3) / (1.0 + std::pow ((hz - fc) / bw, 2.0));
                    }
                    amp[(size_t) k] = a / std::sqrt ((double) k) * (hz < 9000 ? 1.0 : 0.0);
                }
                return fromSines (amp);
            }
            case 3: // harmonic sweep: a resonant peak travels up the series
            {
                const double c = std::exp (std::log (1.0) + t * std::log (90.0));
                for (int k = 1; k <= H; ++k)
                    amp[(size_t) k] = (k == 1 ? 0.6 : 0.0) + 1.2 * std::exp (-0.5 * std::pow (std::log ((double) k / c) / 0.18, 2.0)) + 0.25 / k;
                return fromSines (amp);
            }
            case 4: // digital bells
            {
                static const int P[] = { 1, 3, 5, 7, 10, 13, 17, 21, 27, 34, 43, 55 };
                for (int j = 0; j < 12; ++j)
                {
                    const double pos = (double) j / 11.0;
                    const double emph = std::exp (-std::pow ((pos - t) / 0.28, 2.0));
                    amp[(size_t) P[j]] += (0.25 + emph) / std::sqrt ((double) j + 1.0) * (j % 2 ? 0.8 : 1.0);
                }
                return fromSines (amp);
            }
            case 5: // hard sync sweep
            {
                const double r = 1.0 + t * 7.0;
                return timeDomain ([&] (double x) { double p = x * r; p -= std::floor (p); return (2.0 * p - 1.0) * (1.0 - 0.3 * x); });
            }
            case 6: // drawbar organ registrations
            {
                static const double reg[5][7] = { { 1, 0.8, 0, 0.5, 0, 0, 0 }, { 1, 1, 0.8, 0.6, 0.5, 0.3, 0.2 }, { 0.6, 1, 0.3, 0.9, 0.2, 0.7, 0.6 },
                                                  { 1, 0.2, 0.9, 0.1, 0.7, 0.1, 0.5 }, { 0.4, 0.7, 0.7, 1, 0.8, 0.9, 1 } };
                static const int hk[7] = { 1, 2, 3, 4, 6, 8, 10 };
                const double seg = t * 4.0; const int s = std::min ((int) seg, 3); const double u = seg - s;
                for (int j = 0; j < 7; ++j) amp[(size_t) hk[j]] = (1 - u) * reg[s][j] + u * reg[s + 1][j];
                return fromSines (amp);
            }
            case 7: // FM sweep (2:1 then 3:1)
            {
                const double I = t * 7.0, ratio = t < 0.5 ? 2.0 : 3.0;
                return timeDomain ([&] (double x) { return std::sin (2 * kPi * x + I * std::sin (2 * kPi * ratio * x)); });
            }
            case 8: // glass
            {
                for (int j = 1; j * j <= 400; ++j)
                {
                    const int k = j * j; const double pos = (j - 1) / 19.0;
                    amp[(size_t) k] = (0.3 + std::exp (-std::pow ((pos - t) / 0.25, 2.0))) / std::sqrt ((double) j);
                }
                amp[2] += 0.3 * (1 - t);
                return fromSines (amp);
            }
            default: // growl wavefolder
            {
                const double g = 1.0 + t * 7.0;
                return timeDomain ([&] (double x) { return fold (g * std::sin (2 * kPi * x) + 0.15 * t * std::sin (6 * kPi * x)); });
            }
        }
    }
} // namespace detail

//==============================================================================
// one-shot synthesis helpers
namespace osdetail
{
    struct Partial { double ratio, amp, decay; };          // decay: seconds to -60 dB
    inline std::vector<float> additive (double f0, double sr, double secs, const std::vector<Partial>& p, double attack = 0.002, uint32_t seed = 1)
    {
        const int n = (int) (secs * sr);
        std::vector<float> out ((size_t) n, 0.f);
        Rng rng (seed);
        for (const auto& q : p)
        {
            const double f = f0 * q.ratio; if (f >= sr * 0.45) continue;
            const double w = 2 * kPi * f / sr, k = std::exp (std::log (0.001) / (q.decay * sr));
            double env = q.amp, s1 = std::sin (rng.uni() * 6.28), s0 = std::sin (rng.uni() * 6.28 - w);
            const double c = 2 * std::cos (w);
            // recurrence: s[n+1] = c*s[n] - s[n-1]
            double y1 = s1, y0 = s0;
            for (int i = 0; i < n; ++i)
            {
                out[(size_t) i] += (float) (y1 * env);
                const double y2 = c * y1 - y0; y0 = y1; y1 = y2; env *= k;
            }
        }
        const int na = std::max (1, (int) (attack * sr));
        for (int i = 0; i < std::min (na, n); ++i) out[(size_t) i] *= (float) i / (float) na;
        return out;
    }
    inline std::vector<float> karplus (double f0, double sr, double secs, double bright, double sustain, uint32_t seed, double pickPos = 0.2, double buzz = 0)
    {
        const int n = (int) (secs * sr);
        std::vector<float> out ((size_t) n);
        const double sBlend = 0.5 + 0.5 * clampf ((float) bright, 0.f, 0.98f);    // loop filter y = s*x + (1-s)*x1
        const double period = sr / f0 - (1.0 - sBlend);                          // remove the loop filter's delay
        int N = (int) std::floor (period - 0.1); double d = period - N;           // fractional part handled by an allpass, d in [0.1, 1.1)
        if (N < 2) { N = 2; d = 0.5; }
        const double apc = (1 - d) / (1 + d);
        std::vector<double> line ((size_t) N, 0.0);
        Rng rng (seed);
        double lp = 0;
        for (int i = 0; i < N; ++i) { lp += (0.25 + 0.75 * bright) * (rng.bi() - lp); line[(size_t) i] = lp; }
        const int pk = std::max (1, (int) (pickPos * N));
        for (int i = N - 1; i >= pk; --i) line[(size_t) i] -= line[(size_t) (i - pk)];
        const double fb = std::pow (0.001, 1.0 / (sustain * f0));
        int idx = 0; double prev = 0, apx1 = 0, apy1 = 0;
        for (int i = 0; i < n; ++i)
        {
            const double x = line[(size_t) idx];
            double y = sBlend * x + (1 - sBlend) * prev; prev = x;
            const double ya = apc * y + apx1 - apc * apy1; apx1 = y; apy1 = ya;
            double z = ya;
            if (buzz > 0) z = z * (1 - 0.4 * buzz) + 0.4 * buzz * std::tanh (4 * z) / 4;   // never adds energy
            line[(size_t) idx] = z * fb;
            out[(size_t) i] = (float) x;
            idx = (idx + 1) % N;
        }
        return out;
    }
    inline void normalise (std::vector<float>& v, float peak = 0.9f)
    {
        float m = 1e-9f; for (float x : v) m = std::max (m, std::fabs (x));
        for (float& x : v) x *= peak / m;
    }
    inline void fadeOut (std::vector<float>& v, double sr, double secs = 0.05)
    {
        const int n = std::min ((int) v.size(), (int) (secs * sr));
        for (int i = 0; i < n; ++i) v[v.size() - 1 - (size_t) i] *= (float) i / (float) n;
    }
}

inline std::vector<std::string> factoryOneShotNames()
{
    return { "Felt Keys", "Vinyl Rhodes", "Glass Bell", "Kalimba", "Marimba", "Steel Guitar", "Nylon Pluck", "Brass Stab",
             "Choir Ah", "Breathy Flute", "Music Box", "Steel Drum", "Upright Piano", "Celesta", "Concert Harp", "Funk Clav",
             "Sitar Pluck", "Koto", "808 Sub", "Hollow Hit", "Vox Chop", "Orchestra Hit", "Supersaw Stab", "Bass Pluck" };
}

inline std::shared_ptr<SampleData> makeFactoryOneShot (int index)
{
    using namespace osdetail;
    const double sr = 44100.0, f0 = noteToHz (60);
    auto s = std::make_shared<SampleData>();
    const auto names = factoryOneShotNames();
    s->name = names[(size_t) std::clamp (index, 0, (int) names.size() - 1)];
    s->sampleRate = sr; s->rootNote = 60;
    std::vector<float> v;
    Rng rng (777u + (uint32_t) index * 31u);
    auto noiseBurst = [&] (std::vector<float>& x, double secs, double amp, double lpHz)
    {
        OnePoleLP lp; lp.setHz (lpHz, sr);
        const int n = std::min ((int) x.size(), (int) (secs * sr));
        for (int i = 0; i < n; ++i) x[(size_t) i] += (float) (lp.process (rng.bi()) * amp * (1.0 - (double) i / n));
    };
    switch (index)
    {
        case 0: { // felt keys: soft piano-like
            std::vector<Partial> p; for (int k = 1; k <= 14; ++k) p.push_back ({ k * std::sqrt (1 + 0.0003 * k * k), 1.0 / std::pow (k, 1.6), 3.5 / (1 + 0.35 * k) });
            v = additive (f0, sr, 3.0, p, 0.006, 11); noiseBurst (v, 0.02, 0.05, 800); break; }
        case 1: { // rhodes: FM-ish via additive sidebands + tine
            std::vector<Partial> p { { 1, 1, 3.5 }, { 2, 0.35, 1.6 }, { 3, 0.12, 0.9 }, { 4, 0.08, 0.6 }, { 7.1, 0.06, 0.25 }, { 14.2, 0.1, 0.08 } };
            v = additive (f0, sr, 3.2, p, 0.002, 12); break; }
        case 2: { // glass bell
            std::vector<Partial> p { { 1, 1, 4 }, { 2.0, 0.5, 3 }, { 2.76, 0.6, 2.5 }, { 5.4, 0.35, 1.6 }, { 8.93, 0.25, 1.0 }, { 13.3, 0.15, 0.6 } };
            v = additive (f0, sr, 4.0, p, 0.001, 13); break; }
        case 3: { std::vector<Partial> p { { 1, 1, 1.4 }, { 5.9, 0.35, 0.25 }, { 16.7, 0.15, 0.08 } }; v = additive (f0, sr, 1.8, p, 0.001, 14); break; }
        case 4: { std::vector<Partial> p { { 1, 1, 0.9 }, { 4.0, 0.25, 0.25 }, { 9.9, 0.08, 0.08 } }; v = additive (f0, sr, 1.4, p, 0.001, 15); noiseBurst (v, 0.008, 0.2, 3000); break; }
        case 5: v = karplus (f0, sr, 3.0, 0.85, 3.0, 16, 0.18); break;
        case 6: v = karplus (f0, sr, 2.5, 0.45, 2.4, 17, 0.3); break;
        case 7: { // brass stab: stacked saws through a closing filter
            const int n = (int) (1.2 * sr); v.assign ((size_t) n, 0.f);
            double ph[3] = { 0, 0.3, 0.6 }; const double det[3] = { 1.0, 1.004, 0.996 }; double z1 = 0, z2 = 0;
            for (int i = 0; i < n; ++i)
            {
                const double tt = i / sr; double x = 0;
                for (int j = 0; j < 3; ++j) { ph[j] += f0 * det[j] / sr; ph[j] -= std::floor (ph[j]); x += 2 * ph[j] - 1; }
                const double cut = 300 + 4500 * std::exp (-tt * 5) * std::min (1.0, tt * 40);
                const double g = std::tan (kPi * std::min (cut, sr * 0.45) / sr);
                z1 += g * (x / 3 - z1); z2 += g * (z1 - z2);
                v[(size_t) i] = (float) (z2 * std::min (1.0, tt * 60) * std::exp (-tt * 1.8));
            }
            break; }
        case 8: case 20: { // choir ah / vox chop: formant-filtered detuned pulse trains
            const double secs = index == 8 ? 3.0 : 0.8;
            const int n = (int) (secs * sr); v.assign ((size_t) n, 0.f);
            double ph[5] = { 0, 0.2, 0.4, 0.6, 0.8 };
            struct BP { double z1 = 0, z2 = 0; double proc (double x, double f, double q, double fs) { const double g = std::tan (kPi * f / fs), k = 1 / q;
                const double hp = (x - (k + g) * z1 - z2) / (1 + k * g + g * g); const double bp = g * hp + z1; const double lp = g * bp + z2; z1 = g * hp + bp; z2 = g * bp + lp; return bp; } } bp[3];
            for (int i = 0; i < n; ++i)
            {
                const double tt = i / sr; double x = 0;
                for (int j = 0; j < (index == 8 ? 5 : 2); ++j)
                {
                    const double vib = 1 + 0.004 * std::sin (2 * kPi * (5.1 + j * 0.3) * tt + j);
                    ph[j] += f0 * vib * (1 + (j - 2) * 0.003) / sr; ph[j] -= std::floor (ph[j]);
                    x += 2 * ph[j] - 1;
                }
                const double u = index == 20 ? std::min (1.0, tt / secs) : 0.0;      // ah -> oh for the chop
                const double f1 = 800 - 350 * u, f2 = 1150 - 350 * u, f3 = 2900 - 70 * u;
                double y = bp[0].proc (x, f1, 6, sr) + 0.6 * bp[1].proc (x, f2, 8, sr) + 0.25 * bp[2].proc (x, f3, 10, sr);
                const double env = std::min (1.0, tt / (index == 8 ? 0.25 : 0.01)) * (index == 8 ? std::exp (-tt * 0.4) : std::exp (-tt * 3.0));
                v[(size_t) i] = (float) (y * env);
            }
            break; }
        case 9: { // breathy flute
            const int n = (int) (2.5 * sr); v.assign ((size_t) n, 0.f); double ph = 0; OnePoleLP lp; lp.setHz (2500, sr);
            for (int i = 0; i < n; ++i)
            {
                const double tt = i / sr; ph += f0 * (1 + 0.005 * std::sin (2 * kPi * 5 * tt) * std::min (1.0, tt)) / sr; ph -= std::floor (ph);
                const double tone = std::sin (2 * kPi * ph) + 0.12 * std::sin (4 * kPi * ph) + 0.05 * std::sin (6 * kPi * ph);
                const double breath = lp.process (rng.bi()) * 0.25;
                v[(size_t) i] = (float) ((tone + breath) * std::min (1.0, tt / 0.08) * std::exp (-tt * 0.5));
            }
            break; }
        case 10: { std::vector<Partial> p { { 1, 1, 2.2 }, { 4.0, 0.4, 1.0 }, { 10.6, 0.2, 0.4 }, { 3.0, 0.1, 0.8 } }; v = additive (f0 * 2, sr, 2.5, p, 0.001, 18); break; }
        case 11: { std::vector<Partial> p { { 1, 1, 1.8 }, { 2.0, 0.5, 1.2 }, { 2.9, 0.4, 0.9 }, { 3.9, 0.25, 0.6 }, { 5.1, 0.2, 0.4 } }; v = additive (f0, sr, 2.2, p, 0.002, 19); break; }
        case 12: { std::vector<Partial> p; for (int k = 1; k <= 22; ++k) p.push_back ({ k * std::sqrt (1 + 0.0005 * k * k), (k == 1 ? 1.0 : 0.7) / std::pow (k, 1.1), 5.0 / (1 + 0.25 * k) });
            v = additive (f0, sr, 4.0, p, 0.002, 20); noiseBurst (v, 0.015, 0.12, 2500); break; }
        case 13: { std::vector<Partial> p { { 1, 1, 1.6 }, { 3.0, 0.3, 0.7 }, { 6.0, 0.1, 0.3 } }; v = additive (f0 * 2, sr, 2.0, p, 0.001, 21); break; }
        case 14: v = karplus (f0, sr, 4.0, 0.6, 4.5, 22, 0.5); break;
        case 15: { v = karplus (f0, sr, 1.2, 0.95, 0.5, 23, 0.08); for (auto& x : v) x = (float) std::tanh (2.5 * x); break; }
        case 16: v = karplus (f0, sr, 3.0, 0.9, 3.0, 24, 0.12, 0.9); break;
        case 17: { v = karplus (f0, sr, 2.5, 0.95, 1.8, 25, 0.1); break; }
        case 18: { // 808 sub (pitched at C4; play it low)
            const int n = (int) (2.0 * sr); v.assign ((size_t) n, 0.f); double ph = 0;
            for (int i = 0; i < n; ++i) { const double tt = i / sr; const double f = f0 * (1 + 1.5 * std::exp (-tt * 30)); ph += f / sr;
                v[(size_t) i] = (float) std::tanh (1.6 * std::sin (2 * kPi * ph) * std::exp (-tt * 1.2)); }
            break; }
        case 19: { // hollow hit: filtered square
            const int n = (int) (2.5 * sr); v.assign ((size_t) n, 0.f); double ph = 0; double z = 0;
            for (int i = 0; i < n; ++i) { const double tt = i / sr; ph += f0 / sr; ph -= std::floor (ph); const double x = ph < 0.5 ? 1 : -1;
                const double g = 1 - std::exp (-2 * kPi * (400 + 2500 * std::exp (-tt * 3)) / sr); z += g * (x - z);
                v[(size_t) i] = (float) (z * std::min (1.0, tt / 0.005) * std::exp (-tt * 1.3)); }
            break; }
        case 21: { // orchestra hit: chord of saws + noise
            const int n = (int) (1.6 * sr); v.assign ((size_t) n, 0.f); const double ratios[] = { 0.5, 1, 1.189, 1.498, 2, 2.378 }; double ph[6] = {}; double z = 0;
            for (int i = 0; i < n; ++i) { const double tt = i / sr; double x = 0; for (int j = 0; j < 6; ++j) { ph[j] += f0 * ratios[j] * (1 + 0.002 * j) / sr; ph[j] -= std::floor (ph[j]); x += 2 * ph[j] - 1; }
                x += rng.bi() * 2.0 * std::exp (-tt * 20); const double g = 1 - std::exp (-2 * kPi * (800 + 7000 * std::exp (-tt * 6)) / sr); z += g * (x - z);
                v[(size_t) i] = (float) (z * std::exp (-tt * 2.6)); }
            break; }
        case 22: { // supersaw stab
            const int n = (int) (1.4 * sr); v.assign ((size_t) n, 0.f); double ph[7]; for (int j = 0; j < 7; ++j) ph[j] = rng.uni(); double z = 0;
            for (int i = 0; i < n; ++i) { const double tt = i / sr; double x = 0; for (int j = 0; j < 7; ++j) { ph[j] += f0 * (1 + (j - 3) * 0.006) / sr; ph[j] -= std::floor (ph[j]); x += 2 * ph[j] - 1; }
                const double g = 1 - std::exp (-2 * kPi * (600 + 9000 * std::exp (-tt * 7)) / sr); z += g * (x / 3 - z);
                v[(size_t) i] = (float) (z * std::exp (-tt * 2.2)); }
            break; }
        default: { v = karplus (f0 * 0.5, sr, 1.5, 0.5, 0.9, 26, 0.25); for (auto& x : v) x = (float) std::tanh (2.0 * x); break; }
    }
    normalise (v, 0.85f); fadeOut (v, sr, 0.08);
    s->L = std::move (v);
    return s;
}

//==============================================================================
// shared, lazily-built factory content
struct FactoryContent
{
    std::vector<Wavetable> tables;
    std::vector<std::shared_ptr<SampleData>> oneShots;

    static FactoryContent& get()
    {
        static FactoryContent fc;
        return fc;
    }
private:
    FactoryContent()
    {
        const auto names = std::vector<std::string> { "Basic Shapes", "PWM Sweep", "Vocal Formant", "Harmonic Sweep", "Digital Bells",
                                                      "Sync Sweep", "Drawbar Organ", "FM Sweep", "Glass", "Growl Fold" };
        tables.resize (names.size());
        for (int t = 0; t < (int) names.size(); ++t)
        {
            std::vector<detail::Spectrum> frames;
            for (int f = 0; f < Wavetable::kFrames; ++f) frames.push_back (detail::frameFor (t, (double) f / (Wavetable::kFrames - 1)));
            tables[(size_t) t].name = names[(size_t) t];
            detail::buildTable (tables[(size_t) t], frames);
        }
        const int n = (int) factoryOneShotNames().size();
        for (int i = 0; i < n; ++i) oneShots.push_back (makeFactoryOneShot (i));
    }
};
} // namespace nova
