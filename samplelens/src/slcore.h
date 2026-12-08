// SampleLens core DSP (no JUCE). Header-only so the same code runs in the app and in the offline tests.
//
//  - FFT                 radix-2 complex FFT
//  - SincResampler       streaming windowed-sinc resampler (varispeed / sample-rate conversion)
//  - PhaseVocoder        streaming time-stretch with identity phase locking + transient phase reset
//  - Pipeline            source -> (phase vocoder) -> (resampler): varispeed, pitch, stretch, loop, region
//  - Sampler             16-voice sampler (repitch / keytrack / slices, one-shot or gate, ADSR-lite)
//  - Loudness            ITU-R BS.1770-4 / EBU R128: integrated, LRA, momentary, short-term, true peak
//  - findOnsets          transient detection for slicing
#pragma once
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <memory>
#include <array>
#include <complex>

namespace slcore
{
static constexpr double kPi = 3.14159265358979323846;

//==============================================================================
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
        for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.0f, (float) (-2.0 * kPi * i / n));
    }
    // in-place; inverse is unscaled
    void run (std::complex<float>* x, bool inverse) const
    {
        const int n = size;
        for (int i = 0; i < n; ++i) { const int r = rev[(size_t) i]; if (r > i) std::swap (x[i], x[r]); }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    std::complex<float> w = tw[(size_t) (j * step)];
                    if (inverse) w = std::conj (w);
                    const std::complex<float> u = x[i + j], v = x[i + j + half] * w;
                    x[i + j] = u + v; x[i + j + half] = u - v;
                }
        }
    }
    int getSize() const { return size; }
private:
    int size = 0, bits = 0;
    std::vector<int> rev;
    std::vector<std::complex<float>> tw;
};

//==============================================================================
// Kaiser-windowed sinc table, shared by every resampler
struct SincTable
{
    static constexpr int kHalf = 16;          // zero crossings each side at cutoff 1
    static constexpr int kRes  = 512;         // table points per zero crossing
    std::vector<float> t;
    static double bessel0 (double x) { double s = 1, d = 1; for (int k = 1; k < 30; ++k) { d *= (x / (2 * k)) * (x / (2 * k)); s += d; if (d < 1e-12 * s) break; } return s; }
    SincTable()
    {
        const double beta = 8.6, i0b = bessel0 (beta);
        t.resize ((size_t) (kHalf * kRes + 2));
        for (size_t i = 0; i < t.size(); ++i)
        {
            const double x = (double) i / kRes;
            const double s = x < 1e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double r = x / kHalf, w = r >= 1 ? 0.0 : bessel0 (beta * std::sqrt (1 - r * r)) / i0b;
            t[i] = (float) (s * w);
        }
    }
    inline float at (double x) const   // x >= 0, in zero crossings
    {
        const double p = x * kRes; const int i = (int) p;
        if (i >= kHalf * kRes) return 0.0f;
        const float f = (float) (p - i);
        return t[(size_t) i] + (t[(size_t) i + 1] - t[(size_t) i]) * f;
    }
    static const SincTable& get() { static SincTable s; return s; }
};

//==============================================================================
// Streaming resampler. ratio = input samples consumed per output sample (2 = an octave up, twice as fast).
class SincResampler
{
public:
    static constexpr int kRing = 4096;   // must exceed 2 * kHalf * maxRatio
    void reset() { std::fill (std::begin (ringL), std::end (ringL), 0.0f); std::fill (std::begin (ringR), std::end (ringR), 0.0f); writeIdx = 0; frac = 0; primed = false; consumed = 0; }
    // pull(L, R, n) must deliver n input samples
    template <typename Pull>
    void process (float* outL, float* outR, int n, double ratio, Pull&& pull)
    {
        const auto& T = SincTable::get();
        ratio = std::clamp (ratio, 1.0 / 64.0, 8.0);
        const double fc = ratio > 1.0 ? 1.0 / ratio : 1.0;       // anti-alias when going up
        const int half = (int) std::ceil (SincTable::kHalf / fc);
        if (! primed)
        {
            // pre-fill with `half` samples so the first output is centred on the first input sample
            float tl[256], tr[256];
            int need = half;
            while (need > 0) { const int k = std::min (need, 256); std::fill (tl, tl + k, 0.0f); std::fill (tr, tr + k, 0.0f); push (tl, tr, k); need -= k; }
            fetch (half + 2, pull);
            centre = (double) (writeIdx - half - 2);   // absolute index of the sample being interpolated
            prefix = half;
            primed = true;
        }
        for (int i = 0; i < n; ++i)
        {
            const int64_t c = (int64_t) std::floor (centre);
            const double f = centre - (double) c;
            const int64_t needUpTo = c + half + 1;
            if (needUpTo >= writeIdx) fetch ((int) (needUpTo - writeIdx + 1 + 32), pull);
            double sl = 0, sr = 0;
            for (int k = -half + 1; k <= half; ++k)
            {
                const double x = std::fabs ((k - f) * fc);
                if (x >= SincTable::kHalf) continue;
                const float w = T.at (x);
                const int idx = (int) ((c + k) & (kRing - 1));
                sl += w * ringL[idx]; sr += w * ringR[idx];
            }
            outL[i] = (float) (sl * fc); outR[i] = (float) (sr * fc);
            centre += ratio;
        }
        consumed = centre;
    }
    // input-stream position (in pulled samples) of the sample currently being output
    double inputPosition() const { return centre - (double) prefix; }
private:
    template <typename Pull>
    void fetch (int count, Pull& pull)
    {
        float tl[512], tr[512];
        while (count > 0)
        {
            const int k = std::min (count, 512);
            pull (tl, tr, k);
            push (tl, tr, k);
            count -= k;
        }
    }
    void push (const float* l, const float* r, int k)
    {
        for (int i = 0; i < k; ++i) { const int idx = (int) (writeIdx & (kRing - 1)); ringL[idx] = l[i]; ringR[idx] = r[i]; ++writeIdx; }
    }
    float ringL[kRing] {}, ringR[kRing] {};
    int64_t writeIdx = 0;
    double centre = 0, frac = 0, consumed = 0;
    int prefix = 0;
    bool primed = false;
};

//==============================================================================
// Source view: a stereo buffer plus a region and loop flag. Positions are "virtual": they run forward
// forever; map() folds them into the loop.
struct Source
{
    const float* L = nullptr; const float* R = nullptr;
    int64_t length = 0;
    int64_t start = 0, end = 0;   // region [start, end)
    bool loop = false;

    int64_t map (int64_t v) const   // -1 = silence
    {
        if (v < start || v < 0) return -1;
        if (v < end) return v < length ? v : -1;
        if (! loop || end - start < 16) return -1;
        return start + (v - start) % (end - start);
    }
    // read with a short crossfade into the loop seam: approaching the loop end we blend towards the audio
    // just before the loop start, so the jump back to the start is continuous (no click)
    inline void read (int64_t v, float& l, float& r, int xf) const
    {
        const int64_t m = map (v);
        if (m < 0) { l = r = 0; return; }
        l = L[m]; r = R[m];
        if (loop && xf > 0)
        {
            const int64_t len = end - start, toEnd = end - m;
            if (len > 4 * xf && toEnd <= xf && start - toEnd >= 0)
            {
                const int64_t pre = start - toEnd;
                const float a = (float) toEnd / (float) xf;
                l = l * a + L[pre] * (1 - a);
                r = r * a + R[pre] * (1 - a);
            }
        }
    }
    bool pastEnd (int64_t v) const { return ! loop && v >= end; }
};

//==============================================================================
class PhaseVocoder
{
public:
    void prepare (double sampleRate)
    {
        int n = 1024; while (n < 0.085 * sampleRate) n <<= 1;     // 4096 @ 44.1/48 k, 8192 @ 96 k
        N = std::min (n, 16384); Hs = N / 4;
        fft.init (N);
        win.resize ((size_t) N);
        for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / N));
        const int B = N / 2 + 1;
        for (int c = 0; c < 2; ++c)
        {
            buf[c].assign ((size_t) N, {});
            prevPh[c].assign ((size_t) B, 0.0f); synPh[c].assign ((size_t) B, 0.0f);
            ola[c].assign ((size_t) N, 0.0f);
        }
        mag.assign ((size_t) B, 0.0f); prevLogMag.assign ((size_t) B, -20.0f); peaks.reserve ((size_t) B);
        q[0].assign ((size_t) Hs, 0.0f); q[1].assign ((size_t) Hs, 0.0f);
        reset (0);
    }
    int fftSize() const { return N; }
    int hop() const { return Hs; }
    void reset (int64_t virtualPos)
    {
        anaPos = (double) virtualPos; first = true; qRead = qLen = 0; fluxAvg = 0; outIndex = 0;
        for (int c = 0; c < 2; ++c) std::fill (ola[c].begin(), ola[c].end(), 0.0f);
        std::fill (prevLogMag.begin(), prevLogMag.end(), -20.0f);
        anchorCount = 0;
        // The first frame is centred on pos; its centre comes out of the overlap-add two hops later, so the
        // first two chunks (window edges, nothing but pre-roll) are dropped: output starts exactly at pos,
        // with the transient at the window centre (not faded in).
        discard = 2;
    }
    // alpha = output duration / input duration
    void pull (const Source& s, float* l, float* r, int n, double alpha)
    {
        int done = 0;
        while (done < n)
        {
            while (qRead >= qLen) { makeFrame (s, alpha); if (discard > 0) { --discard; qRead = qLen; } }
            const int k = std::min (n - done, qLen - qRead);
            std::memcpy (l + done, q[0].data() + qRead, sizeof (float) * (size_t) k);
            std::memcpy (r + done, q[1].data() + qRead, sizeof (float) * (size_t) k);
            qRead += k; done += k; outIndex += k;
        }
    }
    // virtual source position of the sample about to be output
    double currentSourcePos() const
    {
        if (anchorCount == 0) return anaPos;
        return chunkSrc + (double) qRead * chunkStep;
    }
    double analysisPos() const { return anaPos; }
private:
    void makeFrame (const Source& s, double alpha)
    {
        const double Ha = std::clamp ((double) Hs / std::max (alpha, 0.05), 1.0, (double) N * 0.75);
        const int64_t centreV = (int64_t) std::llround (anaPos);
        const int64_t startV = centreV - N / 2;
        const int B = N / 2 + 1;
        const double actualHop = first ? Ha : (double) (centreV - lastCentre);
        // analysis + magnitude (from channel sum for the shared peak map / transient detector)
        {
            auto* x0 = buf[0].data(); auto* x1 = buf[1].data();
            for (int i = 0; i < N; ++i)
            {
                float l, r; s.read (startV + i, l, r, 0);
                x0[i] = { l * win[(size_t) i], 0.0f }; x1[i] = { r * win[(size_t) i], 0.0f };
            }
            fft.run (x0, false); fft.run (x1, false);
        }
        double flux = 0;
        for (int k = 0; k < B; ++k)
        {
            const float m = std::abs (buf[0][(size_t) k]) + std::abs (buf[1][(size_t) k]);
            mag[(size_t) k] = m;
            const float lm = std::log (m + 1e-6f);
            if (k > 2 && k < B * 3 / 4) flux += std::max (0.0f, lm - prevLogMag[(size_t) k]);
            prevLogMag[(size_t) k] = lm;
        }
        flux /= (double) B;
        const bool transient = ! first && flux > 0.25 && flux > 2.2 * fluxAvg;
        fluxAvg = fluxAvg * 0.85 + flux * 0.15;
        // peaks
        peaks.clear();
        for (int k = 2; k < B - 2; ++k)
        {
            const float m = mag[(size_t) k];
            if (m > mag[(size_t) k - 1] && m >= mag[(size_t) k + 1] && m > mag[(size_t) k - 2] && m >= mag[(size_t) k + 2]) peaks.push_back (k);
        }
        for (int c = 0; c < 2; ++c)
        {
            auto* x = buf[c].data();
            auto& pp = prevPh[c]; auto& sp = synPh[c];
            if (first || transient || actualHop <= 0 || actualHop > N)
            {
                for (int k = 0; k < B; ++k) { const float ph = std::arg (x[k]); sp[(size_t) k] = ph; pp[(size_t) k] = ph; }
            }
            else
            {
                // true frequency at each peak, advance synthesis phase, lock neighbours to it
                const double hopRatio = (double) Hs / actualHop;
                auto advance = [&] (int k)
                {
                    const float ph = std::arg (x[k]);
                    const double expected = 2.0 * kPi * k * actualHop / N;
                    double d = ph - pp[(size_t) k] - expected;
                    d -= 2.0 * kPi * std::round (d / (2.0 * kPi));
                    const double omegaHop = expected + d;          // phase advance over one analysis hop
                    sp[(size_t) k] = (float) std::remainder (sp[(size_t) k] + omegaHop * hopRatio, 2.0 * kPi);
                };
                if (peaks.empty()) for (int k = 0; k < B; ++k) advance (k);
                else
                {
                    for (int p : peaks) advance (p);
                    // identity phase locking: each bin follows its region's peak
                    size_t pi = 0;
                    for (int k = 0; k < B; ++k)
                    {
                        while (pi + 1 < peaks.size() && std::abs (peaks[pi + 1] - k) < std::abs (peaks[pi] - k)) ++pi;
                        const int p = peaks[pi];
                        if (p == k) continue;
                        sp[(size_t) k] = sp[(size_t) p] + (std::arg (x[k]) - std::arg (x[p]));
                    }
                }
                for (int k = 0; k < B; ++k) pp[(size_t) k] = std::arg (x[k]);
            }
            // rebuild spectrum with synthesis phases (hermitian), inverse FFT
            for (int k = 0; k < B; ++k) x[k] = std::polar (std::abs (x[k]), sp[(size_t) k]);
            for (int k = B; k < N; ++k) x[k] = std::conj (x[N - k]);
            fft.run (x, true);
            // overlap-add; Hann^2 at hop N/4 sums to 1.5
            const float g = 1.0f / ((float) N * 1.5f);
            auto& o = ola[c];
            for (int i = 0; i < N; ++i) o[(size_t) i] += x[i].real() * win[(size_t) i] * g;
            std::memcpy (q[c].data(), o.data(), sizeof (float) * (size_t) Hs);
            std::memmove (o.data(), o.data() + Hs, sizeof (float) * (size_t) (N - Hs));
            std::fill (o.begin() + (N - Hs), o.end(), 0.0f);
        }
        // the Hs samples just completed start at this frame's window edge = centre - N/2 (in output time),
        // which corresponds to the analysis frame two hops back (N/2 = 2 Hs)
        centres[anchorCount % 4] = (double) centreV; ++anchorCount;
        const double cBack = anchorCount >= 3 ? centres[(anchorCount - 3) % 4] : (double) centreV - 2 * Ha;
        chunkSrc = cBack; chunkStep = Ha / Hs;
        lastCentre = centreV; first = false;
        anaPos += Ha;
        qRead = 0; qLen = Hs;
    }

    int N = 4096, Hs = 1024;
    FFT fft;
    std::vector<float> win;
    std::vector<std::complex<float>> buf[2];
    std::vector<float> prevPh[2], synPh[2], ola[2], q[2];
    std::vector<float> mag, prevLogMag;
    std::vector<int> peaks;
    double anaPos = 0, fluxAvg = 0;
    int64_t lastCentre = 0, outIndex = 0;
    bool first = true;
    int qRead = 0, qLen = 0, discard = 0;
    double centres[4] {}; int anchorCount = 0; double chunkSrc = 0, chunkStep = 1;
};

//==============================================================================
struct PlayParams
{
    double vari = 1.0;      // tape-style speed (pitch and time together)
    double pitch = 1.0;     // pitch ratio, time unchanged
    double stretch = 1.0;   // time speed ratio, pitch unchanged (2 = twice as fast)
    double srRatio = 1.0;   // source sample rate / output sample rate
};

// One playback chain: source -> [phase vocoder] -> [resampler]
class Pipeline
{
public:
    void prepare (double sourceSampleRate) { pv.prepare (sourceSampleRate); }
    void setSource (const float* L, const float* R, int64_t length) { src.L = L; src.R = R; src.length = length; src.start = 0; src.end = length; }
    void setRegion (int64_t s, int64_t e, bool loop) { src.start = std::clamp<int64_t> (s, 0, src.length); src.end = std::clamp<int64_t> (e, src.start, src.length); src.loop = loop; }
    void setLoop (bool l) { src.loop = l; }
    void start (int64_t pos)
    {
        directPos = pos; pv.reset (pos); rs.reset(); tailCount = 0; finished = false; pvWasOn = false; firstBlock = true;
        aPulled = 0; anchorA = 0; anchorSrc = (double) pos; anchorStep = 1;
    }
    bool isFinished() const { return finished; }
    const Source& source() const { return src; }

    // fills n samples; returns false once the region has fully played out (non-loop)
    bool process (float* outL, float* outR, int n, const PlayParams& p)
    {
        if (finished || src.L == nullptr) { std::fill (outL, outL + n, 0.0f); std::fill (outR, outR + n, 0.0f); return false; }
        const bool pvOn = std::fabs (p.pitch - 1.0) > 1e-6 || std::fabs (p.stretch - 1.0) > 1e-6;
        if (pvOn != pvWasOn && ! firstBlock)
        {
            // switching chains mid-stream: restart the new chain where the old one is
            const int64_t here = (int64_t) std::llround (currentVirtualPos());
            directPos = here; pv.reset (here); rs.reset(); aPulled = 0; anchorA = 0; anchorSrc = (double) here; anchorStep = 1;
        }
        pvWasOn = pvOn; firstBlock = false;
        alpha = pvOn ? p.pitch / p.stretch : 1.0;
        const double rho = (pvOn ? p.vari * p.pitch : p.vari) * p.srRatio;
        rhoNow = rho;
        auto pullA = [this, pvOn] (float* l, float* r, int k) { this->pullA (l, r, k, pvOn); };
        if (std::fabs (rho - 1.0) < 1e-9) { pullA (outL, outR, n); usedResampler = false; }
        else { rs.process (outL, outR, n, rho, pullA); usedResampler = true; }
        // end detection: a few hundred ms of silence after the region end
        if (! src.loop)
        {
            const double v = currentVirtualPos();
            if (v >= (double) src.end)
            {
                tailCount += n;
                if (tailCount > (int64_t) (pv.fftSize() * 2 + 2048)) finished = true;
            }
        }
        return ! finished;
    }

    // position (virtual) of the audio being heard right now
    double currentVirtualPos() const
    {
        double aPos = (double) aPulled;
        if (usedResampler) aPos = rs.inputPosition();   // index into the A stream
        // A stream index -> source position via the latest anchor
        double v = anchorSrc + (aPos - (double) anchorA) * anchorStep;
        return v;
    }
    double currentSourcePos() const
    {
        const double v = currentVirtualPos();
        const int64_t m = src.map ((int64_t) v);
        return m < 0 ? (double) std::min<int64_t> ((int64_t) v, src.length) : (double) m;
    }
private:
    void pullA (float* l, float* r, int k, bool pvOn)
    {
        if (pvOn)
        {
            // anchor: the PV knows the source position of its output
            anchorA = aPulled; anchorSrc = pv.currentSourcePos(); anchorStep = 1.0 / std::max (alpha, 0.05);
            pv.pull (src, l, r, k, alpha);
        }
        else
        {
            anchorA = aPulled; anchorSrc = (double) directPos; anchorStep = 1;
            const int xf = 256;
            for (int i = 0; i < k; ++i) src.read (directPos + i, l[i], r[i], xf);
            directPos += k;
        }
        aPulled += k;
    }

    Source src;
    PhaseVocoder pv;
    SincResampler rs;
    int64_t directPos = 0, tailCount = 0, aPulled = 0, anchorA = 0;
    double anchorSrc = 0, anchorStep = 1, alpha = 1, rhoNow = 1;
    bool finished = false, pvWasOn = false, firstBlock = true, usedResampler = false;
};

//==============================================================================
struct SamplerSettings
{
    int mode = 0;            // 0 repitch, 1 keytrack (pitch without changing speed), 2 slices
    int trigger = 0;         // 0 gate (note-off releases), 1 one-shot
    int rootNote = 60;
    int sliceCount = 16;     // 0 = transients
    float attackMs = 2, releaseMs = 120;
    float velSens = 0.7f;
};

class Sampler
{
public:
    static constexpr int kVoices = 16;
    void prepare (double sourceSr)
    {
        srcSr = sourceSr;
        for (auto& v : voices) { v.pipe.prepare (sourceSr); v.active = false; }
        tmpL.assign (4096, 0.0f); tmpR.assign (4096, 0.0f);
    }
    void setSource (const float* L, const float* R, int64_t len) { sL = L; sR = R; sLen = len; allOff(); }
    void setSlices (std::vector<int64_t> starts) { sliceStarts = std::move (starts); }
    const std::vector<int64_t>& slices() const { return sliceStarts; }
    void allOff() { for (auto& v : voices) v.active = false; }

    void noteOn (int note, float velocity, int64_t regionStart, int64_t regionEnd, const SamplerSettings& st)
    {
        if (sL == nullptr || sLen <= 0) return;
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& c : voices) if (c.age < v->age) v = &c; }   // steal oldest
        int64_t s = regionStart, e = regionEnd;
        if (st.mode == 2)
        {
            if (sliceStarts.empty()) return;
            const int idx = note - st.rootNote;
            if (idx < 0 || idx >= (int) sliceStarts.size()) return;
            s = sliceStarts[(size_t) idx];
            e = idx + 1 < (int) sliceStarts.size() ? sliceStarts[(size_t) idx + 1] : regionEnd;
        }
        if (e - s < 32) return;
        v->pipe.setSource (sL, sR, sLen);
        v->pipe.setRegion (s, e, false);
        v->pipe.start (s);
        v->note = note; v->active = true; v->releasing = false; v->env = 0;
        v->gain = 1.0f - st.velSens + st.velSens * velocity;
        v->age = ++counter;
    }
    void noteOff (int note, const SamplerSettings& st)
    {
        if (st.trigger == 1) return;
        for (auto& v : voices) if (v.active && v.note == note && ! v.releasing) v.releasing = true;
    }
    // adds into outL/outR
    void render (float* outL, float* outR, int n, const PlayParams& base, const SamplerSettings& st, double outSr)
    {
        if ((int) tmpL.size() < n) { tmpL.resize ((size_t) n); tmpR.resize ((size_t) n); }
        const float aStep = 1.0f / std::max (1.0f, st.attackMs * 0.001f * (float) outSr);
        const float rMul = std::exp (-1.0f / std::max (1.0f, st.releaseMs * 0.001f * (float) outSr / 4.6f));
        for (auto& v : voices)
        {
            if (! v.active) continue;
            PlayParams p = base;
            const double keyRatio = st.mode == 2 ? 1.0 : std::pow (2.0, (v.note - st.rootNote) / 12.0);
            if (st.mode == 0) p.vari *= keyRatio;
            else if (st.mode == 1) p.pitch *= keyRatio;
            const bool alive = v.pipe.process (tmpL.data(), tmpR.data(), n, p);
            for (int i = 0; i < n; ++i)
            {
                if (v.releasing) v.env *= rMul;
                else v.env = std::min (1.0f, v.env + aStep);
                const float g = v.env * v.gain;
                outL[i] += tmpL[(size_t) i] * g; outR[i] += tmpR[(size_t) i] * g;
            }
            if (! alive || (v.releasing && v.env < 1e-4f)) v.active = false;
        }
    }
    int activeVoices() const { int c = 0; for (auto& v : voices) c += v.active ? 1 : 0; return c; }
private:
    struct Voice { Pipeline pipe; int note = 0; bool active = false, releasing = false; float env = 0, gain = 1; uint64_t age = 0; };
    std::array<Voice, kVoices> voices;
    const float* sL = nullptr; const float* sR = nullptr; int64_t sLen = 0;
    std::vector<int64_t> sliceStarts;
    std::vector<float> tmpL, tmpR;
    double srcSr = 44100; uint64_t counter = 0;
};

//==============================================================================
// ITU-R BS.1770-4 K-weighting (coefficients derived for any sample rate, as in libebur128)
struct KWeight
{
    double b0, b1, b2, a1, a2;     // stage 1 (shelf)
    double c0, c1, c2, d1, d2;     // stage 2 (high-pass)
    void init (double fs)
    {
        double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        double K = std::tan (kPi * f0 / fs), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        double a0 = 1.0 + K / Q + K * K;
        b0 = (Vh + Vb * K / Q + K * K) / a0; b1 = 2.0 * (K * K - Vh) / a0; b2 = (Vh - Vb * K / Q + K * K) / a0;
        a1 = 2.0 * (K * K - 1.0) / a0; a2 = (1.0 - K / Q + K * K) / a0;
        f0 = 38.13547087602444; Q = 0.5003270373238773; K = std::tan (kPi * f0 / fs);
        c0 = 1.0; c1 = -2.0; c2 = 1.0;
        d1 = 2.0 * (K * K - 1.0) / (1.0 + K / Q + K * K); d2 = (1.0 - K / Q + K * K) / (1.0 + K / Q + K * K);
    }
    struct State { double x1 = 0, x2 = 0, y1 = 0, y2 = 0, u1 = 0, u2 = 0, z1 = 0, z2 = 0; };
    inline double run (State& s, double x) const
    {
        const double y = b0 * x + b1 * s.x1 + b2 * s.x2 - a1 * s.y1 - a2 * s.y2;
        s.x2 = s.x1; s.x1 = x; s.y2 = s.y1; s.y1 = y;
        const double z = c0 * y + c1 * s.u1 + c2 * s.u2 - d1 * s.z1 - d2 * s.z2;
        s.u2 = s.u1; s.u1 = y; s.z2 = s.z1; s.z1 = z;
        return z;
    }
};

inline double channelWeight (int ch, int numCh)
{
    if (numCh == 6) { if (ch == 3) return 0.0; if (ch >= 4) return 1.41; }     // 5.1: L R C LFE Ls Rs
    if (numCh == 8) { if (ch == 3) return 0.0; if (ch >= 4) return 1.41; }     // 7.1
    return 1.0;
}

struct LoudnessResult
{
    double integrated = -INFINITY, lra = 0, truePeakDb = -INFINITY, samplePeakDb = -INFINITY, rmsDb = -INFINITY;
    double maxMomentary = -INFINITY, maxShortTerm = -INFINITY, dcOffset = 0;
    bool valid = false;
};

// Offline analysis of a whole file. ch = channel pointers, n samples each.
inline LoudnessResult analyseLoudness (const float* const* ch, int numCh, int64_t n, double fs)
{
    LoudnessResult r;
    if (numCh <= 0 || n <= 0) return r;
    KWeight kw; kw.init (fs);
    const int64_t block = (int64_t) std::llround (0.1 * fs);          // 100 ms sub-blocks
    const int64_t nb = n / block + 1;
    std::vector<double> sub ((size_t) nb, 0.0);                       // weighted mean-square per 100 ms
    double peak = 0, sumSq = 0, dc = 0;
    for (int c = 0; c < numCh; ++c)
    {
        const double w = channelWeight (c, numCh);
        KWeight::State st;
        const float* x = ch[c];
        for (int64_t i = 0; i < n; ++i)
        {
            const double v = x[i];
            peak = std::max (peak, std::fabs (v)); sumSq += v * v; dc += v;
            const double z = kw.run (st, v);
            if (w > 0) sub[(size_t) (i / block)] += w * z * z;
        }
    }
    r.samplePeakDb = 20 * std::log10 (std::max (peak, 1e-12));
    r.rmsDb = 10 * std::log10 (std::max (sumSq / ((double) n * numCh), 1e-24));
    r.dcOffset = dc / ((double) n * numCh);
    auto lufs = [] (double ms) { return -0.691 + 10.0 * std::log10 (std::max (ms, 1e-24)); };
    // momentary blocks: 400 ms (4 sub-blocks), 75 % overlap
    std::vector<double> mBlocks;
    const int64_t full = n / block;
    for (int64_t i = 0; i + 4 <= full; ++i) { double s = 0; for (int k = 0; k < 4; ++k) s += sub[(size_t) (i + k)]; mBlocks.push_back (s / (4.0 * (double) block)); }
    if (mBlocks.empty() && n > 0) { double s = 0; for (auto v : sub) s += v; mBlocks.push_back (s / (double) n); }
    for (auto m : mBlocks) r.maxMomentary = std::max (r.maxMomentary, lufs (m));
    // integrated: absolute gate -70, relative gate -10
    double s1 = 0; int c1 = 0;
    for (auto m : mBlocks) if (lufs (m) > -70) { s1 += m; ++c1; }
    if (c1 > 0)
    {
        const double rel = lufs (s1 / c1) - 10.0;
        double s2 = 0; int c2 = 0;
        for (auto m : mBlocks) if (lufs (m) > -70 && lufs (m) > rel) { s2 += m; ++c2; }
        if (c2 > 0) r.integrated = lufs (s2 / c2);
    }
    // short-term 3 s windows every 100 ms -> max short-term and LRA (EBU Tech 3342)
    std::vector<double> st;
    for (int64_t i = 0; i + 30 <= full; ++i) { double s = 0; for (int k = 0; k < 30; ++k) s += sub[(size_t) (i + k)]; st.push_back (lufs (s / (30.0 * (double) block))); }
    for (auto v : st) r.maxShortTerm = std::max (r.maxShortTerm, v);
    {
        std::vector<double> g; for (auto v : st) if (v > -70) g.push_back (v);
        if (! g.empty())
        {
            double lin = 0; for (auto v : g) lin += std::pow (10.0, (v + 0.691) / 10.0);
            const double rel = -0.691 + 10 * std::log10 (lin / g.size()) - 20.0;
            std::vector<double> h; for (auto v : g) if (v > rel) h.push_back (v);
            if (h.size() >= 2)
            {
                std::sort (h.begin(), h.end());
                auto pct = [&] (double p) { const double idx = p * (h.size() - 1); const size_t a = (size_t) idx; const size_t b = std::min (a + 1, h.size() - 1); return h[a] + (h[b] - h[a]) * (idx - a); };
                r.lra = pct (0.95) - pct (0.10);
            }
        }
    }
    // true peak: 4x oversampled windowed-sinc interpolation around every sample peak candidate
    {
        const auto& T = SincTable::get();
        const int taps = SincTable::kHalf;
        double tp = peak;
        for (int c = 0; c < numCh; ++c)
        {
            const float* x = ch[c];
            for (int64_t i = 0; i < n; ++i)
            {
                const float a = std::fabs (x[i]);
                if (a < 0.5 * peak) continue;
                if ((i > 0 && std::fabs (x[i - 1]) > a) || (i + 1 < n && std::fabs (x[i + 1]) > a)) continue;
                for (int q = -3; q <= 3; ++q)
                {
                    if (q == 0) continue;
                    const double f = q / 4.0;          // fraction of a sample either side of i
                    double s = 0;
                    for (int k = -taps; k <= taps; ++k)
                    {
                        const int64_t j = i + k; if (j < 0 || j >= n) continue;
                        const double d = std::fabs ((double) k - f);
                        if (d >= taps) continue;
                        s += x[j] * T.at (d);
                    }
                    tp = std::max (tp, std::fabs (s));
                }
            }
        }
        r.truePeakDb = 20 * std::log10 (std::max (tp, 1e-12));
    }
    r.valid = true;
    return r;
}

// Real-time meter (momentary 400 ms, short-term 3 s) on a stereo stream
class LoudnessMeter
{
public:
    void prepare (double fs) { kw.init (fs); sub.assign (30, 0.0); acc = 0; accN = 0; block = (int) std::llround (0.1 * fs); idx = 0; filled = 0; sl = sr = {}; }
    void reset() { std::fill (sub.begin(), sub.end(), 0.0); acc = 0; accN = 0; filled = 0; sl = sr = {}; }
    void process (const float* L, const float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double a = kw.run (sl, L[i]), b = kw.run (sr, R[i]);
            acc += a * a + b * b; ++accN;
            if (accN >= block) { sub[(size_t) idx] = acc / block; idx = (idx + 1) % 30; acc = 0; accN = 0; filled = std::min (30, filled + 1); }
        }
    }
    double momentary() const { return lufsOf (4); }
    double shortTerm() const { return lufsOf (30); }
private:
    double lufsOf (int count) const
    {
        if (filled == 0) return -INFINITY;
        count = std::min (count, filled);
        double s = 0; for (int k = 1; k <= count; ++k) s += sub[(size_t) ((idx - k + 30) % 30)];
        return -0.691 + 10 * std::log10 (std::max (s / count, 1e-24));
    }
    KWeight kw; KWeight::State sl, sr;
    std::vector<double> sub; double acc = 0; int accN = 0, block = 4410, idx = 0, filled = 0;
};

//==============================================================================
// Transient detection for slicing: positive spectral flux over a short STFT, adaptive threshold.
inline std::vector<int64_t> findOnsets (const float* L, const float* R, int64_t n, double fs, float sensitivity /*0..1*/, int maxSlices = 64)
{
    std::vector<int64_t> out;
    if (n < 2048) { out.push_back (0); return out; }
    const int N = 1024, H = 256;
    FFT fft; fft.init (N);
    std::vector<std::complex<float>> x ((size_t) N);
    std::vector<float> prev ((size_t) N / 2 + 1, 0.0f), flux;
    std::vector<float> win ((size_t) N); for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * i / N));
    for (int64_t s = 0; s + N <= n; s += H)
    {
        for (int i = 0; i < N; ++i) x[(size_t) i] = { 0.5f * (L[s + i] + R[s + i]) * win[(size_t) i], 0 };
        fft.run (x.data(), false);
        double f = 0;
        for (int k = 1; k <= N / 2; ++k) { const float m = std::log1p (100.0f * std::abs (x[(size_t) k])); f += std::max (0.0f, m - prev[(size_t) k]); prev[(size_t) k] = m; }
        flux.push_back ((float) f);
    }
    const int M = (int) flux.size();
    const float k = 1.2f + (1.0f - sensitivity) * 2.5f;
    const int minGap = (int) (0.07 * fs / H);
    int last = -minGap;
    out.push_back (0);
    for (int i = 1; i + 1 < M; ++i)
    {
        double mean = 0; int c = 0;
        for (int j = std::max (0, i - 8); j <= std::min (M - 1, i + 8); ++j) { mean += flux[(size_t) j]; ++c; }
        mean /= c;
        if (flux[(size_t) i] > flux[(size_t) i - 1] && flux[(size_t) i] >= flux[(size_t) i + 1] && flux[(size_t) i] > k * mean && flux[(size_t) i] > 1.0f && i - last >= minGap)
        {
            const int64_t pos = (int64_t) i * H + N / 2;
            if (pos > (int64_t) (0.03 * fs)) out.push_back (pos);
            last = i;
            if ((int) out.size() >= maxSlices) break;
        }
    }
    return out;
}

} // namespace slcore
