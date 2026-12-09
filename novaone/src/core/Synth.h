// NOVA ONE - voices, modulation matrix, polyphony and the master FX chain
#pragma once
#include "Modules.h"
#include "FX.h"
#include <atomic>
#include <memory>
#include <stdexcept>

namespace nova
{
//==============================================================================
struct MidiEv
{
    enum Type : uint8_t { NoteOn, NoteOff, CC, Bend, AfterTouch, AllOff };
    int offset = 0;     // sample offset inside the block
    Type type = NoteOn;
    int d1 = 0, d2 = 0; // note/velocity, cc/value, bend 0..16383, pressure
};

struct Transport { double bpm = 120; double ppq = 0; bool playing = false; };

//==============================================================================
// cached parameter indices
struct PIdx
{
    int masterVol, hq, voiceMode, poly, glide, drift, driftRate, bend, routing;
    struct O { int on, mode, wave, table, sample, oct, semi, fine, voices, detune, spread, pan, level, pos, fbal, sStart, sEnd, sRev, sLoop, sRoot; } o[3];
    struct Fl { int on, type, cutoff, res, drive, env, envsel, key; } f[3];
    struct E { int a, d, s, r, curve, vel; } e[3];
    struct L { int shape, rate, sync, div, mode, depth, fade, phase, pol; } l[3];
    struct M { int src, dst, amt; } m[kModSlots];
    int macro[4];
    int sat[6], flu[8], dw[7], dub[10], ag[8];

    static const PIdx& get()
    {
        static PIdx p = []
        {
            PIdx x {};
            auto I = [] (const std::string& id) { const int i = paramIndex (id); if (i < 0) throw std::runtime_error ("missing param " + id); return i; };
            x.masterVol = I ("master_vol"); x.hq = I ("hq"); x.voiceMode = I ("voice_mode"); x.poly = I ("polyphony"); x.glide = I ("glide");
            x.drift = I ("drift"); x.driftRate = I ("drift_rate"); x.bend = I ("bend_range"); x.routing = I ("flt_routing");
            for (int i = 0; i < 3; ++i)
            {
                const std::string o = "osc" + std::to_string (i + 1) + "_";
                x.o[i] = { I (o + "on"), I (o + "mode"), I (o + "wave"), I (o + "table"), I (o + "sample"), I (o + "oct"), I (o + "semi"), I (o + "fine"),
                           I (o + "voices"), I (o + "detune"), I (o + "spread"), I (o + "pan"), I (o + "level"), I (o + "pos"), I (o + "fbal"),
                           I (o + "smp_start"), I (o + "smp_end"), I (o + "smp_rev"), I (o + "smp_loop"), I (o + "smp_root") };
                const std::string f = "flt" + std::to_string (i + 1) + "_";
                x.f[i] = { I (f + "on"), I (f + "type"), I (f + "cutoff"), I (f + "res"), I (f + "drive"), I (f + "env"), I (f + "envsel"), I (f + "key") };
                const char* en[] = { "amp_", "fenv_", "menv_" };
                const std::string e = en[i];
                x.e[i] = { I (e + "a"), I (e + "d"), I (e + "s"), I (e + "r"), I (e + "curve"), I (e + "vel") };
                const std::string l = "lfo" + std::to_string (i + 1) + "_";
                x.l[i] = { I (l + "shape"), I (l + "rate"), I (l + "sync"), I (l + "div"), I (l + "mode"), I (l + "depth"), I (l + "fade"), I (l + "phase"), I (l + "polarity") };
            }
            for (int k = 0; k < kModSlots; ++k)
            {
                const std::string m = "mod" + std::to_string (k + 1) + "_";
                x.m[k] = { I (m + "src"), I (m + "dst"), I (m + "amt") };
            }
            for (int k = 0; k < 4; ++k) x.macro[k] = I ("macro" + std::to_string (k + 1));
            const char* sat[] = { "sat_on", "sat_mode", "sat_drive", "sat_tone", "sat_mix", "sat_out" };
            for (int k = 0; k < 6; ++k) x.sat[k] = I (sat[k]);
            const char* flu[] = { "flu_on", "flu_wow", "flu_flutter", "flu_detune", "flu_lofi", "flu_noise", "flu_tone", "flu_mix" };
            for (int k = 0; k < 8; ++k) x.flu[k] = I (flu[k]);
            const char* dw[] = { "dw_on", "dw_mode", "dw_rate", "dw_depth", "dw_fb", "dw_width", "dw_mix" };
            for (int k = 0; k < 7; ++k) x.dw[k] = I (dw[k]);
            const char* dub[] = { "dub_on", "dub_sync", "dub_div", "dub_time", "dub_fb", "dub_tone", "dub_wow", "dub_sat", "dub_pp", "dub_mix" };
            for (int k = 0; k < 10; ++k) x.dub[k] = I (dub[k]);
            const char* ag[] = { "ag_on", "ag_size", "ag_decay", "ag_damp", "ag_pre", "ag_mod", "ag_width", "ag_mix" };
            for (int k = 0; k < 8; ++k) x.ag[k] = I (ag[k]);
            return x;
        }();
        return p;
    }
};

// state shared between voices for one block
struct SharedState
{
    const ParamValues* pv = nullptr;
    double sr = 44100;            // voice rate (2x in HQ)
    double bpm = 120;
    float modWheel = 0, bend = 0, aftertouch = 0;   // bend -1..1
    float macros[4] {};
    float freeLfo[3] {};          // free-running LFO values (already depth-scaled, bipolar or unipolar)
    LfoShape custom[3];
    const SampleData* userSample[3] { nullptr, nullptr, nullptr };
    // active mod routings (compacted)
    struct Route { int src, dst; float amt; };
    Route routes[kModSlots]; int numRoutes = 0;
    bool envTimeMods = false;
};

//==============================================================================
class Voice
{
public:
    static constexpr int kCtrl = 16;

    int note = -1;
    float velocity = 0;
    bool gate = false;             // key held (or sustained)
    bool held = false;
    uint64_t age = 0;
    float randomVal = 0;
    float glidePitch = 60, targetPitch = 60;
    float lastAmp = 0;

    void prepare (double sr)
    {
        for (auto& e : env) e.sr = sr;
        for (auto& f : flt) f.reset();
    }
    bool active() const { return env[0].active(); }

    void start (int n, float vel, bool legato, bool glideFrom, float fromPitch, uint64_t ageCounter, uint32_t seed, const SharedState& ss)
    {
        const bool wasActive = active();
        note = n; velocity = vel; gate = true; held = true; age = ageCounter;
        targetPitch = (float) n;
        glidePitch = glideFrom ? fromPitch : (float) n;
        if (! (legato && wasActive))
        {
            Rng r (seed); randomVal = r.bi();
            driftRand.seedWith (seed ^ 0xABCDu); driftSrc = driftRand.bi(); driftTgt = driftRand.bi();
            for (int i = 0; i < 3; ++i)
            {
                const auto& L = PIdx::get().l[i];
                lfo[i].reset ((*ss.pv)[L.phase], seed * 7u + (uint32_t) i);
                lfoFadeT[i] = 0;
            }
            for (int i = 0; i < 3; ++i)
            {
                OscLane::Settings s = oscSettings (i, ss, nullptr);
                osc[i].noteOn (s, true, seed * 13u + (uint32_t) i);
            }
            if (! wasActive) for (auto& f : flt) f.reset();
        }
        for (auto& e : env) e.noteOn (legato && wasActive);
        envVelScale();
    }
    void release() { gate = false; held = false; for (auto& e : env) e.noteOff(); }
    void kill() { for (auto& e : env) e.kill(); note = -1; }
    void quickRelease() { gate = false; held = false; env[0].r = 0.004f; env[0].noteOff(); env[0].stage = Envelope::Release; env[0].computeCoef(); }

    // render n samples (adding into outL/outR)
    void render (SharedState& ss, int n, float* outL, float* outR)
    {
        const ParamValues& pv = *ss.pv;
        const PIdx& P = PIdx::get();
        int done = 0;
        while (done < n && active())
        {
            const int m = std::min (kCtrl, n - done);
            updateControl (ss, m);

            float bufL[2][kCtrl] {}, bufR[2][kCtrl] {};
            const bool parallel = pv[P.routing] > 0.5f;
            for (int i = 0; i < 3; ++i)
            {
                if (pv[P.o[i].on] < 0.5f) continue;
                OscLane::Settings s = oscSettings (i, ss, curMod);
                if (! parallel) osc[i].render (s, m, bufL[0], bufR[0]);
                else
                {
                    float tl[kCtrl] {}, tr[kCtrl] {};
                    osc[i].render (s, m, tl, tr);
                    const float b = clampf (pv[P.o[i].fbal], 0.f, 1.f);
                    for (int k = 0; k < m; ++k) { bufL[0][k] += tl[k] * (1 - b); bufR[0][k] += tr[k] * (1 - b); bufL[1][k] += tl[k] * b; bufR[1][k] += tr[k] * b; }
                }
            }
            if (! parallel)
            {
                if (fltOn[0]) flt[0].process (bufL[0], bufR[0], m);
                if (fltOn[1]) flt[1].process (bufL[0], bufR[0], m);
            }
            else
            {
                if (fltOn[0]) flt[0].process (bufL[0], bufR[0], m);
                if (fltOn[1]) flt[1].process (bufL[1], bufR[1], m);
                for (int k = 0; k < m; ++k) { bufL[0][k] += bufL[1][k]; bufR[0][k] += bufR[1][k]; }
            }
            if (fltOn[2]) flt[2].process (bufL[0], bufR[0], m);

            // amp envelope + voice gain / pan
            const float vg = voiceGain, pl = panL, pr = panR;
            for (int k = 0; k < m; ++k)
            {
                const float a = env[0].next() * ampVelScale;
                env[1].next(); env[2].next();
                outL[done + k] += bufL[0][k] * a * vg * pl;
                outR[done + k] += bufR[0][k] * a * vg * pr;
            }
            lastAmp = env[0].level;
            done += m;
        }
        if (! active()) note = -1;
    }

    float envValue (int i) const { return env[i].level * (i == 0 ? ampVelScale : envVel[i]); }
    float lfoValue (int i) const { return lfoOut[i]; }

private:
    OscLane osc[3];
    Filter flt[3];
    bool fltOn[3] {};
    Envelope env[3];
    Lfo lfo[3];
    float lfoOut[3] {}, lfoFadeT[3] {};
    float curMod[MD_Count] {};
    float voiceGain = 1, panL = 1, panR = 1, ampVelScale = 1, envVel[3] { 1, 1, 1 };
    Rng driftRand;
    float driftSrc = 0, driftTgt = 0, driftVal = 0;

    void envVelScale()
    {
        // velocity sensitivity per envelope
        // (read lazily from params in updateControl; here just default)
    }

    OscLane::Settings oscSettings (int i, const SharedState& ss, const float* mod) const
    {
        const ParamValues& pv = *ss.pv;
        const auto& O = PIdx::get().o[i];
        auto M = [&] (int k) { return mod ? mod[MD_OscBase + i * 7 + k] : 0.f; };
        OscLane::Settings s;
        s.sr = ss.sr;
        s.mode = (int) pv[O.mode];
        s.wave = (int) pv[O.wave];
        s.voices = (int) pv[O.voices];
        const auto& fc = FactoryContent::get();
        s.table = &fc.tables[(size_t) std::clamp ((int) pv[O.table], 0, (int) fc.tables.size() - 1)];
        const int si = (int) pv[O.sample];
        if (si >= (int) fc.oneShots.size()) s.sample = ss.userSample[i] != nullptr ? ss.userSample[i] : fc.oneShots[0].get();
        else s.sample = fc.oneShots[(size_t) std::max (0, si)].get();
        const float bend = ss.bend * pv[PIdx::get().bend];
        s.pitch = glidePitch + pv[O.oct] * 12.f + pv[O.semi] + pv[O.fine] * 0.01f + bend + M (0) * 24.f + M (1);
        if (s.mode == 2) s.pitch += 60.f - pv[O.sRoot];        // user can retune the sample root
        s.level = clampf (pv[O.level] + M (2), 0.f, 1.f);
        s.pan = clampf (pv[O.pan] + M (3), -1.f, 1.f);
        s.pos = clampf (pv[O.pos] + M (4), 0.f, 1.f);
        s.detune = clampf (pv[O.detune] + M (5), 0.f, 1.f);
        s.spread = clampf (pv[O.spread] + M (6), 0.f, 1.f);
        s.smpStart = pv[O.sStart]; s.smpEnd = std::max (pv[O.sEnd], pv[O.sStart] + 0.005f);
        s.smpRev = pv[O.sRev] > 0.5f; s.smpLoop = pv[O.sLoop] > 0.5f;
        s.drift = clampf (pv[PIdx::get().drift] + (mod ? mod[MD_DriftAmt] : 0.f), 0.f, 1.f);
        s.driftRate = pv[PIdx::get().driftRate];
        return s;
    }

    void updateControl (SharedState& ss, int m)
    {
        const ParamValues& pv = *ss.pv;
        const PIdx& P = PIdx::get();
        const double dt = (double) m / ss.sr;

        // glide
        const float glideT = pv[P.glide] * std::exp2 (curMod[MD_Glide] * 3.f);
        if (glideT > 0.0005f) glidePitch += (targetPitch - glidePitch) * (1.f - std::exp ((float) (-dt / (glideT * 0.35f))));
        else glidePitch = targetPitch;

        // drift source (slow random)
        driftVal += (driftTgt - driftVal) * (float) std::min (1.0, dt * 1.5);
        if (std::fabs (driftTgt - driftVal) < 0.02f) driftTgt = driftRand.bi();

        // LFOs (retrig ones run per voice)
        for (int i = 0; i < 3; ++i)
        {
            const auto& L = P.l[i];
            float depth = clampf (pv[L.depth] + curMod[MD_LfoBase + i * 2 + 1], 0.f, 1.f);
            const float fade = pv[L.fade];
            if (fade > 0.001f) { lfoFadeT[i] = std::min (1.f, lfoFadeT[i] + (float) (dt / fade)); depth *= lfoFadeT[i]; }
            float v;
            if (pv[L.mode] > 0.5f) v = ss.freeLfo[i] * (pv[L.depth] > 0 ? depth / std::max (0.0001f, pv[L.depth]) : 0.f);
            else
            {
                double hz = pv[L.sync] > 0.5f ? ss.bpm / 60.0 / syncDivBeats ((int) pv[L.div]) : pv[L.rate];
                hz *= std::exp2 (curMod[MD_LfoBase + i * 2] * 4.f);
                v = lfo[i].advance ((int) pv[L.shape], (float) hz, dt, ss.custom[i]);
                if (pv[L.pol] > 0.5f) v = 0.5f * (v + 1.f);
                v *= depth;
            }
            lfoOut[i] = v;
        }

        // envelope settings (velocity scaling, modulated times)
        for (int i = 0; i < 3; ++i)
        {
            const auto& E = P.e[i];
            const float ta = std::exp2 (curMod[MD_EnvBase + i * 4 + 0] * 3.f), td = std::exp2 (curMod[MD_EnvBase + i * 4 + 1] * 3.f),
                        tr = std::exp2 (curMod[MD_EnvBase + i * 4 + 3] * 3.f);
            env[i].set (pv[E.a] * ta, pv[E.d] * td, clampf (pv[E.s] + curMod[MD_EnvBase + i * 4 + 2], 0.f, 1.f), pv[E.r] * tr, pv[E.curve]);
            if (ss.envTimeMods) env[i].refresh();
            const float vs = pv[E.vel];
            const float sc = 1.f - vs + vs * velocity;
            if (i == 0) ampVelScale = sc; else envVel[i] = sc;
        }

        // sources
        float src[MS_Count] {};
        src[MS_AmpEnv] = env[0].level * ampVelScale;
        src[MS_FiltEnv] = env[1].level * envVel[1];
        src[MS_ModEnv] = env[2].level * envVel[2];
        src[MS_Lfo1] = lfoOut[0]; src[MS_Lfo2] = lfoOut[1]; src[MS_Lfo3] = lfoOut[2];
        src[MS_Vel] = velocity;
        src[MS_Note] = (glidePitch - 60.f) / 48.f;
        src[MS_ModWheel] = ss.modWheel; src[MS_Bend] = ss.bend; src[MS_AT] = ss.aftertouch;
        for (int k = 0; k < 4; ++k) src[MS_Macro1 + k] = ss.macros[k];
        src[MS_Random] = randomVal; src[MS_Gate] = gate ? 1.f : 0.f; src[MS_Drift] = driftVal;

        std::fill (std::begin (curMod), std::end (curMod), 0.f);
        for (int r = 0; r < ss.numRoutes; ++r)
        {
            const auto& rt = ss.routes[r];
            if (rt.dst < MD_GlobalBase) curMod[rt.dst] += rt.amt * src[rt.src];
        }

        // filters
        const float fenv[3] = { src[MS_FiltEnv], src[MS_ModEnv], src[MS_AmpEnv] };
        for (int i = 0; i < 3; ++i)
        {
            const auto& F = P.f[i];
            fltOn[i] = pv[F.on] > 0.5f;
            if (! fltOn[i]) continue;
            const float envAmt = clampf (pv[F.env] + curMod[MD_FltBase + i * 4 + 3], -1.f, 1.f);
            const float e = fenv[std::clamp ((int) pv[F.envsel], 0, 2)];
            const float st = envAmt * e * 84.f + pv[F.key] * (glidePitch - 60.f) + curMod[MD_FltBase + i * 4 + 0] * 60.f;
            const float hz = pv[F.cutoff] * std::exp2 (st / 12.f);
            flt[i].set ((int) pv[F.type], i == 2, hz, clampf (pv[F.res] + curMod[MD_FltBase + i * 4 + 1], 0.f, 1.f),
                        clampf (pv[F.drive] + curMod[MD_FltBase + i * 4 + 2], 0.f, 1.f), ss.sr);
        }

        // voice gain / pan
        voiceGain = clampf (1.f + curMod[MD_VoiceVol], 0.f, 2.f);
        const float pan = clampf (curMod[MD_VoicePan], -1.f, 1.f);
        panL = std::sqrt (1.f - pan) ; panR = std::sqrt (1.f + pan);
    }
};

//==============================================================================
class Synth
{
public:
    static constexpr int kMaxVoices = 16;
    static constexpr int kScopeSize = 2048;

    ParamValues params;
    SharedState ss;
    std::shared_ptr<SampleData> userSamples[3];
    LfoShape customShapes[3];

    // UI feedback (written on the audio thread)
    std::atomic<float> meterL { 0 }, meterR { 0 };
    float scope[kScopeSize] {};
    std::atomic<int> scopePos { 0 };
    std::atomic<int> activeVoices { 0 };
    std::atomic<float> lfoDisplay[3] {};
    std::atomic<float> envDisplay[3] {};

    SatPedal sat; FlutterPedal flutter; DualWavePedal dual; DubPedal dub; ReverbPedal reverb;

    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate; blockMax = std::max (1, maxBlock);
        FactoryContent::get();
        hq = params[PIdx::get().hq] > 0.5f;
        for (auto& v : voices) v.prepare (hq ? sr * 2 : sr);
        tmpL.assign ((size_t) blockMax * 2 + 64, 0.f); tmpR.assign ((size_t) blockMax * 2 + 64, 0.f);
        sat.prepare (sr); flutter.prepare (sr); dual.prepare (sr); dub.prepare (sr); reverb.prepare (sr);
        for (auto& d : dec) d.reset();
        dcL.setup (sr); dcR.setup (sr);
        masterSm.setTime (sr, 0.05); masterSm.reset (dbToGain (params[PIdx::get().masterVol]));
        for (int i = 0; i < 3; ++i) { freeLfo[i].reset (0, 99u + (uint32_t) i); }
    }

    void allNotesOff() { for (auto& v : voices) v.kill(); heldNotes.clear(); sustainDown = false; }

    // process one block: events must be sorted by offset
    void process (float* outL, float* outR, int n, const MidiEv* evs, int numEvs, const Transport& tp)
    {
        const PIdx& P = PIdx::get();
        const bool wantHq = params[P.hq] > 0.5f;
        if (wantHq != hq)
        {
            hq = wantHq;
            for (auto& v : voices) { v.kill(); v.prepare (hq ? sr * 2 : sr); }
            for (auto& d : dec) d.reset();
        }
        const int os = hq ? 2 : 1;
        bpm = tp.bpm > 1 ? tp.bpm : 120;

        prepareShared (tp, n);

        std::fill (outL, outL + n, 0.f); std::fill (outR, outR + n, 0.f);
        int pos = 0, e = 0;
        while (pos < n)
        {
            while (e < numEvs && evs[e].offset <= pos) handle (evs[e++]);
            int next = n;
            if (e < numEvs) next = std::clamp (evs[e].offset, pos + 1, n);
            const int len = next - pos;
            renderVoices (outL + pos, outR + pos, len, os);
            pos = next;
        }
        while (e < numEvs) handle (evs[e++]);

        // master FX chain
        applyFx (outL, outR, n, tp);

        // master volume + safety
        const float mvDb = clampf (params[P.masterVol] + globalMod[MD_MasterVol - MD_GlobalBase] * 24.f, -60.f, 12.f);
        masterSm.target = dbToGain (mvDb);
        float pkL = 0, pkR = 0;
        int sp = scopePos.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            const float g = masterSm.next();
            float l = dcL.process (outL[i]) * g, r = dcR.process (outR[i]) * g;
            if (! std::isfinite (l) || ! std::isfinite (r)) { l = r = 0; panicReset(); }
            // transparent safety limiter above 0 dBFS
            l = std::fabs (l) > 0.95f ? std::copysign (0.95f + 0.05f * fastTanh ((std::fabs (l) - 0.95f) * 20.f), l) : l;
            r = std::fabs (r) > 0.95f ? std::copysign (0.95f + 0.05f * fastTanh ((std::fabs (r) - 0.95f) * 20.f), r) : r;
            outL[i] = l; outR[i] = r;
            pkL = std::max (pkL, std::fabs (l)); pkR = std::max (pkR, std::fabs (r));
            scope[sp] = 0.5f * (l + r); sp = (sp + 1) & (kScopeSize - 1);
        }
        scopePos.store (sp, std::memory_order_relaxed);
        meterL.store (std::max (pkL, meterL.load() * 0.85f)); meterR.store (std::max (pkR, meterR.load() * 0.85f));

        int act = 0; const Voice* newest = nullptr;
        for (auto& v : voices) if (v.active()) { ++act; if (newest == nullptr || v.age > newest->age) newest = &v; }
        activeVoices.store (act);
        for (int i = 0; i < 3; ++i)
        {
            lfoDisplay[i].store (newest ? newest->lfoValue (i) : ss.freeLfo[i]);
            envDisplay[i].store (newest ? newest->envValue (i) : 0.f);
        }
    }

    // note bookkeeping for mono/legato
    struct Held { int note; float vel; };

private:
    double sr = 44100, bpm = 120;
    int blockMax = 512;
    bool hq = false;
    Voice voices[kMaxVoices];
    std::vector<float> tmpL, tmpR;
    HalfbandDecimator dec[2];
    DCBlock dcL, dcR;
    Smoother masterSm;
    uint64_t ageCounter = 0;
    uint32_t seedCounter = 1;
    std::vector<Held> heldNotes;
    bool sustainDown = false;
    std::vector<int> sustained;
    Lfo freeLfo[3];
    float globalMod[MD_Count - MD_GlobalBase] {};
    float lastMonoPitch = 60;

    void panicReset()
    {
        for (auto& v : voices) v.kill();
        sat.reset(); flutter.reset(); dual.reset(); dub.reset(); reverb.reset();
    }

    void prepareShared (const Transport& tp, int n)
    {
        const PIdx& P = PIdx::get();
        ss.pv = &params;
        ss.sr = hq ? sr * 2 : sr;
        ss.bpm = bpm;
        for (int k = 0; k < 4; ++k) ss.macros[k] = params[P.macro[k]];
        for (int i = 0; i < 3; ++i) { ss.custom[i] = customShapes[i]; ss.userSample[i] = userSamples[i].get(); }
        ss.numRoutes = 0; ss.envTimeMods = false;
        for (int k = 0; k < kModSlots; ++k)
        {
            const int s = (int) params[P.m[k].src], d = (int) params[P.m[k].dst]; const float a = params[P.m[k].amt];
            if (s <= 0 || d <= 0 || std::fabs (a) < 1e-5f) continue;
            ss.routes[ss.numRoutes++] = { s, d, a };
            if (d >= MD_EnvBase && d < MD_LfoBase) ss.envTimeMods = true;
        }
        // free-running LFOs (tempo-locked to the host when it is playing)
        const double dt = (double) n / sr;
        for (int i = 0; i < 3; ++i)
        {
            const auto& L = P.l[i];
            const bool sync = params[L.sync] > 0.5f;
            const double beats = syncDivBeats ((int) params[L.div]);
            double hz = sync ? bpm / 60.0 / beats : params[L.rate];
            float v;
            if (sync && tp.playing)
            {
                double ph = std::fmod (tp.ppq / beats + params[L.phase], 1.0); if (ph < 0) ph += 1;
                freeLfo[i].phase = (float) ph;
                v = freeLfo[i].advance ((int) params[L.shape], 0.f, 0.0, customShapes[i]);
            }
            else v = freeLfo[i].advance ((int) params[L.shape], (float) hz, dt, customShapes[i]);
            if (params[L.pol] > 0.5f) v = 0.5f * (v + 1.f);
            ss.freeLfo[i] = v * params[L.depth];
        }
        // global (FX / master) modulation uses global sources and the newest voice
        float src[MS_Count] {};
        const Voice* newest = nullptr;
        for (auto& v : voices) if (v.active() && (newest == nullptr || v.age > newest->age)) newest = &v;
        if (newest) { src[MS_AmpEnv] = newest->envValue (0); src[MS_FiltEnv] = newest->envValue (1); src[MS_ModEnv] = newest->envValue (2);
                      src[MS_Vel] = newest->velocity; src[MS_Note] = (newest->glidePitch - 60.f) / 48.f; src[MS_Random] = newest->randomVal; src[MS_Gate] = newest->gate ? 1.f : 0.f; }
        for (int i = 0; i < 3; ++i) src[MS_Lfo1 + i] = params[P.l[i].mode] > 0.5f ? ss.freeLfo[i] : (newest ? newest->lfoValue (i) : 0.f);
        src[MS_ModWheel] = ss.modWheel; src[MS_Bend] = ss.bend; src[MS_AT] = ss.aftertouch;
        for (int k = 0; k < 4; ++k) src[MS_Macro1 + k] = ss.macros[k];
        std::fill (std::begin (globalMod), std::end (globalMod), 0.f);
        for (int r = 0; r < ss.numRoutes; ++r)
            if (ss.routes[r].dst >= MD_GlobalBase) globalMod[ss.routes[r].dst - MD_GlobalBase] += ss.routes[r].amt * src[ss.routes[r].src];
    }

    void renderVoices (float* L, float* R, int n, int os)
    {
        if (os == 1)
        {
            for (auto& v : voices) if (v.active()) v.render (ss, n, L, R);
            return;
        }
        int done = 0;
        while (done < n)
        {
            const int m = std::min (n - done, blockMax);
            const int m2 = m * 2;
            std::fill (tmpL.begin(), tmpL.begin() + m2, 0.f); std::fill (tmpR.begin(), tmpR.begin() + m2, 0.f);
            for (auto& v : voices) if (v.active()) v.render (ss, m2, tmpL.data(), tmpR.data());
            for (int i = 0; i < m; ++i)
            {
                L[done + i] += dec[0].process (tmpL[(size_t) (2 * i)], tmpL[(size_t) (2 * i + 1)]);
                R[done + i] += dec[1].process (tmpR[(size_t) (2 * i)], tmpR[(size_t) (2 * i + 1)]);
            }
            done += m;
        }
    }

    Voice* findVoice()
    {
        const int poly = std::clamp ((int) params[PIdx::get().poly], 1, kMaxVoices);
        int activeCount = 0;
        for (int i = 0; i < kMaxVoices; ++i) if (voices[i].active()) ++activeCount;
        if (activeCount < poly)
            for (auto& v : voices) if (! v.active()) return &v;
        // steal: oldest released voice first, then the oldest held voice
        Voice* best = nullptr;
        for (auto& v : voices) if (v.active() && ! v.gate && (best == nullptr || v.age < best->age)) best = &v;
        if (best == nullptr) for (auto& v : voices) if (v.active() && (best == nullptr || v.age < best->age)) best = &v;
        // a stolen voice gets a fast fade and a fresh voice takes over if one exists
        for (auto& v : voices) if (! v.active() && &v != best) { if (best) best->quickRelease(); return &v; }
        return best;
    }

    void noteOn (int note, float vel)
    {
        const PIdx& P = PIdx::get();
        const int mode = (int) params[P.voiceMode];
        heldNotes.erase (std::remove_if (heldNotes.begin(), heldNotes.end(), [&] (const Held& h) { return h.note == note; }), heldNotes.end());
        heldNotes.push_back ({ note, vel });
        const bool glideOn = params[P.glide] > 0.0005f;
        if (mode == 0)
        {
            // retrigger the same note on the same voice
            for (auto& v : voices) if (v.active() && v.note == note) { v.quickRelease(); }
            Voice* v = findVoice();
            if (v == nullptr) return;
            v->start (note, vel, false, glideOn, lastMonoPitch, ++ageCounter, ++seedCounter * 2654435761u, ss);
            lastMonoPitch = (float) note;
        }
        else
        {
            Voice* v = &voices[0];
            const bool legato = mode == 2 && v->active() && v->gate;
            const bool doGlide = glideOn && v->active() && (mode == 1 || legato);
            v->start (note, vel, legato, doGlide, v->glidePitch, ++ageCounter, ++seedCounter * 2654435761u, ss);
            lastMonoPitch = (float) note;
        }
    }
    void noteOff (int note)
    {
        const PIdx& P = PIdx::get();
        if (sustainDown) { sustained.push_back (note); return; }
        heldNotes.erase (std::remove_if (heldNotes.begin(), heldNotes.end(), [&] (const Held& h) { return h.note == note; }), heldNotes.end());
        const int mode = (int) params[P.voiceMode];
        if (mode == 0) { for (auto& v : voices) if (v.active() && v.note == note && v.gate) v.release(); return; }
        Voice& v = voices[0];
        if (v.note != note) return;
        if (! heldNotes.empty())
        {
            const Held h = heldNotes.back();   // fall back to the previous held note (mono note priority: last)
            v.start (h.note, h.vel, true, params[P.glide] > 0.0005f, v.glidePitch, ++ageCounter, ++seedCounter * 2654435761u, ss);
        }
        else v.release();
    }

    void handle (const MidiEv& ev)
    {
        switch (ev.type)
        {
            case MidiEv::NoteOn: if (ev.d2 > 0) noteOn (ev.d1, (float) ev.d2 / 127.f); else noteOff (ev.d1); break;
            case MidiEv::NoteOff: noteOff (ev.d1); break;
            case MidiEv::CC:
                if (ev.d1 == 1) ss.modWheel = (float) ev.d2 / 127.f;
                else if (ev.d1 == 64)
                {
                    const bool down = ev.d2 >= 64;
                    if (! down && sustainDown) { sustainDown = false; auto s = sustained; sustained.clear(); for (int nn : s) noteOff (nn); }
                    sustainDown = down;
                }
                else if (ev.d1 == 120 || ev.d1 == 123) { for (auto& v : voices) if (v.active()) v.release(); heldNotes.clear(); }
                break;
            case MidiEv::Bend: ss.bend = clampf ((float) (ev.d1 - 8192) / 8191.f, -1.f, 1.f); break;
            case MidiEv::AfterTouch: ss.aftertouch = (float) ev.d1 / 127.f; break;
            case MidiEv::AllOff: for (auto& v : voices) if (v.active()) v.release(); heldNotes.clear(); sustained.clear(); break;
        }
    }

    void applyFx (float* L, float* R, int n, const Transport&)
    {
        const PIdx& P = PIdx::get();
        auto gm = [&] (int d) { return globalMod[d - MD_GlobalBase]; };
        if (params[P.sat[0]] > 0.5f)
        {
            sat.p.mode = (int) params[P.sat[1]];
            sat.p.drive = clampf (params[P.sat[2]] + gm (MD_SatDrive), 0.f, 1.f);
            sat.p.tone = params[P.sat[3]];
            sat.p.mix = clampf (params[P.sat[4]] + gm (MD_SatMix), 0.f, 1.f);
            sat.p.outDb = params[P.sat[5]];
            sat.process (L, R, n);
        }
        if (params[P.flu[0]] > 0.5f)
        {
            flutter.p.wow = clampf (params[P.flu[1]] + gm (MD_FluWow), 0.f, 1.f);
            flutter.p.flutter = params[P.flu[2]]; flutter.p.detune = params[P.flu[3]]; flutter.p.lofi = params[P.flu[4]];
            flutter.p.noise = params[P.flu[5]]; flutter.p.tone = params[P.flu[6]];
            flutter.p.mix = clampf (params[P.flu[7]] + gm (MD_FluMix), 0.f, 1.f);
            flutter.process (L, R, n);
        }
        if (params[P.dw[0]] > 0.5f)
        {
            dual.p.mode = (int) params[P.dw[1]];
            dual.p.rate = params[P.dw[2]] * std::exp2 (gm (MD_DwRate) * 3.f);
            dual.p.depth = clampf (params[P.dw[3]] + gm (MD_DwDepth), 0.f, 1.f);
            dual.p.fb = params[P.dw[4]]; dual.p.width = params[P.dw[5]];
            dual.p.mix = clampf (params[P.dw[6]] + gm (MD_DwMix), 0.f, 1.f);
            dual.process (L, R, n);
        }
        if (params[P.dub[0]] > 0.5f)
        {
            const bool sync = params[P.dub[1]] > 0.5f;
            float t = sync ? (float) (60000.0 / bpm * syncDivBeats ((int) params[P.dub[2]])) : params[P.dub[3]];
            dub.p.timeMs = t * std::exp2 (gm (MD_DubTime));
            dub.p.fb = clampf (params[P.dub[4]] + gm (MD_DubFb), 0.f, 1.1f);
            dub.p.tone = params[P.dub[5]]; dub.p.wow = params[P.dub[6]]; dub.p.sat = params[P.dub[7]];
            dub.p.pingPong = params[P.dub[8]] > 0.5f;
            dub.p.mix = clampf (params[P.dub[9]] + gm (MD_DubMix), 0.f, 1.f);
            dub.process (L, R, n);
        }
        if (params[P.ag[0]] > 0.5f)
        {
            reverb.p.size = clampf (params[P.ag[1]] + gm (MD_RevSize), 0.f, 1.f);
            reverb.p.decay = clampf (params[P.ag[2]] * std::exp2 (gm (MD_RevDecay) * 2.f), 0.1f, 30.f);
            reverb.p.damp = params[P.ag[3]]; reverb.p.preMs = params[P.ag[4]]; reverb.p.mod = params[P.ag[5]]; reverb.p.width = params[P.ag[6]];
            reverb.p.mix = clampf (params[P.ag[7]] + gm (MD_RevMix), 0.f, 1.f);
            reverb.process (L, R, n);
        }
    }
};
} // namespace nova
