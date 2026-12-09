// NOVA ONE - small DSP helpers (no JUCE)
#pragma once
#include <cmath>
#include <cstdint>
#include <complex>
#include <vector>
#include <algorithm>
#include <array>

namespace nova
{
static constexpr double kPi = 3.14159265358979323846;
static constexpr float kTwoPiF = 6.28318530717958647692f;

inline float clampf (float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float lerp (float a, float b, float t) { return a + (b - a) * t; }
inline float dbToGain (float db) { return db <= -96.f ? 0.f : std::pow (10.f, db * 0.05f); }
inline float gainToDb (float g) { return g <= 1e-6f ? -120.f : 20.f * std::log10 (g); }
inline double noteToHz (double note) { return 440.0 * std::pow (2.0, (note - 69.0) / 12.0); }
inline float semitoneRatio (float st) { return std::exp2 (st * (1.f / 12.f)); }

// Pade-style tanh: accurate to ~1e-3 for |x|<4, exact limits
inline float fastTanh (float x)
{
    if (x > 4.97f) return 1.f;
    if (x < -4.97f) return -1.f;
    const float x2 = x * x;
    const float a = x * (135135.f + x2 * (17325.f + x2 * (378.f + x2)));
    const float b = 135135.f + x2 * (62370.f + x2 * (3150.f + x2 * 28.f));
    return a / b;
}
inline float softClip (float x) { return x / (1.f + std::fabs (x)); }

// xorshift rng
struct Rng
{
    uint32_t s = 0x12345678u;
    explicit Rng (uint32_t seed = 0x12345678u) { seedWith (seed); }
    void seedWith (uint32_t seed) { s = seed ? seed : 0x9E3779B9u; for (int i = 0; i < 4; ++i) next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float) (next() >> 8) * (1.f / 16777216.f); }          // [0,1)
    float bi() { return uni() * 2.f - 1.f; }                                    // [-1,1)
    int range (int n) { return n <= 0 ? 0 : (int) (next() % (uint32_t) n); }
    bool chance (float p) { return uni() < p; }
    template <class T> const T& pick (const std::vector<T>& v) { return v[(size_t) range ((int) v.size())]; }
};

// one-pole parameter smoother
struct Smoother
{
    float cur = 0, target = 0, coef = 0.999f;
    void setTime (double sr, double seconds) { coef = (float) std::exp (-1.0 / std::max (1.0, sr * seconds)); }
    void reset (float v) { cur = target = v; }
    float next() { cur = target + (cur - target) * coef; return cur; }
};

struct OnePoleLP
{
    float z = 0, a = 1;
    void setHz (double hz, double sr) { a = (float) (1.0 - std::exp (-2.0 * kPi * std::min (hz, sr * 0.49) / sr)); }
    float process (float x) { z += a * (x - z); return z; }
    void reset (float v = 0) { z = v; }
};
struct DCBlock
{
    float x1 = 0, y1 = 0, r = 0.995f;
    void setup (double sr) { r = (float) (1.0 - 2.0 * kPi * 12.0 / sr); }
    float process (float x) { float y = x - x1 + r * y1; x1 = x; y1 = y; return y; }
};

//------------------------------------------------------------------------------ radix-2 FFT
class FFT
{
public:
    void init (int n)
    {
        if (n == size) return;
        size = n; bits = 0; while ((1 << bits) < n) ++bits;
        rev.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t) i] = r; }
        tw.resize ((size_t) n / 2);
        for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.0, -2.0 * kPi * i / n);
    }
    void run (std::complex<double>* x, bool inverse) const
    {
        const int n = size;
        for (int i = 0; i < n; ++i) { const int r = rev[(size_t) i]; if (r > i) std::swap (x[i], x[r]); }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    std::complex<double> w = tw[(size_t) (j * step)];
                    if (inverse) w = std::conj (w);
                    const auto u = x[i + j], v = x[i + j + half] * w;
                    x[i + j] = u + v; x[i + j + half] = u - v;
                }
        }
    }
private:
    int size = 0, bits = 0;
    std::vector<int> rev;
    std::vector<std::complex<double>> tw;
};

//------------------------------------------------------------------------------ fractional delay line (power-of-two ring)
struct DelayLine
{
    std::vector<float> buf; int mask = 0, w = 0;
    void setMax (int samples) { int n = 1; while (n < samples + 4) n <<= 1; buf.assign ((size_t) n, 0.f); mask = n - 1; w = 0; }
    void clear() { std::fill (buf.begin(), buf.end(), 0.f); }
    void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
    // read d samples behind the last written sample (d >= 1), cubic interpolation
    float read (float d) const
    {
        const float rp = (float) w - d;
        int i = (int) std::floor (rp); const float f = rp - (float) i;
        const float y0 = buf[(size_t) ((i - 1) & mask)], y1 = buf[(size_t) (i & mask)], y2 = buf[(size_t) ((i + 1) & mask)], y3 = buf[(size_t) ((i + 2) & mask)];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
    float readInt (int d) const { return buf[(size_t) ((w - d) & mask)]; }
};

//------------------------------------------------------------------------------ 2x half-band FIR (for HQ mode decimation)
struct HalfbandDecimator
{
    static constexpr int kTaps = 47;            // odd, centre tap 0.5
    std::array<float, kTaps> h {};
    std::array<float, kTaps * 2> hist {};
    int pos = 0;
    HalfbandDecimator()
    {
        const int c = kTaps / 2; const double beta = 8.0;
        auto I0 = [] (double x) { double s = 1, d = 1; for (int k = 1; k < 30; ++k) { d *= (x / (2 * k)) * (x / (2 * k)); s += d; } return s; };
        double sum = 0;
        for (int i = 0; i < kTaps; ++i)
        {
            const int n = i - c;
            double s = n == 0 ? 0.5 : std::sin (kPi * n * 0.5) / (kPi * n);
            const double r = (double) n / c;
            s *= I0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / I0 (beta);
            h[(size_t) i] = (float) s; sum += s;
        }
        for (auto& v : h) v = (float) (v / sum);
    }
    void reset() { hist.fill (0.f); pos = 0; }
    // push two input samples, get one output
    float process (float a, float b)
    {
        push (a); push (b);
        float acc = 0;
        for (int i = 0; i < kTaps; ++i) acc += h[(size_t) i] * hist[(size_t) (pos + i)];
        return acc;
    }
private:
    void push (float x) { pos = (pos == 0 ? kTaps - 1 : pos - 1); hist[(size_t) pos] = x; hist[(size_t) (pos + kTaps)] = x; }
};
} // namespace nova
