// NOVA ONE - arpeggiator and the One Note Engine (MIDI generators that run before the synth)
#pragma once
#include "Synth.h"

namespace nova
{
//==============================================================================
// shared musical helpers
inline const std::vector<int>& scaleSteps (int scaleIndex)
{
    static const std::vector<std::vector<int>> s {
        { 0, 2, 4, 5, 7, 9, 11 },  // Major
        { 0, 2, 3, 5, 7, 8, 10 },  // Minor
        { 0, 2, 3, 5, 7, 9, 10 },  // Dorian
        { 0, 1, 3, 5, 7, 8, 10 },  // Phrygian
        { 0, 2, 4, 6, 7, 9, 11 },  // Lydian
        { 0, 2, 4, 5, 7, 9, 10 },  // Mixolydian
        { 0, 2, 3, 5, 7, 8, 11 },  // Harmonic minor
        { 0, 3, 5, 7, 10 },        // Minor pentatonic
        { 0, 2, 4, 7, 9 } };       // Major pentatonic
    return s[(size_t) std::clamp (scaleIndex, 0, 8)];
}
inline int degreeToSemis (const std::vector<int>& sc, int deg)
{
    const int S = (int) sc.size();
    int oct = deg >= 0 ? deg / S : -((-deg + S - 1) / S);
    const int idx = deg - oct * S;
    return sc[(size_t) idx] + 12 * oct;
}
inline std::string noteName (int note)
{
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[((note % 12) + 12) % 12];
}

//==============================================================================
class Arpeggiator
{
public:
    struct Settings { bool on = false; int mode = 0; int div = 4; int octaves = 1; float gate = 0.6f; float swing = 0; bool latch = false; };

    void prepare (double s) { sr = s; reset(); }
    void reset() { held.clear(); latched.clear(); pending.clear(); clockBeats = 0; stepIndex = 0; lastStep = -1; running = false; rng.seedWith (99); }

    // returns events for the synth; `in` is consumed
    void process (const Settings& st, const std::vector<MidiEv>& in, std::vector<MidiEv>& out, int n, const Transport& tp)
    {
        out.clear();
        if (! st.on)
        {
            if (wasOn) { flushAll (out, 0); held.clear(); latched.clear(); running = false; }
            wasOn = false;
            out = in;
            return;
        }
        wasOn = true;
        const double beatsPerSample = tp.bpm / 60.0 / sr;
        const double stepLen = syncDivBeats (st.div);

        // gather note events (pass everything else straight through)
        for (const auto& e : in)
        {
            if (e.type == MidiEv::NoteOn && e.d2 > 0)
            {
                if (st.latch && physicallyHeld == 0) latched.clear();
                ++physicallyHeld;
                addNote (e.d1, e.d2);
                if (st.latch) addLatched (e.d1, e.d2);
                if (! running)
                {
                    running = true; stepIndex = 0; lastStep = -1;
                    // free clock: first step starts exactly at this note
                    startSample = e.offset; clockBeats = -(double) e.offset * beatsPerSample;
                }
            }
            else if (e.type == MidiEv::NoteOff || (e.type == MidiEv::NoteOn && e.d2 == 0))
            {
                physicallyHeld = std::max (0, physicallyHeld - 1);
                held.erase (std::remove_if (held.begin(), held.end(), [&] (const N& x) { return x.note == e.d1; }), held.end());
            }
            else out.push_back (e);
        }
        if (! st.latch) latched.clear();
        const auto& notes = st.latch ? latched : held;

        if (notes.empty())
        {
            // let pending note-offs finish, then stop
            emitPendingOffs (out, n, 1e18, beatsPerSample);
            if (pending.empty()) running = false;
            if (! running) { clockBeats += n * beatsPerSample; return; }
        }

        const bool hostSync = tp.playing;
        const double blockStart = hostSync ? tp.ppq : clockBeats;
        const double blockEnd = blockStart + n * beatsPerSample;

        // which steps start inside this block?
        long first = (long) std::floor (blockStart / stepLen) - 1;
        for (long k = first; ; ++k)
        {
            double t = k * stepLen;
            if (k % 2 != 0) t += st.swing * stepLen * 0.5;
            if (t >= blockEnd) break;
            if (t < blockStart || k == lastStep) continue;
            lastStep = k;
            const int off = std::clamp ((int) ((t - blockStart) / beatsPerSample), 0, n - 1);
            emitPendingOffs (out, n, t, beatsPerSample, blockStart);
            if (notes.empty()) continue;
            triggerStep (st, notes, out, off, t + stepLen * st.gate);
        }
        emitPendingOffs (out, n, blockEnd, beatsPerSample, blockStart);
        clockBeats += n * beatsPerSample;
        std::stable_sort (out.begin(), out.end(), [] (const MidiEv& a, const MidiEv& b) { return a.offset < b.offset; });
    }

private:
    struct N { int note, vel; };
    struct Pending { int note; double offBeat; };
    double sr = 44100, clockBeats = 0;
    std::vector<N> held, latched;
    std::vector<Pending> pending;
    int physicallyHeld = 0, startSample = 0;
    long stepIndex = 0, lastStep = -1;
    bool running = false, wasOn = false, goingUp = true;
    Rng rng;

    void addNote (int note, int vel) { for (auto& h : held) if (h.note == note) return; held.push_back ({ note, vel }); }
    void addLatched (int note, int vel) { for (auto& h : latched) if (h.note == note) return; latched.push_back ({ note, vel }); }

    void flushAll (std::vector<MidiEv>& out, int off)
    {
        for (auto& p : pending) out.push_back ({ off, MidiEv::NoteOff, p.note, 0 });
        pending.clear();
    }
    void emitPendingOffs (std::vector<MidiEv>& out, int n, double upto, double bps, double blockStart = 0)
    {
        for (size_t i = 0; i < pending.size();)
        {
            if (pending[i].offBeat <= upto)
            {
                const int off = std::clamp ((int) ((pending[i].offBeat - blockStart) / bps), 0, n - 1);
                out.push_back ({ upto > 1e17 ? 0 : off, MidiEv::NoteOff, pending[i].note, 0 });
                pending.erase (pending.begin() + (long) i);
            }
            else ++i;
        }
    }
    void triggerStep (const Settings& st, const std::vector<N>& notes, std::vector<MidiEv>& out, int off, double offBeat)
    {
        std::vector<N> seq = notes;
        if (st.mode != 5) std::sort (seq.begin(), seq.end(), [] (const N& a, const N& b) { return a.note < b.note; });
        std::vector<N> full;
        for (int o = 0; o < std::clamp (st.octaves, 1, 4); ++o) for (auto x : seq) { x.note += 12 * o; if (x.note <= 127) full.push_back (x); }
        if (full.empty()) return;
        auto play = [&] (const N& x)
        {
            // a repeated note needs its previous instance stopped first
            for (size_t i = 0; i < pending.size(); ++i) if (pending[i].note == x.note) { out.push_back ({ off, MidiEv::NoteOff, x.note, 0 }); pending.erase (pending.begin() + (long) i); break; }
            out.push_back ({ off, MidiEv::NoteOn, x.note, x.vel });
            pending.push_back ({ x.note, offBeat });
        };
        const int L = (int) full.size();
        switch (st.mode)
        {
            case 6: for (auto& x : full) play (x); break;                                 // chord
            case 4: play (full[(size_t) rng.range (L)]); break;                           // random
            case 1: play (full[(size_t) (L - 1 - (int) (stepIndex % L))]); break;          // down
            case 2: case 3:                                                              // up/down, down/up
            {
                const int cyc = std::max (1, 2 * L - 2);
                int k = (int) (stepIndex % cyc);
                int idx = k < L ? k : cyc - k;
                if (st.mode == 3) idx = L - 1 - idx;
                play (full[(size_t) std::clamp (idx, 0, L - 1)]);
                break;
            }
            default: play (full[(size_t) (stepIndex % L)]); break;                       // up / as played
        }
        ++stepIndex;
    }
};

//==============================================================================
struct PatNote { double start, len; int layer; int semis; float vel; };   // layer: 0 melody 1 chords 2 bass 3 counter

struct OneNoteSettings
{
    bool on = false;
    int mood = 0, scale = 0, bars = 2, octave = 0, speed = 1, seed = 1234;
    float density = 0.5f, variation = 0.5f, swing = 0;
    bool mute[4] {};
    bool sameGeneration (const OneNoteSettings& o) const
    {
        return mood == o.mood && scale == o.scale && bars == o.bars && octave == o.octave && seed == o.seed
            && std::fabs (density - o.density) < 1e-4f && std::fabs (variation - o.variation) < 1e-4f;
    }
};

// the melody generator (deterministic for a given setting + seed)
inline std::vector<PatNote> generateOneNotePattern (const OneNoteSettings& st, int* usedScale = nullptr)
{
    Rng r ((uint32_t) st.seed * 2654435761u + (uint32_t) st.mood * 97u + 17u);
    const int mood = std::clamp (st.mood, 0, 4);
    // --- scale
    static const std::vector<std::vector<int>> moodScales { { 2, 4, 7 }, { 2, 3 }, { 2, 3, 8 }, { 3, 1, 6 }, { 2, 7, 5 } }; // scaleNames index (1-based)
    int scaleSel = st.scale > 0 ? st.scale : r.pick (moodScales[(size_t) mood]);
    if (usedScale) *usedScale = scaleSel;
    const int scaleIdx = scaleSel - 1;                     // into scaleSteps
    const bool pent = scaleIdx >= 7;
    const auto& melSc = scaleSteps (scaleIdx);
    const auto& harmSc = scaleSteps (pent ? (scaleIdx == 7 ? 1 : 0) : scaleIdx);

    // --- progression
    static const std::vector<std::vector<std::vector<int>>> progs {
        { { 0, 5, 3, 4 }, { 0, 1, 5, 0 }, { 0, 3, 5, 4 }, { 0, 0, 5, 6 }, { 0, 5, 1, 4 } },        // dark
        { { 5, 3, 0, 4 }, { 0, 5, 2, 6 }, { 3, 4, 0, 5 }, { 0, 6, 5, 4 }, { 5, 6, 0, 0 } },        // emotional
        { { 0, 3, 0, 4 }, { 0, 6, 5, 6 }, { 0, 2, 3, 4 }, { 0, 0, 3, 3 }, { 0, 5, 0, 6 } },        // wavy
        { { 1, 4, 0, 5 }, { 0, 3, 1, 4 }, { 3, 2, 1, 0 }, { 0, 5, 1, 4 }, { 3, 4, 2, 5 } },        // smooth
        { { 0, 5, 2, 6 }, { 0, 5, 3, 4 }, { 5, 6, 0, 0 }, { 0, 2, 5, 4 }, { 0, 3, 5, 6 } } };     // cinematic
    const auto prog = r.pick (progs[(size_t) mood]);
    const int bars = st.bars <= 0 ? 1 : (st.bars == 1 ? 2 : 4);
    const double total = bars * 4.0;
    const int numChords = bars == 1 ? 2 : 4;
    const double chordLen = total / numChords;
    const bool sevenths = mood == 1 || mood == 3 || (mood == 4 && r.chance (0.3f));
    const bool ninths = mood == 3 && r.chance (0.5f);
    const float dens = clampf (st.density, 0.f, 1.f), var = clampf (st.variation, 0.f, 1.f);

    std::vector<PatNote> out;
    struct Chord { int deg; std::vector<int> semis; std::vector<int> degs; };
    std::vector<Chord> chords;
    std::vector<int> prevVoicing;
    for (int c = 0; c < numChords; ++c)
    {
        Chord ch; ch.deg = prog[(size_t) c];
        std::vector<int> ds { ch.deg, ch.deg + 2, ch.deg + 4 };
        if (sevenths) ds.push_back (ch.deg + 6);
        if (ninths) ds.push_back (ch.deg + 8);
        ch.degs = ds;
        std::vector<int> v; for (int d : ds) v.push_back (degreeToSemis (harmSc, d));
        // voice-leading: keep tones inside [-3, 15], closest to the previous voicing
        for (auto& x : v) { while (x > 15) x -= 12; while (x < -3) x += 12; }
        std::sort (v.begin(), v.end());
        if (! prevVoicing.empty())
        {
            int bestShift = 0, bestCost = 1 << 30;
            for (int sh = -12; sh <= 12; sh += 12)
            {
                int cost = 0; for (size_t i = 0; i < v.size(); ++i) cost += std::abs (v[i] + sh - prevVoicing[std::min (i, prevVoicing.size() - 1)]);
                if (v.front() + sh < -5 || v.back() + sh > 19) continue;
                if (cost < bestCost) { bestCost = cost; bestShift = sh; }
            }
            for (auto& x : v) x += bestShift;
        }
        prevVoicing = v;
        ch.semis = v;
        chords.push_back (ch);
    }

    // ---- chords layer
    for (int c = 0; c < numChords; ++c)
    {
        const double t0 = c * chordLen;
        const auto& ch = chords[(size_t) c];
        auto hit = [&] (double t, double len, float vel, double strum = 0)
        {
            for (size_t i = 0; i < ch.semis.size(); ++i)
                out.push_back ({ t + strum * (double) i, std::max (0.1, len - strum * (double) i), 1, ch.semis[i], vel });
        };
        switch (mood)
        {
            case 0: if (r.chance (0.35f + 0.3f * dens)) { hit (t0, 0.6, 0.7f); hit (t0 + 1.5, chordLen - 1.6, 0.6f); } else hit (t0, chordLen * 0.97, 0.68f); break;
            case 1: hit (t0, chordLen * 0.5, 0.66f); hit (t0 + chordLen * 0.5, chordLen * 0.48, 0.5f); break;
            case 2:
            {
                static const double pat[] = { 0.0, 0.75, 1.5, 2.5, 3.0 };
                const int hits = 2 + (int) (dens * 3);
                for (int k = 0; k < hits && pat[k] < chordLen; ++k) hit (t0 + pat[k], std::min (0.45, chordLen - pat[k]), k == 0 ? 0.72f : 0.55f);
                break;
            }
            case 3: hit (t0, chordLen * 0.98, 0.6f, 0.03); break;
            default:
                hit (t0, chordLen * 0.98, 0.62f);
                out.push_back ({ t0, chordLen * 0.98, 1, ch.semis.front() - 12, 0.5f });
                break;
        }
    }

    // ---- bass layer
    for (int c = 0; c < numChords; ++c)
    {
        const double t0 = c * chordLen;
        int root = degreeToSemis (harmSc, chords[(size_t) c].deg); while (root > 6) root -= 12;
        root -= 12;
        const int fifth = root + (degreeToSemis (harmSc, chords[(size_t) c].deg + 4) - degreeToSemis (harmSc, chords[(size_t) c].deg));
        switch (mood)
        {
            case 0: out.push_back ({ t0, chordLen * 0.95, 2, root, 0.8f }); if (dens > 0.5f) out.push_back ({ t0 + chordLen - 0.5, 0.45, 2, root + 12, 0.6f }); break;
            case 1: out.push_back ({ t0, chordLen * 0.48, 2, root, 0.78f }); out.push_back ({ t0 + chordLen * 0.5, chordLen * 0.48, 2, r.chance (0.5f) ? root : fifth, 0.65f }); break;
            case 2:
            {
                static const double pat[] = { 0.0, 0.75, 1.75, 2.5, 3.25 };
                const int hits = 2 + (int) (dens * 3);
                for (int k = 0; k < hits && pat[k] < chordLen; ++k)
                {
                    const double len = (k + 1 < hits && pat[k + 1] < chordLen ? pat[k + 1] : chordLen) - pat[k];
                    out.push_back ({ t0 + pat[k], len * 0.9, 2, (k == 2 && r.chance (0.5f)) ? root + 12 : root, k == 0 ? 0.85f : 0.7f });
                }
                break;
            }
            case 3:
            {
                const int steps = (int) (chordLen / (dens > 0.6f ? 0.5 : 1.0));
                const double sl = chordLen / std::max (1, steps);
                for (int k = 0; k < steps; ++k) out.push_back ({ t0 + k * sl, sl * 0.85, 2, k % 4 == 2 ? fifth : (k % 4 == 3 ? root + 12 : root), k == 0 ? 0.78f : 0.62f });
                break;
            }
            default:
                if (dens > 0.45f) { for (double t = 0; t < chordLen - 0.01; t += 0.5) out.push_back ({ t0 + t, 0.42, 2, std::fmod (t, 1.0) < 0.25 ? root : root + 12, std::fmod (t, 1.0) < 0.25 ? 0.75f : 0.55f }); }
                else out.push_back ({ t0, chordLen * 0.97, 2, root, 0.8f });
                break;
        }
    }

    // ---- melody layer: motif + variations
    const int melOffset = 12 + st.octave * 12;
    auto chordAt = [&] (double t) -> const Chord& { return chords[(size_t) std::clamp ((int) (t / chordLen), 0, numChords - 1)]; };
    // rhythm template for one bar (16 steps)
    auto makeRhythm = [&] () {
        std::vector<int> on;
        static const float stepWeight[16] = { 1.0f, 0.15f, 0.45f, 0.2f, 0.8f, 0.15f, 0.45f, 0.25f, 0.9f, 0.15f, 0.45f, 0.2f, 0.75f, 0.2f, 0.5f, 0.3f };
        const float moodBias[5] = { -0.15f, -0.1f, 0.15f, -0.2f, -0.25f };
        const float synco = mood == 2 ? 0.35f : (mood == 3 ? 0.15f : 0.f);
        for (int s = 0; s < 16; ++s)
        {
            float w = stepWeight[s];
            if (s % 2 == 1) w += synco;
            const float p = clampf (w * (0.35f + 0.9f * dens) + moodBias[mood], 0.f, 0.95f);
            if (s == 0 || r.chance (p)) on.push_back (s);
        }
        if (mood == 4 || mood == 3) { std::vector<int> thin; for (int s : on) if (s % 2 == 0) thin.push_back (s); on = thin; }
        if (on.empty()) on.push_back (0);
        return on;
    };
    auto chordToneNear = [&] (int deg, const Chord& ch)
    {
        // nearest melody-scale degree whose pitch class is in the chord
        for (int dist = 0; dist < 5; ++dist)
            for (int sgn : { 1, -1 })
            {
                const int d = deg + dist * sgn;
                const int pc = ((degreeToSemis (melSc, d) % 12) + 12) % 12;
                for (int cs : ch.semis) if (((cs % 12) + 12) % 12 == pc) return d;
            }
        return deg;
    };
    struct MNote { int step; int deg; };
    std::vector<MNote> motif;
    {
        const auto rhythm = makeRhythm();
        const int S = (int) melSc.size();
        int deg = r.range (3) == 0 ? S : (r.chance (0.5f) ? 2 : 4);
        for (int s : rhythm)
        {
            const float leap = mood == 4 ? 0.3f : (mood == 2 ? 0.2f : 0.12f);
            int stepSz = r.chance (leap) ? (2 + r.range (3)) : (1 + r.range (2) - (r.chance (0.3f) ? 1 : 0));
            if (r.chance (0.5f)) stepSz = -stepSz;
            if (mood == 2 && r.chance (0.25f)) stepSz = 0;                         // repeated notes in wavy flows
            deg = std::clamp (deg + stepSz, -2, S + 5);
            motif.push_back ({ s, deg });
        }
    }
    const int S = (int) melSc.size();
    for (int b = 0; b < bars; ++b)
    {
        const bool lastBar = (b == bars - 1) && bars > 1;
        std::vector<MNote> bar = motif;
        if (b % 2 == 1)                                     // answer phrase: vary some notes
            for (auto& m : bar) if (r.chance (0.2f + 0.6f * var)) m.deg = std::clamp (m.deg + (r.chance (0.5f) ? 1 : -1) * (1 + r.range (2)), -2, S + 5);
        if (b >= 2 && r.chance (var * 0.5f))                // late bars: occasional rhythmic displacement
            for (auto& m : bar) if (m.step < 14 && r.chance (0.3f)) m.step += 2;
        std::sort (bar.begin(), bar.end(), [] (const MNote& a, const MNote& c) { return a.step < c.step; });
        bar.erase (std::unique (bar.begin(), bar.end(), [] (const MNote& a, const MNote& c) { return a.step == c.step; }), bar.end());
        if (lastBar)
        {
            // resolve: cut the phrase after beat 3 and land on the tonic
            std::vector<MNote> cut; for (auto& m : bar) if (m.step < 8) cut.push_back (m);
            cut.push_back ({ 8, r.chance (0.6f) ? 0 : S });
            bar = cut;
        }
        for (size_t i = 0; i < bar.size(); ++i)
        {
            const double t = b * 4.0 + bar[i].step * 0.25;
            const double nextT = i + 1 < bar.size() ? b * 4.0 + bar[i + 1].step * 0.25 : (b + 1) * 4.0;
            const auto& ch = chordAt (t);
            int deg = bar[i].deg;
            if (bar[i].step % 4 == 0) deg = chordToneNear (deg, ch);          // strong beats land on chord tones
            const float legato = mood == 3 ? 0.95f : (mood == 2 ? 0.6f : (mood == 1 ? 0.9f : 0.8f));
            const double len = std::max (0.12, (nextT - t) * legato);
            const float vel = (bar[i].step % 4 == 0 ? 0.85f : 0.68f) + r.bi() * 0.06f;
            out.push_back ({ t, len, 0, degreeToSemis (melSc, deg) + melOffset, vel });
        }
    }

    // ---- counter layer: arpeggiated chord tones
    {
        const double step = (mood == 2 || dens > 0.7f) ? 0.25 : 0.5;
        int k = 0;
        for (double t = 0; t < total - 1e-6; t += step, ++k)
        {
            const auto& ch = chordAt (t);
            const int nTones = (int) ch.semis.size();
            const int cyc = nTones * 2 - 2;
            int idx = cyc > 0 ? k % cyc : 0; if (idx >= nTones) idx = cyc - idx;
            out.push_back ({ t, step * 0.8, 3, ch.semis[(size_t) std::clamp (idx, 0, nTones - 1)] + 12, (k % 4 == 0 ? 0.55f : 0.42f) });
        }
    }
    std::sort (out.begin(), out.end(), [] (const PatNote& a, const PatNote& b) { return a.start < b.start; });
    return out;
}

//==============================================================================
class OneNoteEngine
{
public:
    std::atomic<int> displayRoot { -1 };      // last root note (for the UI)
    std::atomic<int> displayScale { 0 };
    std::atomic<bool> playing { false };
    std::atomic<float> displayPhase { 0 };    // 0..1 position in the loop

    void prepare (double s) { sr = s; reset(); }
    void reset() { sounding.clear(); keys.clear(); active = false; beat = 0; }

    const std::vector<PatNote>& pattern() const { return pat; }
    double patternBeats() const { return patBeats; }

    void regenerateIfNeeded (const OneNoteSettings& st)
    {
        if (havePattern && st.sameGeneration (gen)) return;
        int used = 0;
        pat = generateOneNotePattern (st, &used);
        displayScale.store (used);
        patBeats = (st.bars <= 0 ? 1 : (st.bars == 1 ? 2 : 4)) * 4.0;
        gen = st; havePattern = true;
    }

    void process (const OneNoteSettings& st, const std::vector<MidiEv>& in, std::vector<MidiEv>& out, int n, const Transport& tp)
    {
        out.clear();
        if (! st.on)
        {
            if (wasOn) { for (auto& s : sounding) out.push_back ({ 0, MidiEv::NoteOff, s.note, 0 }); sounding.clear(); keys.clear(); active = false; playing.store (false); }
            wasOn = false;
            out = in;
            return;
        }
        wasOn = true;
        regenerateIfNeeded (st);
        const double speed = st.speed == 0 ? 0.5 : (st.speed == 2 ? 2.0 : 1.0);
        const double bps = tp.bpm / 60.0 / sr * speed;

        int pos = 0; size_t e = 0;
        std::vector<MidiEv> evs = in;
        std::stable_sort (evs.begin(), evs.end(), [] (const MidiEv& a, const MidiEv& b) { return a.offset < b.offset; });
        while (pos < n)
        {
            // handle key events at this position
            while (e < evs.size() && evs[e].offset <= pos)
            {
                const auto& ev = evs[e++];
                if (ev.type == MidiEv::NoteOn && ev.d2 > 0)
                {
                    keys.push_back ({ ev.d1, ev.d2 });
                    root = ev.d1; vel = (float) ev.d2 / 127.f;
                    displayRoot.store (root);
                    if (! active) { active = true; beat = 0; nextIdx = 0; }
                }
                else if (ev.type == MidiEv::NoteOff || (ev.type == MidiEv::NoteOn && ev.d2 == 0))
                {
                    keys.erase (std::remove_if (keys.begin(), keys.end(), [&] (const K& k) { return k.note == ev.d1; }), keys.end());
                    if (keys.empty() && active)
                    {
                        active = false;
                        for (auto& s : sounding) out.push_back ({ ev.offset, MidiEv::NoteOff, s.note, 0 });
                        sounding.clear();
                    }
                    else if (! keys.empty()) { root = keys.back().note; displayRoot.store (root); }
                }
                else out.push_back (ev);
            }
            const int next = e < evs.size() ? std::clamp (evs[e].offset, pos + 1, n) : n;
            if (active) runSpan (st, pos, next - pos, bps, out);
            pos = next;
        }
        while (e < evs.size()) { if (evs[e].type != MidiEv::NoteOn && evs[e].type != MidiEv::NoteOff) out.push_back (evs[e]); ++e; }
        playing.store (active);
        displayPhase.store (active && patBeats > 0 ? (float) (std::fmod (beat, patBeats) / patBeats) : 0.f);
        std::stable_sort (out.begin(), out.end(), [] (const MidiEv& a, const MidiEv& b) { return a.offset < b.offset; });
    }

private:
    struct K { int note, vel; };
    struct Sounding { int note; double offBeat; };
    double sr = 44100, beat = 0, patBeats = 16;
    std::vector<PatNote> pat;
    OneNoteSettings gen; bool havePattern = false;
    std::vector<K> keys;
    std::vector<Sounding> sounding;
    bool active = false, wasOn = false;
    int root = 60; float vel = 0.8f;
    size_t nextIdx = 0;

    double swung (double t, float swing) const
    {
        const double s16 = std::fmod (t, 0.5);
        return (std::fabs (s16 - 0.25) < 1e-6) ? t + swing * 0.125 : t;
    }

    void runSpan (const OneNoteSettings& st, int off, int len, double bps, std::vector<MidiEv>& out)
    {
        const double b0 = beat, b1 = beat + len * bps;
        // note-offs due
        for (size_t i = 0; i < sounding.size();)
        {
            if (sounding[i].offBeat < b1)
            {
                out.push_back ({ off + std::clamp ((int) ((sounding[i].offBeat - b0) / bps), 0, len - 1), MidiEv::NoteOff, sounding[i].note, 0 });
                sounding.erase (sounding.begin() + (long) i);
            }
            else ++i;
        }
        if (pat.empty() || patBeats <= 0) { beat = b1; return; }
        // note-ons due (loop the pattern)
        const long loop0 = (long) std::floor (b0 / patBeats), loop1 = (long) std::floor (b1 / patBeats);
        for (long L = loop0; L <= loop1; ++L)
            for (const auto& p : pat)
            {
                if (st.mute[std::clamp (p.layer, 0, 3)]) continue;
                const double t = L * patBeats + swung (p.start, st.swing);
                if (t < b0 || t >= b1) continue;
                const int note = std::clamp (root + p.semis, 0, 127);
                const int o = off + std::clamp ((int) ((t - b0) / bps), 0, len - 1);
                for (size_t i = 0; i < sounding.size(); ++i)
                    if (sounding[i].note == note) { out.push_back ({ o, MidiEv::NoteOff, note, 0 }); sounding.erase (sounding.begin() + (long) i); break; }
                out.push_back ({ o, MidiEv::NoteOn, note, std::clamp ((int) (p.vel * (0.55f + 0.45f * vel) * 127.f), 1, 127) });
                sounding.push_back ({ note, t + p.len });
            }
        beat = b1;
    }
};
} // namespace nova
