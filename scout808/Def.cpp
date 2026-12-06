// 808 SCOUT v3 - drop in a melody or sample; it finds the bass notes, the chords and the key,
// lays the bass notes out as 808 MIDI you can fix, plays them on a built-in 808 under your
// sample, and exports 808-ready MIDI (drag it straight into your DAW).
// (Workflow modelled on Ashborne Audio's 808 FINDER; original implementation.)
//
//  * detection: harmonic/percussive split (drums are ignored), bass + chord evidence,
//    Viterbi smoothing, onset snapping, key detection, chord names, "to check" flags.
//  * detect controls: low-pass (bass band), sensitivity, minimum length in ms.
//  * output: root notes or bass line, quantize (off / 1/16 / 1/8 / 1/4 / bar),
//    808 range (low/high), octave, FL / standard / Ableton note names.
//  * tempo: from the file name, from the loop length, from the song, or set by hand.
//  * editing: move, resize, add, delete, undo; edits are saved with the project.
//  * genre (trap, drill, memphis, r&b, boom bap, lo-fi) + tempo found in the audio.
//  * 808 IDEAS: six different 808 melodies that fit the song, in its genre.
//  * 808 voice: 4 types, sub, click, slides; attack, tone, space, delay, chorus, phaser;
//    rerolls; ducking + limiter.
#include "core/PluginDef.h"
#include "core/EventLoop.h"
#include "dsp/DSP.h"
#include "dsp/FFT.h"
#include "dsp/Sample.h"
#include "../../../scout808/ScoutApi.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <numeric>
#include <sstream>
#include <thread>

using namespace suite;

namespace
{
enum P { TEMPO_SRC, BPM, KEY, SCALE, STYLE, GRID, OCTAVE, SENS, MINLEN, LOCK,
         LOWPASS, RANGE_LO, RANGE_HI, NOTENAMES,
         SAMPLE_LVL, BASS_LVL, DECAY, PUNCH, DRIVE, GLIDE,
         TYPE808, SUB, CLICK, GROOVE, FOLLOWKICK, DUCK, LIMIT,
         ATTACK808, TONE808, SPACE808, DELAY808, DELAYTIME808, CHORUS808, PHASER808, NUM };
const double kGrid[] = { 0.0, 0.25, 0.5, 1.0, 4.0 };
const int kMinor[7] = { 0, 2, 3, 5, 7, 8, 10 }, kMajor[7] = { 0, 2, 4, 5, 7, 9, 11 };
const char* kNames[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
enum Type808 { CLEAN, HARD, MEMPHIS, LONGSLIDE };
constexpr int kBassLo = 33, kBassHi = 64, kNB = kBassHi - kBassLo + 1;   // A1 .. E4 candidates
constexpr int kPlayOffset = 24;
constexpr double kAudioBpmConf = 1.25;   // how clear the beat must be to trust the tempo found in the audio   // exported C5 (FL) = MIDI 60 plays the built-in 808 at C3 (MIDI 36)

struct Frame { double t; std::array<float, kNB> bassS, bassF; std::array<float, 12> chroma; float mid; };
struct Note { double start, len; int pitch; float vel = 0.85f; bool slide = false; bool check = false; float conf = 1.0f; std::string chord; };

//------------------------------------------------------------------------------
// 808 voice
struct Bass808
{
    double sr = 44100, ph = 0, subPh = 0;
    double semi = 33, targetSemi = 33;
    float env = 0, pitchEnv = 0, clickEnv = 0, vel = 0.85f, lpz = 0;
    bool gate = false, attacking = false;
    float attackSec = 0.0015f;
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

        float dec = decaySec * (type == MEMPHIS ? 0.55f : type == LONGSLIDE ? 1.6f : 1.0f);
        if (gate && attacking)
        {
            env += (1.0f - env) * dsp::timeCoeff (attackSec, sr);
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
                lpz += (y - lpz) * 0.35f;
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
        const float s = (float) std::sin (dsp::TWO_PI * subPh);
        y = y * (1.0f - 0.45f * sub) + s * sub * 0.8f;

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

// Best major/minor triad for a 12-bin chroma (+ a little weight on the bass note).
std::string chordName (const std::array<float, 12>& chroma, int bassPc)
{
    float mean = 0; for (float v : chroma) mean += v; mean /= 12.0f;
    float best = -1e9f; int root = 0; bool minor = false;
    for (int r = 0; r < 12; ++r)
    {
        auto c = [&] (int iv) { return chroma[(size_t) ((r + iv) % 12)] - mean; };
        float others = 0; for (int iv : { 1, 2, 5, 6, 8, 9, 10, 11 }) others += c (iv);
        const float bonus = r == bassPc ? 0.12f * (std::fabs (mean) + 1e-3f) * 12.0f : 0.0f;
        const float maj = c (0) + c (4) + c (7) - 0.25f * others + bonus, mnr = c (0) + c (3) + c (7) - 0.25f * others + bonus;
        if (maj > best) { best = maj; root = r; minor = false; }
        if (mnr > best) { best = mnr; root = r; minor = true; }
    }
    return std::string (kNames[root]) + (minor ? "m" : "");
}

//------------------------------------------------------------------------------
class ScoutEngine : public Engine, public ScoutApi
{
public:
    ScoutEngine() { const auto& ps = getPluginDef().params; for (size_t i = 0; i < ps.size() && i < (size_t) NUM; ++i) uiParams[i].store (ps[i].def); }
    void prepare (double s, int) override
    {
        sr = s; for (auto& b : keys) b.sr = s; bass.sr = s; lastStep = -1; limiter.prepare (s);
        fxVerb.prepare (s); fxChorus.prepare (s); fxDL.prepare ((int) (s * 1.6)); fxDR.prepare ((int) (s * 1.6));
        duckRel = dsp::timeCoeff (0.12, s); duckAtk = dsp::timeCoeff (0.004, s);
    }
    void reset() override { bass.release(); playing = -1; }
    double tailSeconds() const override { return 2.0; }

    ~ScoutEngine() override { if (worker.joinable()) worker.join(); }

    // The sample plays right away; the analysis runs on a background thread so the window
    // never freezes, even on long files. (Analysis covers the first 4 minutes.)
    void loadSample (std::vector<float> L, std::vector<float> R, double rate) override
    {
        std::vector<float> mono (std::min (L.size(), (size_t) (rate * 240.0)));
        for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * (L[i] + R[i]);
        const double secs = (double) L.size() / rate;
        holder.load (std::move (L), std::move (R), rate, sr);
        if (worker.joinable()) worker.join();
        {
            std::lock_guard<std::mutex> g (m);
            frames.clear(); baseNotes.clear(); finalNotes.clear(); detectedNotes.clear(); undoStack.clear(); ideas.clear(); activeIdea = -1; audioBpm = 0;
            analysing = true; vis[0].store (1.0f); hasSample = true; sampleSeconds = secs; loopBpm = findLoopBpm (secs); publishLocked();
        }
        const int ticket = ++loadTicket;
        auto job = [this, ticket, rate, mono = std::move (mono)]() mutable
        {
            Analysis a = analyse (std::move (mono), rate);
            std::lock_guard<std::mutex> g (m);
            if (ticket != loadTicket.load()) return;
            frames = std::move (a.frames); detectedKey = a.key; detectedMinor = a.minor; kickTimes = std::move (a.kicks); onsetTimes = std::move (a.onsets);
            hatTimes = std::move (a.hats); audioBpm = a.bpm; audioBpmConf = a.bpmConf;
            derivedLp = -1.0f; lastHash = 0; baseNotes.clear(); analysing = false; vis[0].store (0.0f);
            redetectLocked();
        };
        if (synchronousLoads) job();
        else worker = std::thread (std::move (job));
    }
    static inline bool synchronousLoads = false;   // tests
    bool getWaveOverview (std::vector<float>& peaks, int& numSlices) const override
    { numSlices = 0; return holder.read ([&] (const dsp::SampleData& s) { peaks = s.peaks; }); }

    // Generic interface (seconds) - kept for the suite's tests.
    bool getNotes (std::vector<NoteInfo>& out) const override
    {
        std::lock_guard<std::mutex> g (m);
        const_cast<ScoutEngine*> (this)->redetectLocked();
        const double spb = 60.0 / bpmUsed;
        for (const auto& n : baseNotes)
        {
            NoteInfo ni; ni.start = n.start * spb; ni.length = n.len * spb; ni.pitch = (float) n.pitch;
            out.push_back (ni);
        }
        return true;
    }
    void setNoteEdit (int index, float shift, double timeShift) override
    {
        std::lock_guard<std::mutex> g (m);
        if (index < 0 || index >= (int) baseNotes.size()) return;
        pushUndoLocked();
        auto& n = baseNotes[(size_t) index];
        n.pitch += (int) std::lround (shift); n.start = std::max (0.0, n.start + timeShift / (60.0 / bpmUsed)); n.check = false;
        custom = true; publishLocked();
    }
    double getPlayPosition() const override { const double b = playBeat.load(); return b < 0 ? -1.0 : b * 60.0 / std::max (1.0, bpmUsedAudio.load()); }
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
        if (detectedNotes.empty()) return;
        pushUndoLocked();
        if (a == 0) rerollLocked();                                                       // REROLL
        else if (a == 1) { baseNotes = detectedNotes; rolls = 0; custom = false; activeIdea = -1; publishLocked(); } // ORIGINAL
    }

    //-------------------------------------------------------------------------------------------
    // ScoutApi
    bool getScout (std::vector<ScoutNote>& notes, std::vector<ScoutChord>& chords, ScoutInfo& info) const override
    {
        std::lock_guard<std::mutex> g (m);
        auto* self = const_cast<ScoutEngine*> (this);
        self->redetectLocked();
        if (! detectedNotes.empty() && self->grooveLocked() != ideaGroove) { self->makeIdeasLocked(); self->ideaGroove = self->grooveLocked(); }
        notes.clear(); chords.clear();
        int check = 0;
        for (const auto& n : baseNotes)
        {
            ScoutNote s; s.start = n.start; s.len = n.len; s.pitch = n.pitch; s.vel = n.vel; s.slide = n.slide; s.check = n.check;
            if (n.check) ++check;
            notes.push_back (s);
        }
        for (const auto& n : detectedNotes)
        {
            if (! chords.empty() && chords.back().name == n.chord && n.start - chords.back().end < 0.01) { chords.back().end = n.start + n.len; continue; }
            chords.push_back ({ n.start, n.start + n.len, n.chord });
        }
        info.analysing = analysing.load();
        info.hasSample = hasSample;
        info.keyName = std::string (kNames[keyPcUsed]) + (minorUsed ? " minor" : " major");
        info.keyAuto = (int) (up (KEY) + 0.5f) == 0;
        info.bpm = bpmUsed;
        info.tempoSource = tempoSource;
        info.lengthBeats = sampleSeconds / (60.0 / bpmUsed);
        info.toCheck = check;
        static const char* gnames[6] = { "Trap", "Drill", "Memphis", "R&B", "Boom Bap", "Lo-fi" };
        info.genre = gnames[std::clamp (detectedGenre, 0, 5)];
        info.genreSure = genreSure;
        info.style = gnames[std::clamp (grooveLocked(), 0, 5)];
        info.styleAuto = upi (GROOVE) == 0;
        info.audioBpm = audioBpm;
        static const char* inames[6] = { "GROOVE", "HOLD", "BOUNCE", "SLIDES", "MELODIC", "ROLLS" };
        info.ideas.clear();
        for (size_t i = 0; i < ideas.size() && i < 6; ++i) info.ideas.push_back (inames[i]);
        info.activeIdea = activeIdea;
        info.canUndo = ! undoStack.empty();
        info.previewing = previewOn.load();
        info.playBeat = playBeat.load();
        return true;
    }
    void beginEdit() override { std::lock_guard<std::mutex> g (m); pushUndoLocked(); }
    void setNote (int index, const ScoutNote& s) override
    {
        std::lock_guard<std::mutex> g (m);
        if (index < 0 || index >= (int) baseNotes.size()) return;
        auto& n = baseNotes[(size_t) index];
        n.start = std::max (0.0, s.start); n.len = std::max (1.0 / 32.0, s.len); n.pitch = std::clamp (s.pitch, 0, 127);
        n.vel = s.vel; n.slide = s.slide; n.check = false;
        custom = true; publishLocked();
    }
    int addNote (const ScoutNote& s) override
    {
        std::lock_guard<std::mutex> g (m);
        Note n; n.start = std::max (0.0, s.start); n.len = std::max (1.0 / 32.0, s.len); n.pitch = std::clamp (s.pitch, 0, 127); n.vel = s.vel;
        baseNotes.push_back (n);
        custom = true; publishLocked();
        return (int) baseNotes.size() - 1;
    }
    void removeNote (int index) override
    {
        std::lock_guard<std::mutex> g (m);
        if (index < 0 || index >= (int) baseNotes.size()) return;
        baseNotes.erase (baseNotes.begin() + index);
        custom = true; publishLocked();
    }
    void undo() override
    {
        std::lock_guard<std::mutex> g (m);
        if (undoStack.empty()) return;
        baseNotes = undoStack.back(); undoStack.pop_back();
        custom = true; publishLocked();
    }
    void setFileBpm (double b) override { std::lock_guard<std::mutex> g (m); fileBpm = b; }
    void setPreview (bool on) override { previewOn.store (on); }
    void useIdea (int i) override
    {
        std::lock_guard<std::mutex> g (m);
        if (i < 0 || i >= (int) ideas.size()) return;
        pushUndoLocked();
        baseNotes = ideas[(size_t) i]; activeIdea = i; custom = true;
        publishLocked();
    }
    void newIdeas() override { std::lock_guard<std::mutex> g (m); makeIdeasLocked(); }

    //-------------------------------------------------------------------------------------------
    // Saved with the project: file tempo + any edited / rerolled notes.
    std::string getExtraState() const override
    {
        std::lock_guard<std::mutex> g (m);
        std::ostringstream o;
        o << "scout3 " << fileBpm << " " << (custom ? (int) baseNotes.size() : 0);
        if (custom)
            for (const auto& n : baseNotes)
                o << " " << n.start << " " << n.len << " " << n.pitch << " " << n.vel << " " << (n.slide ? 1 : 0);
        return o.str();
    }
    void setExtraState (const std::string& s) override
    {
        std::istringstream in (s);
        std::string tag; int count = 0; double fb = 0;
        if (! (in >> tag) || tag != "scout3") return;
        in >> fb >> count;
        std::vector<Note> notes;
        for (int i = 0; i < count && in; ++i)
        {
            Note n; int sl = 0;
            in >> n.start >> n.len >> n.pitch >> n.vel >> sl;
            n.slide = sl != 0;
            if (in) notes.push_back (n);
        }
        std::lock_guard<std::mutex> g (m);
        fileBpm = fb;
        if (notes.empty()) return;
        pending = notes; hasPending = true;
        if (! frames.empty()) { lastHash = 0; redetectLocked(); }
    }

    //-------------------------------------------------------------------------------------------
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
        // 808 FX (Attack / Tone / Space / Delay / Chorus / Phaser), on the 808 only
        { const float a = pv (p, ATTACK808); bass.attackSec = keys[0].attackSec = 0.0015f + a * a * 0.35f; }
        const float tone = pv (p, TONE808), space = pv (p, SPACE808), dly = pv (p, DELAY808), cho = pv (p, CHORUS808), pha = pv (p, PHASER808);
        if (tone < 0.49f) { toneLP.lowpass (150.0 * std::pow (20000.0 / 150.0, tone / 0.5), 0.707, sr); toneShelf.highShelf (900, 0.0f, sr); }
        else { toneLP.lowpass (20000.0, 0.707, sr); toneShelf.highShelf (900, (tone - 0.5f) * 24.0f, sr); }
        const bool fxOn = space > 0.001f || dly > 0.001f || cho > 0.001f || pha > 0.001f;
        if (space > 0.001f) fxVerb.setParams (0.4f + space * 0.5f, 0.8f + space * 3.0f, 5000.0f, 0.015f, 0.4f, false);
        static const float dDivs[3] = { 0.5f, 0.75f, 1.0f };
        const float dSamp = (float) (dDivs[std::clamp (pint (p, DELAYTIME808), 0, 2)] * 60.0 / std::max (40.0, t.bpm > 0 ? t.bpm : 120.0) * sr);
        fxLfo.set (0.35 + pha * 0.5, sr);
        fxDLP.setLP (3000, sr); fxDRP.a = fxDLP.a;
        const double sampleBpm = std::max (1.0, bpmUsedAudio.load());

        // the DAW's transport drives playback; PREVIEW runs our own clock when the DAW is stopped
        const bool host = t.playing && t.hasPpq;
        const bool prev = ! host && previewOn.load();
        const bool run = (host || prev) && ! playNotes.empty() && loopBeats > 0;
        const double beat0 = host ? t.ppq : previewBeat;
        const double beatsPerSample = (host ? std::max (1.0, t.bpm) : sampleBpm) / 60.0 / sr;
        if (prev) previewBeat = std::fmod (previewBeat + n * beatsPerSample, std::max (1.0, loopBeats));
        else previewBeat = 0.0;

        runBlock (n, ev, nev,
            [&] (const MidiEvent& e)
            {
                // play the 808 yourself from a MIDI keyboard (overlapping keys slide)
                if (e.type == MidiEvent::NoteOn)
                {
                    const bool held = keyNote >= 0;
                    keys[0].trigger (e.note - kPlayOffset, std::max (0.3f, e.value), held);
                    keyNote = e.note;
                }
                else if (e.type == MidiEvent::NoteOff && e.note == keyNote) { keys[0].release(); keyNote = -1; }
            },
            [&] (int start, int count)
            {
                for (int i = start; i < start + count; ++i)
                {
                    float l = 0, r = 0;
                    if (run)
                    {
                        const double beat = std::fmod (beat0 + i * beatsPerSample, loopBeats);
                        const long long step = (long long) std::floor (beat * 64.0);
                        if (step != lastStep)
                        {
                            lastStep = step;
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
                                    bass.trigger (nt.pitch - kPlayOffset, nt.vel, nt.slide && playing >= 0);
                                    if (! nt.slide && glideSec > 0.001f && playing >= 0) bass.targetSemi = nt.pitch - kPlayOffset;
                                }
                                else bass.release();
                                playing = act;
                            }
                        }
                        playBeat = beat;
                        if (s && s->length() > 1)
                        {
                            const double pos = beat * 60.0 / sampleBpm * sr;
                            if (pos < s->length() - 1)
                            {
                                const int i0 = (int) pos; const float fr = (float) (pos - i0);
                                l += (s->L[(size_t) i0] + (s->L[(size_t) i0 + 1] - s->L[(size_t) i0]) * fr) * sLvl;
                                r += (s->R[(size_t) i0] + (s->R[(size_t) i0 + 1] - s->R[(size_t) i0]) * fr) * sLvl;
                            }
                        }
                    }
                    else if (lastStep != -1) { lastStep = -1; bass.release(); playing = -1; playBeat = -1.0; }

                    float e1 = 0, e2 = 0;
                    const float b = (bass.next (type, decay, punch, drive, glideSec, sub, click, e1)
                                   + keys[0].next (type, decay, punch, drive, glideSec, sub, click, e2)) * bLvl * 0.75f;
                    const float target = std::min (1.0f, std::max (e1, e2));
                    duckEnv += (target - duckEnv) * (target > duckEnv ? duckAtk : duckRel);
                    const float dg = 1.0f - duck * 0.75f * duckEnv;
                    float b2 = toneShelf.process (toneLP.process (b)), bl = b2, br = b2;
                    if (fxOn)
                    {
                        if (pha > 0.001f)
                        {
                            const float c = -0.15f - 0.8f * (0.5f + 0.5f * fxLfo.sine());
                            float xl = bl, xr = br;
                            for (int k = 0; k < 4; ++k)
                            {
                                const float yl = c * xl + apl[(size_t) k] - c * apyl[(size_t) k]; apl[(size_t) k] = xl; apyl[(size_t) k] = yl; xl = yl;
                                const float yr = c * (xr * 0.98f) + apr[(size_t) k] - c * apyr[(size_t) k]; apr[(size_t) k] = xr; apyr[(size_t) k] = yr; xr = yr;
                            }
                            bl = bl * (1.0f - 0.4f * pha) + xl * pha * 0.8f; br = br * (1.0f - 0.4f * pha) + xr * pha * 0.8f;
                        }
                        if (cho > 0.001f) fxChorus.process (bl, br, 9.0f, 4.0f, 0.5f, 0.0f, cho);
                        if (dly > 0.001f)
                        {
                            const float el = fxDLP.lp (fxDL.read (dSamp)), er = fxDRP.lp (fxDR.read (dSamp));
                            fxDL.push (bl + er * 0.35f); fxDR.push (br * 0.5f + el * 0.35f);
                            bl += el * dly * 0.8f; br += er * dly * 0.8f;
                        }
                        if (space > 0.001f) { float vl, vr; fxVerb.process (bl, br, vl, vr); bl += vl * space * 0.7f; br += vr * space * 0.7f; }
                    }
                    float outL = l * dg + bl, outR = r * dg + br;
                    if (limit) limiter.process (outL, outR);
                    else { outL = std::tanh (outL); outR = std::tanh (outR); }
                    L[i] = outL; R[i] = outR;
                }
            });
    }

private:
    //-------------------------------------------------------------------------------------------
    // Analysis (background thread)
    struct Analysis { std::vector<Frame> frames; int key = 9; bool minor = true; std::vector<double> kicks, onsets, hats; double bpm = 0, bpmConf = 0; };

    // A loop that is a whole number of bars long gives its own tempo (85-170 BPM).
    static double findLoopBpm (double secs)
    {
        if (secs < 1.0) return 0.0;
        for (int bars = 1; bars <= 64; bars *= 2)
        {
            const double b = 240.0 * bars / secs;
            if (b > 85.0 && b <= 170.0)
                return std::fabs (b - std::round (b)) < 0.06 ? std::round (b) : 0.0;
        }
        return 0.0;
    }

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

        // Harmonic / percussive split: keep the sustained (harmonic) part for pitch.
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
            // bass candidates: fundamental must be present; harmonics add confidence
            for (int mm = kBassLo; mm <= kBassHi; ++mm)
            {
                const double f0 = dsp::mtof (mm);
                const float v = at (f0) + 0.5f * at (2 * f0) + 0.33f * at (3 * f0) - 0.4f * at (f0 * 0.5);
                fm.bassS[(size_t) (mm - kBassLo)] = std::max (0.0f, v);
                fm.bassF[(size_t) (mm - kBassLo)] = at (f0);
                if (mm <= 57) keyChroma[(size_t) (mm % 12)] += 0.5 * std::max (0.0f, v) / 25.0;
            }
            // chroma from the mid range (chords / melody)
            for (int mm = 48; mm <= 84; ++mm)
            {
                const double f0 = dsp::mtof (mm);
                const float v = at (f0) + 0.4f * at (2 * f0) + 0.2f * at (3 * f0);
                fm.chroma[(size_t) (mm % 12)] += v;
                keyChroma[(size_t) (mm % 12)] += v;
                fm.mid += at (f0);
            }
            for (int k = kb0; k <= kb1 && k < K; ++k) lowPerc[(size_t) f] += Pm[(size_t) f * K + k];
            out.frames.push_back (fm);
        }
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
        // hats (above 6 kHz) and the tempo, from onset strength in 5.8 ms steps
        {
            const int hs = 256; const double fps = rate / hs;
            dsp::Biquad h1, h2, l1, l2; h1.highpass (6000.0, 0.707, rate); h2.highpass (6000.0, 0.707, rate);
            l1.lowpass (180.0, 0.707, rate); l2.lowpass (180.0, 0.707, rate);
            std::vector<float> eh, el, ef; double ah = 0, al = 0, af = 0; int c = 0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const float v = x[i], hv = h2.process (h1.process (v)), lv = l2.process (l1.process (v));
                ah += hv * hv; al += lv * lv; af += v * v;
                if (++c == hs)
                {
                    eh.push_back ((float) std::log (1e-10 + ah / hs)); el.push_back ((float) std::log (1e-10 + al / hs)); ef.push_back ((float) std::log (1e-10 + af / hs));
                    ah = al = af = 0; c = 0;
                }
            }
            const size_t E = eh.size();
            std::vector<float> fh (E, 0.0f), on (E, 0.0f);
            float mxh = 1e-9f;
            for (size_t i = 2; i < E; ++i)
            {
                const bool highLoud = eh[i] - ef[i] > -4.6f && ef[i] > -18.0f;      // highs are >1% of the energy
                fh[i] = highLoud ? std::max (0.0f, eh[i] - eh[i - 2]) : 0.0f;
                mxh = std::max (mxh, fh[i]);
                on[i] = fh[i] + std::max (0.0f, el[i] - el[i - 2]) + 0.5f * std::max (0.0f, ef[i] - ef[i - 2]);
            }
            double last = -1;
            for (size_t i = 1; i + 1 < E; ++i)
                if (fh[i] > 0.35f * mxh && mxh > 1.0f && fh[i] >= fh[i - 1] && fh[i] > fh[i + 1])
                {
                    const double tt = (double) (i - 1) * hs / rate;
                    if (tt - last > 0.04) { out.hats.push_back (tt); last = tt; }
                }
            // tempo: autocorrelation of the (locally detrended) onset strength
            std::vector<double> o (E, 0.0);
            for (size_t i = 0; i < E; ++i)
            {
                double m = 0; int k = 0;
                for (size_t j = i >= 12 ? i - 12 : 0; j <= std::min (E - 1, i + 12); ++j) { m += on[j]; ++k; }
                o[i] = std::max (0.0, on[i] - m / std::max (1, k));
            }
            {   // soften: hits rarely land exactly on a 5.8 ms step
                std::vector<double> sm (E, 0.0);
                for (size_t i = 0; i < E; ++i)
                    for (int k = -2; k <= 2; ++k)
                    {
                        const long j = (long) i + k;
                        if (j >= 0 && j < (long) E) sm[i] += o[(size_t) j] * (3 - std::abs (k)) / 9.0;
                    }
                o.swap (sm);
            }
            std::vector<double> cache;
            auto acInt = [&] (size_t L)
            {
                if (L >= E) return 0.0;
                if (cache.size() <= L) cache.resize (L + 1, -1.0);
                if (cache[L] < 0) { double sum = 0; for (size_t i = 0; i + L < E; ++i) sum += o[i] * o[i + L]; cache[L] = sum / (double) (E - L); }
                return cache[L];
            };
            auto ac = [&] (double L) { const size_t a = (size_t) L; const double f = L - (double) a; return acInt (a) * (1 - f) + acInt (a + 1) * f; };
            double bestB = 0, bestS = -1, sum = 0; int n = 0;
            if (E > (size_t) (fps * 4))
            {
                for (double b = 60.0; b <= 200.0; b += 0.25)
                {
                    const double L = 60.0 * fps / b;
                    const double lg = std::log2 (b / 120.0);
                    const double sc = (ac (L) + 0.5 * ac (2 * L) + 0.5 * ac (4 * L)) * std::exp (-0.5 * lg * lg / (0.7 * 0.7));
                    sum += sc; ++n;
                    if (sc > bestS) { bestS = sc; bestB = b; }
                }
                // no drums to say otherwise: slow pulses (chord changes) are usually half-time, so prefer the double
                if (bestB < 85.0 && out.hats.size() < 8)
                {
                    const double L2 = 60.0 * fps / (bestB * 2.0);
                    const double s2 = ac (L2) + 0.5 * ac (2 * L2) + 0.5 * ac (4 * L2);
                    (void) s2; bestB *= 2.0;
                }
                // fix double / half time from how busy the drums are at that tempo
                {
                    const double beatsAt = (double) x.size() / rate * bestB / 60.0;
                    const double hatsPerBeat = out.hats.size() / std::max (1.0, beatsAt);
                    const double hitsPerBeat = (out.hats.size() + out.kicks.size()) / std::max (1.0, beatsAt);
                    if (bestB < 90.0 && hatsPerBeat >= 3.0 && bestB * 2.0 <= 200.0) bestB *= 2.0;
                    else if (bestB > 110.0 && out.hats.size() >= 8 && hitsPerBeat < 1.0) bestB *= 0.5;
                }
                // refine on longer spans (4 and 8 beats)
                double refB = bestB, refS = -1;
                for (double b = bestB - 1.0; b <= bestB + 1.0; b += 0.02)
                {
                    const double L = 60.0 * fps / b;
                    const double sc = ac (L) + ac (4 * L) + ac (8 * L);
                    if (sc > refS) { refS = sc; refB = b; }
                }
                out.bpm = std::fabs (refB - std::round (refB)) < 0.35 ? std::round (refB) : std::round (refB * 10.0) / 10.0;
                out.bpmConf = n > 0 && sum > 0 ? bestS / (sum / n) : 0.0;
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
    int upi (int i) const { return (int) std::lround (uiParams[(size_t) i].load()); }

    // Per-frame bass evidence limited to the LOW-PASS band (re-done only when that knob moves).
    void deriveLocked (float lowpass)
    {
        if (std::fabs (lowpass - derivedLp) < 0.5f && dBass.size() == frames.size()) return;
        derivedLp = lowpass;
        const size_t F = frames.size();
        dBass.assign (F, {}); dBassE.assign (F, 0.0f); dOnset.assign (F, 0.0f);
        for (size_t i = 0; i < F; ++i)
            for (int mm = kBassLo; mm <= kBassHi; ++mm)
            {
                if (mm > kBassLo + 2 && dsp::mtof (mm) > lowpass) break;     // always keep the lowest few
                auto& slot = dBass[i][(size_t) (mm % 12)];
                slot = std::max (slot, frames[i].bassS[(size_t) (mm - kBassLo)]);
                dBassE[i] += frames[i].bassF[(size_t) (mm - kBassLo)];
            }
        for (size_t i = 1; i < F; ++i) dOnset[i] = std::max (0.0f, dBassE[i] - dBassE[i - 1]);
    }

    // Viterbi over 12 pitch classes + silence. Returns a state per frame (12 = silence);
    // agree[i] says whether that frame's own evidence picked the same note.
    std::vector<int> trackLocked (bool chords, float sens, bool lock, int keyPc, const int* sc, std::vector<char>& agree) const
    {
        const size_t F = frames.size();
        std::vector<int> path (F, 12);
        agree.assign (F, 1);
        if (F == 0) return path;
        float maxBass = 1e-9f, maxE = 1e-9f;
        for (size_t i = 0; i < F; ++i) { maxBass = std::max (maxBass, dBassE[i]); maxE = std::max (maxE, frames[i].mid + dBassE[i]); }
        auto inKey = [&] (int pc) { const int r = ((pc - keyPc) % 12 + 12) % 12; for (int i = 0; i < 7; ++i) if (sc[i] == r) return true; return false; };

        std::vector<std::array<float, 13>> em (F);
        for (size_t i = 0; i < F; ++i)
        {
            const auto& f = frames[i];
            const auto& bass = dBass[i];
            const float bassE = dBassE[i], energy = f.mid + bassE;
            float bmax = 1e-9f; for (float v : bass) bmax = std::max (bmax, v);
            const float mid = std::max (1e-6f, f.mid);
            const float global = dsp::clampf (bassE / (0.3f * maxBass), 0.0f, 1.0f);
            const float presence = chords ? std::min (global, dsp::clampf ((bassE / mid - 0.08f) / 0.25f, 0.0f, 1.0f)) : global;
            std::array<float, 12> ch {};
            float cmean = 0; for (float v : f.chroma) cmean += v; cmean /= 12.0f;
            float cmax = -1e9f, cmin = 1e9f;
            for (int r = 0; r < 12; ++r)
            {
                auto c = [&] (int iv) { return f.chroma[(size_t) ((r + iv) % 12)] - cmean; };
                const float maj = c (0) + c (4) + c (7), mnr = c (0) + c (3) + c (7);
                float others = 0; for (int iv : { 1, 2, 5, 6, 8, 9, 10, 11 }) others += c (iv);
                ch[(size_t) r] = std::max (maj, mnr) - 0.25f * others + 0.15f * c (0);
                cmax = std::max (cmax, ch[(size_t) r]); cmin = std::min (cmin, ch[(size_t) r]);
            }
            const float silence = 1.0f - dsp::clampf (energy / ((0.10f - sens * 0.08f) * maxE), 0.0f, 1.0f);
            for (int r = 0; r < 12; ++r)
            {
                const float b = bass[(size_t) r] / bmax * presence;
                const float c = (ch[(size_t) r] - cmin) / std::max (1e-6f, cmax - cmin);
                float s = chords ? (1.3f * b + (1.15f - 0.6f * presence) * c) : (1.5f * b + 0.05f * c);
                if (lock && ! inKey (r)) s -= 0.35f;
                em[i][(size_t) r] = s * (1.0f - silence);
            }
            em[i][12] = silence * 1.6f;
        }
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
        // does each frame on its own agree with the smoothed choice? (clear runner-up = no)
        for (size_t i = 0; i < F; ++i)
        {
            const int st = path[i]; if (st == 12) continue;
            float other = -1e9f; for (int r = 0; r < 12; ++r) if (r != st) other = std::max (other, em[i][(size_t) r]);
            agree[i] = em[i][(size_t) st] >= other * 0.97f ? 1 : 0;
        }
        return path;
    }

    // A whole-bar length only counts as a loop if the beat in the audio doesn't disagree.
    bool loopAgrees() const
    {
        if (audioBpm <= 0 || audioBpmConf <= kAudioBpmConf) return true;
        for (double f : { 1.0, 2.0, 0.5 })
            if (std::fabs (loopBpm - audioBpm * f) <= 0.008 * loopBpm) return true;
        return false;
    }

    void pushUndoLocked()
    {
        undoStack.push_back (baseNotes);
        if (undoStack.size() > 40) undoStack.erase (undoStack.begin());
    }

    // Fold a pitch class into the 808 range, then move it by the octave setting.
    int placePitch (int pc) const
    {
        const int lo = upi (RANGE_LO), hi = std::max (lo, upi (RANGE_HI));
        int p = lo + ((pc - lo) % 12 + 12) % 12;
        if (p > hi && p - 12 >= lo - 11) p -= 12;
        return std::clamp (p + 12 * upi (OCTAVE), 0, 127);
    }

    // m held
    void redetectLocked()
    {
        if (frames.empty()) return;
        const int tempoMode = std::clamp (upi (TEMPO_SRC), 0, 2);
        // effective tempo of the sample
        double bpm; std::string src;
        if (tempoMode == 2) { bpm = up (BPM); src = "SET"; }
        else if (tempoMode == 0 && fileBpm > 0) { bpm = fileBpm; src = "FILE"; }
        else if (tempoMode == 0 && loopBpm > 0 && loopAgrees()) { bpm = loopBpm; src = "LOOP"; }
        else if (tempoMode == 0 && audioBpm > 0 && audioBpmConf > kAudioBpmConf) { bpm = audioBpm; src = "AUDIO"; }
        else { bpm = hostBpm.load(); src = "SONG"; }
        bpm = std::clamp (bpm, 40.0, 300.0);

        double h = bpm * 7.0 + 0.5;
        for (int i : { TEMPO_SRC, BPM, KEY, SCALE, STYLE, GRID, OCTAVE, SENS, MINLEN, LOCK, LOWPASS, RANGE_LO, RANGE_HI }) h = h * 1.618 + up (i) * (i + 3);
        tempoSource = src;
        if (h == lastHash && ! detectedNotes.empty()) return;
        lastHash = h;

        const double spb = 60.0 / bpm;
        const float sens = up (SENS);
        const double grid = kGrid[std::clamp (upi (GRID), 0, 4)];
        const double minLen = std::max (0.0f, up (MINLEN)) / 1000.0 / spb;     // ms -> beats
        const bool chords = upi (STYLE) == 0, lock = up (LOCK) > 0.5f;
        const int keySel = upi (KEY);
        const int keyPc = keySel == 0 ? detectedKey : keySel - 1;
        const bool minor = keySel == 0 ? detectedMinor : upi (SCALE) == 0;
        const int* sc = minor ? kMinor : kMajor;

        deriveLocked (up (LOWPASS));
        std::vector<char> agree;
        const auto path = trackLocked (chords, sens, lock, keyPc, sc, agree);
        float maxOn = 1e-9f; for (float o : dOnset) maxOn = std::max (maxOn, o);
        struct Raw { int pc; double s, e; size_t f0, f1; };
        std::vector<Raw> raw;
        int cur = 12; double curS = 0; size_t curF = 0;
        for (size_t i = 0; i < frames.size(); ++i)
        {
            const int st = path[i]; const double t = frames[i].t;
            const bool hit = ! chords && dOnset[i] > (0.45f - 0.3f * sens) * maxOn && t - curS > spb * 0.2;
            if (st != cur || (hit && st != 12))
            {
                if (cur != 12) raw.push_back ({ cur, curS, t, curF, i });
                cur = st; curS = t; curF = i;
            }
        }
        if (cur != 12) raw.push_back ({ cur, curS, frames.back().t + 0.05, curF, frames.size() });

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

        std::vector<Note> outN;
        for (auto& rn : raw)
        {
            double s = rn.s / spb, e = rn.e / spb;
            if (grid > 0) { s = std::round (s / grid) * grid; e = std::max (s + grid, std::round (e / grid) * grid); }
            Note nn; nn.start = std::max (0.0, s); nn.len = e - nn.start; nn.pitch = placePitch (rn.pc);
            // confidence + chord name over the segment
            int ag = 0, tot = 0; std::array<float, 12> chroma {};
            for (size_t f = rn.f0; f < rn.f1 && f < frames.size(); ++f)
            {
                ++tot; ag += agree[f];
                for (int k = 0; k < 12; ++k) chroma[(size_t) k] += frames[f].chroma[(size_t) k];
            }
            nn.conf = tot > 0 ? (float) ag / (float) tot : 0.0f;
            nn.chord = chordName (chroma, rn.pc);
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
            {
                auto& j = joined.back();
                const double newLen = nn.start + nn.len - j.start;
                j.conf = (float) ((j.conf * j.len + nn.conf * nn.len) / std::max (1e-6, j.len + nn.len));
                j.len = newLen;
            }
            else joined.push_back (nn);
        }
        const double holdGap = chords ? 1.01 : 0.51;
        for (size_t i = 0; i + 1 < joined.size(); ++i) if (joined[i + 1].start - (joined[i].start + joined[i].len) < holdGap) joined[i].len = joined[i + 1].start - joined[i].start;
        for (auto& nn : joined)
        {
            nn.vel = std::fmod (nn.start, 4.0) < 1e-6 ? 1.0f : 0.85f;
            nn.check = nn.conf < 0.6f;
        }

        if (custom && ! baseNotes.empty()) pushUndoLocked();
        detectedNotes = joined; keyPcUsed = keyPc; minorUsed = minor;
        baseNotes = joined; bpmUsed = bpm; rolls = 0; custom = false;
        if (hasPending) { baseNotes = pending; pending.clear(); hasPending = false; custom = true; }
        kickBeats.clear(); for (double k : kickTimes) kickBeats.push_back (k / spb);
        loopBeatsUi = std::max (4.0, std::ceil (sampleSeconds / spb / 4.0 - 0.01) * 4.0);
        detectGenreLocked (bpm);
        makeIdeasLocked(); ideaGroove = grooveLocked();
        publishLocked();
    }

    // Genre from the drums + tempo (a best guess; the user can override it).
    void detectGenreLocked (double bpm)
    {
        const double spb = 60.0 / bpm;
        const double beats = std::max (1.0, sampleSeconds / spb);
        double b = bpm; if (b < 100.0) b *= 2.0;                      // half-time feels count double
        const double hatsPerBeat = (double) hatTimes.size() / beats;
        int fast = 0, trip = 0, offs = 0, swingHits = 0, straightHits = 0;
        for (size_t i = 1; i < hatTimes.size(); ++i)
        {
            const double d = (hatTimes[i] - hatTimes[i - 1]) / spb;   // in beats
            if (d < 0.2) ++fast;
            if (std::fabs (d - 1.0 / 3.0) < 0.05 || std::fabs (d - 1.0 / 6.0) < 0.03 || std::fabs (d - 2.0 / 3.0) < 0.05) ++trip;
        }
        for (double h : hatTimes)
        {
            const double ph = std::fmod (h / spb, 1.0);
            if (ph > 0.4 && ph < 0.75) { ++offs; if (ph > 0.56) ++swingHits; else ++straightHits; }
        }
        int kickOff = 0; for (double k : kickTimes) { const double ph = std::fmod (k / spb, 1.0); if (ph > 0.15 && ph < 0.85) ++kickOff; }
        const bool drums = hatTimes.size() + kickTimes.size() > beats * 0.5;
        const double hn = std::max<size_t> (1, hatTimes.size() - 1);
        const double fastF = fast / hn, tripF = trip / hn;
        const double swing = offs > 3 ? (double) swingHits / offs : 0.0;
        const double kickSync = kickTimes.empty() ? 0.0 : (double) kickOff / kickTimes.size();

        std::array<double, 6> s {};   // TRAP, DRILL, MEMPHIS, RNB, BOOMBAP, LOFI
        auto inR = [] (double v, double lo, double hi) { return v >= lo && v <= hi ? 1.0 : 0.0; };
        if (drums)
        {
            s[0] = 1.2 * inR (b, 125, 180) + 1.5 * std::min (1.0, hatsPerBeat / 3.5) + 1.2 * fastF;
            s[1] = 1.4 * inR (b, 128, 156) + 2.2 * tripF + 0.8 * kickSync - 0.6 * fastF * (tripF < 0.15);
            s[2] = 1.0 * inR (b, 125, 170) + 1.0 * inR (hatsPerBeat, 1.5, 2.6) + (minorUsed ? 0.5 : 0.0) + 0.5 * kickSync;
            s[3] = 1.4 * inR (bpm, 55, 110) + 1.0 * inR (hatsPerBeat, 0.0, 2.2) + (minorUsed ? 0.0 : 0.4) - 0.5 * fastF;
            s[4] = 1.4 * inR (bpm, 82, 100) + 1.0 * inR (hatsPerBeat, 1.5, 2.6) + 1.5 * swing;
            s[5] = 1.2 * inR (bpm, 60, 92) + 1.6 * swing + 0.6 * inR (hatsPerBeat, 0.0, 2.2);
        }
        else
        {
            s[0] = 1.0 * inR (b, 125, 180);
            s[3] = 1.0 * inR (bpm, 55, 110) + (minorUsed ? 0.0 : 0.3);
            s[4] = 0.8 * inR (bpm, 85, 100);
            s[5] = 0.6 * inR (bpm, 60, 92);
        }
        int best = 0; for (int i = 1; i < 6; ++i) if (s[(size_t) i] > s[(size_t) best]) best = i;
        double second = -1e9; for (int i = 0; i < 6; ++i) if (i != best) second = std::max (second, s[(size_t) i]);
        detectedGenre = best;
        genreSure = drums && s[(size_t) best] - second > 0.35;
    }

    int grooveLocked() const { const int g = upi (GROOVE); return g <= 0 ? detectedGenre : std::clamp (g - 1, 0, 5); }

    // One 808 pattern over the detected roots. flavor: 0 groove, 1 hold, 2 bounce (kick),
    // 3 slides, 4 melodic (chord tones), 5 rolls. -1 = random mix (REROLL).
    std::vector<Note> makePatternLocked (int flavor, dsp::Rng& rng) const
    {
        const int groove = grooveLocked();
        const bool haveKicks = kickBeats.size() >= 2;
        const bool followKick = flavor == 2 ? haveKicks : (flavor < 0 && up (FOLLOWKICK) > 0.5f && haveKicks);

        static const std::vector<std::vector<double>> trap {
            { 0, 2.5 }, { 0, 1.5, 2.5 }, { 0, 0.75, 1.5, 3 }, { 0, 2, 2.75, 3.5 }, { 0, 1.5, 3, 3.5 }, { 0, 0.75, 2, 3.25 },
            { 0, 3, 3.5 }, { 0, 1, 2.5, 3.5 }, { 0, 0.5, 1.5, 2.5, 3 }, { 0, 2, 3, 3.25, 3.5 }, { 0, 1.75, 2.5 }, { 0, 0.75, 1.5, 2.25, 3 } };
        static const std::vector<std::vector<double>> drill {
            { 0, 0.75, 1.5, 2.5 }, { 0, 1.25, 2, 3.5 }, { 0, 0.75, 2.25, 3 }, { 0, 1.5, 2.25, 3.25 }, { 0, 0.5, 1.75, 2.5, 3.5 }, { 0, 1, 1.75, 3 } };
        static const std::vector<std::vector<double>> memphis {
            { 0, 0.75, 1.5, 2, 2.75, 3.5 }, { 0, 0.5, 1.5, 2, 3 }, { 0, 0.75, 1.5, 2.5, 3.25 }, { 0, 1, 1.5, 2.5, 3, 3.5 }, { 0, 0.75, 2, 2.75, 3.5 } };
        static const std::vector<std::vector<double>> rnb {
            { 0, 2 }, { 0, 2.5 }, { 0, 1.5, 3 }, { 0, 3 }, { 0, 2, 3.5 }, { 0 } };
        static const std::vector<std::vector<double>> boombap {
            { 0, 1.75, 2.5 }, { 0, 0.75, 2.5, 3.25 }, { 0, 2.5, 3.5 }, { 0, 1.5, 2.75 }, { 0, 2, 2.75 }, { 0, 0.75, 2.5 } };
        static const std::vector<std::vector<double>> lofi {
            { 0, 2 }, { 0, 2.75 }, { 0, 1.5, 3 }, { 0, 3.5 }, { 0 }, { 0, 2.5 } };
        static const std::vector<std::vector<double>> hold { { 0 }, { 0, 2 }, { 0 } };
        const auto& bank = flavor == 1 ? hold
                         : groove == 1 ? drill : groove == 2 ? memphis : groove == 3 ? rnb : groove == 4 ? boombap : groove == 5 ? lofi : trap;

        const int* sc = minorUsed ? kMinor : kMajor;
        auto scaleStep = [&] (int pitch, int steps)
        {
            const int rel = ((pitch - keyPcUsed) % 12 + 12) % 12; int idx = 0;
            for (int i = 0; i < 7; ++i) if (sc[i] == rel) idx = i;
            const int t = idx + steps, oct = (int) std::floor (t / 7.0);
            return pitch - rel + sc[((t % 7) + 7) % 7] + 12 * oct;
        };
        float octP = 0.1f + rng.uni() * 0.2f, fifthP = rng.uni() * 0.2f, approachP = 0.2f + rng.uni() * 0.4f, rollP = rng.uni() * 0.3f, slideP = 0.4f;
        double noteLen = 0.5, swing = 0.0;
        if (groove == 1) { slideP = 0.55f; octP = 0.25f; rollP *= 0.5f; noteLen = 0.75; }
        if (groove == 2) { slideP = 0.05f; octP = 0.35f; rollP = 0.05f; noteLen = 0.375; }
        if (groove == 3) { slideP = 0.35f; octP = 0.05f; rollP = 0.0f; fifthP = 0.15f; approachP = 0.7f; noteLen = 1.5; }
        if (groove == 4) { slideP = 0.1f; octP = 0.15f; rollP = 0.0f; fifthP = 0.2f; noteLen = 0.75; swing = 0.06; }
        if (groove == 5) { slideP = 0.25f; octP = 0.05f; rollP = 0.0f; fifthP = 0.1f; approachP = 0.5f; noteLen = 1.5; swing = 0.08; }
        float melodicP = 0.0f;
        switch (flavor)
        {
            case 1: octP = 0.0f; fifthP = 0.0f; rollP = 0.0f; approachP = 0.35f; noteLen = 4.0; break;           // hold
            case 2: rollP *= 0.5f; break;                                                                         // bounce
            case 3: slideP = 0.9f; octP = 0.45f; rollP = 0.0f; approachP = 0.8f; break;                           // slides
            case 4: melodicP = 0.75f; octP = 0.1f; fifthP = 0.0f; rollP = 0.0f; slideP = 0.5f; approachP = 0.6f; break; // melodic
            case 5: rollP = 0.75f; octP = 0.2f; break;                                                            // rolls
            default: break;
        }

        std::vector<Note> out;
        for (size_t ni = 0; ni < detectedNotes.size(); ++ni)
        {
            const auto& n = detectedNotes[ni]; const double end = n.start + n.len;
            const bool chordMinor = ! n.chord.empty() && n.chord.back() == 'm';
            for (double bar = std::floor (n.start / 4.0) * 4.0; bar < end; bar += 4.0)
            {
                std::vector<double> hits;
                if (followKick && (flavor == 2 || rng.uni() < 0.75f))
                {
                    for (double k : kickBeats)
                    {
                        const double kb = std::round (std::fmod (k, loopBeatsUi) * 4.0) / 4.0;
                        if (kb >= bar && kb < bar + 4.0) hits.push_back (kb - bar);
                    }
                    if (hits.empty() || hits.front() > 0.01) hits.insert (hits.begin(), 0.0);
                    const auto& rh = bank[(size_t) rng.range (0, (int) bank.size() - 1)];
                    for (double x : rh) if (rng.uni() < (flavor == 2 ? 0.1f : 0.25f)) hits.push_back (x);
                    std::sort (hits.begin(), hits.end()); hits.erase (std::unique (hits.begin(), hits.end()), hits.end());
                }
                else hits = bank[(size_t) rng.range (0, (int) bank.size() - 1)];

                int walk = 0;
                for (size_t k = 0; k < hits.size(); ++k)
                {
                    double st = bar + hits[k];
                    if (st < n.start - 1e-6 || st >= end - 1e-6) continue;
                    if (swing > 0 && std::fabs (std::fmod (hits[k], 0.5) - 0.25) < 1e-6) st += swing;
                    Note nn; nn.start = st; nn.len = noteLen; nn.pitch = n.pitch;
                    nn.vel = (std::fmod (hits[k], 4.0) < 1e-6) ? 1.0f : 0.72f + rng.uni() * 0.2f;
                    if (k > 0 && rng.uni() < melodicP)
                    {
                        // walk the chord: root, 3rd, 5th, octave (and the 7th now and then)
                        static const int upWalk[5] = { 0, 1, 2, 3, 4 };
                        walk = std::min (4, walk + 1 + (rng.uni() < 0.3f ? 1 : 0));
                        const int third = chordMinor ? 3 : 4;
                        const int tones[5] = { 0, third, 7, 12, rng.uni() < 0.5f ? 10 : 7 };
                        const int pick = tones[upWalk[walk]];
                        nn.pitch = n.pitch + (pick == 10 ? scaleStep (n.pitch, 6) - n.pitch : pick);
                        nn.slide = rng.uni() < slideP;
                    }
                    else if (k > 0 && rng.uni() < octP) { nn.pitch += 12; nn.slide = rng.uni() < slideP; }
                    else if (k > 0 && rng.uni() < fifthP) nn.pitch = scaleStep (n.pitch, 4);
                    else if (k > 0 && (groove == 1 || flavor == 3) && rng.uni() < 0.3f) { nn.pitch = scaleStep (n.pitch, rng.uni() < 0.5f ? 2 : -1); nn.slide = true; }
                    out.push_back (nn);
                    if (rng.uni() < rollP && st + 0.75 < end)
                    {
                        const double step = (groove == 0 || flavor == 5) && rng.uni() < 0.5f ? 1.0 / 6.0 : 0.125;
                        const int count = flavor == 5 ? 3 : 2;
                        for (int q = 1; q <= count; ++q) { Note rr = nn; rr.start = st + 0.25 + step * (q - 1); rr.len = step; rr.vel = 0.62f; rr.slide = false; out.push_back (rr); }
                    }
                }
            }
            if (ni + 1 < detectedNotes.size() && rng.uni() < approachP && end - 0.5 >= n.start + 0.5)
            {
                const bool longA = groove == 3 || groove == 5;
                Note a; a.start = end - (longA ? 1.0 : 0.5); a.len = longA ? 1.0 : 0.5;
                a.pitch = scaleStep (detectedNotes[ni + 1].pitch, rng.uni() < 0.5f ? -1 : 1); a.vel = 0.75f;
                a.slide = longA || groove == 1 || flavor == 3;
                out.push_back (a);
            }
        }
        std::sort (out.begin(), out.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        std::vector<Note> clean;
        for (auto& nn : out) { if (! clean.empty() && std::fabs (clean.back().start - nn.start) < 1e-6) clean.pop_back(); clean.push_back (nn); }
        const int lo = upi (RANGE_LO) + 12 * upi (OCTAVE), hi = std::max (upi (RANGE_LO), upi (RANGE_HI)) + 12 * upi (OCTAVE);
        for (size_t i = 0; i < clean.size(); ++i)
        {
            const double gap = i + 1 < clean.size() ? clean[i + 1].start - clean[i].start : 2.0;
            const double maxLen = flavor == 1 ? 4.0 : 2.0;
            clean[i].len = clean[i].len < 0.2 ? clean[i].len : std::max (0.125, std::min (maxLen, std::max (clean[i].len, gap)));
            if (i + 1 < clean.size()) clean[i].len = std::min (clean[i].len, gap);
            clean[i].pitch = std::clamp (clean[i].pitch, lo - 2, hi + 12);
        }
        return clean;
    }

    // REROLL: a new pattern each press, in a random flavour.
    void rerollLocked()
    {
        if (detectedNotes.empty()) return;
        ++rolls;
        dsp::Rng rng ((uint32_t) (std::chrono::steady_clock::now().time_since_epoch().count() ^ (rolls * 2654435761u)));
        const int flavors[6] = { 0, 0, 2, 3, 4, 5 };
        baseNotes = makePatternLocked (flavors[rng.range (0, 5)], rng);
        activeIdea = -1;
        custom = true;
        publishLocked();
    }

    // 808 IDEAS: six different 808 melodies that fit the song.
    void makeIdeasLocked()
    {
        ideas.clear();
        if (detectedNotes.empty()) return;
        ++ideaRound;
        dsp::Rng rng ((uint32_t) (std::chrono::steady_clock::now().time_since_epoch().count() ^ (ideaRound * 2246822519u)));
        for (int f = 0; f < 6; ++f) ideas.push_back (makePatternLocked (f, rng));
        activeIdea = -1;
    }

    void publishLocked()
    {
        finalNotes.clear();
        for (const auto& n : baseNotes) if (n.len > 1e-4) finalNotes.push_back (n);
        std::sort (finalNotes.begin(), finalNotes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        bpmUsedAudio = bpmUsed;
        dirty = true;
    }

    double sr = 44100;
    dsp::SampleHolder holder;
    mutable std::mutex m;
    std::vector<Frame> frames;
    std::vector<std::array<float, 12>> dBass;
    std::vector<float> dBassE, dOnset;
    float derivedLp = -1.0f;
    std::vector<double> kickTimes, kickBeats, onsetTimes;
    std::vector<Note> baseNotes, finalNotes, playNotes, detectedNotes, pending;
    std::vector<std::vector<Note>> undoStack, ideas;
    std::vector<double> hatTimes;
    double audioBpm = 0, audioBpmConf = 0;
    int detectedGenre = 0, activeIdea = -1, ideaGroove = -1; bool genreSure = false; uint32_t ideaRound = 0;
    bool hasPending = false, custom = false, hasSample = false;
    int keyPcUsed = 9, rolls = 0; bool minorUsed = true;
    int detectedKey = 9; bool detectedMinor = true;
    double sampleSeconds = 0, bpmUsed = 120, lastHash = 0, loopBeatsUi = 16, loopBeats = 16, fileBpm = 0, loopBpm = 0, previewBeat = 0;
    std::string tempoSource = "SONG";
    std::atomic<double> bpmUsedAudio { 120.0 }, playBeat { -1.0 }, hostBpm { 120.0 };
    std::atomic<bool> previewOn { false };
    std::array<std::atomic<float>, NUM> uiParams {};
    bool dirty = false;
    Bass808 bass;
    std::array<Bass808, 1> keys;
    Limiter limiter;
    dsp::Biquad toneLP, toneShelf;
    dsp::FDNReverb fxVerb;
    dsp::Chorus fxChorus;
    dsp::DelayLine fxDL, fxDR;
    dsp::OnePole fxDLP, fxDRP;
    dsp::LFO fxLfo;
    std::array<float, 4> apl {}, apr {}, apyl {}, apyr {};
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
    d.dropHint = "Drag in a melody or sample (or click LOAD)";
    d.accent = 0xfff0c766; d.accent2 = 0xffb9852a; d.background = 0xff121114;
    d.visual = Visual::NoteRoll;
    d.actions = { "REROLL", "ORIGINAL" };
    d.canExportMidi = true;
    std::vector<std::string> keys { "Auto-detect" }; for (auto* k : kNames) keys.push_back (k);
    d.params.resize (NUM);
    d.params[TEMPO_SRC]  = choice ("temposrc", "Sample Tempo", { "Auto (file name / loop / audio)", "Same as song", "Set manually" }, 0);
    d.params[BPM]        = flt ("bpm", "Sample BPM", 40.0f, 240.0f, 140.0f, "bpm");
    d.params[KEY]        = choice ("key", "Key", keys, 0);
    d.params[SCALE]      = choice ("scale", "Scale", { "Minor", "Major" }, 0);
    d.params[STYLE]      = choice ("style", "Export", { "Root Notes", "Bass Line" }, 0);
    d.params[GRID]       = choice ("grid", "Quantize", { "Off", "1/16", "1/8", "1/4", "Bar" }, 2);
    d.params[OCTAVE]     = integer ("octave", "Octave", -3, 3, 0);
    d.params[SENS]       = pct ("sens", "Sensitivity", 0.5f);
    d.params[MINLEN]     = flt ("minlen", "Min Length", 0.0f, 1000.0f, 200.0f, "ms");
    d.params[LOCK]       = toggle ("lock", "Lock To Key", true);
    d.params[LOWPASS]    = flt ("lowpass", "Low-Pass", 80.0f, 500.0f, 225.0f, "Hz", 200.0f);
    d.params[RANGE_LO]   = integer ("rangelo", "808 Range Low", 24, 96, 57);
    d.params[RANGE_HI]   = integer ("rangehi", "808 Range High", 24, 96, 72);
    d.params[NOTENAMES]  = choice ("notenames", "Note Names", { "FL Studio (C5)", "Standard (C4)", "Ableton (C3)" }, 0);
    d.params[SAMPLE_LVL] = pct ("samplelvl", "Sample Level", 0.6f);
    d.params[BASS_LVL]   = pct ("basslvl", "808 Level", 0.7f);
    d.params[DECAY]      = pct ("decay", "808 Decay", 0.3f);
    d.params[PUNCH]      = pct ("punch", "808 Punch", 0.5f);
    d.params[DRIVE]      = pct ("drive", "808 Drive", 0.25f);
    d.params[GLIDE]      = pct ("glide", "808 Glide", 0.0f);
    d.params[TYPE808]    = choice ("type", "808 Type", { "Clean Sub", "Hard", "Memphis", "Long Slide" }, 0);
    d.params[SUB]        = pct ("sub", "Sub Layer", 0.3f);
    d.params[CLICK]      = pct ("click", "Click", 0.2f);
    d.params[GROOVE]     = choice ("groove", "Style", { "Auto (genre)", "Trap", "Drill", "Memphis", "R&B", "Boom Bap", "Lo-fi" }, 0);
    d.params[FOLLOWKICK] = toggle ("followkick", "Follow Kick", true);
    d.params[DUCK]       = pct ("duck", "Duck Sample", 0.25f);
    d.params[LIMIT]      = toggle ("limit", "Limiter", true);
    d.params[ATTACK808]  = pct ("attack808", "808 Attack", 0.0f);
    d.params[TONE808]    = pct ("tone808", "808 Tone", 0.5f);
    d.params[SPACE808]   = pct ("space808", "808 Space", 0.0f);
    d.params[DELAY808]   = pct ("delay808", "808 Delay", 0.0f);
    d.params[DELAYTIME808] = choice ("delaytime808", "808 Delay Time", { "1/8", "1/8 dot", "1/4" }, 1);
    d.params[CHORUS808]  = pct ("chorus808", "808 Chorus", 0.0f);
    d.params[PHASER808]  = pct ("phaser808", "808 Phaser", 0.0f);
    d.presets = {
        { "Classic 808",     {} },
        { "Hard Trap 808",   { { "type", 1 }, { "punch", 0.8f }, { "drive", 0.55f }, { "decay", 0.45f }, { "click", 0.4f }, { "sub", 0.45f } } },
        { "Smooth Slides",   { { "type", 3 }, { "glide", 0.35f }, { "decay", 0.6f }, { "drive", 0.15f }, { "groove", 4 } } },
        { "Bass Line",       { { "style", 1 }, { "grid", 1 }, { "minlen", 120.0f } } },
        { "Deep Sub",        { { "octave", -1 }, { "drive", 0.05f }, { "punch", 0.3f }, { "sub", 0.7f }, { "click", 0.05f } } },
        { "Drill Slides",    { { "type", 1 }, { "groove", 2 }, { "glide", 0.3f }, { "drive", 0.45f }, { "decay", 0.55f } } },
        { "Memphis Bounce",  { { "type", 2 }, { "groove", 3 }, { "punch", 0.75f }, { "drive", 0.5f }, { "click", 0.35f } } },
    };
    d.makeEngine = [] { return std::make_unique<ScoutEngine>(); };
    return d;
}
} // namespace

const PluginDef& suite::getPluginDef() { static const PluginDef d = makeDef(); return d; }
