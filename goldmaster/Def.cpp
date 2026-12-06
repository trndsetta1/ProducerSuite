// GOLD MASTER - an all-in-one mastering chain.
// Auto input gain -> CLEAR (dynamic mud cut) -> TAME (dynamic harshness cut) -> 3-band EQ + SHINE (air exciter)
// -> 3-band compression + WIDTH (lows kept centred) -> GLUE -> LIFT (upward compression) -> WARMTH (saturation,
// 4 models, 3 ranges) -> TAPE (warm <-> tight) -> VINTAGE (classic colour) -> BIND (cohesion) -> LOUDNESS into a
// look-ahead limiter with EDGE (smooth limiting <-> clipping) -> CEILING.
// Plus UNITY (loudness-matched compare), BYPASS, LUFS / true-peak / RMS / PLR meters, a Safe/Optimal/Crush zone,
// reference track A/B (level matched), listening modes (mono, small speakers, phone, dim) and A/B/C snapshots.
// (Feature set inspired by all-in-one mastering plugins such as Musik Hack's Master Plan 2; original DSP.)
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "../../../goldmaster/MasterApi.h"
#include <atomic>
#include <array>
#include <mutex>
#include <memory>
#include <complex>
#include <deque>

using namespace suite;

namespace
{
enum P { AUTO_IN, INPUT, LOW, MID, HIGH, SHINE, LOW_COMP, MID_COMP, HIGH_COMP, TAME, CLEAR, VINTAGE,
         LOUDNESS, CEILING, EDGE, GLUE, LIFT, WARMTH, WARMTH_BAND, WARMTH_MODEL, TAPE, BIND, WIDTH,
         UNITY, BYPASS, MONITOR, DIM, LISTEN, MATCH_REF, NUM };

inline float dbToG (float db) { return std::pow (10.0f, db / 20.0f); }
inline float gToDb (float g) { return 20.0f * std::log10 (std::max (g, 1e-9f)); }

//------------------------------------------------------------------------------ magnitude of a biquad at f
double biquadMag (const dsp::Biquad& b, double f, double sr)
{
    const double w = dsp::TWO_PI * f / sr;
    const std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2 * w);
    const auto num = (double) b.b0 + (double) b.b1 * z1 + (double) b.b2 * z2;
    const auto den = 1.0 + (double) b.a1 * z1 + (double) b.a2 * z2;
    return std::abs (num / den);
}

//------------------------------------------------------------------------------ BS.1770 loudness meter
struct Loudness
{
    dsp::Biquad sL, sR, hL, hR;     // K-weighting: shelf + high-pass
    double sr = 48000;
    int sub = 4800, subCount = 0;   // 100 ms sub-blocks
    double subSum = 0;
    std::array<double, 30> ring {}; // last 3 s of sub-blocks (mean square)
    int ringPos = 0, ringFill = 0;
    std::array<double, 800> binE {}; std::array<int, 800> binN {};   // gated histogram for integrated (-70..+10, 0.1 dB)
    float momentary = -70, shortTerm = -70, integrated = -70;
    void prepare (double s)
    {
        sr = s; sub = std::max (1, (int) (s * 0.1));
        // exact BS.1770 K-weighting at any sample rate (pre-filter shelf + RLB high-pass)
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (dsp::PI * f0 / s), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            sL.setNorm (Vh + Vb * K / Q + K * K, 2.0 * (K * K - Vh), Vh - Vb * K / Q + K * K, a0, 2.0 * (K * K - 1.0), 1.0 - K / Q + K * K);
            sR.copyCoeffsFrom (sL);
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (dsp::PI * f0 / s);
            hL.setNorm (1.0, -2.0, 1.0, 1.0 + K / Q + K * K, 2.0 * (K * K - 1.0), 1.0 - K / Q + K * K);
            hR.copyCoeffsFrom (hL);
        }
        resetAll();
    }
    void resetAll() { subCount = 0; subSum = 0; ring.fill (0); ringPos = ringFill = 0; resetIntegrated(); momentary = shortTerm = -70; }
    void resetIntegrated() { binE.fill (0); binN.fill (0); integrated = -70; }
    static float lufs (double ms) { return ms <= 1e-12 ? -70.0f : (float) std::max (-70.0, -0.691 + 10.0 * std::log10 (ms)); }
    void push (float l, float r)
    {
        const float a = hL.process (sL.process (l)), b = hR.process (sR.process (r));
        subSum += (double) a * a + (double) b * b;
        if (++subCount < sub) return;
        ring[(size_t) ringPos] = subSum / sub; ringPos = (ringPos + 1) % 30; ringFill = std::min (30, ringFill + 1);
        subSum = 0; subCount = 0;
        double m4 = 0; for (int k = 1; k <= 4; ++k) m4 += ring[(size_t) ((ringPos - k + 30) % 30)];
        m4 /= 4.0;
        momentary = lufs (m4);
        double s30 = 0; for (int k = 0; k < ringFill; ++k) s30 += ring[(size_t) k];
        shortTerm = lufs (s30 / std::max (1, ringFill));
        // integrated: 400 ms blocks every 100 ms, absolute gate -70, relative gate -10
        if (ringFill >= 4 && momentary > -70.0f)
        {
            const int bin = std::clamp ((int) ((momentary + 70.0f) * 10.0f), 0, 799);
            binE[(size_t) bin] += m4; binN[(size_t) bin] += 1;
            double e = 0; long n = 0;
            for (int i = 0; i < 800; ++i) { e += binE[(size_t) i]; n += binN[(size_t) i]; }
            if (n > 0)
            {
                const float gate = lufs (e / n) - 10.0f;
                const int g0 = std::clamp ((int) ((gate + 70.0f) * 10.0f), 0, 799);
                double e2 = 0; long n2 = 0;
                for (int i = g0; i < 800; ++i) { e2 += binE[(size_t) i]; n2 += binN[(size_t) i]; }
                integrated = n2 > 0 ? lufs (e2 / n2) : -70.0f;
            }
        }
    }
};

//------------------------------------------------------------------------------ 4x true-peak estimate
struct TruePeak
{
    std::array<float, 8> hl {}, hr {};
    int pos = 0;
    std::array<std::array<float, 8>, 4> coef {};
    TruePeak()
    {
        for (int ph = 0; ph < 4; ++ph)
        {
            double s = 0;
            for (int k = 0; k < 8; ++k)
            {
                const double t = (k - 3.5) + (ph / 4.0 - 0.5) + 0.5;   // centred windowed sinc
                const double x = t - 0.0;
                const double sinc = std::fabs (x) < 1e-9 ? 1.0 : std::sin (dsp::PI * x) / (dsp::PI * x);
                const double win = 0.5 + 0.5 * std::cos (dsp::PI * x / 4.5);
                coef[(size_t) ph][(size_t) k] = (float) (sinc * win); s += sinc * win;
            }
            for (auto& c : coef[(size_t) ph]) c = (float) (c / s);
        }
    }
    float push (float l, float r)
    {
        hl[(size_t) pos] = l; hr[(size_t) pos] = r; pos = (pos + 1) & 7;
        float m = std::max (std::fabs (l), std::fabs (r));
        for (int ph = 1; ph < 4; ++ph)
        {
            float a = 0, b = 0;
            for (int k = 0; k < 8; ++k) { const int i = (pos + k) & 7; a += hl[(size_t) i] * coef[(size_t) ph][(size_t) k]; b += hr[(size_t) i] * coef[(size_t) ph][(size_t) k]; }
            m = std::max (m, std::max (std::fabs (a), std::fabs (b)));
        }
        return m;
    }
};

//------------------------------------------------------------------------------ envelope follower (dB)
struct Env
{
    float a = 0, r = 0, v = 0;
    void set (double attS, double relS, double sr) { a = (float) std::exp (-1.0 / (attS * sr)); r = (float) std::exp (-1.0 / (relS * sr)); }
    float push (float x2) { const float c = x2 > v ? a : r; v = x2 + c * (v - x2); return v; }   // tracks a power value
};

// Linkwitz-Riley 4th order split (two cascaded Butterworth stages)
struct LR4
{
    dsp::Biquad lp1, lp2, hp1, hp2;
    void set (double f, double sr) { lp1.lowpass (f, 0.70710678, sr); lp2.copyCoeffsFrom (lp1); hp1.highpass (f, 0.70710678, sr); hp2.copyCoeffsFrom (hp1); }
    void split (float x, float& lo, float& hi) { lo = lp2.process (lp1.process (x)); hi = hp2.process (hp1.process (x)); }
};

float saturate (float x, int model)
{
    switch (model)
    {
        case 0: return std::tanh (x);                                            // Dense: smooth odd harmonics
        case 1: { const float y = x + 0.25f * x * x; return std::tanh (y) - 0.25f * std::tanh (0.25f); }   // Rich: even harmonics
        case 2: { const float c = std::clamp (x, -1.5f, 1.5f); return c - c * c * c / 6.75f; }           // Pure: gentle
        default: { const float c = std::clamp (x * 1.4f, -1.0f, 1.0f); return 0.8f * c + 0.2f * std::sin (c * 3.0f) / 3.0f; } // Rasp: edgy
    }
}

//------------------------------------------------------------------------------
class MasterEngine : public Engine, public MasterApi
{
public:
    MasterEngine()
    {
        const auto& d = getPluginDef();
        for (int i = 0; i < NUM; ++i) pcopy[(size_t) i].store (d.params[(size_t) i].def);
        for (auto& s : spec) s.store (0.0f);
    }

    void prepare (double s, int) override
    {
        sr = s;
        look = std::max (8, (int) std::lround (s * 0.0015));
        const int cap = look + 2;
        delL.assign ((size_t) cap, 0.0f); delR.assign ((size_t) cap, 0.0f); dryL.assign ((size_t) cap, 0.0f); dryR.assign ((size_t) cap, 0.0f);
        gainWin.assign ((size_t) cap, 1.0f); boxWin.assign ((size_t) look, 1.0f);
        qCap = look + 4; qIdx.assign ((size_t) qCap, 0); qHead = qTail = 0; sampleIdx = 0;
        dpos = 0; boxSum = look; relG = 1;
        meterIn.prepare (s); meterOut.prepare (s);
        for (int c = 0; c < 2; ++c)
        {
            x1[c].set (200, s); x2[c].set (3000, s); apLo[c].set (3000, s);
            kin[c].highShelf (1681, 4.0, s); kin2[c].highpass (38, 0.5, s);
            shineHp1[c].highpass (5500, 0.7, s); shineHp2[c].highpass (5500, 0.7, s);
            vintLo[c].lowShelf (110, 1.0, s); vintPk[c].peak (2800, 0.8, 1.5, s); vintHi[c].highShelf (14000, -1.0, s);
            mudDet[c].bandpass (280, 0.9, s); harshDet[c].bandpass (3800, 1.1, s);
            monA[c].highpass (20, 0.7, s); monB[c].lowpass (20000, 0.7, s); monC[c].peak (1000, 1, 0, s);
            bindAp1[c].z = 0; bindAp2[c].z = 0;
        }
        for (auto& e : bandEnv) e.set (0.01, 0.15, s);
        bandSlow[0].set (1.0, 1.0, s); bandSlow[1].set (1.0, 1.0, s); bandSlow[2].set (1.0, 1.0, s);
        glueEnv.set (0.03, 0.2, s); glueSlow.set (1.5, 1.5, s);
        liftEnv.set (0.02, 0.25, s); liftSlow.set (4.0, 4.0, s);
        mudFast.set (0.01, 0.08, s); mudSlow.set (1.5, 1.5, s); harshFast.set (0.004, 0.06, s); harshSlow.set (1.5, 1.5, s);
        bbFast.set (0.01, 0.08, s); bbSlow.set (1.5, 1.5, s);
        relCoef = (float) std::exp (-1.0 / (0.06 * s));
        autoG = 1; unityG = 1; histCounter = 0;
        bindD1.assign ((size_t) (s * 0.004) + 4, 0.0f); bindD2.assign ((size_t) (s * 0.004) + 4, 0.0f);
        lastFilterKey = -1;
        updateFilters (pcopy[LOW].load(), pcopy[MID].load(), pcopy[HIGH].load(), pcopy[TAPE].load(), pcopy[WARMTH_BAND].load(), pcopy[MONITOR].load());
        std::lock_guard<std::mutex> g (refLock);
        resampleRef();
    }
    int latencySamples() const override { return look; }
    double tailSeconds() const override { return 0.5; }
    void reset() override { std::fill (delL.begin(), delL.end(), 0.0f); std::fill (delR.begin(), delR.end(), 0.0f); }

    // ---------------------------------------------------------------- MasterApi
    void getMeters (MasterMeters& m) const override
    {
        m.inShort = mv[0].load(); m.inInteg = mv[1].load(); m.momentary = mv[2].load(); m.shortTerm = mv[3].load(); m.integ = mv[4].load();
        m.truePeak = mv[5].load(); m.rms = mv[6].load(); m.autoGainDb = mv[7].load(); m.unityDb = mv[8].load();
        m.grLimit = mv[9].load(); m.grGlue = mv[10].load(); m.grLow = mv[11].load(); m.grMid = mv[12].load(); m.grHigh = mv[13].load();
        m.liftDb = mv[14].load(); m.tameDb = mv[15].load(); m.clearDb = mv[16].load();
        m.plr = m.integ > -69.0f ? m.truePeak - m.integ : 0.0f;
        m.crest = m.rms > -69.0f ? m.truePeak - m.rms : 0.0f;
        const float lv = m.shortTerm;
        m.zone = lv > -7.5f ? 2 : lv > -11.5f ? 1 : 0;
        m.listeningRef = mv[17].load() > 0.5f;
        std::lock_guard<std::mutex> g (refLock);
        m.hasReference = ! refOrigL.empty(); m.refName = refName; m.refInteg = refInteg; m.refPeak = refPeak;
    }
    void getHistory (std::vector<MasterHistPoint>& out) const override
    {
        out.resize (kHist);
        const int w = histWrite.load();
        for (int i = 0; i < kHist; ++i)
        {
            const int idx = (w + i) % kHist;
            auto& p = out[(size_t) i];
            p.limit = hist[(size_t) idx][0].load(); p.glue = hist[(size_t) idx][1].load(); p.low = hist[(size_t) idx][2].load();
            p.mid = hist[(size_t) idx][3].load(); p.high = hist[(size_t) idx][4].load(); p.shortTerm = hist[(size_t) idx][5].load();
        }
    }
    bool getSpectrum (std::vector<float>& db, double& rate, bool reference) const override
    {
        rate = sr;
        if (reference)
        {
            std::lock_guard<std::mutex> g (refLock);
            if (refSpec.empty()) return false;
            db = refSpec; rate = refSpecRate; return true;
        }
        std::vector<float> buf (kFFT);
        const int w = specWrite.load();
        for (int i = 0; i < kFFT; ++i) buf[(size_t) i] = spec[(size_t) ((w + i) % kSpecBuf)].load();
        db = fftDb (buf);
        return true;
    }
    void getCurve (const std::vector<double>& freqs, std::vector<float>& db) const override
    {
        std::lock_guard<std::mutex> g (curveLock);
        db.resize (freqs.size());
        const float vint = pcopy[VINTAGE].load();
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            const double f = freqs[i];
            double m = biquadMag (cLow, f, sr) * biquadMag (cMid, f, sr) * biquadMag (cHigh, f, sr) * biquadMag (cTape1, f, sr) * biquadMag (cTape2, f, sr);
            const double v = biquadMag (vintLo[0], f, sr) * biquadMag (vintPk[0], f, sr) * biquadMag (vintHi[0], f, sr);
            m *= (1.0 - vint) + vint * v;
            m *= biquadMag (cMud, f, sr) * biquadMag (cHarsh, f, sr);
            db[i] = (float) (20.0 * std::log10 (std::max (m, 1e-6)));
        }
    }
    void resetIntegrated() override { resetFlag.store (true); }
    bool loadReference (std::vector<float> L, std::vector<float> R, double rate, const std::string& name, const std::string& path) override
    {
        if (L.empty() || rate < 4000) return false;
        if (R.size() != L.size()) R = L;
        // loudness + peak + average spectrum of the reference
        Loudness lm; lm.prepare (rate);
        float pk = 0;
        for (size_t i = 0; i < L.size(); ++i) { lm.push (L[i], R[i]); pk = std::max (pk, std::max (std::fabs (L[i]), std::fabs (R[i]))); }
        std::vector<float> avg;
        int frames = 0;
        for (size_t start = 0; start + kFFT <= L.size() && frames < 400; start += L.size() / 120 + 1, ++frames)
        {
            std::vector<float> buf (kFFT);
            for (int i = 0; i < kFFT; ++i) buf[(size_t) i] = 0.5f * (L[start + (size_t) i] + R[start + (size_t) i]);
            auto d = fftDb (buf);
            if (avg.empty()) avg.assign (d.size(), 0.0f);
            for (size_t k = 0; k < d.size(); ++k) avg[k] += std::pow (10.0f, d[k] / 10.0f);
        }
        if (frames > 0) for (auto& v : avg) v = 10.0f * std::log10 (std::max (v / (float) frames, 1e-12f));
        std::lock_guard<std::mutex> g (refLock);
        refOrigL = std::move (L); refOrigR = std::move (R); refOrigRate = rate;
        refName = name; refPath = path; refInteg = lm.integrated; refPeak = gToDb (pk);
        refSpec = avg; refSpecRate = rate;
        resampleRef();
        return true;
    }
    void clearReference() override
    {
        std::lock_guard<std::mutex> g (refLock);
        refOrigL.clear(); refOrigR.clear(); refName.clear(); refPath.clear(); refSpec.clear();
        refPlayL.clear(); refPlayR.clear(); refInteg = -70; refPeak = -70;
    }
    std::string referencePath() const override { std::lock_guard<std::mutex> g (refLock); return refPath; }
    std::string getSnapshot (int slot) const override { std::lock_guard<std::mutex> g (snapLock); return slot >= 0 && slot < 3 ? snaps[(size_t) slot] : std::string(); }
    void setSnapshot (int slot, const std::string& s) override { std::lock_guard<std::mutex> g (snapLock); if (slot >= 0 && slot < 3) snaps[(size_t) slot] = s; }
    int activeSnapshot() const override { return activeSnap.load(); }
    void setActiveSnapshot (int slot) override { activeSnap.store (std::clamp (slot, 0, 2)); }

    // ---------------------------------------------------------------- audio
    void process (float* L, float* R, int n, const float* p, const MidiEvent*, int, const Transport& t) override
    {
        for (int i = 0; i < NUM; ++i) pcopy[(size_t) i].store (p[i]);
        if (resetFlag.exchange (false)) { meterOut.resetIntegrated(); meterIn.resetIntegrated(); }
        updateFilters (pv (p, LOW), pv (p, MID), pv (p, HIGH), pv (p, TAPE), pv (p, WARMTH_BAND), pv (p, MONITOR));

        const bool autoIn = pbool (p, AUTO_IN), bypass = pbool (p, BYPASS), unity = pbool (p, UNITY), dim = pbool (p, DIM);
        const float inTrim = dbToG (pv (p, INPUT));
        const float shine = pv (p, SHINE), tame = pv (p, TAME), clear = pv (p, CLEAR), vint = pv (p, VINTAGE);
        const float compAmt[3] = { pv (p, LOW_COMP), pv (p, MID_COMP), pv (p, HIGH_COMP) };
        const float glue = pv (p, GLUE), lift = pv (p, LIFT), warmth = pv (p, WARMTH), tape = pv (p, TAPE), bind = pv (p, BIND), width = pv (p, WIDTH);
        const int wModel = pint (p, WARMTH_MODEL), wBand = pint (p, WARMTH_BAND), monitor = pint (p, MONITOR);
        const float loudG = dbToG (pv (p, LOUDNESS)), ceil = dbToG (pv (p, CEILING)), edge = pv (p, EDGE);
        const float clipT = ceil * dbToG ((1.0f - edge) * 6.0f + 0.3f);   // clipper sits above the ceiling unless EDGE is up
        const bool wantRef = pint (p, LISTEN) == 1;
        std::unique_lock<std::mutex> rg (refLock, std::try_to_lock);
        const bool refOk = rg.owns_lock() && wantRef && ! refPlayL.empty();
        if (! refOk && rg.owns_lock()) rg.unlock();

        float pkOut = 0; double rmsAcc = 0;
        float grLimMax = 0;
        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = R[i];
            meterIn.push (inL, inR);
            // keep the dry signal aligned with the look-ahead for BYPASS
            dryL[(size_t) dpos] = inL; dryR[(size_t) dpos] = inR;

            // ---- auto input gain: aim the input at about -16 LUFS so every control behaves the same on any mix
            if ((i & 31) == 0)
            {
                float target = 1.0f;
                if (autoIn && meterIn.shortTerm > -50.0f) target = dbToG (std::clamp (-16.0f - meterIn.shortTerm, -12.0f, 12.0f));
                autoTarget = target;
            }
            autoG += (autoTarget - autoG) * 0.00002f;
            const float g0 = autoG * inTrim;
            float l = inL * g0, r = inR * g0;

            // ---- CLEAR (dynamic mud) and TAME (dynamic harshness): cut when the band jumps above its own average
            if ((i & 31) == 0)
            {
                const float mf = mudFast.v, ms = mudSlow.v, hf = harshFast.v, hs = harshSlow.v, bf = bbFast.v, bs = bbSlow.v;
                const float mudEx = clear > 0 ? std::clamp (10.0f * std::log10 ((mf + 1e-12f) / (ms + 1e-12f)) - 10.0f * std::log10 ((bf + 1e-12f) / (bs + 1e-12f)), 0.0f, 9.0f) : 0.0f;
                const float harshEx = tame > 0 ? std::clamp (10.0f * std::log10 ((hf + 1e-12f) / (hs + 1e-12f)) - 10.0f * std::log10 ((bf + 1e-12f) / (bs + 1e-12f)), 0.0f, 9.0f) : 0.0f;
                clearCut += ((clear * (1.0f + mudEx * 0.6f)) - clearCut) * 0.2f;
                tameCut += ((tame * (1.5f + harshEx * 0.7f)) - tameCut) * 0.3f;
                for (int c = 0; c < 2; ++c) { mudEq[c].peak (280, 0.9, -clearCut, sr); harshEq[c].peak (3800, 1.2, -tameCut, sr); air2[c].peak (7500, 1.5, -tameCut * 0.6, sr); }
                std::lock_guard<std::mutex> cg (curveLock);
                cMud.copyCoeffsFrom (mudEq[0]); cHarsh.copyCoeffsFrom (harshEq[0]);
            }
            {
                const float m = 0.5f * (l + r);
                const float md = mudDet[0].process (m), hd = harshDet[0].process (m);
                mudFast.push (md * md); mudSlow.push (md * md); harshFast.push (hd * hd); harshSlow.push (hd * hd); bbFast.push (m * m); bbSlow.push (m * m);
            }
            if (clear > 0.001f) { l = mudEq[0].process (l); r = mudEq[1].process (r); }
            if (tame > 0.001f) { l = air2[0].process (harshEq[0].process (l)); r = air2[1].process (harshEq[1].process (r)); }

            // ---- EQ
            l = eqH[0].process (eqM[0].process (eqL[0].process (l)));
            r = eqH[1].process (eqM[1].process (eqL[1].process (r)));

            // ---- SHINE: excite the air band
            if (shine > 0.001f)
            {
                const float al = shineHp1[0].process (l), ar = shineHp1[1].process (r);
                const float el = shineHp2[0].process (std::tanh (al * 4.0f) * 0.25f), er = shineHp2[1].process (std::tanh (ar * 4.0f) * 0.25f);
                l += (el + al * 0.35f) * shine; r += (er + ar * 0.35f) * shine;
            }

            // ---- 3 bands: compression + width
            float lo[2], mi[2], hi[2];
            {
                float rest, a, b;
                x1[0].split (l, a, rest); apLo[0].split (a, lo[0], b); lo[0] += b; x2[0].split (rest, mi[0], hi[0]);
                x1[1].split (r, a, rest); apLo[1].split (a, lo[1], b); lo[1] += b; x2[1].split (rest, mi[1], hi[1]);
            }
            float* bands[3] = { lo, mi, hi };
            for (int b = 0; b < 3; ++b)
            {
                const float pw = 0.5f * (bands[b][0] * bands[b][0] + bands[b][1] * bands[b][1]);
                const float fast = bandEnv[b].push (pw), slow = bandSlow[b].push (pw);
                float gdb = 0;
                if (compAmt[b] > 0.001f)
                {
                    const float lv = 10.0f * std::log10 (fast + 1e-12f), thr = 10.0f * std::log10 (slow + 1e-12f) + 3.0f - compAmt[b] * 9.0f;
                    const float ratio = 1.5f + compAmt[b] * 3.5f;
                    if (lv > thr) gdb = (lv - thr) * (1.0f - 1.0f / ratio);
                    gdb = std::min (gdb, 12.0f);
                }
                bandGR[b] = gdb;
                const float g = dbToG (-gdb + compAmt[b] * 1.5f);   // gentle make-up
                bands[b][0] *= g; bands[b][1] *= g;
            }
            // width: sides of mids/highs scaled, lows pulled towards the centre when widening
            {
                const float wLow = width > 1.0f ? std::max (0.0f, 1.0f - (width - 1.0f) * 1.5f) : 1.0f;
                auto ms = [] (float* x, float s) { const float m = 0.5f * (x[0] + x[1]), d = 0.5f * (x[0] - x[1]) * s; x[0] = m + d; x[1] = m - d; };
                ms (lo, wLow); ms (mi, width); ms (hi, width);
            }
            l = lo[0] + mi[0] + hi[0]; r = lo[1] + mi[1] + hi[1];

            // ---- GLUE: smooth bus compression
            {
                const float pw = 0.5f * (l * l + r * r);
                const float fast = glueEnv.push (pw), slow = glueSlow.push (pw);
                float gdb = 0;
                if (glue > 0.001f)
                {
                    const float lv = 10.0f * std::log10 (fast + 1e-12f), thr = 10.0f * std::log10 (slow + 1e-12f) + 2.0f - glue * 7.0f;
                    if (lv > thr) gdb = std::min (10.0f, (lv - thr) * (1.0f - 1.0f / (1.5f + glue * 2.5f)));
                }
                glueGR = gdb;
                const float g = dbToG (-gdb + glue * 1.2f);
                l *= g; r *= g;
            }
            // ---- LIFT: upward compression (quiet parts come up, loud parts stay)
            {
                const float pw = 0.5f * (l * l + r * r);
                const float fast = liftEnv.push (pw), slow = liftSlow.push (pw);
                float up = 0;
                if (lift > 0.001f)
                {
                    const float lv = 10.0f * std::log10 (fast + 1e-12f), ref = 10.0f * std::log10 (slow + 1e-12f);
                    const float below = ref - 1.0f - lv;
                    if (below > 0 && lv > -60.0f) up = std::min (below * 0.65f, 10.0f) * lift;
                }
                liftDb += (up - liftDb) * 0.003f;
                const float g = dbToG (liftDb);
                l *= g; r *= g;
            }
            // ---- WARMTH: saturation in a chosen range
            if (warmth > 0.001f)
            {
                const float drive = 1.0f + warmth * 5.0f;
                float bl = l, br = r;
                if (wBand == 0) { bl = wLp[0].process (l); br = wLp[1].process (r); }
                else if (wBand == 2) { bl = wHp[0].process (l); br = wHp[1].process (r); }
                const float sl = saturate (bl * drive, wModel) / drive, sr2 = saturate (br * drive, wModel) / drive;
                l += (sl - bl) * std::min (1.0f, warmth * 1.4f); r += (sr2 - br) * std::min (1.0f, warmth * 1.4f);
            }
            // ---- TAPE: warm (-) <-> tight (+)
            if (std::fabs (tape) > 0.005f)
            {
                l = tapeB[0].process (tapeA[0].process (l)); r = tapeB[1].process (tapeA[1].process (r));
                const float k = 1.0f + std::fabs (tape) * (tape < 0 ? 1.2f : 2.2f);
                const float tl = std::tanh (l * k) / k, tr = std::tanh (r * k) / k;
                l += (tl - l) * std::fabs (tape) * 0.8f; r += (tr - r) * std::fabs (tape) * 0.8f;
            }
            // ---- VINTAGE: classic colour (tilted EQ + soft glue saturation), blended in
            if (vint > 0.001f)
            {
                const float vl = std::tanh (vintHi[0].process (vintPk[0].process (vintLo[0].process (l))) * 1.25f) / 1.25f;
                const float vr = std::tanh (vintHi[1].process (vintPk[1].process (vintLo[1].process (r))) * 1.25f) / 1.25f;
                l += (vl - l) * vint; r += (vr - r) * vint;
            }
            // ---- BIND: cohesion without compression (a whisper of shared ambience + gentle density)
            if (bind > 0.001f)
            {
                const int d1 = (int) (sr * 0.0011), d2 = (int) (sr * 0.0029);
                const int s1 = (int) bindD1.size(), s2 = (int) bindD2.size();
                const float m = 0.5f * (l + r);
                bindD1[(size_t) (bindPos % s1)] = m; bindD2[(size_t) (bindPos % s2)] = m;
                const float e1 = bindD1[(size_t) ((bindPos - d1 + s1 * 4) % s1)], e2 = bindD2[(size_t) ((bindPos - d2 + s2 * 4) % s2)];
                ++bindPos;
                const float amb = (e1 * 0.6f + e2 * 0.4f) * bind * 0.12f;
                const float dl = std::tanh (l * 1.5f) / 1.5f, dr = std::tanh (r * 1.5f) / 1.5f;
                l += amb + (dl - l) * bind * 0.35f; r += amb + (dr - r) * bind * 0.35f;
            }
            // ---- LOUDNESS -> clipper (EDGE) -> look-ahead limiter -> CEILING
            l *= loudG; r *= loudG;
            {
                auto clip = [&] (float x)
                {
                    const float a = std::fabs (x);
                    if (a <= clipT * 0.8f) return x;
                    const float over = (a - clipT * 0.8f) / (clipT * 0.2f);
                    const float y = clipT * 0.8f + clipT * 0.2f * std::tanh (over);
                    return x < 0 ? -y : y;
                };
                l = clip (l); r = clip (r);
            }
            // limiter listens to the true (inter-sample) peak, so the output stays under the ceiling after D/A too
            const float tpIn = tpLim.push (l, r) * 1.03f;
            const float need = std::min (1.0f, ceil / std::max (1e-9f, std::max (tpIn, std::max (std::fabs (l), std::fabs (r)))));
            // min over the look-ahead window (look + 1 samples) - fixed-size monotonic queue, no allocation
            const int N = look + 1;
            gainWin[(size_t) (sampleIdx % N)] = need;
            while (qTail > qHead && gainWin[(size_t) (qIdx[(size_t) ((qTail - 1) % qCap)] % N)] >= need) --qTail;
            qIdx[(size_t) (qTail % qCap)] = sampleIdx; ++qTail;
            while (qIdx[(size_t) (qHead % qCap)] < sampleIdx - look) ++qHead;
            const float gmin = gainWin[(size_t) (qIdx[(size_t) (qHead % qCap)] % N)];
            // release (instant down, smooth up), then a box filter of the look-ahead length for a smooth attack
            relG = gmin < relG ? gmin : gmin + (relG - gmin) * relCoef;
            const size_t bi = (size_t) (sampleIdx % look);
            boxSum += relG - boxWin[bi]; boxWin[bi] = relG;
            const float gLim = std::min (1.0f, (float) (boxSum / look));
            // delayed audio (look samples)
            delL[(size_t) dpos] = l; delR[(size_t) dpos] = r;
            const int rd = (dpos + 1) % N;
            dpos = (dpos + 1) % N;
            ++sampleIdx;
            float ol = delL[(size_t) rd] * gLim, orr = delR[(size_t) rd] * gLim;
            ol = std::clamp (ol, -ceil, ceil); orr = std::clamp (orr, -ceil, ceil);
            grLimMax = std::max (grLimMax, -gToDb (gLim));

            // ---- what goes out: master, bypass (dry) or the reference
            if (bypass) { ol = dryL[(size_t) rd]; orr = dryR[(size_t) rd]; }
            meterOut.push (ol, orr);
            const float tp = tpOut.push (ol, orr);
            pkOut = std::max (pkOut, tp);
            rmsAcc += 0.5 * ((double) ol * ol + (double) orr * orr);
            // UNITY: match the output loudness to the input so you hear the change, not the volume
            if ((i & 63) == 0)
            {
                float tgt = 1.0f;
                if (unity && ! bypass && meterOut.shortTerm > -60.0f && meterIn.shortTerm > -60.0f)
                    tgt = dbToG (std::clamp (meterIn.shortTerm - meterOut.shortTerm, -24.0f, 12.0f));
                unityTarget = tgt;
            }
            unityG += (unityTarget - unityG) * 0.0002f;
            if (unity && ! bypass) { ol *= unityG; orr *= unityG; }
            if (refOk)
            {
                const size_t n2 = refPlayL.size();
                float rl = refPlayL[refPos % n2], rr = refPlayR[refPos % n2];
                if (t.playing || ! t.hasPpq) refPos = (refPos + 1) % n2;
                const float match = pbool (p, MATCH_REF) && refInteg > -60.0f && meterOut.shortTerm > -60.0f ? dbToG (std::clamp (meterOut.shortTerm - refInteg, -24.0f, 12.0f)) : 1.0f;
                refMatchG += (match - refMatchG) * 0.0005f;
                ol = rl * refMatchG; orr = rr * refMatchG;
            }
            // listening modes (for checking only - set back to NORMAL before you bounce)
            if (monitor == 1) { const float m = 0.5f * (ol + orr); ol = orr = m; }
            else if (monitor >= 2)
            {
                ol = monC[0].process (monB[0].process (monA[0].process (ol))); orr = monC[1].process (monB[1].process (monA[1].process (orr)));
                if (monitor == 3) { const float m = std::tanh (0.5f * (ol + orr) * 2.0f) * 0.5f; ol = orr = m; }
            }
            if (dim) { ol *= 0.1f; orr *= 0.1f; }
            L[i] = ol; R[i] = orr;

            // spectrum buffer
            const int sw = specWrite.load (std::memory_order_relaxed);
            spec[(size_t) sw].store (0.5f * (L[i] + R[i]), std::memory_order_relaxed);
            specWrite.store ((sw + 1) % kSpecBuf, std::memory_order_relaxed);

            // history (~every 40 ms)
            if (++histCounter >= (int) (sr * 0.04))
            {
                histCounter = 0;
                const int hw = histWrite.load();
                hist[(size_t) hw][0].store (histLim); hist[(size_t) hw][1].store (glueGR); hist[(size_t) hw][2].store (bandGR[0]);
                hist[(size_t) hw][3].store (bandGR[1]); hist[(size_t) hw][4].store (bandGR[2]); hist[(size_t) hw][5].store (meterOut.shortTerm);
                histWrite.store ((hw + 1) % kHist);
                histLim = 0;
            }
            histLim = std::max (histLim, -gToDb (gLim));
        }
        if (rg.owns_lock()) rg.unlock();

        // meters for the editor
        tpHold = std::max (tpHold * 0.995f, pkOut);
        rmsSm += (float) (rmsAcc / std::max (1, n) - rmsSm) * 0.05f;
        mv[0].store (meterIn.shortTerm); mv[1].store (meterIn.integrated); mv[2].store (meterOut.momentary); mv[3].store (meterOut.shortTerm);
        mv[4].store (meterOut.integrated); mv[5].store (gToDb (tpHold)); mv[6].store (10.0f * std::log10 (std::max (rmsSm, 1e-12f)));
        mv[7].store (gToDb (autoG)); mv[8].store (unity ? gToDb (unityG) : 0.0f);
        mv[9].store (grLimMax); mv[10].store (glueGR); mv[11].store (bandGR[0]); mv[12].store (bandGR[1]); mv[13].store (bandGR[2]);
        mv[14].store (liftDb); mv[15].store (tameCut); mv[16].store (clearCut); mv[17].store (refOk ? 1.0f : 0.0f);
    }

    // ---------------------------------------------------------------- state: snapshots + reference path
    std::string getExtraState() const override
    {
        std::lock_guard<std::mutex> g (snapLock);
        std::string s = "goldmaster1\n" + std::to_string (activeSnap.load()) + "\n";
        for (auto& x : snaps) { std::string y = x; for (auto& c : y) if (c == '\n') c = ' '; s += y + "\n"; }
        std::lock_guard<std::mutex> g2 (refLock);
        s += refPath + "\n";
        return s;
    }
    void setExtraState (const std::string& s) override
    {
        std::vector<std::string> lines; size_t a = 0;
        while (a <= s.size()) { const size_t e = s.find ('\n', a); lines.push_back (s.substr (a, e == std::string::npos ? std::string::npos : e - a)); if (e == std::string::npos) break; a = e + 1; }
        if (lines.empty() || lines[0] != "goldmaster1" || lines.size() < 5) return;
        {
            std::lock_guard<std::mutex> g (snapLock);
            activeSnap.store (std::clamp (std::atoi (lines[1].c_str()), 0, 2));
            for (int k = 0; k < 3; ++k) snaps[(size_t) k] = lines[(size_t) (2 + k)];
        }
        if (lines.size() > 5) { std::lock_guard<std::mutex> g (refLock); savedRefPath = lines[5]; if (refPath.empty()) refPath = savedRefPath; }
    }

private:
    static constexpr int kFFT = 4096, kSpecBuf = 8192, kHist = 512;

    static void fft (std::vector<std::complex<float>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[i], a[j]); }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const float ang = (float) (-2.0 * dsp::PI / (double) len);
            const std::complex<float> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1, 0);
                for (size_t j = 0; j < len / 2; ++j) { const auto u = a[i + j], v = a[i + j + len / 2] * w; a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wl; }
            }
        }
    }
    static std::vector<float> fftDb (const std::vector<float>& x)
    {
        const size_t n = x.size();
        std::vector<std::complex<float>> a (n);
        for (size_t i = 0; i < n; ++i) a[i] = x[i] * (float) (0.5 - 0.5 * std::cos (2.0 * dsp::PI * (double) i / (double) (n - 1)));
        fft (a);
        std::vector<float> d (n / 2 + 1);
        for (size_t k = 0; k <= n / 2; ++k) d[k] = 20.0f * std::log10 (std::abs (a[k]) * 4.0f / (float) n + 1e-9f);
        return d;
    }

    void updateFilters (float lowDb, float midDb, float highDb, float tape, float wband, float monitor)
    {
        const long key = (long) std::lround (lowDb * 100) * 1000003L + (long) std::lround (midDb * 100) * 10007L + (long) std::lround (highDb * 100) * 101L
                       + (long) std::lround (tape * 100) * 7L + (long) wband * 3L + (long) monitor;
        if (key == lastFilterKey) return;
        lastFilterKey = key;
        for (int c = 0; c < 2; ++c)
        {
            eqL[c].lowShelf (100, lowDb, sr); eqM[c].peak (1200, 0.7, midDb, sr); eqH[c].highShelf (9000, highDb, sr);
            if (tape < 0) { tapeA[c].lowShelf (90, 1.8 * -tape, sr); tapeB[c].highShelf (9000, -2.5 * -tape, sr); }
            else { tapeA[c].lowShelf (55, -1.2 * tape, sr); tapeB[c].peak (2500, 0.8, 1.2 * tape, sr); }
            wLp[c].lowpass (337, 0.7, sr); wHp[c].highpass (1500, 0.7, sr);
            const int m = (int) (monitor + 0.5f);
            if (m == 2) { monA[c].highpass (75, 0.7, sr); monB[c].lowpass (11000, 0.7, sr); monC[c].peak (1400, 0.7, 4.0, sr); }        // small studio speakers
            else if (m == 3) { monA[c].highpass (380, 0.7, sr); monB[c].lowpass (3600, 0.7, sr); monC[c].peak (1800, 1.0, 3.0, sr); }  // phone
        }
        std::lock_guard<std::mutex> g (curveLock);
        cLow.copyCoeffsFrom (eqL[0]); cMid.copyCoeffsFrom (eqM[0]); cHigh.copyCoeffsFrom (eqH[0]);
        if (std::fabs (tape) > 0.005f) { cTape1.copyCoeffsFrom (tapeA[0]); cTape2.copyCoeffsFrom (tapeB[0]); }
        else { cTape1 = dsp::Biquad(); cTape2 = dsp::Biquad(); }
    }

    void resampleRef()   // refLock held
    {
        refPlayL.clear(); refPlayR.clear(); refPos = 0;
        if (refOrigL.empty() || sr < 1000) return;
        const double ratio = refOrigRate / sr;
        const size_t n = (size_t) ((double) refOrigL.size() / ratio);
        refPlayL.resize (n); refPlayR.resize (n);
        for (size_t i = 0; i < n; ++i)
        {
            const double pos = (double) i * ratio;
            const size_t a = (size_t) pos; const float f = (float) (pos - (double) a);
            const size_t b = std::min (a + 1, refOrigL.size() - 1);
            refPlayL[i] = refOrigL[a] + (refOrigL[b] - refOrigL[a]) * f;
            refPlayR[i] = refOrigR[a] + (refOrigR[b] - refOrigR[a]) * f;
        }
    }

    double sr = 44100;
    int look = 64, dpos = 0;
    long long sampleIdx = 0;
    std::vector<float> delL, delR, dryL, dryR, gainWin, boxWin;
    std::vector<long long> qIdx;
    long long qHead = 0, qTail = 0;
    int qCap = 8;
    double boxSum = 64;
    float relG = 1, relCoef = 0.999f;
    Loudness meterIn, meterOut;
    TruePeak tpOut, tpLim;
    float autoG = 1, autoTarget = 1, unityG = 1, unityTarget = 1, refMatchG = 1;
    float clearCut = 0, tameCut = 0, liftDb = 0, glueGR = 0;
    float bandGR[3] = { 0, 0, 0 };
    dsp::Biquad eqL[2], eqM[2], eqH[2], shineHp1[2], shineHp2[2], vintLo[2], vintPk[2], vintHi[2], mudDet[2], harshDet[2], mudEq[2], harshEq[2], air2[2],
                tapeA[2], tapeB[2], wLp[2], wHp[2], monA[2], monB[2], monC[2], kin[2], kin2[2];
    dsp::OnePole bindAp1[2], bindAp2[2];
    LR4 x1[2], x2[2], apLo[2];
    Env bandEnv[3], bandSlow[3], glueEnv, glueSlow, liftEnv, liftSlow, mudFast, mudSlow, harshFast, harshSlow, bbFast, bbSlow;
    std::vector<float> bindD1, bindD2;
    long bindPos = 0;
    long lastFilterKey = -1;
    float tpHold = 0, rmsSm = 0, histLim = 0;
    int histCounter = 0;

    mutable std::mutex curveLock;
    dsp::Biquad cLow, cMid, cHigh, cTape1, cTape2, cMud, cHarsh;

    mutable std::mutex refLock;
    std::vector<float> refOrigL, refOrigR, refPlayL, refPlayR, refSpec;
    double refOrigRate = 44100, refSpecRate = 44100;
    size_t refPos = 0;
    std::string refName, refPath, savedRefPath;
    float refInteg = -70, refPeak = -70;

    mutable std::mutex snapLock;
    std::array<std::string, 3> snaps;
    std::atomic<int> activeSnap { 0 };

    std::array<std::atomic<float>, NUM> pcopy {};
    std::array<std::atomic<float>, 18> mv {};
    std::array<std::atomic<float>, kSpecBuf> spec;
    std::atomic<int> specWrite { 0 };
    std::array<std::array<std::atomic<float>, 6>, kHist> hist {};
    std::atomic<int> histWrite { 0 };
    std::atomic<bool> resetFlag { false };
};

PluginDef makeDef()
{
    PluginDef d;
    d.name = "Gold Master";
    d.tagline = "All-in-one mastering";
    d.isSynth = false;
    d.accent = 0xfff0c766; d.accent2 = 0xffb9852a; d.background = 0xff121114;
    d.params.resize (NUM);
    d.params[AUTO_IN]      = toggle ("autoin", "Auto Input", true);
    d.params[INPUT]        = flt ("input", "Input", -12.0f, 12.0f, 0.0f, "dB");
    d.params[LOW]          = flt ("low", "Low", -6.0f, 6.0f, 0.0f, "dB");
    d.params[MID]          = flt ("mid", "Mid", -6.0f, 6.0f, 0.0f, "dB");
    d.params[HIGH]         = flt ("high", "High", -6.0f, 6.0f, 0.0f, "dB");
    d.params[SHINE]        = pct ("shine", "Shine", 0.0f);
    d.params[LOW_COMP]     = pct ("lowcomp", "Low Comp", 0.0f);
    d.params[MID_COMP]     = pct ("midcomp", "Mid Comp", 0.0f);
    d.params[HIGH_COMP]    = pct ("highcomp", "High Comp", 0.0f);
    d.params[TAME]         = pct ("tame", "Tame", 0.0f);
    d.params[CLEAR]        = pct ("clear", "Clear", 0.0f);
    d.params[VINTAGE]      = pct ("vintage", "Vintage", 0.0f);
    d.params[LOUDNESS]     = flt ("loudness", "Loudness", 0.0f, 18.0f, 4.0f, "dB");
    d.params[CEILING]      = flt ("ceiling", "Ceiling", -3.0f, 0.0f, -0.3f, "dB");
    d.params[EDGE]         = pct ("edge", "Edge", 0.5f);
    d.params[GLUE]         = pct ("glue", "Glue", 0.0f);
    d.params[LIFT]         = pct ("lift", "Lift", 0.0f);
    d.params[WARMTH]       = pct ("warmth", "Warmth", 0.0f);
    d.params[WARMTH_BAND]  = choice ("warmthband", "Warmth Range", { "Lows", "Full", "Highs" }, 1);
    d.params[WARMTH_MODEL] = choice ("warmthmodel", "Warmth Model", { "Dense", "Rich", "Pure", "Rasp" }, 0);
    d.params[TAPE]         = flt ("tape", "Tape", -1.0f, 1.0f, 0.0f);
    d.params[BIND]         = pct ("bind", "Bind", 0.0f);
    d.params[WIDTH]        = flt ("width", "Width", 0.5f, 2.0f, 1.0f, "x");
    d.params[UNITY]        = toggle ("unity", "Unity Gain", false);
    d.params[BYPASS]       = toggle ("bypass", "Bypass", false);
    d.params[MONITOR]      = choice ("monitor", "Listen On", { "Normal", "Mono", "Small Speakers", "Phone" }, 0);
    d.params[DIM]          = toggle ("dim", "Dim", false);
    d.params[LISTEN]       = choice ("listen", "Listen To", { "Master", "Reference" }, 0);
    d.params[MATCH_REF]    = toggle ("matchref", "Match Reference Level", true);
    d.presets = {
        { "Clean Start",        { } },
        { "R&B / Soul Smooth",  { { "low", 0.8f }, { "high", 0.6f }, { "shine", 0.3f }, { "tame", 0.35f }, { "clear", 0.25f }, { "vintage", 0.6f }, { "glue", 0.14f }, { "lift", 0.08f }, { "warmth", 0.22f }, { "tape", -0.5f }, { "bind", 0.28f }, { "width", 1.33f }, { "loudness", 6.0f }, { "edge", 0.5f } } },
        { "Hip Hop Punch",      { { "low", 1.5f }, { "lowcomp", 0.3f }, { "midcomp", 0.2f }, { "clear", 0.4f }, { "glue", 0.25f }, { "warmth", 0.3f }, { "warmthband", 0 }, { "tape", 0.4f }, { "loudness", 8.0f }, { "edge", 0.6f } } },
        { "Trap Loud",          { { "low", 1.2f }, { "high", 1.0f }, { "shine", 0.4f }, { "lowcomp", 0.35f }, { "tame", 0.4f }, { "glue", 0.2f }, { "lift", 0.15f }, { "warmth", 0.25f }, { "warmthmodel", 3 }, { "width", 1.25f }, { "loudness", 10.0f }, { "edge", 0.75f } } },
        { "House / Garage Club",{ { "low", 1.0f }, { "high", 0.8f }, { "lowcomp", 0.25f }, { "highcomp", 0.2f }, { "clear", 0.3f }, { "glue", 0.3f }, { "bind", 0.3f }, { "width", 1.2f }, { "loudness", 9.0f }, { "edge", 0.6f } } },
        { "Gospel / Live Warm", { { "low", 0.5f }, { "mid", 0.4f }, { "vintage", 0.5f }, { "tape", -0.6f }, { "warmth", 0.2f }, { "warmthmodel", 1 }, { "glue", 0.2f }, { "lift", 0.12f }, { "loudness", 6.0f }, { "edge", 0.35f } } },
        { "Gentle Streaming",   { { "tame", 0.25f }, { "glue", 0.12f }, { "loudness", 3.0f }, { "edge", 0.3f }, { "ceiling", -1.0f } } },
        { "Crushed & Loud",     { { "lowcomp", 0.4f }, { "midcomp", 0.4f }, { "highcomp", 0.4f }, { "glue", 0.4f }, { "lift", 0.3f }, { "warmth", 0.4f }, { "loudness", 14.0f }, { "edge", 0.9f } } },
    };
    d.makeEngine = [] { return std::make_unique<MasterEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
