// NOVA ONE - per-voice building blocks: oscillators, filters, envelopes, LFOs
#pragma once
#include "NovaBase.h"
#include "Sources.h"
#include "Params.h"

namespace nova
{
//==============================================================================
inline float polyBlep (float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
    if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}

// One oscillator lane with up to 8 unison copies
struct OscLane
{
    static constexpr int kMaxUni = 8;
    float phase[kMaxUni] {};
    double spos[kMaxUni] {};            // sample read positions (one-shot)
    float driftVal[kMaxUni] {}, driftTarget[kMaxUni] {};
    int driftCount[kMaxUni] {};
    float noiseZ[kMaxUni] {};
    bool finished = false;
    Rng rng;

    struct Settings
    {
        int mode = 0, wave = 0, voices = 1;
        const Wavetable* table = nullptr;
        const SampleData* sample = nullptr;
        float pitch = 60;               // MIDI note (fractional)
        float detune = 0, spread = 0, pan = 0, level = 0, pos = 0;
        float smpStart = 0, smpEnd = 1; bool smpRev = false, smpLoop = false;
        float drift = 0, driftRate = 0;
        double sr = 44100;
    };

    void noteOn (const Settings& s, bool resetPhase, uint32_t seed)
    {
        rng.seedWith (seed);
        finished = false;
        for (int j = 0; j < kMaxUni; ++j)
        {
            if (resetPhase) phase[j] = (s.mode == 0 && s.voices > 1) || s.mode == 1 ? rng.uni() : 0.f;
            if (s.mode == 0 && s.voices == 1 && resetPhase) phase[j] = rng.uni() * 0.05f;   // analog-style tiny random start
            driftVal[j] = rng.bi() * 0.5f; driftTarget[j] = rng.bi(); driftCount[j] = 0;
            noiseZ[j] = 0;
            if (s.sample != nullptr)
            {
                const int len = s.sample->length();
                // Position sets the start offset at note-on (modulating it later would make the play-head jump)
                const double st = clampf (s.smpStart + s.pos * (1.f - s.smpStart), 0.f, 0.995f) * len;
                const double en = std::max (st + 4.0, (double) std::max (s.smpEnd, s.smpStart + 0.005f) * len);
                spos[j] = s.smpRev ? en - 1.0 - (st - s.smpStart * len) : st;
            }
        }
    }

    // render n samples, ADDING into outL/outR
    void render (const Settings& s, int n, float* outL, float* outR)
    {
        if (s.level <= 0.0001f) return;
        const int V = std::clamp (s.voices, 1, kMaxUni);
        const float norm = s.level / std::sqrt ((float) V);
        const float basePan = s.pan;

        for (int j = 0; j < V; ++j)
        {
            const float rel = V == 1 ? 0.f : (float) j / (float) (V - 1) * 2.f - 1.f;     // -1..1
            // detune curve: slightly more spread on the outer voices (supersaw-like)
            const float detCents = s.detune * s.detune * 55.f * rel * (0.6f + 0.4f * std::fabs (rel));
            // analog drift: slow random walk
            if (s.drift > 0)
            {
                if (--driftCount[j] <= 0)
                {
                    driftTarget[j] = rng.bi();
                    driftCount[j] = 1 + (int) (s.sr / (0.4 + 6.0 * s.driftRate) / std::max (1, n));
                }
                driftVal[j] += (driftTarget[j] - driftVal[j]) * (0.02f + 0.2f * s.driftRate);
            }
            const float driftCents = s.drift * 14.f * driftVal[j];
            const float note = s.pitch + (detCents + driftCents) * 0.01f;
            const float p = clampf (basePan + s.spread * rel * (V == 1 ? 0.f : 1.f), -1.f, 1.f);
            const float gl = norm * std::sqrt (0.5f * (1.f - p)), gr = norm * std::sqrt (0.5f * (1.f + p));

            if (s.mode == 2) { renderSample (s, j, note, n, gl, gr, outL, outR); continue; }

            const float hz = (float) noteToHz (note);
            const float inc = clampf (hz / (float) s.sr, 0.f, 0.49f);
            float ph = phase[j];
            if (s.mode == 1 && s.table != nullptr)
            {
                const int L = Wavetable::levelFor (inc);
                for (int i = 0; i < n; ++i)
                {
                    const float v = s.table->sample (L, s.pos, ph);
                    outL[i] += v * gl; outR[i] += v * gr;
                    ph += inc; if (ph >= 1.f) ph -= 1.f;
                }
            }
            else
            {
                renderAnalog (s.wave, s.pos, inc, ph, j, n, gl, gr, outL, outR);
            }
            phase[j] = ph;
        }
    }

private:
    void renderAnalog (int wave, float shape, float inc, float& ph, int j, int n, float gl, float gr, float* outL, float* outR)
    {
        switch (wave)
        {
            case 0: // saw, shape blends towards a square (saw+square = "hollow" saw)
            {
                const float mix = shape * 0.7f;
                for (int i = 0; i < n; ++i)
                {
                    float v = 2.f * ph - 1.f - polyBlep (ph, inc);
                    if (mix > 0)
                    {
                        float p2 = ph + 0.5f; if (p2 >= 1.f) p2 -= 1.f;
                        const float sq = (ph < 0.5f ? 1.f : -1.f) + polyBlep (ph, inc) - polyBlep (p2, inc);
                        v = v * (1 - mix) + sq * mix;
                    }
                    outL[i] += v * gl; outR[i] += v * gr;
                    ph += inc; if (ph >= 1.f) ph -= 1.f;
                }
                break;
            }
            case 1: case 4: // square / pulse (shape = pulse width)
            {
                const float pw = wave == 1 ? 0.5f - 0.42f * shape : 0.25f - 0.2f * shape;
                for (int i = 0; i < n; ++i)
                {
                    float p2 = ph + (1.f - pw); if (p2 >= 1.f) p2 -= 1.f;
                    float v = (ph < pw ? 1.f : -1.f) + polyBlep (ph, inc) - polyBlep (p2, inc);
                    v += (2.f * pw - 1.f);         // remove DC
                    outL[i] += v * gl; outR[i] += v * gr;
                    ph += inc; if (ph >= 1.f) ph -= 1.f;
                }
                break;
            }
            case 2: // triangle, shape skews towards a ramp
            {
                const float k = 0.5f + 0.45f * shape;
                for (int i = 0; i < n; ++i)
                {
                    const float v = ph < k ? (2.f * ph / k - 1.f) : (1.f - 2.f * (ph - k) / (1.f - k));
                    outL[i] += v * gl; outR[i] += v * gr;
                    ph += inc; if (ph >= 1.f) ph -= 1.f;
                }
                break;
            }
            case 3: // sine, shape = gentle fold for extra harmonics
            {
                const float g = 1.f + shape * 3.f * clampf (1.f - inc * 20.f, 0.f, 1.f);
                for (int i = 0; i < n; ++i)
                {
                    float v = std::sin (kTwoPiF * ph);
                    if (g > 1.001f) { v = std::sin (v * g * 1.5707963f); }
                    outL[i] += v * gl; outR[i] += v * gr;
                    ph += inc; if (ph >= 1.f) ph -= 1.f;
                }
                break;
            }
            default: // noise, shape = colour (white -> dark)
            {
                const float a = 1.f - 0.97f * shape;
                float z = noiseZ[j];
                for (int i = 0; i < n; ++i)
                {
                    z += a * (rng.bi() - z);
                    const float v = z * (1.f + shape * 2.f);
                    outL[i] += v * gl; outR[i] += v * gr;
                }
                noiseZ[j] = z;
                break;
            }
        }
    }

    void renderSample (const Settings& s, int j, float note, int n, float gl, float gr, float* outL, float* outR)
    {
        const SampleData* sd = s.sample;
        if (sd == nullptr || sd->length() < 4) return;
        const int len = sd->length();
        const double st = clampf (s.smpStart, 0.f, 0.995f) * len;
        const double en = std::max (st + 4.0, (double) s.smpEnd * len);
        const double rate = std::pow (2.0, (note - (float) sd->rootNote) / 12.0) * sd->sampleRate / s.sr * (s.smpRev ? -1.0 : 1.0);
        const float* L = sd->L.data(); const float* R = sd->R.empty() ? L : sd->R.data();
        double p = spos[j];
        for (int i = 0; i < n; ++i)
        {
            if (p < st || p >= en - 1)
            {
                if (! s.smpLoop) { finished = true; break; }
                const double span = en - 1 - st;
                if (span <= 1) break;
                while (p >= en - 1) p -= span;
                while (p < st) p += span;
            }
            int k = (int) p; const float t = (float) (p - k);
            auto at = [&] (const float* d, int idx) { return d[std::clamp (idx, 0, len - 1)]; };
            auto herm = [&] (const float* d)
            {
                const float y0 = at (d, k - 1), y1 = at (d, k), y2 = at (d, k + 1), y3 = at (d, k + 2);
                const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                return ((c3 * t + c2) * t + c1) * t + y1;
            };
            const float vl = herm (L), vr = (R == L) ? vl : herm (R);
            outL[i] += vl * gl * 1.41f; outR[i] += vr * gr * 1.41f;
            p += rate;
        }
        spos[j] = p;
    }
};

//==============================================================================
// Filters (stereo). Coefficients are set once per control block.
struct Filter
{
    // analog family (filters 1 & 2)
    enum Analog { Ladder = 0, SovietLP, SovietBP, Vintage };
    // utility family (filter 3)
    enum Utility { LP6 = 0, LP12, LP24, HP6, HP12, HP24, BP12, BP24, Notch, Peak };

    bool utility = false;
    int type = 0;
    float g = 0.5f, G = 0.33f, k = 0, res = 0, drive = 0, preGain = 1;
    float s[2][4] {};          // ladder states / SVF ic1, ic2 (x2 cascades)
    float lastBp[2] {};

    void reset() { for (auto& c : s) for (auto& v : c) v = 0; lastBp[0] = lastBp[1] = 0; }

    void set (int t, bool util, float cutoffHz, float resonance, float drv, double sr)
    {
        if (t != type || util != utility) { type = t; utility = util; reset(); }
        const float fc = clampf (cutoffHz, 16.f, (float) (sr * 0.47));
        g = std::tan ((float) kPi * fc / (float) sr);
        G = g / (1.f + g);
        res = clampf (resonance, 0.f, 1.f);
        drive = clampf (drv, 0.f, 1.f);
        preGain = 1.f + drive * drive * 9.f;
    }

    void process (float* L, float* R, int n)
    {
        float* ch[2] = { L, R };
        for (int c = 0; c < 2; ++c)
        {
            float* x = ch[c];
            if (! utility)
            {
                switch (type)
                {
                    case Ladder:   ladder (x, n, s[c]); break;
                    case SovietLP: soviet (x, n, s[c], false); break;
                    case SovietBP: soviet (x, n, s[c], true); break;
                    default:       vintage (x, n, s[c], lastBp[c]); break;
                }
            }
            else utilityProcess (x, n, s[c]);
        }
    }

private:
    void ladder (float* x, int n, float* st)
    {
        const float kk = res * 4.15f;
        const float b = 1.f / (1.f + g);
        const float G2 = G * G, G3 = G2 * G, G4 = G3 * G;
        const float comp = 1.f + 0.6f * kk;              // pass-band compensation
        const float inGain = preGain * 0.8f, outGain = 1.f / std::sqrt (preGain * 0.8f) * 1.15f;
        for (int i = 0; i < n; ++i)
        {
            const float S = G3 * b * st[0] + G2 * b * st[1] + G * b * st[2] + b * st[3];
            float u = (x[i] * inGain * comp - kk * S) / (1.f + kk * G4);
            u = fastTanh (u);
            float y = u;
            for (int j = 0; j < 4; ++j)
            {
                const float v = (y - st[j]) * G;
                const float o = v + st[j];
                st[j] = o + v;
                y = o;
            }
            x[i] = y * outGain;
        }
    }
    // Polivoks-style SVF: clipping integrators give the gritty, unstable resonance
    void soviet (float* x, int n, float* st, bool bandpass)
    {
        const float kk = 2.f - 2.05f * res;                // can go slightly negative: clipped self-oscillation
        const float a1 = 1.f / (1.f + g * (g + kk)), a2 = g * a1, a3 = g * a2;
        const float inGain = preGain, outGain = 1.f / std::sqrt (preGain);
        for (int i = 0; i < n; ++i)
        {
            const float in = softClip (x[i] * inGain * 0.7f) * 1.4f;
            const float v3 = in - st[1];
            const float v1 = a1 * st[0] + a2 * v3;
            const float v2 = st[1] + a2 * st[0] + a3 * v3;
            st[0] = 2.f * v1 - st[0]; st[1] = 2.f * v2 - st[1];
            st[0] = softClip (st[0] * 0.6f) / 0.6f;           // the "Soviet" clip
            st[1] = clampf (st[1], -4.f, 4.f);
            x[i] = (bandpass ? v1 * (1.f + res) : v2) * outGain;
        }
    }
    // MS-style: amplitude-dependent damping (resonance screams then compresses)
    void vintage (float* x, int n, float* st, float& bp)
    {
        const float inGain = preGain, outGain = 1.f / std::sqrt (preGain);
        for (int i = 0; i < n; ++i)
        {
            const float kk = std::max (0.02f, 2.f - 2.f * res + 0.9f * bp * bp);
            const float a1 = 1.f / (1.f + g * (g + kk)), a2 = g * a1, a3 = g * a2;
            float in = x[i] * inGain;
            in = in > 0 ? fastTanh (in) : fastTanh (in * 0.8f) * 1.1f;     // asymmetric front end
            const float v3 = in - st[1];
            const float v1 = a1 * st[0] + a2 * v3;
            const float v2 = st[1] + a2 * st[0] + a3 * v3;
            st[0] = 2.f * v1 - st[0]; st[1] = 2.f * v2 - st[1];
            bp = v1;
            x[i] = v2 * outGain * 1.1f;
        }
    }
    void utilityProcess (float* x, int n, float* st)
    {
        const float q = 0.5f + res * 11.f;
        const float kk = 1.f / q;
        const float a1 = 1.f / (1.f + g * (g + kk)), a2 = g * a1, a3 = g * a2;
        auto svf = [&] (float in, float& ic1, float& ic2, float& lp, float& bp, float& hp)
        {
            const float v3 = in - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2;
            lp = v2; bp = v1; hp = in - kk * v1 - v2;
        };
        for (int i = 0; i < n; ++i)
        {
            float in = x[i] * preGain; if (drive > 0) in = fastTanh (in);
            float lp, bp, hp, out = in;
            switch (type)
            {
                case LP6:  { const float v = (in - st[0]) * G; const float y = v + st[0]; st[0] = y + v; out = y; break; }
                case HP6:  { const float v = (in - st[0]) * G; const float y = v + st[0]; st[0] = y + v; out = in - y; break; }
                case LP12: svf (in, st[0], st[1], lp, bp, hp); out = lp; break;
                case HP12: svf (in, st[0], st[1], lp, bp, hp); out = hp; break;
                case BP12: svf (in, st[0], st[1], lp, bp, hp); out = bp * kk; break;
                case Notch: svf (in, st[0], st[1], lp, bp, hp); out = lp + hp; break;
                case Peak: svf (in, st[0], st[1], lp, bp, hp); out = in + bp * kk * (1.f + res * 6.f); break;
                case LP24: svf (in, st[0], st[1], lp, bp, hp); { float l2, b2, h2; svf (lp, st[2], st[3], l2, b2, h2); out = l2; } break;
                case HP24: svf (in, st[0], st[1], lp, bp, hp); { float l2, b2, h2; svf (hp, st[2], st[3], l2, b2, h2); out = h2; } break;
                default:   svf (in, st[0], st[1], lp, bp, hp); { float l2, b2, h2; svf (bp * kk, st[2], st[3], l2, b2, h2); out = b2 * kk; } break;
            }
            x[i] = drive > 0 ? out / std::sqrt (preGain) : out / preGain;
        }
    }
};

//==============================================================================
struct Envelope
{
    enum Stage { Idle, Attack, Decay, Sustain, Release };
    Stage stage = Idle;
    float level = 0;
    float a = 0.01f, d = 0.3f, sus = 0.7f, r = 0.3f, curve = 0.3f;
    double sr = 44100;
    float coef = 0, target = 0, base = 0;

    void set (float at, float dt, float s, float rt, float cv) { a = at; d = dt; sus = clampf (s, 0.f, 1.f); r = rt; curve = cv; }
    void noteOn (bool legato)
    {
        if (legato && stage != Idle && stage != Release) return;
        stage = Attack; computeCoef();
    }
    void noteOff() { if (stage != Idle) { stage = Release; computeCoef(); } }
    void kill() { stage = Idle; level = 0; }
    bool active() const { return stage != Idle; }

    // overshoot of the exponential target: small = curved, large = nearly linear
    float overshoot() const { return std::pow (10.f, -2.f * clampf (curve, -1.f, 1.f) - 0.5f); }

    void computeCoef()
    {
        const float ov = overshoot();
        float t = 0;
        switch (stage)
        {
            case Attack:  t = a; target = 1.f + ov * 0.6f; base = 0; break;
            case Decay:   t = d; target = sus - ov * (1.f - sus) - 1e-4f; break;
            case Release: t = r; target = -ov * std::max (level, 1e-3f) - 1e-4f; break;
            default: coef = 0; return;
        }
        const float span = stage == Attack ? (1.f + ov * 0.6f) / (ov * 0.6f) : (1.f + ov) / ov;
        coef = std::exp (-std::log (std::max (span, 1.0001f)) / std::max (1.f, t * (float) sr));
    }
    // refresh coefficients mid-stage (when times are modulated)
    void refresh() { if (stage == Attack || stage == Decay || stage == Release) computeCoef(); }

    float next()
    {
        switch (stage)
        {
            case Attack:
                level = target + (level - target) * coef;
                if (level >= 1.f) { level = 1.f; stage = Decay; computeCoef(); }
                break;
            case Decay:
                level = target + (level - target) * coef;
                if (level <= sus) { level = sus; stage = Sustain; }
                break;
            case Sustain: level = sus; break;
            case Release:
                level = target + (level - target) * coef;
                if (level <= 0.f) { level = 0.f; stage = Idle; }
                break;
            default: break;
        }
        return level;
    }
};

//==============================================================================
struct LfoShape
{
    // custom shape: up to 16 points, x ascending in [0,1], y in [-1,1]
    std::vector<std::pair<float, float>> pts { { 0.f, 0.f }, { 0.25f, 1.f }, { 0.75f, -1.f }, { 1.f, 0.f } };
    float eval (float x) const
    {
        if (pts.size() < 2) return 0.f;
        for (size_t i = 1; i < pts.size(); ++i)
            if (x <= pts[i].first)
            {
                const auto& a = pts[i - 1]; const auto& b = pts[i];
                const float t = (b.first - a.first) > 1e-6f ? (x - a.first) / (b.first - a.first) : 0.f;
                return a.second + (b.second - a.second) * t;
            }
        return pts.back().second;
    }
};

struct Lfo
{
    float phase = 0, value = 0, held = 0, prevRand = 0, nextRand = 0, fade = 1;
    Rng rng;
    void reset (float startPhase, uint32_t seed) { phase = startPhase; rng.seedWith (seed); held = rng.bi(); prevRand = rng.bi(); nextRand = rng.bi(); fade = 0; }
    // advance by dt seconds at rate hz; returns bipolar value
    float advance (int shape, float hz, double dt, const LfoShape& custom)
    {
        phase += (float) (hz * dt);
        bool wrapped = false;
        while (phase >= 1.f) { phase -= 1.f; wrapped = true; }
        if (wrapped) { held = rng.bi(); prevRand = nextRand; nextRand = rng.bi(); }
        value = shapeAt (shape, phase, custom);
        return value;
    }
    float shapeAt (int shape, float p, const LfoShape& custom) const
    {
        switch (shape)
        {
            case 0: return std::sin (kTwoPiF * p);
            case 1: return p < 0.25f ? p * 4.f : (p < 0.75f ? 2.f - p * 4.f : p * 4.f - 4.f);
            case 2: return 2.f * p - 1.f;
            case 3: return 1.f - 2.f * p;
            case 4: return p < 0.5f ? 1.f : -1.f;
            case 5: return held;
            case 6: { const float t = 0.5f - 0.5f * std::cos ((float) kPi * p); return prevRand + (nextRand - prevRand) * t; }
            default: return custom.eval (p);
        }
    }
};
} // namespace nova
