// 808 SCOUT - drop in a melody or sample; it finds the bass notes and the key, lays them out
// as 808 notes you can fix, plays them on a built-in 808 under your sample in sync with the
// song, and exports 808-ready MIDI. (Inspired by the feature set of Ashborne Audio's 808
// FINDER; original implementation.)
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "dsp/FFT.h"
#include "dsp/Sample.h"
#include <chrono>
#include <mutex>

using namespace suite;

namespace
{
enum P { TEMPO_SRC, BPM, KEY, SCALE, STYLE, GRID, OCTAVE, SENS, MINLEN, LOCK,
         SAMPLE_LVL, BASS_LVL, DECAY, PUNCH, DRIVE, GLIDE, NUM };
const double kGrid[] = { 0.25, 0.5, 1.0, 0.0 };
const double kMinLen[] = { 0.25, 0.5, 1.0, 2.0 };
const int kMinor[7] = { 0, 2, 3, 5, 7, 8, 10 }, kMajor[7] = { 0, 2, 4, 5, 7, 9, 11 };

struct Frame { double t; std::array<float, 36> sal; float energy; };
struct Note { double start, len; int pitch; };     // beats, MIDI
struct Edit { int shift = 0; double beatShift = 0; bool deleted = false; };

//------------------------------------------------------------------------------
// 808: sine with a fast pitch drop for the punch, drive and a long decay; glides when asked.
struct Bass808
{
    double sr = 44100, ph = 0, cur = 55, target = 55;
    float env = 0, pitchEnv = 0;
    bool gate = false;
    void trigger (double hz, bool glide)
    {
        target = hz;
        if (! glide || env < 0.01f) { cur = hz; pitchEnv = 1.0f; }
        gate = true; if (env < 0.02f) env = 0.02f;
    }
    void release() { gate = false; }
    float next (float decaySec, float punch, float drive, float glideSec)
    {
        cur += (target - cur) * dsp::timeCoeff (std::max (0.004f, glideSec), sr);
        pitchEnv *= 1.0f - dsp::timeCoeff (0.03, sr);
        const double f = cur * std::pow (2.0, punch * 1.6 * pitchEnv);
        ph += f / sr; if (ph >= 1) ph -= 1;
        if (gate) env += (1.0f - env) * dsp::timeCoeff (0.002, sr);
        env *= 1.0f - dsp::timeCoeff (gate ? decaySec * 0.5 : 0.06, sr) * (gate ? 0.35f : 1.0f);
        float s = (float) std::sin (dsp::TWO_PI * ph) * env;
        const float g = 1.0f + drive * 8.0f;
        return std::tanh (s * g) / std::tanh (g);
    }
};

class ScoutEngine : public Engine
{
public:
    ScoutEngine() { const auto& ps = getPluginDef().params; for (size_t i = 0; i < ps.size() && i < (size_t) NUM; ++i) uiParams[i].store (ps[i].def); }
    void prepare (double s, int) override { sr = s; for (auto& b : keys) b.sr = s; bass.sr = s; lastStep = -1; }
    void reset() override { bass.release(); }
    double tailSeconds() const override { return 2.0; }

    void loadSample (std::vector<float> L, std::vector<float> R, double rate) override
    {
        std::vector<float> mono (L.size());
        for (size_t i = 0; i < L.size(); ++i) mono[i] = 0.5f * (L[i] + R[i]);
        auto fr = analyse (mono, rate);
        holder.load (std::move (L), std::move (R), rate, sr);
        std::lock_guard<std::mutex> g (m);
        frames = std::move (fr.first); detectedKey = fr.second.first; detectedMinor = fr.second.second;
        sampleSeconds = (double) mono.size() / rate;
        edits.clear(); lastHash = 0; redetectLocked();
    }
    bool getWaveOverview (std::vector<float>& peaks, int& numSlices) const override
    { numSlices = 0; return holder.read ([&] (const dsp::SampleData& s) { peaks = s.peaks; }); }

    // NoteRoll (message thread): re-run detection when settings changed, then hand out notes in seconds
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
        for (auto& n : finalNotes) out.push_back ({ n.start, n.len, n.pitch, 0.8f });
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
        if (m.try_lock()) { if (dirty) { playNotes = finalNotes; loopBeats = loopBeatsUi; dirty = false; } m.unlock(); }

        const float decay = 0.2f + pv (p, DECAY) * 2.8f, punch = pv (p, PUNCH), drive = pv (p, DRIVE);
        const float glideSec = pv (p, GLIDE) * 0.25f;
        const float sLvl = pv (p, SAMPLE_LVL), bLvl = pv (p, BASS_LVL);
        const double bpm = pint (p, TEMPO_SRC) == 0 ? t.bpm : pv (p, BPM);
        const double beatsPerSample = bpm / 60.0 / sr;
        // the sample plays at its own speed: its beats are measured with the tempo it was made at
        const double sampleBpm = pint (p, TEMPO_SRC) == 0 ? t.bpm : pv (p, BPM);

        runBlock (n, ev, nev,
            [&] (const MidiEvent& e)
            {
                // play the 808 yourself from a MIDI keyboard
                if (e.type == MidiEvent::NoteOn) { keys[0].trigger (dsp::mtof (e.note), glideSec > 0.001f); keyNote = e.note; }
                else if (e.type == MidiEvent::NoteOff && e.note == keyNote) keys[0].release();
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
                            bool on = false;
                            for (auto& nt : playNotes)
                            {
                                const long long s0 = (long long) std::floor (nt.start * 64.0), s1 = (long long) std::floor ((nt.start + nt.len) * 64.0);
                                if (s0 == step) { bass.trigger (dsp::mtof (nt.pitch), glideSec > 0.001f); on = true; }
                                else if (s1 == step && ! on) bass.release();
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
                    else if (lastStep != -1) { lastStep = -1; bass.release(); playPos = -1.0; }
                    const float b = (bass.next (decay, punch, drive, glideSec) + keys[0].next (decay, punch, drive, glideSec)) * bLvl * 0.7f;
                    L[i] = std::tanh (l + b); R[i] = std::tanh (r + b);
                }
            });
    }

private:
    // --- analysis (message thread) -----------------------------------------------------------
    static std::pair<std::vector<Frame>, std::pair<int, bool>> analyse (const std::vector<float>& x, double rate)
    {
        const int N = 8192, hop = 1024;
        std::vector<Frame> fr;
        std::array<double, 12> chroma {};
        if ((int) x.size() < N) return { fr, { 9, true } };
        std::vector<float> win (N); for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * (float) dsp::PI * i / (N - 1));
        std::vector<std::complex<float>> buf (N);
        const int count = (int) ((x.size() - N) / hop) + 1;
        auto bin = [&] (double f) { return (int) std::lround (f * N / rate); };
        for (int f = 0; f < count; ++f)
        {
            for (int i = 0; i < N; ++i) buf[(size_t) i] = { x[(size_t) (f * hop + i)] * win[(size_t) i], 0.0f };
            dsp::fft (buf);
            auto mag = [&] (int k) { return std::abs (buf[(size_t) std::clamp (k, 0, N / 2 - 1)]); };
            Frame fm; fm.t = (f * hop + N * 0.25) / rate; fm.energy = 0;
            for (int mm = 24; mm < 60; ++mm)
            {
                const double f0 = dsp::mtof (mm); const int b = bin (f0);
                const float a = std::max ({ mag (b - 1), mag (b), mag (b + 1) });
                fm.sal[(size_t) (mm - 24)] = a + 0.5f * mag (bin (2 * f0)) + 0.3f * mag (bin (3 * f0));
                fm.energy += a;
            }
            for (int k = bin (60); k < bin (2000); ++k)
            {
                const double fq = k * rate / N; const int mm = (int) std::lround (69 + 12 * std::log2 (fq / 440.0));
                chroma[(size_t) (((mm % 12) + 12) % 12)] += mag (k);
            }
            fr.push_back (fm);
        }
        static const double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        double best = -1e18; int key = 9; bool minor = true;
        for (int k = 0; k < 12; ++k)
            for (int mi = 0; mi < 2; ++mi)
            {
                double sc = 0; for (int i = 0; i < 12; ++i) sc += chroma[(size_t) ((i + k) % 12)] * (mi ? mnr[i] : maj[i]);
                if (sc > best) { best = sc; key = k; minor = mi == 1; }
            }
        return { fr, { key, minor } };
    }

    float up (int i) const { return uiParams[(size_t) i].load(); }

    // m held
    void redetectLocked()
    {
        if (frames.empty()) return;
        // hash of the settings that change detection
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
        auto inKey = [&] (int pc) { const int r = ((pc - keyPc) % 12 + 12) % 12; for (int i = 0; i < 7; ++i) if (sc[i] == r) return true; return false; };

        float maxE = 1e-9f; for (auto& f : frames) maxE = std::max (maxE, f.energy);
        std::vector<int> per (frames.size(), -1);
        for (size_t i = 0; i < frames.size(); ++i)
        {
            const auto& f = frames[i];
            if (f.energy < maxE * (0.12f - sens * 0.1f)) continue;
            float top = 0; for (float v : f.sal) top = std::max (top, v);
            for (int k = 0; k < 36; ++k)
            {
                const float v = f.sal[(size_t) k];
                if (v >= top * (0.62f - sens * 0.3f) && v >= f.sal[(size_t) std::max (0, k - 1)] && v >= f.sal[(size_t) std::min (35, k + 1)])
                {
                    int pc = (k + 24) % 12;
                    if (lock && ! inKey (pc)) pc = inKey ((pc + 11) % 12) ? (pc + 11) % 12 : (pc + 1) % 12;
                    per[i] = pc; break;
                }
            }
        }
        struct Raw { int pc; double s, e; };
        std::vector<Raw> raw; int curPc = -1; double curS = 0;
        auto close = [&] (double t) { if (curPc >= 0) raw.push_back ({ curPc, curS, t }); curPc = -1; };
        for (size_t i = 0; i < frames.size(); ++i)
        {
            const int pcv = per[i]; const double t = frames[i].t;
            const bool stable = pcv >= 0 && i + 1 < frames.size() && per[i + 1] == pcv;
            const bool onset = i > 0 && frames[i].energy > frames[i - 1].energy * (1.35f - sens * 0.2f) && frames[i].energy > maxE * 0.15f;
            if (pcv < 0) { if (curPc >= 0 && (i + 1 >= frames.size() || per[i + 1] != curPc)) close (t); continue; }
            if (curPc < 0) { if (stable) { curPc = pcv; curS = t; } continue; }
            if (pcv != curPc && stable) { close (t); curPc = pcv; curS = t; }
            else if (! chords && onset && t - curS > spb * 0.2) { close (t); curPc = pcv; curS = t; }
        }
        close (frames.back().t + 0.05);

        const int base = 24 + 12 * (int) (up (OCTAVE) + 0.5f);
        std::vector<Note> outN;
        for (auto& rn : raw)
        {
            double s = rn.s / spb, e = rn.e / spb;
            if (grid > 0) { s = std::round (s / grid) * grid; e = std::max (s + grid, std::round (e / grid) * grid); }
            outN.push_back ({ std::max (0.0, s), e - s, base + rn.pc });
        }
        std::vector<Note> trimmed;
        for (auto& nn : outN) { if (! trimmed.empty() && nn.start < trimmed.back().start + trimmed.back().len) trimmed.back().len = nn.start - trimmed.back().start; trimmed.push_back (nn); }
        std::vector<Note> kept; for (auto& nn : trimmed) if (nn.len >= minLen - 1e-6) kept.push_back (nn);
        // chord mode: a short blip between two of the same bass note is the bass resting, not a new chord
        if (chords)
            for (size_t i = 1; i + 1 < kept.size(); ++i)
                if (kept[i].len <= 1.0 + 1e-6 && kept[i - 1].pitch == kept[i + 1].pitch && kept[i].pitch != kept[i - 1].pitch)
                { kept.erase (kept.begin() + (long) i); --i; }
        std::vector<Note> joined;
        const double joinGap = chords ? 1.01 : 0.01;
        for (auto& nn : kept)
        {
            if (! joined.empty() && joined.back().pitch == nn.pitch && nn.start - (joined.back().start + joined.back().len) < joinGap)
                joined.back().len = nn.start + nn.len - joined.back().start;
            else joined.push_back (nn);
        }
        detectedNotes = joined; keyPcUsed = keyPc; minorUsed = minor; octaveBase = base;
        edits.assign (joined.size(), {});
        baseNotes = joined; bpmUsed = bpm; rolls = 0;
        loopBeatsUi = std::max (4.0, std::ceil (sampleSeconds / spb / 4.0) * 4.0);
        publishLocked();
    }
    // A new trap-style 808 pattern over the detected chord roots: rhythms, octave jumps, fifths,
    // quick rolls and passing notes into the next chord. Each press is different.
    void rerollLocked()
    {
        if (detectedNotes.empty()) return;
        ++rolls;
        dsp::Rng rng ((uint32_t) (std::chrono::steady_clock::now().time_since_epoch().count() ^ (rolls * 2654435761u)));
        static const std::vector<std::vector<double>> rhythms {
            { 0, 2.5 }, { 0, 1.5, 2.5 }, { 0, 0.75, 1.5, 3 }, { 0, 2, 2.75, 3.5 }, { 0, 1.5, 3, 3.5 }, { 0, 0.75, 2, 3.25 },
            { 0, 3, 3.5 }, { 0, 1, 2.5, 3.5 }, { 0, 0.5, 1.5, 2.5, 3 }, { 0, 2, 3, 3.25, 3.5 }, { 0, 1.75, 2.5 }, { 0, 0.75, 1.5, 2.25, 3 } };
        const int* sc = minorUsed ? kMinor : kMajor;
        auto scaleStep = [&] (int pitch, int steps)
        {
            const int rel = ((pitch - keyPcUsed) % 12 + 12) % 12; int idx = 0;
            for (int i = 0; i < 7; ++i) if (sc[i] == rel) idx = i;
            const int t = idx + steps, oct = (int) std::floor (t / 7.0);
            return pitch - rel + sc[((t % 7) + 7) % 7] + 12 * oct;
        };
        const float octP = 0.1f + rng.uni() * 0.25f, fifthP = rng.uni() * 0.25f, approachP = rng.uni() * 0.5f, rollP = rng.uni() * 0.35f;
        std::vector<Note> out;
        for (size_t ni = 0; ni < detectedNotes.size(); ++ni)
        {
            const auto& n = detectedNotes[ni]; const double end = n.start + n.len;
            for (double bar = std::floor (n.start / 4.0) * 4.0; bar < end; bar += 4.0)
            {
                const auto& rh = rhythms[(size_t) rng.range (0, (int) rhythms.size() - 1)];
                for (size_t k = 0; k < rh.size(); ++k)
                {
                    const double st = bar + rh[k];
                    if (st < n.start - 1e-6 || st >= end - 1e-6) continue;
                    int pitch = n.pitch;
                    if (k > 0 && rng.uni() < octP) pitch += 12;
                    else if (k > 0 && rng.uni() < fifthP) pitch = scaleStep (n.pitch, 4);
                    out.push_back ({ st, 0.5, pitch });
                    if (rng.uni() < rollP && st + 0.75 < end) { out.push_back ({ st + 0.25, 0.125, pitch }); out.push_back ({ st + 0.375, 0.125, pitch }); }
                }
            }
            if (ni + 1 < detectedNotes.size() && rng.uni() < approachP && end - 0.5 >= n.start + 0.5)
                out.push_back ({ end - 0.5, 0.5, scaleStep (detectedNotes[ni + 1].pitch, rng.uni() < 0.5f ? -1 : 1) });
        }
        std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        std::vector<Note> clean;
        for (auto& nn : out) { if (! clean.empty() && std::fabs (clean.back().start - nn.start) < 1e-6) clean.pop_back(); clean.push_back (nn); }
        for (size_t i = 0; i < clean.size(); ++i)
        {
            const double limit = i + 1 < clean.size() ? clean[i + 1].start - clean[i].start : 2.0;
            clean[i].len = std::max (0.125, std::min (2.0, std::max (clean[i].len, limit)));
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
    int keyNote = -1;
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
    d.presets = {
        { "Classic 808",     {} },
        { "Hard Trap 808",   { { "punch", 0.8f }, { "drive", 0.55f }, { "decay", 0.45f } } },
        { "Smooth Slides",   { { "glide", 0.35f }, { "decay", 0.6f }, { "drive", 0.15f } } },
        { "Every Bass Hit",  { { "style", 1 }, { "grid", 0 } } },
        { "Deep Sub",        { { "octave", 0 }, { "drive", 0.05f }, { "punch", 0.3f } } },
    };
    d.makeEngine = [] { return std::make_unique<ScoutEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
