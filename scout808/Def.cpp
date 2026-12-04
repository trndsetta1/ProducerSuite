// 808 SCOUT v2 - drop in a melody or sample; it finds the bass notes and the key, lays them out
// as 808 notes you can fix, plays them on a built-in 808 under your sample in sync with the
// song, and exports 808-ready MIDI. (Inspired by the feature set of Ashborne Audio's 808
// FINDER; original implementation.)
//
// v2 engine:
//  * detection: harmonic/percussive split (drums are ignored), bass + chord evidence,
//    Viterbi smoothing, finer time steps, key-aware.
//  * 808 voice: 4 types (Clean Sub, Hard, Memphis, Long Slide), sub layer, attack click,
//    legato slides, velocity.
//  * rerolls: Trap / Drill / Memphis / R&B grooves, can follow the sample's kick, accents,
//    rolls and slides (exported as overlapping MIDI notes so FL slides them).
//  * mix: sample ducks under the 808, output limiter.
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "dsp/FFT.h"
#include "dsp/Sample.h"
#include <algorithm>
#include <chrono>
#include <mutex>
#include <numeric>
#include <thread>

using namespace suite;

namespace
{
enum P { TEMPO_SRC, BPM, KEY, SCALE, STYLE, GRID, OCTAVE, SENS, MINLEN, LOCK,
         SAMPLE_LVL, BASS_LVL, DECAY, PUNCH, DRIVE, GLIDE,
         TYPE808, SUB, CLICK, GROOVE, FOLLOWKICK, DUCK, LIMIT, NUM };
const double kGrid[] = { 0.25, 0.5, 1.0, 0.0 };
const double kMinLen[] = { 0.25, 0.5, 1.0, 2.0 };
const int kMinor[7] = { 0, 2, 3, 5, 7, 8, 10 }, kMajor[7] = { 0, 2, 4, 5, 7, 9, 11 };
enum Type808 { CLEAN, HARD, MEMPHIS, LONGSLIDE };
enum Groove { TRAP, DRILL, MEMPHIS_G, RNB };

struct Frame { double t; std::array<float, 12> bass, chroma; float bassE, energy, onset; };
struct Note { double start, len; int pitch; float vel = 0.85f; bool slide = false; };  // beats, MIDI
struct Edit { int shift = 0; double beatShift = 0; bool deleted = false; };

//------------------------------------------------------------------------------
// 808 voice
struct Bass808
{
    double sr = 44100, ph = 0, subPh = 0;
    double semi = 33, targetSemi = 33;
    float env = 0, pitchEnv = 0, clickEnv = 0, vel = 0.85f, lpz = 0;
    bool gate = false, attacking = false;
    dsp::DCBlock dc;
    dsp::Rng rng { 808 };

    void trigger (int midi, float velocity, bool slide)
    {
        targetSemi = midi;
        if (slide && gate && env > 0.05f) return;            // legato: just glide there
        if (env < 0.01f) { semi = midi; ph = 0; subPh = 0; }
        else semi = midi;                                     // retrigger keeps the phase (no click)
        pitchEnv = 1.0f; clickEnv = 1.0f; vel = velocity;
        gate = true; attacking = true;
    }
    void release() { gate = false; }

    // returns the 808 sample; envOut gets the amp envelope (for ducking)
    float next (int type, float decaySec, float punch, float drive, float glideSec, float sub, float click, float& envOut)
    {
        const float glide = type == LONGSLIDE ? std::max (glideSec, 0.11f) : std::max (0.004f, glideSec);
        semi += (targetSemi - semi) * dsp::timeCoeff (glide, sr);
        const float dropSemis = (type == MEMPHIS ? 26.0f : 19.0f) * punch;
        pitchEnv *= 1.0f - dsp::timeCoeff (type == MEMPHIS ? 0.022 : 0.032, sr);
        const double f = dsp::mtof (semi + dropSemis * pitchEnv);
        ph += f / sr; if (ph >= 1) ph -= 1;
        subPh += dsp::mtof (semi) / sr; if (subPh >= 1) subPh -= 1;

        // envelope: fast attack, long exponential decay, short release
        float dec = decaySec * (type == MEMPHIS ? 0.55f : type == LONGSLIDE ? 1.6f : 1.0f);
        if (gate && attacking)
        {
            env += (1.0f - env) * dsp::timeCoeff (0.0015, sr);
            if (env > 0.985f) attacking = false;
        }
        else if (gate) env *= 1.0f - dsp::timeCoeff (dec, sr);
        else env *= 1.0f - dsp::timeCoeff (0.045, sr);
        envOut = env;

        const float x = (float) std::sin (dsp::TWO_PI * ph);
        float y;
        switch (type)
        {
            case HARD:
            {
                const float g = 2.0f + drive * 14.0f;
                y = (std::tanh (x * g + 0.25f) - std::tanh (0.25f)) / std::tanh (g);
                lpz += (y - lpz) * 0.35f;                     // tame the fizz
                y = lpz * 1.15f;
                break;
            }
            case MEMPHIS:
            {
                const float g = 1.5f + drive * 9.0f;
                y = dsp::clampf (x * g, -1.0f, 1.0f) * 0.85f + std::tanh (x * g) * 0.15f;
                break;
            }
            default:
            {
                const float g = 1.0f + drive * 5.0f;
                y = std::tanh (x * g) / std::tanh (g);
            }
        }
        // sub layer: clean sine at the note's pitch keeps the low end solid under distortion
        const float s = (float) std::sin (dsp::TWO_PI * subPh);
        y = y * (1.0f - 0.45f * sub) + s * sub * 0.8f;

        // attack click so the 808 cuts through on small speakers
        float c = 0;
        if (clickEnv > 0.001f)
        {
            c = (rng.bi() * 0.5f + (float) std::sin (dsp::TWO_PI * ph * 9.0)) * clickEnv * click * 0.6f;
            clickEnv *= 1.0f - dsp::timeCoeff (0.003, sr);
        }
        const float v = std::pow (vel, 0.7f);
        return dc.process ((y * env + c) * v);
    }
};

// Peak limiter (instant attack, smooth release) for the final mix.
struct Limiter
{
    float gain = 1.0f, rel = 0.0005f, ceiling = 0.93f;
    void prepare (double sr) { rel = dsp::timeCoeff (0.08, sr); }
    void process (float& l, float& r)
    {
        const float pk = std::max (std::fabs (l), std::fabs (r));
        const float want = pk > ceiling ? ceiling / pk : 1.0f;
        gain = want < gain ? want : gain + (want - gain) * rel;
        l *= gain; r *= gain;
    }
};

//------------------------------------------------------------------------------
class ScoutEngine : public Engine
{
public:
    ScoutEngine() { const auto& ps = getPluginDef().params; for (size_t i = 0; i < ps.size() && i < (size_t) NUM; ++i) uiParams[i].store (ps[i].def); }
    void prepare (double s, int) override
    {
        sr = s; for (auto& b : keys) b.sr = s; bass.sr = s; lastStep = -1; limiter.prepare (s);
        duckRel = dsp::timeCoeff (0.12, s); duckAtk = dsp::timeCoeff (0.004, s);
    }
    void reset() override { bass.release(); playing = -1; }
    double tailSeconds() const override { return 2.0; }

    ~ScoutEngine() override { if (worker.joinable()) worker.join(); }

    // The sample plays right away; the note analysis runs on a background thread so the
    // plugin window never freezes, even on long files. (Analysis covers the first 4 minutes.)
    void loadSample (std::vector<float> L, std::vector<float> R, double rate) override
    {
        std::vector<float> mono (std::min (L.size(), (size_t) (rate * 240.0)));
        for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * (L[i] + R[i]);
        const double secs = (double) L.size() / rate;
        holder.load (std::move (L), std::move (R), rate, sr);
        if (worker.joinable()) worker.join();
        {
            std::lock_guard<std::mutex> g (m);
            frames.clear(); baseNotes.clear(); finalNotes.clear(); edits.clear(); analysing = true; vis[0].store (1.0f); publishLocked();
        }
        const int ticket = ++loadTicket;
        auto job = [this, ticket, secs, rate, mono = std::move (mono)]() mutable
        {
            Analysis a = analyse (std::move (mono), rate);
            std::lock_guard<std::mutex> g (m);
            if (ticket != loadTicket.load()) return;
            frames = std::move (a.frames); detectedKey = a.key; detectedMinor = a.minor; kickTimes = std::move (a.kicks); onsetTimes = std::move (a.onsets);
            sampleSeconds = secs;
            edits.clear(); lastHash = 0; baseNotes.clear(); analysing = false; vis[0].store (0.0f); redetectLocked();
        };
        if (synchronousLoads) job();
        else worker = std::thread (std::move (job));
    }
    static inline bool synchronousLoads = false;   // tests
    bool isAnalysing() const { return analysing.load(); }
    bool getWaveOverview (std::vector<float>& peaks, int& numSlices) const override
    { numSlices = 0; return holder.read ([&] (const dsp::SampleData& s) { peaks = s.peaks; }); }

    bool getNotes (std::vector<NoteInfo>& out) const override
    {
        std::lock_guard<std::mutex> g (m);
        const_cast<ScoutEngine*> (this)->redetectLocked();
        const double spb = 60.0 / bpmUsed;
        for (size_t i = 0; i < baseNotes.size(); ++i)
        {
            const auto& n = baseNotes[i]; const auto& e = edits[i];
            NoteInfo ni; ni.start = n.start * spb; ni.length = e.deleted ? 0.0001 : n.len * spb; ni.pitch = (float) n.pitch;
            ni.shift = (float) e.shift; ni.timeShift = e.beatShift * spb;
            out.push_back (ni);
        }
        return true;
    }
    void setNoteEdit (int index, float shift, double timeShift) override
    {
        std::lock_guard<std::mutex> g (m);
        if (index < 0 || index >= (int) edits.size()) return;
        edits[(size_t) index].shift = (int) std::lround (shift);
        edits[(size_t) index].beatShift = timeShift / (60.0 / bpmUsed);
        edits[(size_t) index].deleted = false;
        publishLocked();
    }
    double getPlayPosition() const override { return playPos.load(); }
    bool getMidiExport (std::vector<MidiNoteOut>& out) const override
    {
        std::lock_guard<std::mutex> g (m);
        const_cast<ScoutEngine*> (this)->redetectLocked();
        for (size_t i = 0; i < finalNotes.size(); ++i)
        {
            const auto& n = finalNotes[i];
            double len = n.len;
            // a slide into the next note is written as an overlap (FL Studio / most 808s slide on overlaps)
            if (i + 1 < finalNotes.size() && finalNotes[i + 1].slide && finalNotes[i + 1].start - (n.start + n.len) < 0.01)
                len = finalNotes[i + 1].start - n.start + 0.125;
            out.push_back ({ n.start, len, n.pitch, n.vel });
        }
        return ! out.empty();
    }
    void triggerAction (int a) override
    {
        std::lock_guard<std::mutex> g (m);
        if (a == 0) rerollLocked();                                                        // REROLL
        else if (a == 1) { baseNotes = detectedNotes; rolls = 0; edits.assign (baseNotes.size(), {}); publishLocked(); } // ORIGINAL
    }

    void process (float* L, float* R, int n, const float* p, const MidiEvent* ev, int nev, const Transport& t) override
    {
        for (int i = 0; i < NUM; ++i) uiParams[(size_t) i].store (p[i]);
        hostBpm = t.bpm;
        const auto* s = holder.acquire();
        if (m.try_lock()) { if (dirty) { playNotes = finalNotes; loopBeats = loopBeatsUi; dirty = false; playing = -1; } m.unlock(); }

        const int type = pint (p, TYPE808);
        const float decay = 0.2f + pv (p, DECAY) * 2.8f, punch = pv (p, PUNCH), drive = pv (p, DRIVE);
        const float glideSec = pv (p, GLIDE) * 0.25f, sub = pv (p, SUB), click = pv (p, CLICK);
        const float sLvl = pv (p, SAMPLE_LVL), bLvl = pv (p, BASS_LVL), duck = pv (p, DUCK);
        const bool limit = pbool (p, LIMIT);
        const double bpm = pint (p, TEMPO_SRC) == 0 ? t.bpm : pv (p, BPM);
        const double beatsPerSample = bpm / 60.0 / sr;
        const double sampleBpm = bpm;

        runBlock (n, ev, nev,
            [&] (const MidiEvent& e)
            {
                // play the 808 yourself from a MIDI keyboard (overlapping keys slide)
                if (e.type == MidiEvent::NoteOn)
                {
                    const bool held = keyNote >= 0;
                    keys[0].trigger (e.note, std::max (0.3f, e.value), held || glideSec > 0.001f ? held : false);
                    keyNote = e.note;
                }
                else if (e.type == MidiEvent::NoteOff && e.note == keyNote) { keys[0].release(); keyNote = -1; }
            },
            [&] (int start, int count)
            {
                for (int i = start; i < start + count; ++i)
                {
                    float l = 0, r = 0;
                    if (t.playing && t.hasPpq && ! playNotes.empty() && loopBeats > 0)
                    {
                        const double beat = std::fmod (t.ppq + i * beatsPerSample, loopBeats);
                        const long long step = (long long) std::floor (beat * 64.0);
                        if (step != lastStep)
                        {
                            lastStep = step;
                            // the sounding note is the latest one that covers this step
                            int act = -1;
                            for (int k = 0; k < (int) playNotes.size(); ++k)
                            {
                                const auto& nt = playNotes[(size_t) k];
                                const long long s0 = (long long) std::floor (nt.start * 64.0), s1 = (long long) std::floor ((nt.start + nt.len) * 64.0);
                                if (step >= s0 && step < s1) act = k;
                            }
                            if (act != playing)
                            {
                                if (act >= 0)
                                {
                                    const auto& nt = playNotes[(size_t) act];
                                    const bool slide = (nt.slide || glideSec > 0.001f) && playing >= 0;
                                    bass.trigger (nt.pitch, nt.vel, slide && nt.slide);
                                    if (! nt.slide && glideSec > 0.001f && playing >= 0) bass.targetSemi = nt.pitch;
                                }
                                else bass.release();
                                playing = act;
                            }
                        }
                        playPos = beat * 60.0 / std::max (1.0, bpmUsedAudio.load());
                        if (s && s->length() > 1)
                        {
                            const double pos = beat * 60.0 / std::max (1.0, sampleBpm) * sr;
                            if (pos < s->length() - 1)
                            {
                                const int i0 = (int) pos; const float fr = (float) (pos - i0);
                                l += (s->L[(size_t) i0] + (s->L[(size_t) i0 + 1] - s->L[(size_t) i0]) * fr) * sLvl;
                                r += (s->R[(size_t) i0] + (s->R[(size_t) i0 + 1] - s->R[(size_t) i0]) * fr) * sLvl;
                            }
                        }
                    }
                    else if (lastStep != -1) { lastStep = -1; bass.release(); playing = -1; playPos = -1.0; }

                    float e1 = 0, e2 = 0;
                    const float b = (bass.next (type, decay, punch, drive, glideSec, sub, click, e1)
                                   + keys[0].next (type, decay, punch, drive, glideSec, sub, click, e2)) * bLvl * 0.75f;
                    // duck the sample under the 808
                    const float target = std::min (1.0f, std::max (e1, e2));
                    duckEnv += (target - duckEnv) * (target > duckEnv ? duckAtk : duckRel);
                    const float dg = 1.0f - duck * 0.75f * duckEnv;
                    float outL = l * dg + b, outR = r * dg + b;
                    if (limit) limiter.process (outL, outR);
                    else { outL = std::tanh (outL); outR = std::tanh (outR); }
                    L[i] = outL; R[i] = outR;
                }
            });
    }

private:
    //-------------------------------------------------------------------------------------------
    // Analysis (message thread)
    struct Analysis { std::vector<Frame> frames; int key = 9; bool minor = true; std::vector<double> kicks, onsets; };

    static Analysis analyse (std::vector<float> x, double rate)
    {
        Analysis out;
        const int N = 8192, hop = 1024;
        if ((int) x.size() < N) x.resize ((size_t) N, 0.0f);
        const int count = (int) ((x.size() - N) / hop) + 1;
        const int K = std::min (N / 2, (int) (2600.0 * N / rate) + 2);
        auto bin = [&] (double f) { return (int) std::lround (f * N / rate); };

        std::vector<float> win (N); for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * (float) dsp::PI * i / (N - 1));
        std::vector<std::complex<float>> buf (N);
        std::vector<float> mag ((size_t) count * K);
        for (int f = 0; f < count; ++f)
        {
            for (int i = 0; i < N; ++i) buf[(size_t) i] = { x[(size_t) (f * hop + i)] * win[(size_t) i], 0.0f };
            dsp::fft (buf);
            for (int k = 0; k < K; ++k) mag[(size_t) f * K + k] = std::abs (buf[(size_t) k]);
        }

        // Harmonic / percussive split: sustained tones survive a median across time,
        // drum hits survive a median across frequency. Keep the harmonic part.
        const int tw = 6, fw = 8;
        std::vector<float> H ((size_t) count * K), Pm ((size_t) count * K), tmp;
        for (int k = 0; k < K; ++k)
            for (int f = 0; f < count; ++f)
            {
                tmp.clear();
                for (int j = std::max (0, f - tw); j <= std::min (count - 1, f + tw); ++j) tmp.push_back (mag[(size_t) j * K + k]);
                std::nth_element (tmp.begin(), tmp.begin() + (long) tmp.size() / 2, tmp.end());
                H[(size_t) f * K + k] = tmp[tmp.size() / 2];
            }
        for (int f = 0; f < count; ++f)
            for (int k = 0; k < K; ++k)
            {
                tmp.clear();
                for (int j = std::max (0, k - fw); j <= std::min (K - 1, k + fw); ++j) tmp.push_back (mag[(size_t) f * K + j]);
                std::nth_element (tmp.begin(), tmp.begin() + (long) tmp.size() / 2, tmp.end());
                Pm[(size_t) f * K + k] = tmp[tmp.size() / 2];
            }
        float gmax = 1e-9f;
        for (size_t i = 0; i < mag.size(); ++i)
        {
            const float h = H[i], pp = Pm[i];
            const float mask = h * h / (h * h + pp * pp + 1e-12f);
            Pm[i] = mag[i] * (1.0f - mask);
            H[i] = mag[i] * mask;
            gmax = std::max (gmax, H[i]);
        }
        // log-compressed harmonic spectrum
        std::vector<float> X (H.size());
        for (size_t i = 0; i < H.size(); ++i) X[i] = std::log1p (100.0f * H[i] / gmax);

        std::array<double, 12> keyChroma {};
        std::vector<float> lowPerc ((size_t) count, 0.0f);
        const int kb0 = bin (40.0), kb1 = bin (160.0);
        for (int f = 0; f < count; ++f)
        {
            const float* row = &X[(size_t) f * K];
            auto at = [&] (double fq) { const int b = bin (fq); if (b < 1 || b >= K - 1) return 0.0f; return std::max ({ row[b - 1], row[b], row[b + 1] }); };
            Frame fm {}; fm.t = (f * hop + N * 0.5) / rate;
            // bass: fundamental must be present; harmonics add confidence (A1..A3)
            for (int mm = 33; mm <= 57; ++mm)
            {
                const double f0 = dsp::mtof (mm);
                const float v = at (f0) + 0.5f * at (2 * f0) + 0.33f * at (3 * f0) - 0.4f * at (f0 * 0.5);
                auto& slot = fm.bass[(size_t) (mm % 12)];
                slot = std::max (slot, std::max (0.0f, v));
                fm.bassE += at (f0);
            }
            // chroma from the mid range (chords / melody)
            for (int mm = 48; mm <= 84; ++mm)
            {
                const double f0 = dsp::mtof (mm);
                const float v = at (f0) + 0.4f * at (2 * f0) + 0.2f * at (3 * f0);
                fm.chroma[(size_t) (mm % 12)] += v;
                keyChroma[(size_t) (mm % 12)] += v;
                fm.energy += at (f0);
            }
            for (int mm = 33; mm <= 57; ++mm) keyChroma[(size_t) (mm % 12)] += 0.5 * fm.bass[(size_t) (mm % 12)] / 25.0;
            fm.energy += fm.bassE;
            for (int k = kb0; k <= kb1 && k < K; ++k) lowPerc[(size_t) f] += Pm[(size_t) f * K + k];
            out.frames.push_back (fm);
        }
        // bass onsets (for "every bass hit")
        for (int f = 1; f < count; ++f)
            out.frames[(size_t) f].onset = std::max (0.0f, out.frames[(size_t) f].bassE - out.frames[(size_t) f - 1].bassE);
        // kicks: peaks in the low percussive band
        {
            float mx = 1e-9f; for (float v : lowPerc) mx = std::max (mx, v);
            double last = -1.0;
            for (int f = 1; f + 1 < count; ++f)
            {
                const float v = lowPerc[(size_t) f];
                if (v > 0.35f * mx && v >= lowPerc[(size_t) f - 1] && v > lowPerc[(size_t) f + 1])
                {
                    const double tt = (f * hop + N * 0.5) / rate - 0.03;
                    if (tt - last > 0.12) { out.kicks.push_back (std::max (0.0, tt)); last = tt; }
                }
            }
        }
        // sharp bass-band attacks (time domain, 5.8 ms steps) to line note starts up with the audio
        {
            dsp::Biquad a, b; a.lowpass (260.0, 0.707, rate); b.lowpass (260.0, 0.707, rate);
            const int hs = 256; std::vector<float> env;
            double acc = 0; int c = 0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const float y = b.process (a.process (x[i]));
                acc += y * y;
                if (++c == hs) { env.push_back ((float) std::log (1e-9 + acc / hs)); acc = 0; c = 0; }
            }
            std::vector<float> flux (env.size(), 0.0f);
            float mx = 1e-9f;
            for (size_t i = 3; i < env.size(); ++i) { flux[i] = std::max (0.0f, env[i] - env[i - 3]); mx = std::max (mx, flux[i]); }
            double last = -1;
            for (size_t i = 1; i + 1 < flux.size(); ++i)
                if (flux[i] > 0.3f * mx && flux[i] >= flux[i - 1] && flux[i] > flux[i + 1])
                {
                    const double tt = (double) (i - 2) * hs / rate;
                    if (tt - last > 0.06) { out.onsets.push_back (tt); last = tt; }
                }
        }
        // key (Krumhansl profiles on the harmonic chroma)
        static const double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        double best = -1e18;
        const double mean = std::accumulate (keyChroma.begin(), keyChroma.end(), 0.0) / 12.0;
        for (int k = 0; k < 12; ++k)
            for (int mi = 0; mi < 2; ++mi)
            {
                double sc = 0; for (int i = 0; i < 12; ++i) sc += (keyChroma[(size_t) ((i + k) % 12)] - mean) * (mi ? mnr[i] : maj[i]);
                if (sc > best) { best = sc; out.key = k; out.minor = mi == 1; }
            }
        return out;
    }

    float up (int i) const { return uiParams[(size_t) i].load(); }

    // Viterbi over 12 pitch classes + silence. Returns a state per frame (12 = silence).
    std::vector<int> trackLocked (bool chords, float sens, bool lock, int keyPc, const int* sc) const
    {
        const size_t F = frames.size();
        std::vector<int> path (F, 12);
        if (F == 0) return path;
        float maxBass = 1e-9f, maxE = 1e-9f;
        for (auto& f : frames) { maxBass = std::max (maxBass, f.bassE); maxE = std::max (maxE, f.energy); }
        auto inKey = [&] (int pc) { const int r = ((pc - keyPc) % 12 + 12) % 12; for (int i = 0; i < 7; ++i) if (sc[i] == r) return true; return false; };

        std::vector<std::array<float, 13>> em (F);
        for (size_t i = 0; i < F; ++i)
        {
            const auto& f = frames[i];
            float bmax = 1e-9f; for (float v : f.bass) bmax = std::max (bmax, v);
            // is there really a bass part here? judged against this sample's loudest bass AND
            // against the mid-range in the same frame (a sample with no bass gets ~0)
            const float mid = std::max (1e-6f, f.energy - f.bassE);
            const float global = dsp::clampf (f.bassE / (0.3f * maxBass), 0.0f, 1.0f);
            const float presence = chords ? std::min (global, dsp::clampf ((f.bassE / mid - 0.08f) / 0.25f, 0.0f, 1.0f)) : global;
            // chord template score (major / minor triad on each root)
            std::array<float, 12> ch {};
            float cmean = 0; for (float v : f.chroma) cmean += v; cmean /= 12.0f;
            float cmax = -1e9f, cmin = 1e9f;
            for (int r = 0; r < 12; ++r)
            {
                auto c = [&] (int iv) { return f.chroma[(size_t) ((r + iv) % 12)] - cmean; };
                // equal-weight triad templates; notes outside the chord count against it
                const float maj = c (0) + c (4) + c (7), mnr = c (0) + c (3) + c (7);
                float others = 0; for (int iv : { 1, 2, 5, 6, 8, 9, 10, 11 }) others += c (iv);
                ch[(size_t) r] = std::max (maj, mnr) - 0.25f * others + 0.15f * c (0);
                cmax = std::max (cmax, ch[(size_t) r]); cmin = std::min (cmin, ch[(size_t) r]);
            }
            const float silence = 1.0f - dsp::clampf (f.energy / ((0.10f - sens * 0.08f) * maxE), 0.0f, 1.0f);
            for (int r = 0; r < 12; ++r)
            {
                const float b = f.bass[(size_t) r] / bmax * presence;
                const float c = (ch[(size_t) r] - cmin) / std::max (1e-6f, cmax - cmin);
                float s = chords ? (1.3f * b + (1.15f - 0.6f * presence) * c) : (1.5f * b + 0.05f * c);
                if (lock && ! inKey (r)) s -= 0.6f;
                em[i][(size_t) r] = s * (1.0f - silence);
            }
            em[i][12] = silence * 1.6f;
        }
        // switching penalty in "frames of evidence"; chords stay put, bass hits move fast
        const float lambda = (chords ? 4.5f : 0.8f) * (1.4f - 0.8f * sens);   // frames are 23 ms
        std::vector<std::array<int, 13>> back (F);
        std::array<float, 13> score = em[0], next {};
        for (size_t i = 1; i < F; ++i)
        {
            int bestPrev = 0; for (int s = 1; s < 13; ++s) if (score[(size_t) s] > score[(size_t) bestPrev]) bestPrev = s;
            for (int s = 0; s < 13; ++s)
            {
                const float stay = score[(size_t) s];
                const float sw = score[(size_t) bestPrev] - (bestPrev == s ? 0.0f : lambda * (s == 12 || bestPrev == 12 ? 0.5f : 1.0f));
                if (stay >= sw) { next[(size_t) s] = stay + em[i][(size_t) s]; back[i][(size_t) s] = s; }
                else { next[(size_t) s] = sw + em[i][(size_t) s]; back[i][(size_t) s] = bestPrev; }
            }
            score = next;
        }
        int s = 0; for (int k = 1; k < 13; ++k) if (score[(size_t) k] > score[(size_t) s]) s = k;
        for (size_t i = F; i-- > 0;) { path[i] = s; s = back[i][(size_t) s]; }
        return path;
    }

    // m held
    void redetectLocked()
    {
        if (frames.empty()) return;
        double h = hostBpm.load() * 7.0;
        for (int i : { TEMPO_SRC, BPM, KEY, SCALE, STYLE, GRID, OCTAVE, SENS, MINLEN, LOCK }) h = h * 1.618 + up (i) * (i + 3);
        if (h == lastHash && ! baseNotes.empty()) return;
        lastHash = h;

        const double bpm = (int) (up (TEMPO_SRC) + 0.5f) == 0 ? std::max (40.0, hostBpm.load()) : std::max (40.0f, up (BPM));
        const double spb = 60.0 / bpm;
        const float sens = up (SENS);
        const double grid = kGrid[std::clamp ((int) (up (GRID) + 0.5f), 0, 3)], minLen = kMinLen[std::clamp ((int) (up (MINLEN) + 0.5f), 0, 3)];
        const bool chords = (int) (up (STYLE) + 0.5f) == 0, lock = up (LOCK) > 0.5f;
        const int keySel = (int) (up (KEY) + 0.5f);
        const int keyPc = keySel == 0 ? detectedKey : keySel - 1;
        const bool minor = keySel == 0 ? detectedMinor : (int) (up (SCALE) + 0.5f) == 0;
        const int* sc = minor ? kMinor : kMajor;

        const auto path = trackLocked (chords, sens, lock, keyPc, sc);
        // segments from the path; in "every bass hit" mode also split at bass onsets
        float maxOn = 1e-9f; for (auto& f : frames) maxOn = std::max (maxOn, f.onset);
        struct Raw { int pc; double s, e; };
        std::vector<Raw> raw;
        int cur = 12; double curS = 0;
        for (size_t i = 0; i < frames.size(); ++i)
        {
            const int st = path[i]; const double t = frames[i].t;
            const bool hit = ! chords && frames[i].onset > (0.45f - 0.3f * sens) * maxOn && t - curS > spb * 0.2;
            if (st != cur || (hit && st != 12))
            {
                if (cur != 12) raw.push_back ({ cur, curS, t });
                cur = st; curS = t;
            }
        }
        if (cur != 12) raw.push_back ({ cur, curS, frames.back().t + 0.05 });

        for (size_t i = 0; i < raw.size(); ++i)
        {
            double bestT = raw[i].s, bestD = 1e9;
            for (double o : onsetTimes)
            {
                const double dd = o - raw[i].s;
                if (dd > -0.16 && dd < 0.04 && std::fabs (dd) < bestD) { bestD = std::fabs (dd); bestT = o; }
            }
            if (i > 0 && raw[i - 1].e > bestT) raw[i - 1].e = bestT;
            raw[i].s = bestT;
        }

        const int base = 24 + 12 * (int) (up (OCTAVE) + 0.5f);
        std::vector<Note> outN;
        for (auto& rn : raw)
        {
            double s = rn.s / spb, e = rn.e / spb;
            if (grid > 0) { s = std::round (s / grid) * grid; e = std::max (s + grid, std::round (e / grid) * grid); }
            Note nn; nn.start = std::max (0.0, s); nn.len = e - nn.start; nn.pitch = base + rn.pc;
            outN.push_back (nn);
        }
        std::vector<Note> trimmed;
        for (auto& nn : outN) { if (! trimmed.empty() && nn.start < trimmed.back().start + trimmed.back().len) trimmed.back().len = nn.start - trimmed.back().start; if (nn.len > 1e-6) trimmed.push_back (nn); }
        std::vector<Note> kept; for (auto& nn : trimmed) if (nn.len >= minLen - 1e-6) kept.push_back (nn);
        if (chords)
            for (size_t i = 1; i + 1 < kept.size(); ++i)
                if (kept[i].len <= 1.0 + 1e-6 && kept[i - 1].pitch == kept[i + 1].pitch && kept[i].pitch != kept[i - 1].pitch)
                { kept.erase (kept.begin() + (long) i); --i; }
        std::vector<Note> joined;
        const double joinGap = chords ? 1.01 : 0.01;
        for (auto& nn : kept)
        {
            if (! joined.empty() && joined.back().pitch == nn.pitch && nn.start - (joined.back().start + joined.back().len) < joinGap
                && (chords || nn.start - (joined.back().start + joined.back().len) > 0.001))
                joined.back().len = nn.start + nn.len - joined.back().start;
            else joined.push_back (nn);
        }
        // hold each note until the next one (808s ring through)
        const double holdGap = chords ? 1.01 : 0.51;
        for (size_t i = 0; i + 1 < joined.size(); ++i) if (joined[i + 1].start - (joined[i].start + joined[i].len) < holdGap) joined[i].len = joined[i + 1].start - joined[i].start;
        // accents: downbeats a little harder
        for (auto& nn : joined) nn.vel = std::fmod (nn.start, 4.0) < 1e-6 ? 1.0f : 0.85f;

        detectedNotes = joined; keyPcUsed = keyPc; minorUsed = minor; octaveBase = base;
        edits.assign (joined.size(), {});
        baseNotes = joined; bpmUsed = bpm; rolls = 0;
        kickBeats.clear(); for (double k : kickTimes) kickBeats.push_back (k / spb);
        loopBeatsUi = std::max (4.0, std::ceil (sampleSeconds / spb / 4.0) * 4.0);
        publishLocked();
    }

    // A new 808 pattern over the detected roots, in the chosen groove. Each press is different.
    void rerollLocked()
    {
        if (detectedNotes.empty()) return;
        ++rolls;
        dsp::Rng rng ((uint32_t) (std::chrono::steady_clock::now().time_since_epoch().count() ^ (rolls * 2654435761u)));
        const int groove = std::clamp ((int) (up (GROOVE) + 0.5f), 0, 3);
        const bool followKick = up (FOLLOWKICK) > 0.5f && kickBeats.size() >= 2;

        static const std::vector<std::vector<double>> trap {
            { 0, 2.5 }, { 0, 1.5, 2.5 }, { 0, 0.75, 1.5, 3 }, { 0, 2, 2.75, 3.5 }, { 0, 1.5, 3, 3.5 }, { 0, 0.75, 2, 3.25 },
            { 0, 3, 3.5 }, { 0, 1, 2.5, 3.5 }, { 0, 0.5, 1.5, 2.5, 3 }, { 0, 2, 3, 3.25, 3.5 }, { 0, 1.75, 2.5 }, { 0, 0.75, 1.5, 2.25, 3 } };
        static const std::vector<std::vector<double>> drill {
            { 0, 0.75, 1.5, 2.5 }, { 0, 1.25, 2, 3.5 }, { 0, 0.75, 2.25, 3 }, { 0, 1.5, 2.25, 3.25 }, { 0, 0.5, 1.75, 2.5, 3.5 }, { 0, 1, 1.75, 3 } };
        static const std::vector<std::vector<double>> memphis {
            { 0, 0.75, 1.5, 2, 2.75, 3.5 }, { 0, 0.5, 1.5, 2, 3 }, { 0, 0.75, 1.5, 2.5, 3.25 }, { 0, 1, 1.5, 2.5, 3, 3.5 }, { 0, 0.75, 2, 2.75, 3.5 } };
        static const std::vector<std::vector<double>> rnb {
            { 0, 2 }, { 0, 2.5 }, { 0, 1.5, 3 }, { 0, 3 }, { 0, 2, 3.5 }, { 0 } };
        const auto& bank = groove == DRILL ? drill : groove == MEMPHIS_G ? memphis : groove == RNB ? rnb : trap;

        const int* sc = minorUsed ? kMinor : kMajor;
        auto scaleStep = [&] (int pitch, int steps)
        {
            const int rel = ((pitch - keyPcUsed) % 12 + 12) % 12; int idx = 0;
            for (int i = 0; i < 7; ++i) if (sc[i] == rel) idx = i;
            const int t = idx + steps, oct = (int) std::floor (t / 7.0);
            return pitch - rel + sc[((t % 7) + 7) % 7] + 12 * oct;
        };
        // groove character
        float octP = 0.1f + rng.uni() * 0.2f, fifthP = rng.uni() * 0.2f, approachP = 0.2f + rng.uni() * 0.4f, rollP = rng.uni() * 0.3f, slideP = 0.4f;
        double noteLen = 0.5;
        if (groove == DRILL)     { slideP = 0.55f; octP = 0.25f; rollP *= 0.5f; noteLen = 0.75; }
        if (groove == MEMPHIS_G) { slideP = 0.05f; octP = 0.35f; rollP = 0.05f; noteLen = 0.375; }
        if (groove == RNB)       { slideP = 0.35f; octP = 0.05f; rollP = 0.0f; fifthP = 0.15f; approachP = 0.7f; noteLen = 1.5; }

        std::vector<Note> out;
        for (size_t ni = 0; ni < detectedNotes.size(); ++ni)
        {
            const auto& n = detectedNotes[ni]; const double end = n.start + n.len;
            for (double bar = std::floor (n.start / 4.0) * 4.0; bar < end; bar += 4.0)
            {
                std::vector<double> hits;
                if (followKick && rng.uni() < 0.75f)
                {
                    for (double k : kickBeats)
                    {
                        const double kb = std::round (std::fmod (k, loopBeatsUi) * 4.0) / 4.0;
                        if (kb >= bar && kb < bar + 4.0) hits.push_back (kb - bar);
                    }
                    if (hits.empty() || hits.front() > 0.01) hits.insert (hits.begin(), 0.0);
                    // fill a gap with a pattern hit now and then
                    const auto& rh = bank[(size_t) rng.range (0, (int) bank.size() - 1)];
                    for (double x : rh) if (rng.uni() < 0.25f) hits.push_back (x);
                    std::sort (hits.begin(), hits.end()); hits.erase (std::unique (hits.begin(), hits.end()), hits.end());
                }
                else hits = bank[(size_t) rng.range (0, (int) bank.size() - 1)];

                for (size_t k = 0; k < hits.size(); ++k)
                {
                    const double st = bar + hits[k];
                    if (st < n.start - 1e-6 || st >= end - 1e-6) continue;
                    Note nn; nn.start = st; nn.len = noteLen; nn.pitch = n.pitch;
                    nn.vel = (std::fmod (hits[k], 4.0) < 1e-6) ? 1.0f : 0.72f + rng.uni() * 0.2f;
                    if (k > 0 && rng.uni() < octP) { nn.pitch += 12; nn.slide = rng.uni() < slideP; }
                    else if (k > 0 && rng.uni() < fifthP) nn.pitch = scaleStep (n.pitch, 4);
                    else if (k > 0 && groove == DRILL && rng.uni() < 0.3f) { nn.pitch = scaleStep (n.pitch, rng.uni() < 0.5f ? 2 : -1); nn.slide = true; }
                    out.push_back (nn);
                    if (rng.uni() < rollP && st + 0.75 < end)
                    {
                        const double step = groove == TRAP && rng.uni() < 0.5f ? 1.0 / 6.0 : 0.125;
                        for (int q = 1; q <= 2; ++q) { Note rr = nn; rr.start = st + 0.25 + step * (q - 1); rr.len = step; rr.vel = 0.62f; rr.slide = false; out.push_back (rr); }
                    }
                }
            }
            if (ni + 1 < detectedNotes.size() && rng.uni() < approachP && end - 0.5 >= n.start + 0.5)
            {
                Note a; a.start = end - (groove == RNB ? 1.0 : 0.5); a.len = groove == RNB ? 1.0 : 0.5;
                a.pitch = scaleStep (detectedNotes[ni + 1].pitch, rng.uni() < 0.5f ? -1 : 1); a.vel = 0.75f;
                a.slide = groove == RNB || groove == DRILL;
                out.push_back (a);
            }
        }
        std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        std::vector<Note> clean;
        for (auto& nn : out) { if (! clean.empty() && std::fabs (clean.back().start - nn.start) < 1e-6) clean.pop_back(); clean.push_back (nn); }
        for (size_t i = 0; i < clean.size(); ++i)
        {
            const double gap = i + 1 < clean.size() ? clean[i + 1].start - clean[i].start : 2.0;
            // ring until the next hit (up to 2 beats), but keep rolls short
            clean[i].len = clean[i].len < 0.2 ? clean[i].len : std::max (0.125, std::min (2.0, std::max (clean[i].len, gap)));
            if (i + 1 < clean.size()) clean[i].len = std::min (clean[i].len, gap);
            clean[i].pitch = std::clamp (clean[i].pitch, octaveBase - 2, octaveBase + 23);
        }
        baseNotes = clean;
        edits.assign (baseNotes.size(), {});
        publishLocked();
    }

    void publishLocked()
    {
        finalNotes.clear();
        for (size_t i = 0; i < baseNotes.size(); ++i)
        {
            if (edits[i].deleted) continue;
            Note nn = baseNotes[i]; nn.pitch += edits[i].shift; nn.start = std::max (0.0, nn.start + edits[i].beatShift);
            finalNotes.push_back (nn);
        }
        std::sort (finalNotes.begin(), finalNotes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        bpmUsedAudio = bpmUsed;
        dirty = true;
    }

    double sr = 44100;
    dsp::SampleHolder holder;
    mutable std::mutex m;
    std::vector<Frame> frames;
    std::vector<double> kickTimes, kickBeats, onsetTimes;
    std::vector<Note> baseNotes, finalNotes, playNotes, detectedNotes;
    int keyPcUsed = 9, octaveBase = 36, rolls = 0; bool minorUsed = true;
    std::vector<Edit> edits;
    int detectedKey = 9; bool detectedMinor = true;
    double sampleSeconds = 0, bpmUsed = 120, lastHash = 0, loopBeatsUi = 16, loopBeats = 16;
    std::atomic<double> bpmUsedAudio { 120.0 }, playPos { -1.0 }, hostBpm { 120.0 };
    std::array<std::atomic<float>, NUM> uiParams {};
    bool dirty = false;
    Bass808 bass;
    std::array<Bass808, 1> keys;
    Limiter limiter;
    float duckEnv = 0, duckAtk = 0.01f, duckRel = 0.001f;
    int keyNote = -1, playing = -1;
    std::thread worker;
    std::atomic<int> loadTicket { 0 };
    std::atomic<bool> analysing { false };
    long long lastStep = -1;
};

PluginDef makeDef()
{
    PluginDef d;
    d.name = "808 Scout";
    d.tagline = "turn any melody into 808 MIDI";
    d.isSynth = true;
    d.acceptsFile = true;
    d.dropHint = "Drag a melody or sample here (or click LOAD)";
    d.accent = 0xffff4f7b; d.accent2 = 0xff8f7cff; d.background = 0xff1a1320;
    d.visual = Visual::NoteRoll;
    d.actions = { "REROLL", "ORIGINAL" };
    d.canExportMidi = true;
    std::vector<std::string> keys { "Auto-detect" }; for (auto& k : dsp::keyNames()) keys.push_back (k);
    d.params.resize (NUM);
    d.params[TEMPO_SRC]  = choice ("temposrc", "Sample Tempo", { "Same as song", "Set manually" }, 0);
    d.params[BPM]        = flt ("bpm", "Sample BPM", 40.0f, 240.0f, 140.0f, "bpm");
    d.params[KEY]        = choice ("key", "Key", keys, 0);
    d.params[SCALE]      = choice ("scale", "Scale", { "Minor", "Major" }, 0);
    d.params[STYLE]      = choice ("style", "Note Style", { "Chord changes", "Every bass hit" }, 0);
    d.params[GRID]       = choice ("grid", "Snap", { "1/16", "1/8", "1/4", "Off" }, 1);
    d.params[OCTAVE]     = choice ("octave", "808 Octave", { "0 (deep)", "1 (classic)", "2 (punchy)" }, 1);
    d.params[SENS]       = pct ("sens", "Sensitivity", 0.5f);
    d.params[MINLEN]     = choice ("minlen", "Shortest Note", { "1/16", "1/8", "1/4", "1/2" }, 1);
    d.params[LOCK]       = toggle ("lock", "Lock To Key", true);
    d.params[SAMPLE_LVL] = pct ("samplelvl", "Sample Level", 0.6f);
    d.params[BASS_LVL]   = pct ("basslvl", "808 Level", 0.7f);
    d.params[DECAY]      = pct ("decay", "808 Decay", 0.3f);
    d.params[PUNCH]      = pct ("punch", "808 Punch", 0.5f);
    d.params[DRIVE]      = pct ("drive", "808 Drive", 0.25f);
    d.params[GLIDE]      = pct ("glide", "808 Glide", 0.0f);
    d.params[TYPE808]    = choice ("type", "808 Type", { "Clean Sub", "Hard", "Memphis", "Long Slide" }, 0);
    d.params[SUB]        = pct ("sub", "Sub Layer", 0.3f);
    d.params[CLICK]      = pct ("click", "Click", 0.2f);
    d.params[GROOVE]     = choice ("groove", "Reroll Style", { "Trap", "Drill", "Memphis", "R&B" }, 0);
    d.params[FOLLOWKICK] = toggle ("followkick", "Follow Kick", true);
    d.params[DUCK]       = pct ("duck", "Duck Sample", 0.25f);
    d.params[LIMIT]      = toggle ("limit", "Limiter", true);
    d.presets = {
        { "Classic 808",     {} },
        { "Hard Trap 808",   { { "type", 1 }, { "punch", 0.8f }, { "drive", 0.55f }, { "decay", 0.45f }, { "click", 0.4f }, { "sub", 0.45f } } },
        { "Smooth Slides",   { { "type", 3 }, { "glide", 0.35f }, { "decay", 0.6f }, { "drive", 0.15f }, { "groove", 3 } } },
        { "Every Bass Hit",  { { "style", 1 }, { "grid", 0 } } },
        { "Deep Sub",        { { "octave", 0 }, { "drive", 0.05f }, { "punch", 0.3f }, { "sub", 0.7f }, { "click", 0.05f } } },
        { "Drill Slides",    { { "type", 1 }, { "groove", 1 }, { "glide", 0.3f }, { "drive", 0.45f }, { "decay", 0.55f } } },
        { "Memphis Bounce",  { { "type", 2 }, { "groove", 2 }, { "punch", 0.75f }, { "drive", 0.5f }, { "click", 0.35f } } },
    };
    d.makeEngine = [] { return std::make_unique<ScoutEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
