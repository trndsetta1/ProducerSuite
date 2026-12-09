// NOVA ONE - the five FX pedals (also used by the stand-alone FX plug-ins)
#pragma once
#include "NovaBase.h"

namespace nova
{
//==============================================================================
// SAT-77: tape / tube saturation (anti-aliased with first-order ADAA)
struct SatPedal
{
    struct P { int mode = 0; float drive = 0.35f, tone = 0, mix = 1, outDb = 0; } p;
    double sr = 44100;
    float x1[2] {}, pre[2] {}, post[2] {}, tiltLp[2] {}, hf[2] {};
    DCBlock dc[2];
    Smoother sDrive, sMix;

    void prepare (double s) { sr = s; for (auto& d : dc) d.setup (s); sDrive.setTime (s, 0.03); sMix.setTime (s, 0.03); sDrive.reset (p.drive); sMix.reset (p.mix); reset(); }
    void reset() { for (int c = 0; c < 2; ++c) { x1[c] = pre[c] = post[c] = tiltLp[c] = hf[c] = 0; } }

    static double logcosh (double x) { const double a = std::fabs (x); return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453; }
    float shape (float x, float& prev, bool tube) const
    {
        const double b = tube ? 0.35 : 0.0;
        auto F = [&] (double v) { return logcosh (v + b) - std::tanh (b) * v; };
        auto f = [&] (double v) { return std::tanh (v + b) - std::tanh (b); };
        const double d = (double) x - (double) prev;
        double y = std::fabs (d) > 1e-5 ? (F (x) - F (prev)) / d : f (0.5 * ((double) x + prev));
        prev = x;
        return (float) y;
    }
    void process (float* L, float* R, int n)
    {
        sDrive.target = p.drive; sMix.target = p.mix;
        const bool tube = p.mode == 1;
        const float out = dbToGain (p.outDb);
        const float aPre = (float) (1.0 - std::exp (-2 * kPi * 3000.0 / sr));     // emphasis split
        const float aTilt = (float) (1.0 - std::exp (-2 * kPi * 900.0 / sr));
        const float aHf = (float) (1.0 - std::exp (-2 * kPi * (tube ? 14000.0 : 11000.0) / sr));
        const float tl = p.tone < 0 ? 1.f - p.tone * 0.8f : 1.f, th = p.tone > 0 ? 1.f + p.tone * 0.9f : 1.f + p.tone * 0.6f;
        float* ch[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            const float dr = sDrive.next(), mx = sMix.next();
            const float g = 1.f + 24.f * dr * dr;
            const float makeup = 1.f / (0.7f + 0.3f * std::sqrt (g)) * (tube ? 1.25f : 1.1f);
            for (int c = 0; c < 2; ++c)
            {
                const float dry = ch[c][i];
                float x = dry;
                // tape: emphasise highs before the curve, de-emphasise after (keeps highs cleaner)
                pre[c] += aPre * (x - pre[c]);
                const float hiIn = x - pre[c];
                if (! tube) x = pre[c] + hiIn * 0.6f;
                float y = shape (x * g, x1[c], tube) * makeup;
                if (! tube) { post[c] += aPre * (y - post[c]); y = post[c] + (y - post[c]) * 1.4f; }
                y = dc[c].process (y);
                hf[c] += aHf * (y - hf[c]); y = hf[c];
                tiltLp[c] += aTilt * (y - tiltLp[c]);
                y = tiltLp[c] * tl + (y - tiltLp[c]) * th;
                ch[c][i] = (dry + (y - dry) * mx) * out;
            }
        }
    }
};

//==============================================================================
// FlutterFLX: wow & flutter, stereo detune, lo-fi crush, hiss & crackle
struct FlutterPedal
{
    struct P { float wow = 0.3f, flutter = 0.2f, detune = 0.2f, lofi = 0, noise = 0.1f, tone = 0.7f, mix = 1; } p;
    double sr = 44100;
    DelayLine dl[2];
    double ph[4] {};
    float held[2] {}, holdCount = 0, lp[2] {}, hiss = 0, crackle = 0;
    Rng rng { 4242 };
    Smoother sMix;
    float wowRand = 0, wowRandT = 0; int wowCount = 0;

    void prepare (double s) { sr = s; for (auto& d : dl) d.setMax ((int) (s * 0.05)); sMix.setTime (s, 0.03); sMix.reset (p.mix); reset(); }
    void reset() { for (auto& d : dl) d.clear(); held[0] = held[1] = 0; lp[0] = lp[1] = 0; }

    void process (float* L, float* R, int n)
    {
        sMix.target = p.mix;
        const double base = 0.006 * sr;
        const double wowD = p.wow * 0.0032 * sr, fluD = p.flutter * 0.00035 * sr, detD = p.detune * 0.0018 * sr;
        const double incW = 0.55 / sr, incF = 8.7 / sr, incD = 0.23 / sr, incF2 = 13.1 / sr;
        const float holdLen = 1.f + p.lofi * p.lofi * 6.f * (float) (sr / 44100.0);
        const float bits = 16.f - 10.f * p.lofi;
        const float q = std::pow (2.f, bits - 1.f);
        const float toneHz = 1500.f + 18500.f * p.tone * p.tone;
        const float aLp = (float) (1.0 - std::exp (-2 * kPi * std::min ((double) toneHz, sr * 0.45) / sr));
        float* ch[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            const float mx = sMix.next();
            if (--wowCount <= 0) { wowRandT = rng.bi(); wowCount = (int) (sr * 0.7); }
            wowRand += (wowRandT - wowRand) * 0.00005f;
            ph[0] += incW; ph[1] += incF; ph[2] += incD; ph[3] += incF2;
            for (auto& v : ph) if (v >= 1) v -= 1;
            const double wow = std::sin (2 * kPi * ph[0]) * 0.75 + wowRand * 0.5;
            const double flu = std::sin (2 * kPi * ph[1]) * 0.7 + std::sin (2 * kPi * ph[3]) * 0.3;
            const double det = std::sin (2 * kPi * ph[2]);
            // noise sources
            hiss += 0.35f * (rng.bi() - hiss);
            const float crk = rng.chance (0.00012f * p.noise) ? rng.bi() * 0.6f : 0.f;
            crackle = crackle * 0.6f + crk;
            const float nz = (hiss * 0.012f + crackle * 0.5f) * p.noise;
            const bool takeHold = (holdCount += 1.f) >= holdLen;
            if (takeHold) holdCount -= holdLen;
            for (int c = 0; c < 2; ++c)
            {
                const float dry = ch[c][i];
                dl[c].push (dry);
                const double d = base + wowD * wow + fluD * flu + detD * det * (c == 0 ? 1.0 : -1.0);
                float y = dl[c].read ((float) std::max (2.0, d));
                if (p.lofi > 0.001f)
                {
                    if (takeHold) held[c] = std::round (y * q) / q;
                    y = y + (held[c] - y) * std::min (1.f, p.lofi * 1.5f);
                }
                y += nz;
                lp[c] += aLp * (y - lp[c]); y = lp[c];
                ch[c][i] = dry + (y - dry) * mx;
            }
        }
    }
};

//==============================================================================
// DualWave: chorus or phaser
struct DualWavePedal
{
    struct P { int mode = 0; float rate = 0.6f, depth = 0.5f, fb = 0.2f, width = 0.8f, mix = 0.5f; } p;
    double sr = 44100;
    DelayLine dl[2];
    double ph = 0;
    float fbState[2] {};
    float ap[2][8] {};
    Smoother sMix;
    void prepare (double s) { sr = s; for (auto& d : dl) d.setMax ((int) (s * 0.06)); sMix.setTime (s, 0.03); sMix.reset (p.mix); reset(); }
    void reset() { for (auto& d : dl) d.clear(); fbState[0] = fbState[1] = 0; for (auto& c : ap) for (auto& v : c) v = 0; }

    void process (float* L, float* R, int n)
    {
        sMix.target = p.mix;
        float* ch[2] = { L, R };
        const double inc = p.rate / sr;
        for (int i = 0; i < n; ++i)
        {
            const float mx = sMix.next();
            ph += inc; if (ph >= 1) ph -= 1;
            for (int c = 0; c < 2; ++c)
            {
                const double off = c == 0 ? 0.0 : 0.25 * p.width;
                const double lfo = std::sin (2 * kPi * (ph + off));
                const float dry = ch[c][i];
                float wet;
                if (p.mode == 0)
                {
                    dl[c].push (dry + fbState[c] * p.fb * 0.8f);
                    const double base = 0.0075 * sr, dep = 0.0045 * sr * p.depth;
                    const float a = dl[c].read ((float) (base + dep * lfo));
                    const float b = dl[c].read ((float) (base * 1.6 + dep * 0.8 * std::sin (2 * kPi * (ph + off + 0.33))));
                    wet = 0.6f * a + 0.4f * b;
                    fbState[c] = a;
                    ch[c][i] = dry * (1.f - 0.5f * mx) + wet * mx;
                }
                else
                {
                    const double fc = 180.0 * std::pow (2.0, (0.5 + 0.5 * lfo) * (1.5 + 3.5 * p.depth));
                    const float t = (float) std::tan (kPi * std::min (fc, sr * 0.45) / sr);
                    const float a = (t - 1.f) / (t + 1.f);
                    float x = dry + fbState[c] * p.fb;
                    for (int s = 0; s < 6; ++s)
                    {
                        const float y = a * x + ap[c][s];
                        ap[c][s] = x - a * y;
                        x = y;
                    }
                    fbState[c] = fastTanh (x);
                    wet = x;
                    ch[c][i] = dry * (1.f - 0.5f * mx) + wet * 0.5f * mx;     // mix 1 = classic 50/50 phaser notches
                }
            }
        }
    }
};

//==============================================================================
// DUB-09: tape delay with saturation, tone and wow in the loop
struct DubPedal
{
    struct P { float timeMs = 375; float fb = 0.4f, tone = 0.55f, wow = 0.2f, sat = 0.3f; bool pingPong = true; float mix = 0.25f; } p;
    double sr = 44100;
    DelayLine dl[2];
    float lp[2] {}, hp[2] {};
    double ph = 0;
    Smoother sTime, sMix;
    void prepare (double s)
    {
        sr = s; for (auto& d : dl) d.setMax ((int) (s * 4.2));
        sTime.setTime (s, 0.25); sTime.reset (p.timeMs); sMix.setTime (s, 0.03); sMix.reset (p.mix); reset();
    }
    void reset() { for (auto& d : dl) d.clear(); lp[0] = lp[1] = hp[0] = hp[1] = 0; }

    void process (float* L, float* R, int n)
    {
        sTime.target = clampf (p.timeMs, 5.f, 4000.f); sMix.target = p.mix;
        const float toneHz = 700.f + 11000.f * p.tone * p.tone;
        const float aLp = (float) (1.0 - std::exp (-2 * kPi * toneHz / sr));
        const float aHp = (float) (1.0 - std::exp (-2 * kPi * 110.0 / sr));
        const float drive = 1.f + p.sat * 4.f;
        for (int i = 0; i < n; ++i)
        {
            const float tms = sTime.next(), mx = sMix.next();
            ph += 0.45 / sr; if (ph >= 1) ph -= 1;
            const double d = std::max (4.0, tms * 0.001 * sr * (1.0 + p.wow * 0.004 * std::sin (2 * kPi * ph)));
            const float dryL = L[i], dryR = R[i];
            float tapL = dl[0].read ((float) d), tapR = dl[1].read ((float) d);
            float fbs[2] = { tapL, tapR };
            for (int c = 0; c < 2; ++c)
            {
                lp[c] += aLp * (fbs[c] - lp[c]);
                hp[c] += aHp * (lp[c] - hp[c]);
                fbs[c] = fastTanh ((lp[c] - hp[c]) * drive) / drive * (1.f + 0.1f * p.sat);
            }
            float inL, inR;
            if (p.pingPong) { inL = 0.5f * (dryL + dryR) + fbs[1] * p.fb; inR = fbs[0] * p.fb; }
            else            { inL = dryL + fbs[0] * p.fb; inR = dryR + fbs[1] * p.fb; }
            dl[0].push (inL); dl[1].push (inR);
            L[i] = dryL + tapL * mx; R[i] = dryR + tapR * mx;
        }
    }
};

//==============================================================================
// Afterglow: lush modulated 8-line FDN reverb
struct ReverbPedal
{
    struct P { float size = 0.6f, decay = 3, damp = 0.4f, preMs = 15, mod = 0.4f, width = 1, mix = 0.25f; } p;
    double sr = 44100;
    static constexpr int N = 8;
    DelayLine lines[N], pre, diff[4];
    float lp[N] {};
    double ph[N] {};
    Smoother sMix, sSize;
    static constexpr double baseMs[N] = { 37.1, 41.3, 47.9, 53.3, 59.9, 67.3, 73.7, 81.1 };
    static constexpr double diffMs[4] = { 4.7, 7.3, 11.9, 17.3 };

    void prepare (double s)
    {
        sr = s;
        for (int i = 0; i < N; ++i) { lines[i].setMax ((int) (s * 0.25)); ph[i] = i / (double) N; }
        pre.setMax ((int) (s * 0.3));
        for (auto& d : diff) d.setMax ((int) (s * 0.03));
        sMix.setTime (s, 0.03); sMix.reset (p.mix); sSize.setTime (s, 0.4); sSize.reset (p.size);
        reset();
    }
    void reset() { for (auto& l : lines) l.clear(); pre.clear(); for (auto& d : diff) d.clear(); for (auto& v : lp) v = 0; }

    void process (float* L, float* R, int n)
    {
        sMix.target = p.mix; sSize.target = p.size;
        const float damp = (float) (1.0 - std::exp (-2 * kPi * (16000.0 * std::pow (0.08, p.damp)) / sr));
        for (int i = 0; i < n; ++i)
        {
            const float mx = sMix.next(), sz = sSize.next();
            const double scale = 0.35 + 1.4 * sz;
            const float in = 0.5f * (L[i] + R[i]);
            pre.push (in);
            float x = pre.read ((float) std::max (1.0, p.preMs * 0.001 * sr));
            // input diffusion
            for (int k = 0; k < 4; ++k)
            {
                const float dd = (float) (diffMs[k] * 0.001 * sr * (0.6 + 0.4 * sz));
                const float del = diff[k].read (dd);
                const float y = -0.6f * x + del;
                diff[k].push (x + 0.6f * y);
                x = y;
            }
            float o[N];
            for (int k = 0; k < N; ++k)
            {
                ph[k] += (0.3 + 0.17 * k) / sr; if (ph[k] >= 1) ph[k] -= 1;
                const double len = baseMs[k] * 0.001 * sr * scale;
                const double m = p.mod * 0.0016 * sr * std::sin (2 * kPi * ph[k]);
                o[k] = lines[k].read ((float) std::max (2.0, len + m));
            }
            // Hadamard mix
            float h[N];
            for (int k = 0; k < N; ++k) h[k] = o[k];
            for (int len = 1; len < N; len <<= 1)
                for (int a = 0; a < N; a += 2 * len)
                    for (int b = a; b < a + len; ++b) { const float u = h[b], v = h[b + len]; h[b] = u + v; h[b + len] = u - v; }
            const float norm = 1.f / std::sqrt ((float) N);
            for (int k = 0; k < N; ++k)
            {
                const double len = baseMs[k] * 0.001 * sr * scale;
                const float g = (float) std::pow (10.0, -3.0 * len / (std::max (0.1f, p.decay) * sr));
                float v = h[k] * norm * g;
                lp[k] += damp * (v - lp[k]); v = lp[k];
                lines[k].push (v + x * (k % 2 ? -0.35f : 0.35f));
            }
            float wl = (o[0] + o[2] + o[4] + o[6]) * 0.5f, wr = (o[1] + o[3] + o[5] + o[7]) * 0.5f;
            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * p.width;
            wl = mid + side; wr = mid - side;
            L[i] = L[i] * (1.f - 0.35f * mx) + wl * mx;
            R[i] = R[i] * (1.f - 0.35f * mx) + wr * mx;
        }
    }
};
} // namespace nova
