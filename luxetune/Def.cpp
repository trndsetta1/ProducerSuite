// LUXE TUNE - real-time vocal pitch correction ("auto-tune" style) with a full vocal FX chain.
//
//   Tuning   : Input Type, Tracking, Key, Scale, Learn Key, Live / Studio, Formant (preserve), Transpose, Detune (A4 ref),
//              Mix, Retune Speed, Naturalize, Transition, Pitch Flex, Vibrato Flow, Hold, per-note Use / Remove / Bypass
//   Vibrato  : Shape, Rate, Onset Delay, Variation, Onset Rate, Pitch / Amplitude / Formant amount
//   FX       : Mic Sim (5 models), HPF, EQ (presets + 3 bands), De-Esser, Comp, Saturation, Gender, Throat, Width,
//              Stereo Restore, Polarity, Delay (sync, feedback, throw, stereo, filter), Reverb (pre-delay, decay, hi / lo cut)
//
// Pitch detection: YIN on a decimated copy of the vocal. Pitch shifting: pitch-synchronous overlap-add (PSOLA), which
// keeps the voice's formants (no chipmunk sound) - formants can still be moved with Gender / Throat.
// (Feature set and workflow modelled on EVO X by ITB Audio Plugins; original implementation.)
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "../../../luxetune/TuneApi.h"
#include <atomic>
#include <array>
#include <mutex>

using namespace suite;

namespace
{
enum P { VIEW, SKIN, ADVANCED, BYPASS, INPUT_TYPE, TRACKING, KEY, SCALE, LIVE, FORMANT, TRANSPOSE, DETUNE, MIX,
         RETUNE, NATURALIZE, TRANSITION, FLEX, VIB_FLOW, HOLD,
         VIB_SHAPE, VIB_RATE, VIB_DELAY, VIB_VAR, VIB_ONSET, VIB_PITCH, VIB_AMP, VIB_FORMANT,
         MIC_MODEL, MIC_AMT, HPF, EQ_PRESET, EQ_LF, EQ_LG, EQ_MF, EQ_MG, EQ_HF, EQ_HG, DESS_F, DESS_AMT, COMP, SAT,
         GENDER, THROAT, WIDTH, RESTORE, POLARITY,
         DLY_MIX, DLY_TIME, DLY_FB, DLY_THROW, DLY_STEREO, DLY_CUT, DLY_FILT,
         REV_MIX, REV_PRE, REV_DECAY, REV_HICUT, REV_LOCUT,
         NOTE_BASE, NUM = NOTE_BASE + 12 };

const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* kScaleNames[] = { "Chromatic", "Major", "Minor", "Harmonic Minor", "Melodic Minor", "Major Pentatonic",
                              "Minor Pentatonic", "Blues", "Dorian", "Phrygian", "Lydian", "Mixolydian" };
constexpr int kNumScales = 12;
const int kScaleMask[kNumScales] = {
    0xFFF,
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11),
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11),
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),
    (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11),
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10) };

inline float dbG (float db) { return std::pow (10.0f, db / 20.0f); }

//============================================================================== pitch detection (YIN)
struct Tracker
{
    double sr = 44100, srd = 22050;
    int D = 2, decCount = 0, sinceHop = 0;
    static constexpr int kRing = 8192;
    std::vector<float> ring;
    int64_t w = 0;
    dsp::Biquad aa1, aa2;
    std::vector<float> win, diff, coarse;
    float f0 = 0, conf = 0, level = 0;
    bool voiced = false;
    float hist[3] = { 0, 0, 0 };
    int histN = 0, unvoicedRun = 0, lastW = 800, guardRun = 0;

    void prepare (double s)
    {
        sr = s; D = std::max (1, (int) std::lround (sr / 22050.0)); srd = sr / D;
        ring.assign (kRing, 0.0f); win.assign (2048, 0.0f); diff.assign (2048, 0.0f); coarse.assign (2048, 0.0f);
        aa1.lowpass (srd * 0.42, 0.54, sr); aa2.lowpass (srd * 0.42, 1.31, sr);
        reset();
    }
    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        w = 0; decCount = sinceHop = 0; f0 = 0; voiced = false; histN = 0; level = 0; unvoicedRun = 0; guardRun = 0;
        aa1.reset(); aa2.reset();
    }
    // returns true when a new analysis is ready
    bool push (float x, int type, float tracking, bool live)
    {
        const float y = aa2.process (aa1.process (x));
        if (++decCount < D) return false;
        decCount = 0;
        ring[(size_t) (w & (kRing - 1))] = y; ++w;
        if (++sinceHop < (live ? 64 : 128)) return false;
        sinceHop = 0;
        analyse (type, tracking, live);
        return true;
    }
    // sum of squared differences - 4 independent accumulators so the compiler can pipeline / vectorise it
    static float sqDiff (const float* a, const float* b, int N)
    {
        float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        int j = 0;
        for (; j + 4 <= N; j += 4)
        {
            const float d0 = a[j] - b[j], d1 = a[j + 1] - b[j + 1], d2 = a[j + 2] - b[j + 2], d3 = a[j + 3] - b[j + 3];
            s0 += d0 * d0; s1 += d1 * d1; s2 += d2 * d2; s3 += d3 * d3;
        }
        for (; j < N; ++j) { const float d = a[j] - b[j]; s0 += d * d; }
        return (s0 + s1) + (s2 + s3);
    }
    void analyse (int type, float tracking, bool live)
    {
        static const float fmin[5] = { 140, 85, 55, 45, 30 }, fmax[5] = { 1100, 800, 450, 1500, 400 };
        static const int wins[5] = { 640, 800, 1024, 1024, 1600 };
        static const int kdec[5] = { 1, 1, 2, 1, 4 };      // low voices: find the pitch on a lighter copy first
        const int W = std::min (wins[type], (int) win.size());
        lastW = W;
        if (w < W) { voiced = false; return; }
        double e = 0;
        for (int i = 0; i < W; ++i) { const float v = ring[(size_t) ((w - W + i) & (kRing - 1))]; win[(size_t) i] = v; e += (double) v * v; }
        level = (float) std::sqrt (e / W);
        if (level < 0.0015f) { setUnvoiced(); return; }
        // ---- stage 1: coarse search (YIN, cumulative mean normalised difference)
        const int k = kdec[type];
        const int Wc = W / k;
        const float* x = win.data();
        if (k > 1)
        {
            for (int i = 0; i < Wc; ++i) { float a = 0; for (int q = 0; q < k; ++q) a += win[(size_t) (i * k + q)]; coarse[(size_t) i] = a / (float) k; }
            x = coarse.data();
        }
        const double srC = srd / k;
        const int maxLag = std::min ((int) (srC / fmin[type]), Wc / 2), minLag = std::max (2, (int) (srC / fmax[type]));
        const int N = Wc - maxLag;
        diff[0] = 1.0f;
        double run = 0;
        for (int tau = 1; tau <= maxLag; ++tau)
        {
            const float s = sqDiff (x, x + tau, N);
            run += s;
            diff[(size_t) tau] = run > 0 ? (float) (s * tau / run) : 1.0f;
        }
        const float thr = 0.06f + tracking * 0.0024f;
        int best = -1;
        for (int tau = minLag; tau <= maxLag; ++tau)
            if (diff[(size_t) tau] < thr)
            {
                while (tau + 1 <= maxLag && diff[(size_t) (tau + 1)] < diff[(size_t) tau]) ++tau;
                best = tau; break;
            }
        if (best < 0)
        {
            int m = minLag; for (int tau = minLag; tau <= maxLag; ++tau) if (diff[(size_t) tau] < diff[(size_t) m]) m = tau;
            if (diff[(size_t) m] < thr * 1.7f) best = m;
        }
        if (best < 0) { setUnvoiced(); return; }
        conf = 1.0f - diff[(size_t) best];
        float tau;
        if (k == 1)
        {
            tau = (float) best;
            if (best > 1 && best < maxLag)
            {
                const float a = diff[(size_t) (best - 1)], b = diff[(size_t) best], c = diff[(size_t) (best + 1)];
                const float den = a - 2 * b + c;
                if (std::fabs (den) > 1e-9f) tau += 0.5f * (a - c) / den;
            }
        }
        else
        {
            // ---- stage 2: refine on the full-detail copy, only around the coarse answer
            const int lo = std::max (2, best * k - k - 1), hi = std::min (W / 2, best * k + k + 1);
            const int Nf = W - hi - 1;
            float dv[24]; int nb = 0;
            for (int t = lo - 1; t <= hi + 1 && nb < 24; ++t) dv[nb++] = sqDiff (win.data(), win.data() + t, Nf);
            int bi = 1; for (int i = 1; i < nb - 1; ++i) if (dv[i] < dv[bi]) bi = i;
            tau = (float) (lo - 1 + bi);
            const float a = dv[bi - 1], b = dv[bi], c = dv[bi + 1];
            const float den = a - 2 * b + c;
            if (std::fabs (den) > 1e-12f) tau += 0.5f * (a - c) / den;
        }
        float f = (float) (srd / tau);
        if (histN > 0 && voiced)
        {
            // guard against sudden octave errors
            // (a brief jump is ignored, but if the new octave holds for ~6 readings it is real: accept it, never lock up)
            const float r = f / f0;
            if ((std::fabs (r - 2.0f) < 0.08f || std::fabs (r - 0.5f) < 0.04f) && conf < (live ? 0.95f : 0.9f) && guardRun < 6) { ++guardRun; f = f0; }
            else guardRun = 0;
        }
        unvoicedRun = 0;
        hist[2] = hist[1]; hist[1] = hist[0]; hist[0] = f; histN = std::min (3, histN + 1);
        if (! live && histN == 3)
        {
            float a = hist[0], b = hist[1], c = hist[2];
            const float med = std::max (std::min (a, b), std::min (std::max (a, b), c));   // median of 3
            if (std::fabs (std::log2 (f / med)) > 1.0f / 12.0f) f = med;                  // only replace outliers
        }
        f0 = f; voiced = true;
    }
    void setUnvoiced()
    {
        if (++unvoicedRun >= 2) { voiced = false; histN = 0; }
    }
};

//============================================================================== time-stamped control values
struct CtrlRing
{
    struct Pt { double t = 0; float r = 1, ff = 1, amp = 1, T = 0; };
    static constexpr int kN = 256;
    std::array<Pt, kN> pts;
    int64_t head = 0;
    void reset() { head = 0; }
    void push (double t, float r, float ff, float amp, float T)
    {
        if (head > 0 && t <= pts[(size_t) ((head - 1) % kN)].t) t = pts[(size_t) ((head - 1) % kN)].t + 1e-3;
        pts[(size_t) (head % kN)] = { t, r, ff, amp, T }; ++head;
    }
    void at (double t, float& r, float& ff, float& amp, float& T) const
    {
        if (head == 0) { r = ff = amp = 1; T = 0; return; }
        const int64_t lo = std::max<int64_t> (0, head - kN);
        int64_t i = head - 1;
        while (i > lo && pts[(size_t) (i % kN)].t > t) --i;
        const Pt& a = pts[(size_t) (i % kN)];
        if (i + 1 >= head || t <= a.t) { r = a.r; ff = a.ff; amp = a.amp; T = a.T; return; }
        const Pt& b = pts[(size_t) ((i + 1) % kN)];
        const float u = (float) ((t - a.t) / (b.t - a.t));
        r = a.r * std::pow (b.r / a.r, u); ff = a.ff + (b.ff - a.ff) * u; amp = a.amp + (b.amp - a.amp) * u;
        T = (a.T > 0 && b.T > 0) ? a.T + (b.T - a.T) * u : (u < 0.5f ? a.T : b.T);
    }
};

//============================================================================== PSOLA pitch shifter
struct Psola
{
    double sr = 44100;
    int L = 2205, A = 1100, TsCap = 1000, mask = 0;
    std::vector<float> in, lp, acc;
    int64_t n = 0, lastMark = -1;
    double tsNext = 0;
    struct Mark { int64_t pos = 0; float T = 0; bool voiced = false; };
    static constexpr int kMarks = 1024;
    std::array<Mark, kMarks> marks;
    int64_t mHead = 0, mTail = 0, mi = 0;   // marks[mTail..mHead)
    dsp::OnePole peakLp;
    float Tu = 200;

    // latency follows the lowest note the input type can sing: higher voices get a lot less delay
    void configure (int type)
    {
        static const float fmin[5] = { 140, 85, 55, 45, 30 };
        const double Tmax = sr / fmin[std::clamp (type, 0, 4)];
        L = (int) std::ceil (std::clamp (2.4 * Tmax + 0.001 * sr, 0.012 * sr, 0.062 * sr));
        A = std::min ((int) (1.35 * Tmax) + 2, L / 2 + L / 4);
        TsCap = L - A - 3;
        reset();
    }
    void prepare (double s, int type)
    {
        sr = s;
        if (hann[1] == 0) for (int i = 0; i <= kWin; ++i) hann[(size_t) i] = 0.5f + 0.5f * std::cos ((float) dsp::PI * (float) i / (float) kWin);
        int size = 1; while (size < (int) (sr * 0.4)) size <<= 1;
        mask = size - 1;
        in.assign ((size_t) size, 0.0f); lp.assign ((size_t) size, 0.0f); acc.assign ((size_t) size, 0.0f);
        peakLp.setLP (1000.0, sr);
        Tu = (float) (0.005 * sr);
        configure (type);
    }
    static constexpr int kWin = 1024;
    static inline std::array<float, kWin + 1> hann {};
    void reset()
    {
        std::fill (in.begin(), in.end(), 0.0f); std::fill (lp.begin(), lp.end(), 0.0f); std::fill (acc.begin(), acc.end(), 0.0f);
        n = 0; lastMark = -1; tsNext = 0; mHead = mTail = mi = 0; peakLp.reset();
    }
    float at (double pos) const
    {
        const int64_t i = (int64_t) std::floor (pos);
        const float f = (float) (pos - (double) i);
        const float a = in[(size_t) (i & mask)], b = in[(size_t) ((i + 1) & mask)];
        return a + (b - a) * f;
    }
    // one sample in, one sample out (delayed by L). T = analysis period (samples), voiced flag,
    // r = pitch ratio, ff = formant factor (1 = keep formants), g = grain gain.
    float process (float x, float T, bool voiced, const CtrlRing& ctrl)
    {
        in[(size_t) (n & mask)] = x;
        lp[(size_t) (n & mask)] = peakLp.lp (x);
        ++n;
        const float Tcap = (float) A / 1.3f;
        // ---- analysis marks
        for (;;)
        {
            const float Tm = voiced ? std::min (std::max (T, 16.0f), Tcap) : Tu;
            const int64_t c = lastMark < 0 ? n - 1 - (int64_t) Tm : lastMark + (int64_t) std::lround (Tm);
            const int64_t search = voiced ? (int64_t) (0.2f * Tm) : 0;
            if (c + search >= n - 1) break;
            int64_t best = c;
            if (voiced && lastMark >= 0)
            {
                float bv = -1e9f;
                for (int64_t k = c - search; k <= c + search; ++k) { const float v = lp[(size_t) (k & mask)]; if (v > bv) { bv = v; best = k; } }
            }
            if (best <= lastMark) best = lastMark + 1;
            if (mHead - mTail >= kMarks) { ++mTail; if (mi < mTail) mi = mTail; }
            marks[(size_t) (mHead % kMarks)] = { best, Tm, voiced };
            ++mHead;
            lastMark = best;
        }
        // ---- synthesis grains
        while (tsNext <= (double) (n - A) && mHead > mTail)
        {
            if (mi < mTail) mi = mTail;
            while (mi + 1 < mHead && (double) marks[(size_t) ((mi + 1) % kMarks)].pos <= tsNext) ++mi;
            const Mark* m = &marks[(size_t) (mi % kMarks)];
            if (mi + 1 < mHead)
            {
                const Mark& nx = marks[(size_t) ((mi + 1) % kMarks)];
                if (std::fabs ((double) nx.pos - tsNext) < std::fabs ((double) m->pos - tsNext) && nx.pos + (int64_t) nx.T + 2 < n) m = &nx;
            }
            float r = 1, ff = 1, g = 1, Tc = 0;
            ctrl.at ((double) m->pos, r, ff, g, Tc);
            const float Tloc = m->voiced ? (Tc > 8 ? std::min (Tc, (float) A / 1.3f) : m->T) : Tu;   // the period at this exact moment
            const float rr = std::clamp (r, 0.25f, 4.0f);
            const float ffe = std::clamp (ff, 0.5f, 2.0f);
            float Ta = std::min (Tloc, (float) TsCap * ffe);
            Ta = std::min (Ta, (float) (n - 2 - m->pos));
            if (Ta < 4) { tsNext += Tu; continue; }
            const float Ts = Ta / ffe;
            const float hop = Tloc / rr;
            const int K = (int) Ts;
            const int64_t its = (int64_t) std::llround (tsNext);
            const float gg = g * hop / Ts;
            const float wScale = (float) kWin / Ts;
            const double base = (double) m->pos;
            for (int k = -K; k <= K; ++k)
            {
                const float wv = hann[(size_t) std::min (kWin, (int) ((float) std::abs (k) * wScale + 0.5f))];
                acc[(size_t) ((its + k) & mask)] += gg * wv * at (base + (double) k * ffe);
            }
            tsNext += std::max (8.0f, hop);
        }
        if (mHead == mTail) tsNext = std::max (tsNext, (double) (n - A));
        // ---- output
        const size_t o = (size_t) ((n - 1 - L) & mask);
        const float y = n - 1 - L >= 0 ? acc[o] : 0.0f;
        acc[o] = 0;
        return y;
    }
    float dryDelayed() const { return n - 1 - L >= 0 ? in[(size_t) ((n - 1 - L) & mask)] : 0.0f; }
};

//============================================================================== engine
class TuneEngine : public Engine, public TuneApi
{
public:
    void prepare (double s, int maxBlock) override
    {
        sr = s;
        tracker.prepare (sr);
        psola.prepare (sr, curType);
        latency.store (psola.L);
        sideDelay.prepare ((int) (sr * 0.07) + 8);
        dryR.prepare ((int) (sr * 0.07) + 8);
        dblD1.prepare ((int) (sr * 0.03)); dblD2.prepare ((int) (sr * 0.03));
        dlyL.prepare ((int) (sr * 4.1)); dlyR.prepare ((int) (sr * 4.1));
        throwBuf.prepare ((int) (sr * 0.4));
        verb.prepare (sr);
        comp.prepare (sr);
        (void) maxBlock;
        rng = dsp::Rng (99);
        for (auto& x : last) x = -999.0f;
        reset();
    }
    int latencySamples() const override { return latency.load(); }
    double tailSeconds() const override { return 4.0; }
    void reset() override
    {
        tracker.reset(); psola.reset(); ctrl.reset(); sideDelay.reset(); dryR.reset(); dblD1.reset(); dblD2.reset(); dblPh = 0;
        dlyL.reset(); dlyR.reset(); throwBuf.reset(); verb.reset();
        for (auto* b : { &mic1, &mic2, &mic3, &mic4, &hp1, &hp2, &eqp1, &eqp2, &eqp3, &eqL, &eqM, &eqH, &dsBand, &dsSplit, &rvLo, &rvHi })
            b->reset();
        dlyFiltL.lp = dlyFiltL.bp = dlyFiltL.hp = 0; dlyFiltR = dlyFiltL;
        shift = 0; tp = -1; curNote = -1; noteTime = 0; mLp = 0; vibPhase = 0; unvoicedTime = 1;
        env = 0; dsEnv = 0; throwEnv = 0; throwActive = 0; throwGate = 0; snapBypass = true;
    }

    // ---------------------------------------------------------------- TuneApi
    void getDisplay (TuneDisplay& d) const override
    {
        std::lock_guard<std::mutex> g (dispLock);
        d = disp;
        d.latencyMs = (int) std::lround (1000.0 * latency.load() / sr);
    }
    void startLearn() override { std::lock_guard<std::mutex> g (dispLock); learnHist.fill (0); learnTime = 0; learning = true; disp.learnReady = false; }
    void stopLearn() override
    {
        std::lock_guard<std::mutex> g (dispLock);
        learning = false;
        // Krumhansl-Kessler key profiles
        static const float maj[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
        static const float mnr[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };
        double tot = 0; for (float v : learnHist) tot += v;
        if (tot < 0.5) { disp.learnReady = false; return; }
        float bestR = -2; int bestK = 0, bestS = 1;
        for (int k = 0; k < 12; ++k)
            for (int s = 0; s < 2; ++s)
            {
                const float* pr = s == 0 ? maj : mnr;
                double mx = 0, my = 0;
                for (int i = 0; i < 12; ++i) { mx += learnHist[(size_t) ((i + k) % 12)]; my += pr[i]; }
                mx /= 12; my /= 12;
                double sxy = 0, sxx = 0, syy = 0;
                for (int i = 0; i < 12; ++i)
                {
                    const double x = learnHist[(size_t) ((i + k) % 12)] - mx, y = pr[i] - my;
                    sxy += x * y; sxx += x * x; syy += y * y;
                }
                const float r = (float) (sxy / std::sqrt (std::max (1e-12, sxx * syy)));
                if (r > bestR) { bestR = r; bestK = k; bestS = s == 0 ? 1 : 2; }
            }
        disp.learnReady = true; disp.learnKey = bestK; disp.learnScale = bestS; disp.learnConfidence = bestR;
    }
    void clearLearn() override { std::lock_guard<std::mutex> g (dispLock); disp.learnReady = false; learning = false; }

    // ---------------------------------------------------------------- audio
    void process (float* L, float* R, int n, const float* p, const MidiEvent*, int, const Transport& t) override
    {
        if (t.bpm > 20) bpm = t.bpm;
        configure (p);
        const int type = std::clamp (pint (p, INPUT_TYPE), 0, 4);
        if (type != curType)
        {
            // new input type = new pitch range = new (lower or higher) latency; the host is told and re-aligns
            curType = type;
            psola.configure (type); ctrl.reset(); sideDelay.reset();
            latency.store (psola.L);
        }
        const float tracking = pv (p, TRACKING);
        const bool live = pint (p, LIVE) == 0;
        const bool bypass = pbool (p, BYPASS);
        const float mix = pv (p, MIX) / 100.0f;
        const float micAmt = pint (p, MIC_MODEL) == 0 ? 0.0f : pv (p, MIC_AMT) / 100.0f;
        const bool hpfOn = pv (p, HPF) > 20.5f;
        const int eqPreset = pint (p, EQ_PRESET);
        const bool eqBands = std::fabs (pv (p, EQ_LG)) > 0.05f || std::fabs (pv (p, EQ_MG)) > 0.05f || std::fabs (pv (p, EQ_HG)) > 0.05f;
        const float dsAmt = pv (p, DESS_AMT) / 100.0f;
        static const float ratios[6] = { 1, 2, 3, 4, 6, 8 };
        const float ratio = ratios[std::clamp (pint (p, COMP), 0, 5)];
        const float makeup = dbG (20.0f * (1.0f - 1.0f / ratio) * 0.45f);
        const float dsThr = dbG (-12.0f - 30.0f * dsAmt);
        const float bypassTarget = bypass ? 0.0f : 1.0f;
        const float xfCoef = (float) dsp::timeCoeff (0.012, sr);
        const double dblInc = 1.0 / sr;
        const float lat = (float) psola.L;
        if (snapBypass) { wetGain = bypassTarget; snapBypass = false; }
        const float sat = pv (p, SAT) / 100.0f;
        const float width = pv (p, WIDTH) / 100.0f;
        const bool restore = pbool (p, RESTORE);
        const float pol = pbool (p, POLARITY) ? -1.0f : 1.0f;
        const float dMix = pv (p, DLY_MIX) / 100.0f, dFb = pv (p, DLY_FB) / 100.0f;
        const bool dThrow = pbool (p, DLY_THROW), dStereo = pbool (p, DLY_STEREO);
        static const float beats[8] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 1.0f / 3.0f, 2.0f / 3.0f };
        const float dTime = (float) std::min (sr * 4.0, beats[std::clamp (pint (p, DLY_TIME), 0, 7)] * 60.0 / bpm * sr);
        const int dFilt = pint (p, DLY_FILT);
        const float rMix = pv (p, REV_MIX) / 100.0f;
        float pk = 0, inPk = 0;
        const float thrCoef = (float) dsp::timeCoeff (0.005, sr), relCoef = (float) dsp::timeCoeff (0.06, sr);

        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = R[i];
            const float x = 0.5f * (inL + inR);
            inPk = std::max (inPk, std::fabs (x));
            // pitch tracking + control
            if (tracker.push (x, type, tracking, live)) control (p, (double) (live ? 64 : 128) * tracker.D / sr);
            const float T = tracker.voiced ? (float) (sr / std::max (20.0f, tracker.f0)) : 0.0f;
            float v = psola.process (x, T, tracker.voiced, ctrl);
            const float dry = psola.dryDelayed();
            sideDelay.push (0.5f * (inL - inR)); dryR.push (inR);
            wetGain += (bypassTarget - wetGain) * xfCoef;
            const float dL = dry + sideDelay.read (lat), dR = dry - sideDelay.read (lat);
            if (wetGain < 1e-4f && bypass) { L[i] = dL; R[i] = dR; continue; }   // fully bypassed: skip the chain
            v = dry + (v - dry) * mix;
            // mic sim
            if (micAmt > 0)
            {
                float m = mic4.process (mic3.process (mic2.process (mic1.process (v))));
                if (micSat > 0) m = std::tanh (m * (1.0f + micSat * 3.0f)) / (1.0f + micSat * 1.2f);
                v += micAmt * (m - v);
            }
            if (hpfOn) v = hp2.process (hp1.process (v));
            if (eqPreset > 0) v = eqp3.process (eqp2.process (eqp1.process (v)));
            if (eqBands) v = eqH.process (eqM.process (eqL.process (v)));
            // de-esser: split at the de-ess frequency, duck the top when the sibilant band is hot
            if (dsAmt > 0.001f)
            {
                const float sb = dsBand.process (v);
                const float a = std::fabs (sb);
                dsEnv += (a > dsEnv ? 0.2f : 0.0015f) * (a - dsEnv);
                const float gr = dsEnv > dsThr ? std::pow (dsThr / dsEnv, 0.75f) : 1.0f;
                const float hi = dsSplit.process (v);
                v = v - hi + hi * gr;
            }
            if (ratio > 1.0f)
            {
                const float g = comp.gain (std::fabs (v), -20.0f, ratio, 4.0f, 90.0f);
                v *= g * makeup;
            }
            if (sat > 0.001f) v += sat * (std::tanh (v * (1.0f + sat * 4.0f)) / (1.0f + sat * 1.5f) - v);
            v *= pol;
            float oL = v, oR = v;
            // width: doubled voices, slightly detuned and delayed, panned out
            if (width > 1.001f)
            {
                // two slowly drifting short delays = a natural double-track on each side (much lighter than pitch shifting)
                const float amt = (width - 1.0f) * 0.6f;
                dblPh += dblInc;
                const float m1 = (float) ((0.011 + 0.00035 * std::sin (dsp::TWO_PI * 0.31 * dblPh)) * sr);
                const float m2 = (float) ((0.017 + 0.00035 * std::sin (dsp::TWO_PI * 0.23 * dblPh + 1.0)) * sr);
                dblD1.push (v); dblD2.push (v);
                oL += amt * dblD1.readCubic (m1); oR += amt * dblD2.readCubic (m2);
            }
            if (restore)
            {
                const float side = sideDelay.read (lat) * std::min (width, 1.5f);
                oL += side; oR -= side;
            }
            else if (width < 0.999f) { const float mid = 0.5f * (oL + oR), sd = 0.5f * (oL - oR) * width; oL = mid + sd; oR = mid - sd; }
            // delay (with throw)
            if (dMix > 0.001f)
            {
                throwBuf.push (v);
                float feed = v;
                if (dThrow)
                {
                    const float a = std::fabs (v);
                    throwEnv += (a > throwEnv ? thrCoef : relCoef) * (a - throwEnv);
                    if (throwEnv > 0.02f) throwActive += 1.0f / (float) sr; else if (throwEnv < 0.006f && throwActive > 0)
                    {
                        if (throwActive > 0.15f) throwGate = (float) (0.3 * sr);
                        throwActive = 0;
                    }
                    feed = throwGate > 0 ? throwBuf.read ((float) (0.3 * sr) - throwGate + 1.0f) : 0.0f;
                    if (throwGate > 0) throwGate -= 1.0f;
                }
                const float yl = dlyL.read (dTime), yr = dlyR.read (dTime);
                auto filt = [&] (dsp::SVF& f, float s) { f.process (s); return dFilt == 0 ? f.lp : dFilt == 1 ? f.hp : f.bp; };
                if (dStereo)
                {
                    dlyL.push (feed + filt (dlyFiltR, yr) * dFb);
                    dlyR.push (filt (dlyFiltL, yl) * dFb);
                }
                else
                {
                    dlyL.push (feed + filt (dlyFiltL, yl) * dFb);
                    dlyR.push (feed + filt (dlyFiltR, yr) * dFb);
                }
                oL += yl * dMix; oR += yr * dMix;
            }
            if (rMix > 0.001f)
            {
                const float s = rvHi.process (rvLo.process (v));
                float vl, vr; verb.process (s, s, vl, vr);
                oL += vl * rMix * 1.4f; oR += vr * rMix * 1.4f;
            }
            if (! std::isfinite (oL) || ! std::isfinite (oR)) { oL = oR = 0; reset(); }
            if (wetGain < 0.9999f) { oL = dL + (oL - dL) * wetGain; oR = dR + (oR - dR) * wetGain; }
            L[i] = oL; R[i] = oR;
            pk = std::max (pk, std::max (std::fabs (oL), std::fabs (oR)));
        }
        {
            std::lock_guard<std::mutex> g (dispLock);
            disp.level = std::max (inPk, disp.level * 0.85f);
            disp.outLevel = std::max (pk, disp.outLevel * 0.85f);
        }
    }

private:
    // ---- the tuning brain, run at every pitch analysis
    void control (const float* p, double dt)
    {
        const bool voiced = tracker.voiced;
        const float refA = pv (p, DETUNE);
        const int key = std::clamp (pint (p, KEY), 0, 11), scale = std::clamp (pint (p, SCALE), 0, kNumScales - 1);
        const float retuneMs = pv (p, RETUNE), natur = pv (p, NATURALIZE) / 100.0f, trans = pv (p, TRANSITION) / 100.0f;
        const float flex = pv (p, FLEX) / 100.0f, flow = pv (p, VIB_FLOW) / 100.0f;
        const bool hold = pbool (p, HOLD);
        const float transpose = pv (p, TRANSPOSE);
        // which notes may be targets (scale, minus removed notes); bypassed notes are left alone
        int allowed = 0;
        for (int pc = 0; pc < 12; ++pc)
        {
            const int st = pint (p, NOTE_BASE + pc);
            const bool inScale = (kScaleMask[scale] >> ((pc - key + 12) % 12)) & 1;
            if (inScale && st != 1) allowed |= 1 << pc;
        }
        if (allowed == 0) allowed = 0xFFF;
        float m = 0;
        if (voiced)
        {
            unvoicedTime = 0;
            m = 69.0f + 12.0f * std::log2 (tracker.f0 / refA);
            // pick the target note (with a little stickiness so it doesn't flicker between two notes)
            int nn = -1; float bd = 99;
            for (int k = (int) std::floor (m) - 12; k <= (int) std::floor (m) + 12; ++k)
                if ((allowed >> (((k % 12) + 12) % 12)) & 1) { const float d = std::fabs ((float) k - m); if (d < bd) { bd = d; nn = k; } }
            if (curNote >= 0 && ((allowed >> (curNote % 12)) & 1))
            {
                const float dc = std::fabs ((float) curNote - m);
                if (hold || dc < bd + 0.12f) nn = curNote;
            }
            if (nn != curNote) { curNote = nn; noteTime = 0; if (tp < 0) tp = (float) nn; mLp = m; }
            noteTime += (float) dt;
            const bool bypassNote = pint (p, NOTE_BASE + ((int) std::lround (m) % 12 + 12) % 12) == 2;
            // transition: glide between target notes
            const float tTau = trans * 0.2f;
            tp = tTau < 0.001f ? (float) curNote : tp + ((float) curNote - tp) * (1.0f - std::exp (-(float) dt / tTau));
            float c = tp - m;
            // pitch flex: only correct when the singer is near the note
            if (flex > 0.005f)
            {
                const float zone = 0.6f * (1.0f - flex) + 0.04f;
                const float dist = std::fabs ((float) curNote - m);
                c *= dist <= zone ? 1.0f : std::max (0.0f, 1.0f - (dist - zone) / 0.15f);
            }
            if (bypassNote) c = 0;
            // retune speed (+ naturalize: slower on held notes)
            const float tau = retuneMs / 1000.0f * (1.0f + natur * 4.0f * std::min (1.0f, noteTime / 0.25f)) + natur * 0.06f * std::min (1.0f, noteTime / 0.25f);
            shift = tau < 0.0005f ? c : shift + (c - shift) * (1.0f - std::exp (-(float) dt / tau));
            // vibrato flow: more or less of the singer's own vibrato
            mLp += (m - mLp) * (1.0f - std::exp (-(float) dt * 2.0f * (float) dsp::PI * 3.0f));
            const float vib = m - mLp;
            float total = shift + flow * vib;
            // created vibrato
            float vp = 0, va = 0, vf = 0;
            const int shape = pint (p, VIB_SHAPE);
            if (shape > 0)
            {
                const float delay = pv (p, VIB_DELAY) / 1000.0f, onset = pv (p, VIB_ONSET) / 1000.0f;
                const float envv = noteTime < delay ? 0.0f : std::min (1.0f, (noteTime - delay) / std::max (0.001f, onset));
                varWalk += (rng.bi() * 0.3f - varWalk * 0.05f);
                varWalk = std::clamp (varWalk, -1.0f, 1.0f);
                const float var = pv (p, VIB_VAR) / 100.0f;
                vibPhase += dt * pv (p, VIB_RATE) * (1.0f + var * 0.25f * varWalk);
                vibPhase -= std::floor (vibPhase);
                const float ph = (float) vibPhase;
                const float lfo = shape == 1 ? std::sin (2.0f * (float) dsp::PI * ph) : shape == 2 ? (ph < 0.5f ? 1.0f : -1.0f) : 2.0f * ph - 1.0f;
                const float depth = envv * (1.0f + var * 0.3f * varWalk);
                vp = depth * pv (p, VIB_PITCH) / 100.0f * lfo;
                va = depth * pv (p, VIB_AMP) / 100.0f * 0.5f * lfo;
                vf = depth * pv (p, VIB_FORMANT) / 100.0f * 0.06f * lfo;
            }
            total += vp + transpose;
            ratioNow = std::pow (2.0f, total / 12.0f);
            ampNow = 1.0f + va;
            vibForm = vf;
            outNote = m + total;
            if (learning) { learnHist[(size_t) (((int) std::lround (m) % 12 + 12) % 12)] += (float) dt; learnTime += (float) dt; }
        }
        else
        {
            unvoicedTime += (float) dt;
            shift *= std::exp (-(float) dt / 0.03f);
            if (unvoicedTime > 0.12f && ! hold) { curNote = -1; tp = -1; }
            ratioNow = std::pow (2.0f, transpose / 12.0f);
            ampNow = 1.0f; vibForm = 0;
        }
        // formants: preserve (PSOLA keeps them) or follow the pitch; Gender + Throat move them on purpose
        const float fShift = std::pow (2.0f, (pv (p, GENDER) + vibForm * 12.0f) / 12.0f) * (100.0f / pv (p, THROAT));
        ffNow = pbool (p, FORMANT) ? fShift : fShift * ratioNow;
        // stamp it with the time the pitch reading is centred on, so each grain gets the correction for its own moment
        ctrl.push ((double) psola.n - 0.5 * tracker.lastW * tracker.D, ratioNow, ffNow, ampNow, voiced ? (float) (sr / tracker.f0) : 0.0f);
        // display
        std::lock_guard<std::mutex> g (dispLock);
        disp.voiced = voiced;
        disp.inNote = voiced ? m : 0;
        disp.outNote = voiced ? outNote : 0;
        disp.target = voiced ? curNote : -1;
        disp.cents = voiced && curNote >= 0 ? (m - (float) curNote) * 100.0f : 0;
        disp.correction = voiced ? shift : 0;
        disp.learning = learning; disp.learnSeconds = learnTime;
        if (++trailDiv >= 3)
        {
            trailDiv = 0;
            disp.trailPos = (disp.trailPos + 1) % (int) disp.inTrail.size();
            disp.inTrail[(size_t) disp.trailPos] = voiced ? m : 0;
            disp.outTrail[(size_t) disp.trailPos] = voiced ? outNote : 0;
        }
    }

    bool changed (int slot, float v) { if (last[(size_t) slot] == v) return false; last[(size_t) slot] = v; return true; }
    // recompute filters only when a control moved
    void configure (const float* p)
    {
        const int model = pint (p, MIC_MODEL);
        if (changed (0, (float) model))
        {
            mic1.setNorm (1, 0, 0, 1, 0, 0); mic2 = mic1; mic3 = mic1; mic4 = mic1; micSat = 0;
            switch (model)
            {
                case 1: mic1.highShelf (10000, 3, sr); mic2.peak (5000, 1.0, 2, sr); mic3.lowShelf (120, -1, sr); micSat = 0.1f; break;          // studio condenser
                case 2: mic1.lowShelf (150, 3, sr); mic2.peak (4000, 0.8, 3, sr); mic3.highShelf (9000, -4, sr); micSat = 0.15f; break;         // broadcast dynamic
                case 3: mic1.highShelf (6000, -6, sr); mic2.lowShelf (200, 2, sr); mic3.peak (1000, 0.7, 1, sr); micSat = 0.1f; break;          // ribbon
                case 4: mic1.peak (3000, 0.9, 2, sr); mic2.highShelf (12000, 2, sr); mic3.lowShelf (100, 2, sr); micSat = 0.3f; break;          // tube condenser
                case 5: mic1.highpass (300, 0.7, sr); mic2.lowpass (4000, 0.7, sr); mic3.peak (1500, 1.0, 4, sr); micSat = 0.4f; break;         // vintage radio
                default: break;
            }
        }
        if (changed (1, pv (p, HPF))) { hp1.highpass (pv (p, HPF), 0.54, sr); hp2.highpass (pv (p, HPF), 1.31, sr); }
        const int ep = pint (p, EQ_PRESET);
        if (changed (2, (float) ep))
        {
            eqp1.setNorm (1, 0, 0, 1, 0, 0); eqp2 = eqp1; eqp3 = eqp1;
            switch (ep)
            {
                case 1: eqp1.highpass (400, 0.8, sr); eqp2.lowpass (3200, 0.8, sr); eqp3.peak (1500, 1.0, 6, sr); break;    // telephone
                case 2: eqp1.highpass (200, 0.7, sr); eqp2.lowpass (5000, 0.7, sr); eqp3.peak (2000, 0.8, 3, sr); break;    // radio
                case 3: eqp1.highShelf (12000, 5, sr); eqp2.peak (5000, 0.8, 1.5, sr); break;                              // air
                case 4: eqp1.lowShelf (200, 3, sr); eqp2.highShelf (8000, -2, sr); break;                                  // warm
                case 5: eqp1.peak (3500, 0.9, 4, sr); break;                                                               // presence
                case 6: eqp1.peak (300, 1.0, -3, sr); eqp2.peak (4000, 0.9, 2, sr); eqp3.highShelf (10000, 2, sr); break;   // clarity
                case 7: eqp1.highpass (250, 0.7, sr); eqp2.lowpass (3000, 0.7, sr); break;                                  // lo-fi
                default: break;
            }
        }
        if (changed (3, pv (p, EQ_LF) + pv (p, EQ_LG) * 1000.0f)) eqL.lowShelf (pv (p, EQ_LF), pv (p, EQ_LG), sr);
        if (changed (4, pv (p, EQ_MF) + pv (p, EQ_MG) * 100000.0f)) eqM.peak (pv (p, EQ_MF), 1.0, pv (p, EQ_MG), sr);
        if (changed (5, pv (p, EQ_HF) + pv (p, EQ_HG) * 1000000.0f)) eqH.highShelf (pv (p, EQ_HF), pv (p, EQ_HG), sr);
        if (changed (6, pv (p, DESS_F))) { dsBand.bandpass (pv (p, DESS_F), 1.5, sr); dsSplit.highpass (pv (p, DESS_F) * 0.7, 0.7, sr); }
        if (changed (7, pv (p, DLY_CUT))) { dlyFiltL.set (pv (p, DLY_CUT), 0.7, sr); dlyFiltR.set (pv (p, DLY_CUT), 0.7, sr); }
        if (changed (8, pv (p, REV_LOCUT))) rvLo.highpass (pv (p, REV_LOCUT), 0.7, sr);
        if (changed (9, pv (p, REV_HICUT))) rvHi.lowpass (pv (p, REV_HICUT), 0.7, sr);
        if (changed (10, pv (p, REV_DECAY) * 1000.0f + pv (p, REV_PRE) + pv (p, REV_HICUT) * 1e6f))
            verb.setParams (0.75f, pv (p, REV_DECAY), pv (p, REV_HICUT), pv (p, REV_PRE) / 1000.0f, 0.2f, false);
    }

    double sr = 44100, bpm = 120;
    Tracker tracker;
    Psola psola;
    CtrlRing ctrl;
    dsp::DelayLine sideDelay, dryR, dblD1, dblD2, dlyL, dlyR, throwBuf;
    double dblPh = 0;
    float wetGain = 1;
    bool snapBypass = true;
    int curType = 1;
    std::atomic<int> latency { 2205 };
    dsp::Biquad mic1, mic2, mic3, mic4, hp1, hp2, eqp1, eqp2, eqp3, eqL, eqM, eqH, dsBand, dsSplit, rvLo, rvHi;
    dsp::SVF dlyFiltL, dlyFiltR;
    dsp::FDNReverb verb;
    dsp::Compressor comp;
    dsp::Rng rng { 99 };
    std::array<float, 16> last {};
    float micSat = 0;
    // control state
    float shift = 0, tp = -1, noteTime = 0, mLp = 0, unvoicedTime = 1, varWalk = 0, outNote = 0, vibForm = 0;
    int curNote = -1;
    double vibPhase = 0;
    float ratioNow = 1, ffNow = 1, ampNow = 1;
    float env = 0, dsEnv = 0, throwEnv = 0, throwActive = 0, throwGate = 0;
    // display + learn
    mutable std::mutex dispLock;
    TuneDisplay disp;
    int trailDiv = 0;
    bool learning = false;
    float learnTime = 0;
    std::array<float, 12> learnHist {};
};

PluginDef makeDef()
{
    PluginDef d;
    d.name = "Luxe Tune";
    d.tagline = "Real-time vocal pitch correction + vocal FX";
    d.isSynth = false;
    d.accent = 0xff7fd8ff; d.accent2 = 0xffe8c98a; d.background = 0xff0c0e14;
    std::vector<std::string> keys (kNoteNames, kNoteNames + 12), scales (kScaleNames, kScaleNames + kNumScales);
    d.params.resize (NUM);
    d.params[VIEW]       = choice ("view", "View", { "Modern", "Classic" }, 1);
    d.params[SKIN]       = choice ("skin", "Skin", { "Obsidian", "Platinum", "Royal" }, 0);
    d.params[ADVANCED]   = toggle ("advanced", "Advanced", false);
    d.params[BYPASS]     = toggle ("bypass", "Bypass", false);
    d.params[INPUT_TYPE] = choice ("inputtype", "Input Type", { "Soprano", "Alto / Tenor", "Low Male", "Instrument", "Bass Instrument" }, 1);
    d.params[TRACKING]   = flt ("tracking", "Tracking", 0.0f, 100.0f, 50.0f);
    d.params[KEY]        = choice ("key", "Key", keys, 0);
    d.params[SCALE]      = choice ("scale", "Scale", scales, 0);
    d.params[LIVE]       = choice ("livemode", "Live / Studio", { "Live", "Studio" }, 1);
    d.params[FORMANT]    = toggle ("formant", "Formant", true);
    d.params[TRANSPOSE]  = flt ("transpose", "Transpose", -24.0f, 24.0f, 0.0f, "st");
    d.params[DETUNE]     = flt ("detune", "Detune", 410.0f, 470.0f, 440.0f, "Hz");
    d.params[MIX]        = flt ("mix", "Mix", 0.0f, 100.0f, 100.0f, "%");
    d.params[RETUNE]     = flt ("retune", "Retune Speed", 0.0f, 400.0f, 20.0f, "ms");
    d.params[NATURALIZE] = flt ("naturalize", "Naturalize", 0.0f, 100.0f, 0.0f);
    d.params[TRANSITION] = flt ("transition", "Transition", 0.0f, 100.0f, 0.0f, "%");
    d.params[FLEX]       = flt ("pitchflex", "Pitch Flex", 0.0f, 100.0f, 0.0f);
    d.params[VIB_FLOW]   = flt ("vibflow", "Vibrato Flow", -100.0f, 100.0f, 0.0f);
    d.params[HOLD]       = toggle ("hold", "Hold", false);
    d.params[VIB_SHAPE]  = choice ("vibshape", "Vibrato Shape", { "No Vibrato", "Sine", "Square", "Sawtooth" }, 0);
    d.params[VIB_RATE]   = flt ("vibrate", "Vibrato Rate", 0.1f, 10.0f, 5.5f, "Hz");
    d.params[VIB_DELAY]  = flt ("vibdelay", "Onset Delay", 0.0f, 1000.0f, 500.0f, "ms");
    d.params[VIB_VAR]    = flt ("vibvar", "Variation", 0.0f, 100.0f, 20.0f);
    d.params[VIB_ONSET]  = flt ("vibonset", "Onset Rate", 0.0f, 1000.0f, 500.0f, "ms");
    d.params[VIB_PITCH]  = flt ("vibpitch", "Pitch Amount", 0.0f, 100.0f, 18.0f);
    d.params[VIB_AMP]    = flt ("vibamp", "Amplitude Amount", 0.0f, 100.0f, 10.0f);
    d.params[VIB_FORMANT]= flt ("vibformant", "Formant Amount", 0.0f, 100.0f, 70.0f);
    d.params[MIC_MODEL]  = choice ("micmodel", "Mic Model", { "Off", "Studio Condenser", "Broadcast Dynamic", "Ribbon", "Tube Condenser", "Vintage Radio" }, 0);
    d.params[MIC_AMT]    = flt ("micsim", "Mic Sim", 0.0f, 100.0f, 64.0f, "%");
    d.params[HPF]        = flt ("hpf", "HPF", 20.0f, 400.0f, 80.0f, "Hz");
    d.params[EQ_PRESET]  = choice ("eqpreset", "EQ Preset", { "Flat", "Telephone", "Radio", "Air", "Warm", "Presence", "Clarity", "Lo-Fi" }, 0);
    d.params[EQ_LF]      = flt ("eqlowhz", "Low Hz", 40.0f, 500.0f, 110.0f, "Hz");
    d.params[EQ_LG]      = flt ("eqlow", "Low", -15.0f, 15.0f, 0.0f, "dB");
    d.params[EQ_MF]      = flt ("eqmidhz", "Mid Hz", 200.0f, 8000.0f, 1000.0f, "Hz");
    d.params[EQ_MG]      = flt ("eqmid", "Mid", -15.0f, 15.0f, 0.0f, "dB");
    d.params[EQ_HF]      = flt ("eqhighhz", "High Hz", 2000.0f, 16000.0f, 10000.0f, "Hz");
    d.params[EQ_HG]      = flt ("eqhigh", "High", -15.0f, 15.0f, 0.0f, "dB");
    d.params[DESS_F]     = flt ("dessfreq", "De-Ess Freq", 3000.0f, 10000.0f, 6500.0f, "Hz");
    d.params[DESS_AMT]   = flt ("dess", "De-Ess", 0.0f, 100.0f, 0.0f, "%");
    d.params[COMP]       = choice ("comp", "Comp", { "Off", "2:1", "3:1", "4:1", "6:1", "8:1" }, 0);
    d.params[SAT]        = flt ("sat", "Saturation", 0.0f, 100.0f, 0.0f, "%");
    d.params[GENDER]     = flt ("gender", "Gender", -12.0f, 12.0f, 0.0f, "st");
    d.params[THROAT]     = flt ("throat", "Throat", 50.0f, 180.0f, 100.0f, "%");
    d.params[WIDTH]      = flt ("width", "Width", 0.0f, 200.0f, 100.0f, "%");
    d.params[RESTORE]    = toggle ("stereorestore", "Stereo Restore", false);
    d.params[POLARITY]   = toggle ("polarity", "Polarity", false);
    d.params[DLY_MIX]    = flt ("delay", "Delay", 0.0f, 100.0f, 0.0f, "%");
    d.params[DLY_TIME]   = choice ("delaytime", "Delay Time", { "1/16", "1/8", "1/8 D", "1/4", "1/4 D", "1/2", "1/8 T", "1/4 T" }, 3);
    d.params[DLY_FB]     = flt ("feedback", "Feedback", 0.0f, 95.0f, 12.0f, "%");
    d.params[DLY_THROW]  = toggle ("throw", "Throw", false);
    d.params[DLY_STEREO] = toggle ("delaystereo", "Stereo Delay", false);
    d.params[DLY_CUT]    = flt ("cutoff", "Cutoff", 200.0f, 16000.0f, 4800.0f, "Hz");
    d.params[DLY_FILT]   = choice ("filtermode", "Filter Mode", { "Low Pass", "High Pass", "Band Pass" }, 0);
    d.params[REV_MIX]    = flt ("reverb", "Reverb", 0.0f, 100.0f, 10.0f, "%");
    d.params[REV_PRE]    = flt ("predelay", "Pre-Delay", 0.0f, 200.0f, 0.0f, "ms");
    d.params[REV_DECAY]  = flt ("decay", "Decay", 0.2f, 8.0f, 1.6f, "s");
    d.params[REV_HICUT]  = flt ("highcut", "High Cut", 1000.0f, 18000.0f, 9000.0f, "Hz");
    d.params[REV_LOCUT]  = flt ("lowcut", "Low Cut", 20.0f, 1000.0f, 250.0f, "Hz");
    for (int pc = 0; pc < 12; ++pc)
        d.params[(size_t) (NOTE_BASE + pc)] = choice ("note" + std::to_string (pc), std::string ("Note ") + kNoteNames[pc], { "Use", "Remove", "Bypass" }, 0);

    // Presets shape the SOUND. They never touch Key, Scale, Input Type, the keyboard notes, skin or view
    // (the plugin keeps those as you set them), so every preset tunes to YOUR song's key.
    // EQ presets: 0 Flat 1 Telephone 2 Radio 3 Air 4 Warm 5 Presence 6 Clarity 7 Lo-Fi
    // Delay times: 0 1/16 1 1/8 2 1/8D 3 1/4 4 1/4D 5 1/2 6 1/8T 7 1/4T.  Comp: 1 2:1 2 3:1 3 4:1 4 6:1 5 8:1
    d.presets = {
        { "Lead Vocals - Natural",     { { "retune", 40 }, { "naturalize", 40 }, { "pitchflex", 30 }, { "transition", 10 }, { "micmodel", 1 }, { "micsim", 45 },
                                         { "hpf", 90 }, { "eqpreset", 6 }, { "comp", 2 }, { "dess", 35 }, { "reverb", 14 }, { "decay", 1.4f } } },
        { "Hard Tune (Classic Robot)", { { "retune", 0 }, { "naturalize", 0 }, { "pitchflex", 0 }, { "transition", 0 }, { "eqpreset", 5 }, { "comp", 3 },
                                         { "sat", 15 }, { "dess", 40 }, { "delay", 12 }, { "delaytime", 2 }, { "reverb", 12 } } },
        { "Trap Hard",                 { { "retune", 0 }, { "transition", 3 }, { "hpf", 110 }, { "eqpreset", 5 }, { "sat", 30 }, { "comp", 4 }, { "dess", 45 },
                                         { "width", 140 }, { "delay", 22 }, { "delaytime", 1 }, { "throw", 1 }, { "feedback", 30 }, { "reverb", 10 } } },
        { "Melodic Rap",               { { "retune", 8 }, { "naturalize", 10 }, { "transition", 15 }, { "eqpreset", 3 }, { "sat", 20 }, { "comp", 3 }, { "dess", 35 },
                                         { "width", 130 }, { "delay", 16 }, { "delaytime", 2 }, { "delaystereo", 1 }, { "reverb", 16 } } },
        { "R&B Smooth",                { { "retune", 35 }, { "naturalize", 55 }, { "pitchflex", 40 }, { "vibflow", 35 }, { "micmodel", 4 }, { "micsim", 60 },
                                         { "eqpreset", 4 }, { "comp", 2 }, { "dess", 30 }, { "reverb", 28 }, { "decay", 2.6f }, { "predelay", 30 },
                                         { "delay", 10 }, { "delaytime", 3 }, { "delaystereo", 1 } } },
        { "Gospel Runs",               { { "retune", 60 }, { "naturalize", 60 }, { "pitchflex", 60 }, { "eqpreset", 3 }, { "comp", 2 }, { "dess", 30 },
                                         { "reverb", 34 }, { "decay", 3.2f }, { "predelay", 40 } } },
        { "Pop Polished",              { { "retune", 20 }, { "naturalize", 25 }, { "micmodel", 1 }, { "micsim", 55 }, { "eqpreset", 3 }, { "comp", 3 }, { "dess", 50 },
                                         { "width", 130 }, { "reverb", 20 }, { "delay", 10 }, { "delaytime", 3 }, { "delaystereo", 1 } } },
        { "Background Vocals Wide",    { { "retune", 12 }, { "width", 195 }, { "hpf", 220 }, { "eqpreset", 3 }, { "comp", 3 }, { "dess", 40 }, { "reverb", 40 }, { "decay", 2.5f } } },
        { "Drill Bounce",              { { "retune", 0 }, { "transition", 0 }, { "hpf", 120 }, { "eqpreset", 5 }, { "sat", 35 }, { "comp", 4 }, { "dess", 40 },
                                         { "delay", 18 }, { "delaytime", 6 }, { "reverb", 8 } } },
        { "Telephone Ad-Lib",          { { "retune", 5 }, { "hpf", 300 }, { "eqpreset", 1 }, { "sat", 45 }, { "comp", 3 }, { "delay", 25 }, { "delaytime", 1 },
                                         { "throw", 1 }, { "feedback", 35 }, { "reverb", 6 } } },
        { "Throw Delay Hook",          { { "retune", 10 }, { "comp", 3 }, { "dess", 35 }, { "delay", 35 }, { "throw", 1 }, { "feedback", 40 }, { "delaystereo", 1 },
                                         { "delaytime", 3 }, { "reverb", 18 } } },
        { "Vintage Radio",             { { "retune", 20 }, { "micmodel", 5 }, { "micsim", 100 }, { "hpf", 250 }, { "eqpreset", 2 }, { "sat", 40 }, { "comp", 3 }, { "reverb", 10 } } },
        { "Lo-Fi Bedroom",             { { "retune", 15 }, { "eqpreset", 7 }, { "sat", 30 }, { "comp", 2 }, { "width", 120 }, { "reverb", 22 }, { "decay", 1.8f },
                                         { "delay", 12 }, { "delaytime", 4 } } },
        { "Deep Voice",                { { "retune", 20 }, { "transpose", -5 }, { "gender", -4 }, { "throat", 130 }, { "comp", 2 }, { "reverb", 10 } } },
        { "Octave Down Monster",       { { "retune", 10 }, { "transpose", -12 }, { "gender", -6 }, { "throat", 150 }, { "sat", 25 }, { "comp", 3 }, { "reverb", 12 } } },
        { "Chipmunk",                  { { "retune", 10 }, { "transpose", 7 }, { "formant", 0 }, { "reverb", 10 } } },
        { "Classic Auto Vibrato",      { { "retune", 0 }, { "vibshape", 1 }, { "vibrate", 5.5f }, { "vibpitch", 45 }, { "vibdelay", 150 }, { "vibonset", 200 },
                                         { "comp", 2 }, { "reverb", 14 } } },
    };
    d.makeEngine = [] { return std::make_unique<TuneEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
