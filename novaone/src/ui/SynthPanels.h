// NOVA ONE - synth page panels (oscillators, voice, filters, arp, envelopes, LFOs, scope)
#pragma once
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace novaui
{
// poll helper: call fn when a cheap "signature" of the state changes
struct Poller : public Timer
{
    std::function<void()> fn;
    void timerCallback() override { if (fn) fn(); }
};

inline String P (const String& prefix, int i, const String& suffix) { return prefix + String (i) + "_" + suffix; }

//==============================================================================
class OscView : public Component
{
public:
    OscView (NovaProcessor& p, int idx) : proc (p), i (idx) {}
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        g.setColour (t.lcd); g.fillRoundedRectangle (r, 6);
        g.setColour (t.line.withAlpha (0.5f));
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX() + 4, r.getRight() - 4);
        const int mode = (int) proc.getParam (P ("osc", i + 1, "mode"));
        const float pos = proc.getParam (P ("osc", i + 1, "pos"));
        const bool on = proc.getParam (P ("osc", i + 1, "on")) > 0.5f;
        auto area = r.reduced (6, 8);
        Path path; Path fill;
        const int N = 180;
        if (mode == 2)
        {
            const auto* sd = proc.getSampleForDisplay (i);
            if (sd != nullptr && sd->length() > 0)
            {
                const int len = sd->length();
                const float st = proc.getParam (P ("osc", i + 1, "smp_start")), en = proc.getParam (P ("osc", i + 1, "smp_end"));
                for (int x = 0; x < (int) area.getWidth(); ++x)
                {
                    const int a = (int) ((double) x / area.getWidth() * len), b = jmin (len, (int) ((double) (x + 1) / area.getWidth() * len) + 1);
                    float mx = 0; for (int k = a; k < b; ++k) mx = jmax (mx, std::abs (sd->L[(size_t) k]));
                    const float px = area.getX() + (float) x;
                    fill.addRectangle (px, area.getCentreY() - mx * area.getHeight() * 0.5f, 1.f, jmax (1.f, mx * area.getHeight()));
                }
                g.setGradientFill (t.rainbow (area.getX(), area.getBottom(), area.getRight(), area.getY()));
                g.setOpacity (on ? 1.f : 0.35f);
                g.fillPath (fill);
                g.setOpacity (1.f);
                g.setColour (Colours::black.withAlpha (0.55f));
                g.fillRect (area.withWidth (area.getWidth() * st));
                g.fillRect (area.withLeft (area.getX() + area.getWidth() * en));
                g.setColour (t.warn); g.drawVerticalLine ((int) (area.getX() + area.getWidth() * jmax (st, st + pos * (1 - st))), area.getY(), area.getBottom());
                g.setColour (t.dim); g.setFont (uiFont (9.f, true));
                g.drawText (String (sd->name).toUpperCase(), r.reduced (6, 2), Justification::topLeft, true);
            }
            return;
        }
        for (int k = 0; k <= N; ++k)
        {
            const float ph = (float) k / N;
            float v = 0;
            if (mode == 1)
            {
                const auto& fc = nova::FactoryContent::get();
                const int ti = jlimit (0, (int) fc.tables.size() - 1, (int) proc.getParam (P ("osc", i + 1, "table")));
                v = fc.tables[(size_t) ti].sample (2, pos, ph);
            }
            else
            {
                const int w = (int) proc.getParam (P ("osc", i + 1, "wave"));
                switch (w)
                {
                    case 0: { const float saw = 2 * ph - 1, sq = ph < 0.5f ? 1.f : -1.f; v = saw * (1 - pos * 0.7f) + sq * pos * 0.7f; break; }
                    case 1: { const float pw = 0.5f - 0.42f * pos; v = ph < pw ? 1.f : -1.f; break; }
                    case 4: { const float pw = 0.25f - 0.2f * pos; v = ph < pw ? 1.f : -1.f; break; }
                    case 2: { const float k2 = 0.5f + 0.45f * pos; v = ph < k2 ? (2 * ph / k2 - 1) : (1 - 2 * (ph - k2) / (1 - k2)); break; }
                    case 3: { v = std::sin (MathConstants<float>::twoPi * ph); const float gg = 1 + pos * 3; if (gg > 1.001f) v = std::sin (v * gg * 1.5707963f); break; }
                    default: { Random rr ((int64) k * 7919); v = rr.nextFloat() * 2 - 1; v *= 0.7f; break; }
                }
            }
            const float x = area.getX() + area.getWidth() * ph, y = area.getCentreY() - v * area.getHeight() * 0.45f;
            if (k == 0) { path.startNewSubPath (x, y); fill.startNewSubPath (x, area.getCentreY()); }
            else path.lineTo (x, y);
            fill.lineTo (x, y);
        }
        fill.lineTo (area.getRight(), area.getCentreY()); fill.closeSubPath();
        const Colour c = t.section (i);
        g.setColour (c.withAlpha (on ? 0.18f : 0.06f)); g.fillPath (fill);
        g.setGradientFill (t.rainbow (area.getX(), area.getBottom(), area.getRight(), area.getY()));
        g.setOpacity (on ? 1.f : 0.3f);
        g.strokePath (path, PathStrokeType (2.f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setOpacity (1.f);
    }
private:
    NovaProcessor& proc; int i;
};

//==============================================================================
class OscPanel : public Component, public FileDragAndDropTarget
{
public:
    OscPanel (NovaProcessor& p, int idx)
        : proc (p), i (idx), s (p.apvts),
          on (s, P ("osc", idx + 1, "on"), "ON", T().section (idx)),
          mode (s, P ("osc", idx + 1, "mode")), wave (s, P ("osc", idx + 1, "wave")), table (s, P ("osc", idx + 1, "table")),
          oct (s, P ("osc", idx + 1, "oct"), "OCT"), semi (s, P ("osc", idx + 1, "semi"), "SEMI"),
          fine (s, P ("osc", idx + 1, "fine"), "FINE"), voices (s, P ("osc", idx + 1, "voices"), "VOICES"),
          view (p, idx),
          detune (s, P ("osc", idx + 1, "detune"), "Detune"), spread (s, P ("osc", idx + 1, "spread"), "Spread"),
          pan (s, P ("osc", idx + 1, "pan"), "Pan"), level (s, P ("osc", idx + 1, "level"), "Level"),
          fbal (s, P ("osc", idx + 1, "fbal"), "F1/F2"),
          sStart (s, P ("osc", idx + 1, "smp_start"), "Start"), sEnd (s, P ("osc", idx + 1, "smp_end"), "End"),
          sRoot (s, P ("osc", idx + 1, "smp_root"), "ROOT", [] (double v) { static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; const int k = (int) std::round (v); return String (n[k % 12]) + String (k / 12 - 1); }),
          sRev (s, P ("osc", idx + 1, "smp_rev"), "REV", T().section (idx)), sLoop (s, P ("osc", idx + 1, "smp_loop"), "LOOP", T().section (idx))
    {
        for (Component* c : std::initializer_list<Component*> { &on, &mode, &wave, &table, &sampleBox, &oct, &semi, &fine, &voices, &view, &posSlider,
                                                                 &detune, &spread, &pan, &level, &fbal, &sStart, &sEnd, &sRoot, &sRev, &sLoop, &loadBtn })
            addAndMakeVisible (c);
        posSlider.setSliderStyle (Slider::LinearHorizontal);
        posSlider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        posSlider.setPopupDisplayEnabled (true, true, nullptr, 900);
        posAtt = std::make_unique<APVTS::SliderAttachment> (s, P ("osc", idx + 1, "pos"), posSlider);
        loadBtn.setButtonText ("LOAD");
        loadBtn.setTooltip ("Load your own WAV / AIFF / FLAC one-shot (or drag a file onto this oscillator)");
        loadBtn.onClick = [this] { chooseFile(); };
        sampleBox.onChange = [this] { sampleChosen(); };
        sampleBox.setTooltip ("One-shot sample");
        fillSampleBox();
        for (auto* k : { &detune, &spread, &pan, &level, &fbal, &sStart, &sEnd }) k->slider.setColour (Slider::rotarySliderFillColourId, T().section (idx));
        poll.fn = [this] { refresh(); };
        poll.startTimerHz (12);
        refresh();
    }

    void paint (Graphics& g) override
    {
        drawCard (g, getLocalBounds().toFloat(), "OSC " + String (i + 1), T().section (i));
        g.setColour (T().dim); g.setFont (uiFont (9.f, true));
        g.drawText (posLabel, posLabelArea, Justification::centredLeft, false);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 4);
        auto title = r.removeFromTop (18);
        on.setBounds (title.removeFromRight (46).reduced (0, 1));
        r.removeFromTop (4);
        auto row = r.removeFromTop (20);
        mode.setBounds (row.removeFromLeft (row.getWidth() / 2 - 2)); row.removeFromLeft (4);
        wave.setBounds (row); table.setBounds (row); sampleBox.setBounds (row);
        r.removeFromTop (5);
        auto boxes = r.removeFromTop (28);
        const int bw = (boxes.getWidth() - 9) / 4;
        for (auto* b : { (Component*) &oct, (Component*) &semi, (Component*) &fine, (Component*) &voices }) { b->setBounds (boxes.removeFromLeft (bw)); boxes.removeFromLeft (3); }
        r.removeFromTop (5);
        view.setBounds (r.removeFromTop (62));
        r.removeFromTop (3);
        auto pr = r.removeFromTop (22);
        posLabelArea = pr.removeFromLeft (52).toFloat();
        posSlider.setBounds (pr);
        r.removeFromTop (2);
        auto k1 = r.removeFromTop (52);
        const int kw = k1.getWidth() / 4;
        for (auto* k : { &detune, &spread, &pan, &level }) k->setBounds (k1.removeFromLeft (kw));
        r.removeFromTop (2);
        auto k2 = r.removeFromTop (52);
        fbal.setBounds (k2.removeFromLeft (kw));
        sStart.setBounds (k2.removeFromLeft (kw)); sEnd.setBounds (k2.removeFromLeft (kw));
        sRoot.setBounds (k2.reduced (3, 10));
        r.removeFromTop (3);
        auto tg = r.removeFromTop (20);
        const int tw = tg.getWidth() / 3;
        sRev.setBounds (tg.removeFromLeft (tw).reduced (2, 0)); sLoop.setBounds (tg.removeFromLeft (tw).reduced (2, 0)); loadBtn.setBounds (tg.reduced (2, 0));
    }

    bool isInterestedInFileDrag (const StringArray& files) override
    {
        return files.size() == 1 && File (files[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
    }
    void filesDropped (const StringArray& files, int, int) override { proc.loadUserSample (i, File (files[0])); fillSampleBox(); }

private:
    NovaProcessor& proc; int i; APVTS& s;
    ParamToggle on;
    ParamCombo mode, wave, table;
    ComboBox sampleBox;
    ValueBox oct, semi, fine, voices;
    OscView view;
    Slider posSlider; std::unique_ptr<APVTS::SliderAttachment> posAtt;
    Knob detune, spread, pan, level, fbal, sStart, sEnd;
    ValueBox sRoot;
    ParamToggle sRev, sLoop;
    TextButton loadBtn;
    Poller poll;
    String posLabel { "POSITION" }; Rectangle<float> posLabelArea;
    int lastSig = -1;
    std::unique_ptr<FileChooser> chooser;

    void fillSampleBox()
    {
        sampleBox.clear (dontSendNotification);
        const auto names = nova::factoryOneShotNames();
        sampleBox.addSectionHeading ("Factory one-shots");
        for (int k = 0; k < (int) names.size(); ++k) sampleBox.addItem (names[(size_t) k], k + 1);
        sampleBox.addSeparator();
        const String user = proc.getUserSampleName (i);
        sampleBox.addItem (user.isNotEmpty() ? "User: " + user : "User sample (none)", 128);
        sampleBox.setItemEnabled (128, user.isNotEmpty());
        sampleBox.addItem ("Load file...", 200);
        syncSampleBox();
    }
    void syncSampleBox()
    {
        const int si = (int) proc.getParam (P ("osc", i + 1, "sample"));
        const int id = si >= (int) nova::factoryOneShotNames().size() ? 128 : si + 1;
        if (sampleBox.getSelectedId() != id) sampleBox.setSelectedId (id, dontSendNotification);
    }
    void sampleChosen()
    {
        const int id = sampleBox.getSelectedId();
        if (id == 200) { syncSampleBox(); chooseFile(); return; }
        if (id == 128) proc.setParam (P ("osc", i + 1, "sample"), 127.f);
        else if (id > 0) proc.setParam (P ("osc", i + 1, "sample"), (float) (id - 1));
    }
    void chooseFile()
    {
        chooser = std::make_unique<FileChooser> ("Load a one-shot sample", NovaProcessor::userSampleFolder(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            if (fc.getResult().existsAsFile() && proc.loadUserSample (i, fc.getResult())) fillSampleBox();
        });
    }
    void refresh()
    {
        const int m = (int) proc.getParam (P ("osc", i + 1, "mode"));
        const int w = (int) proc.getParam (P ("osc", i + 1, "wave"));
        wave.setVisible (m == 0); table.setVisible (m == 1); sampleBox.setVisible (m == 2);
        const bool smp = m == 2;
        for (Component* c : std::initializer_list<Component*> { &sStart, &sEnd, &sRoot, &sRev, &sLoop, &loadBtn }) c->setVisible (smp);
        const bool parallel = proc.getParam ("flt_routing") > 0.5f;
        fbal.setVisible (parallel);
        String pl = m == 1 ? "POSITION" : (m == 2 ? "START OFS" : (w == 1 || w == 4 ? "PULSE W" : (w == 5 ? "COLOUR" : (w == 0 ? "HOLLOW" : (w == 2 ? "SKEW" : "FOLD")))));
        if (pl != posLabel) { posLabel = pl; repaint(); }
        if (smp) syncSampleBox();
        // redraw the waveform when anything that shapes it moves
        int sig = m * 131 + w * 17 + (int) (proc.getParam (P ("osc", i + 1, "pos")) * 1000) + (int) proc.getParam (P ("osc", i + 1, "table")) * 7919
                + (int) proc.getParam (P ("osc", i + 1, "sample")) * 104729 + (int) (proc.getParam (P ("osc", i + 1, "smp_start")) * 997) * 3
                + (int) (proc.getParam (P ("osc", i + 1, "smp_end")) * 997) * 5 + (int) proc.getParam (P ("osc", i + 1, "on")) * 99991;
        if (sig != lastSig) { lastSig = sig; view.repaint(); }
    }
};

//==============================================================================
class FilterPanel : public Component
{
public:
    FilterPanel (NovaProcessor& p, int idx)
        : i (idx), s (p.apvts),
          on (s, P ("flt", idx + 1, "on"), "ON", T().section (idx + 3)),
          type (s, P ("flt", idx + 1, "type")), envsel (s, P ("flt", idx + 1, "envsel")),
          cutoff (s, P ("flt", idx + 1, "cutoff"), "Cutoff", T().section (idx + 3)), res (s, P ("flt", idx + 1, "res"), "Reso", T().section (idx + 3)),
          drive (s, P ("flt", idx + 1, "drive"), "Drive", T().section (idx + 3)), env (s, P ("flt", idx + 1, "env"), "Env Amt", T().section (idx + 3)),
          key (s, P ("flt", idx + 1, "key"), "Key", T().section (idx + 3))
    {
        for (Component* c : std::initializer_list<Component*> { &on, &type, &envsel, &cutoff, &res, &drive, &env, &key }) addAndMakeVisible (c);
    }
    void paint (Graphics& g) override { drawCard (g, getLocalBounds().toFloat(), i == 2 ? "FILTER 3" : "FILTER " + String (i + 1), T().section (i + 3)); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (7, 4);
        auto title = r.removeFromTop (18);
        on.setBounds (title.removeFromRight (40).reduced (0, 1));
        r.removeFromTop (4);
        type.setBounds (r.removeFromTop (20));
        r.removeFromTop (4);
        cutoff.setBounds (r.removeFromTop (70));
        r.removeFromTop (2);
        auto row = r.removeFromTop (54);
        res.setBounds (row.removeFromLeft (row.getWidth() / 2)); drive.setBounds (row);
        row = r.removeFromTop (54);
        env.setBounds (row.removeFromLeft (row.getWidth() / 2)); key.setBounds (row);
        r.removeFromTop (4);
        envsel.setBounds (r.removeFromTop (20));
    }
private:
    int i; APVTS& s;
    ParamToggle on;
    ParamCombo type, envsel;
    Knob cutoff, res, drive, env, key;
};

//==============================================================================
class VoicePanel : public Component
{
public:
    explicit VoicePanel (NovaProcessor& p)
        : s (p.apvts), mode (s, "voice_mode"), routing (s, "flt_routing"),
          poly (s, "polyphony", "VOICES"), bend (s, "bend_range", "BEND"),
          glide (s, "glide", "Glide", T().violet), drift (s, "drift", "Drift", T().violet), driftRate (s, "drift_rate", "Drift Rate", T().violet)
    {
        for (Component* c : std::initializer_list<Component*> { &mode, &routing, &poly, &bend, &glide, &drift, &driftRate }) addAndMakeVisible (c);
        routing.setTooltip ("Filter routing: Serial (F1 > F2 > F3) or Parallel (oscillators split between F1 and F2, then F3)");
    }
    void paint (Graphics& g) override
    {
        drawCard (g, getLocalBounds().toFloat(), "VOICE", T().violet);
        g.setColour (T().dim); g.setFont (uiFont (9.f, true));
        g.drawText ("FILTER ROUTING", routeLabel, Justification::centredLeft, false);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (7, 4);
        r.removeFromTop (22);
        mode.setBounds (r.removeFromTop (20));
        r.removeFromTop (5);
        auto boxes = r.removeFromTop (28);
        poly.setBounds (boxes.removeFromLeft (boxes.getWidth() / 2 - 2)); boxes.removeFromLeft (4); bend.setBounds (boxes);
        r.removeFromTop (4);
        glide.setBounds (r.removeFromTop (58));
        drift.setBounds (r.removeFromTop (58));
        driftRate.setBounds (r.removeFromTop (58));
        r.removeFromTop (6);
        routeLabel = r.removeFromTop (12).toFloat();
        routing.setBounds (r.removeFromTop (20));
    }
private:
    APVTS& s;
    ParamCombo mode, routing;
    ValueBox poly, bend;
    Knob glide, drift, driftRate;
    Rectangle<float> routeLabel;
};

//==============================================================================
class ArpPanel : public Component
{
public:
    explicit ArpPanel (NovaProcessor& p)
        : s (p.apvts), on (s, "arp_on", "ON", T().good), latch (s, "arp_latch", "LATCH", T().good),
          rate (s, "arp_rate"), dir (s, "arp_mode"), oct (s, "arp_oct", "OCT"),
          gate (s, "arp_gate", "Gate", T().good), swing (s, "arp_swing", "Swing", T().good)
    {
        for (Component* c : std::initializer_list<Component*> { &on, &latch, &rate, &dir, &oct, &gate, &swing }) addAndMakeVisible (c);
    }
    void paint (Graphics& g) override { drawCard (g, getLocalBounds().toFloat(), "ARPEGGIATOR", T().good); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (7, 4);
        auto title = r.removeFromTop (18);
        on.setBounds (title.removeFromRight (42).reduced (0, 1)); title.removeFromRight (4);
        latch.setBounds (title.removeFromRight (58).reduced (0, 1));
        r.removeFromTop (5);
        auto left = r.removeFromLeft (r.getWidth() - 96);
        rate.setBounds (left.removeFromTop (20)); left.removeFromTop (4);
        dir.setBounds (left.removeFromTop (20)); left.removeFromTop (4);
        oct.setBounds (left.removeFromTop (28).removeFromLeft (60));
        r.removeFromLeft (4);
        gate.setBounds (r.removeFromLeft (46).withHeight (54)); swing.setBounds (r.removeFromLeft (46).withHeight (54));
    }
private:
    APVTS& s;
    ParamToggle on, latch;
    ParamCombo rate, dir;
    ValueBox oct;
    Knob gate, swing;
};

//==============================================================================
// tab strip helper
class Tabs : public Component
{
public:
    Tabs (StringArray names, Colour c) : colour (c)
    {
        for (int k = 0; k < names.size(); ++k)
        {
            auto* b = buttons.add (new TextButton (names[k]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (4242);
            b->onClick = [this, k] { if (buttons[k]->getToggleState()) { selected = k; if (onChange) onChange (k); } };
            addAndMakeVisible (b);
        }
        buttons[0]->setToggleState (true, dontSendNotification);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        const int w = r.getWidth() / jmax (1, buttons.size());
        for (auto* b : buttons) b->setBounds (r.removeFromLeft (w).reduced (1, 0));
    }
    int selected = 0;
    std::function<void (int)> onChange;
private:
    OwnedArray<TextButton> buttons;
    Colour colour;
};

//==============================================================================
class EnvView : public Component
{
public:
    EnvView (NovaProcessor& p) : proc (p) {}
    int env = 0;
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        g.setColour (t.lcd); g.fillRoundedRectangle (r, 6);
        auto a = r.reduced (6, 6);
        const auto pts = handles (a);
        const float curve = proc.getParam (id ("curve"));
        const float e = std::pow (2.f, curve * 2.2f);
        const float s = proc.getParam (id ("s"));
        Path p; p.startNewSubPath (a.getX(), a.getBottom());
        auto seg = [&] (Point<float> p0, Point<float> p1, bool rise)
        {
            for (int k = 1; k <= 24; ++k)
            {
                const float u = (float) k / 24.f;
                const float shape = rise ? 1.f - std::pow (1.f - u, e) : std::pow (1.f - u, e);
                const float y = rise ? p0.y + (p1.y - p0.y) * shape : p1.y + (p0.y - p1.y) * shape;
                p.lineTo (p0.x + (p1.x - p0.x) * u, y);
            }
        };
        seg ({ a.getX(), a.getBottom() }, pts[0], true);
        seg (pts[0], pts[1], false);
        p.lineTo (pts[2].x - (pts[2].x - pts[1].x) * 0.0f, pts[1].y);
        const Point<float> sEnd { pts[1].x + (a.getRight() - pts[1].x) * 0.25f, a.getBottom() - s * a.getHeight() };
        p.lineTo (sEnd);
        seg (sEnd, pts[2], false);
        Path fill (p); fill.lineTo (pts[2].x, a.getBottom()); fill.closeSubPath();
        const Colour c = t.section (env == 0 ? 2 : (env == 1 ? 1 : 0));
        g.setGradientFill (ColourGradient (c.withAlpha (0.35f), a.getX(), a.getY(), c.withAlpha (0.02f), a.getX(), a.getBottom(), false));
        g.fillPath (fill);
        g.setGradientFill (t.rainbow (a.getX(), a.getBottom(), a.getRight(), a.getY()));
        g.strokePath (p, PathStrokeType (2.f, PathStrokeType::curved, PathStrokeType::rounded));
        for (int k = 0; k < 3; ++k)
        {
            g.setColour (k == drag ? t.warn : t.ink);
            g.fillEllipse (pts[(size_t) k].x - 4, pts[(size_t) k].y - 4, 8, 8);
        }
        // live level
        const float lv = proc.synth.envDisplay[env].load();
        g.setColour (t.warn.withAlpha (0.8f));
        g.fillRect (a.getRight() + 1, a.getBottom() - lv * a.getHeight(), 3.f, lv * a.getHeight());
    }
    void mouseDown (const MouseEvent& m) override
    {
        const auto pts = handles (getLocalBounds().toFloat().reduced (6, 6));
        drag = -1; float best = 14;
        for (int k = 0; k < 3; ++k) { const float d = pts[(size_t) k].getDistanceFrom (m.position); if (d < best) { best = d; drag = k; } }
        if (drag >= 0) for (auto* q : params()) if (q) q->beginChangeGesture();
        repaint();
    }
    void mouseDrag (const MouseEvent& m) override
    {
        if (drag < 0) return;
        auto a = getLocalBounds().toFloat().reduced (6, 6);
        const float seg = a.getWidth() * 0.25f;
        auto timeFrom = [&] (float px, float x0, float maxT)
        {
            const float u = jlimit (0.f, 1.f, (px - x0) / seg);
            return (std::pow (1.f + kCurve, u) - 1.f) / kCurve * maxT;
        };
        if (drag == 0) proc.setParam (id ("a"), jmax (0.0005f, timeFrom (m.position.x, a.getX(), 10.f)));
        if (drag == 1)
        {
            const auto pts = handles (a);
            proc.setParam (id ("d"), jmax (0.001f, timeFrom (m.position.x, pts[0].x, 10.f)));
            proc.setParam (id ("s"), jlimit (0.f, 1.f, (a.getBottom() - m.position.y) / a.getHeight()));
        }
        if (drag == 2)
        {
            const float x0 = a.getX() + a.getWidth() * 0.75f - seg * 0.0f;
            proc.setParam (id ("r"), jmax (0.001f, timeFrom (m.position.x, x0 - seg * 0.0f, 12.f)));
        }
        repaint();
    }
    void mouseUp (const MouseEvent&) override { if (drag >= 0) for (auto* q : params()) if (q) q->endChangeGesture(); drag = -1; repaint(); }
private:
    NovaProcessor& proc;
    int drag = -1;
    static constexpr float kCurve = 60.f;
    String id (const String& k) const { static const char* e[] = { "amp_", "fenv_", "menv_" }; return String (e[env]) + k; }
    std::vector<RangedAudioParameter*> params() { return { proc.apvts.getParameter (id ("a")), proc.apvts.getParameter (id ("d")), proc.apvts.getParameter (id ("s")), proc.apvts.getParameter (id ("r")) }; }
    float xFor (float t, float maxT, float seg) const { return std::log (1.f + kCurve * jlimit (0.f, 1.f, t / maxT)) / std::log (1.f + kCurve) * seg; }
    std::array<Point<float>, 3> handles (Rectangle<float> a) const
    {
        const float seg = a.getWidth() * 0.25f;
        const float ax = a.getX() + xFor (proc.getParam (id ("a")), 10.f, seg);
        const float dx = ax + xFor (proc.getParam (id ("d")), 10.f, seg);
        const float s = proc.getParam (id ("s"));
        const float rx0 = a.getX() + a.getWidth() * 0.75f;
        const float rx = rx0 + xFor (proc.getParam (id ("r")), 12.f, seg) * 0.98f;
        return { Point<float> { ax, a.getY() }, Point<float> { dx, a.getBottom() - s * a.getHeight() }, Point<float> { jmin (rx, a.getRight()), a.getBottom() } };
    }
};

class EnvPanel : public Component
{
public:
    explicit EnvPanel (NovaProcessor& p) : proc (p), tabs ({ "AMP", "FILTER", "MOD" }, T().accent2), view (p)
    {
        addAndMakeVisible (tabs); addAndMakeVisible (view);
        static const char* e[] = { "amp_", "fenv_", "menv_" };
        for (int k = 0; k < 3; ++k)
        {
            const String pre = e[k];
            const Colour c = T().section (k == 0 ? 2 : (k == 1 ? 1 : 0));
            auto add = [&] (const String& sfx, const String& lab) { auto kn = std::make_unique<Knob> (p.apvts, pre + sfx, lab, c); addChildComponent (*kn); sets[k].push_back (std::move (kn)); };
            add ("a", "A"); add ("d", "D"); add ("s", "S"); add ("r", "R"); add ("curve", "Curve"); add ("vel", "Vel");
        }
        tabs.onChange = [this] (int k) { view.env = k; show(); };
        show();
        poll.fn = [this] { view.repaint(); };
        poll.startTimerHz (20);
    }
    void paint (Graphics& g) override { drawCard (g, getLocalBounds().toFloat(), "ENVELOPES", T().accent2); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (7, 4);
        auto title = r.removeFromTop (18);
        tabs.setBounds (title.removeFromRight (150));
        r.removeFromTop (5);
        view.setBounds (r.removeFromTop (62).withTrimmedRight (5));
        r.removeFromTop (3);
        for (auto& set : sets)
        {
            auto row = r;
            const int w = row.getWidth() / (int) set.size();
            for (auto& k : set) k->setBounds (row.removeFromLeft (w).withHeight (jmin (48, row.getHeight())));
        }
    }
private:
    NovaProcessor& proc;
    Tabs tabs;
    EnvView view;
    std::vector<std::unique_ptr<Knob>> sets[3];
    Poller poll;
    void show() { for (int k = 0; k < 3; ++k) for (auto& kn : sets[k]) kn->setVisible (k == tabs.selected); view.repaint(); }
};

//==============================================================================
class LfoView : public Component
{
public:
    LfoView (NovaProcessor& p) : proc (p) {}
    int lfo = 0;
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        g.setColour (t.lcd); g.fillRoundedRectangle (r, 6);
        auto a = r.reduced (6, 6);
        g.setColour (t.line.withAlpha (0.4f)); g.drawHorizontalLine ((int) a.getCentreY(), a.getX(), a.getRight());
        const int shape = (int) proc.getParam ("lfo" + String (lfo + 1) + "_shape");
        nova::Lfo l; l.held = 0.6f; l.prevRand = -0.5f; l.nextRand = 0.7f;
        nova::LfoShape custom; custom.pts = proc.getLfoPoints (lfo);
        Path p;
        for (int k = 0; k <= 200; ++k)
        {
            const float ph = (float) k / 200.f;
            float v;
            if (shape == 5) v = (k < 50 ? 0.6f : k < 100 ? -0.3f : k < 150 ? 0.9f : -0.7f);
            else if (shape == 6) { const float tt = 0.5f - 0.5f * std::cos (MathConstants<float>::pi * std::fmod (ph * 2.f, 1.f)); v = ph < 0.5f ? -0.5f + 1.2f * tt : 0.7f - 1.4f * tt; }
            else v = l.shapeAt (shape, ph, custom);
            const float x = a.getX() + a.getWidth() * ph, y = a.getCentreY() - v * a.getHeight() * 0.46f;
            if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setGradientFill (t.rainbow (a.getX(), a.getBottom(), a.getRight(), a.getY()));
        g.strokePath (p, PathStrokeType (2.f, PathStrokeType::curved, PathStrokeType::rounded));
        if (shape == 7)
            for (auto& q : custom.pts)
            {
                const float x = a.getX() + a.getWidth() * q.first, y = a.getCentreY() - q.second * a.getHeight() * 0.46f;
                g.setColour (t.ink); g.fillEllipse (x - 3.5f, y - 3.5f, 7, 7);
            }
        else { g.setColour (t.dim.withAlpha (0.7f)); g.setFont (uiFont (8.5f)); g.drawText ("set shape to Custom to draw", a, Justification::bottomRight, false); }
        const float v = proc.synth.lfoDisplay[lfo].load();
        g.setColour (t.warn); g.fillEllipse (a.getRight() - 4, a.getCentreY() - v * a.getHeight() * 0.46f - 4, 8, 8);
    }
    void mouseDown (const MouseEvent& m) override
    {
        if (! editable()) return;
        auto a = getLocalBounds().toFloat().reduced (6, 6);
        pts = proc.getLfoPoints (lfo);
        drag = -1;
        for (int k = 0; k < (int) pts.size(); ++k)
        {
            const Point<float> q { a.getX() + a.getWidth() * pts[(size_t) k].first, a.getCentreY() - pts[(size_t) k].second * a.getHeight() * 0.46f };
            if (q.getDistanceFrom (m.position) < 8) drag = k;
        }
        if (drag < 0 && pts.size() < 16)
        {
            pts.push_back (toPoint (m.position, a));
            std::sort (pts.begin(), pts.end());
            for (int k = 0; k < (int) pts.size(); ++k) if (std::abs (pts[(size_t) k].first - toPoint (m.position, a).first) < 1e-6f) drag = k;
            proc.setLfoPoints (lfo, pts);
        }
        repaint();
    }
    void mouseDrag (const MouseEvent& m) override
    {
        if (! editable() || drag < 0) return;
        auto a = getLocalBounds().toFloat().reduced (6, 6);
        auto q = toPoint (m.position, a);
        if (drag == 0) q.first = 0; else if (drag == (int) pts.size() - 1) q.first = 1;
        else q.first = jlimit (pts[(size_t) drag - 1].first + 0.005f, pts[(size_t) drag + 1].first - 0.005f, q.first);
        pts[(size_t) drag] = q;
        proc.setLfoPoints (lfo, pts);
        repaint();
    }
    void mouseDoubleClick (const MouseEvent&) override
    {
        if (! editable() || drag <= 0 || drag >= (int) pts.size() - 1) return;
        pts.erase (pts.begin() + drag); proc.setLfoPoints (lfo, pts); drag = -1; repaint();
    }
private:
    NovaProcessor& proc;
    std::vector<std::pair<float, float>> pts;
    int drag = -1;
    bool editable() const { return (int) proc.getParam ("lfo" + String (lfo + 1) + "_shape") == 7; }
    std::pair<float, float> toPoint (Point<float> p, Rectangle<float> a) const
    {
        return { jlimit (0.f, 1.f, (p.x - a.getX()) / a.getWidth()), jlimit (-1.f, 1.f, (a.getCentreY() - p.y) / (a.getHeight() * 0.46f)) };
    }
};

class LfoPanel : public Component
{
public:
    explicit LfoPanel (NovaProcessor& p) : proc (p), tabs ({ "1", "2", "3" }, T().accent3), view (p)
    {
        addAndMakeVisible (tabs); addAndMakeVisible (view);
        for (int k = 0; k < 3; ++k)
        {
            const String pre = "lfo" + String (k + 1) + "_";
            auto& S = sets[k];
            S.shape = std::make_unique<ParamCombo> (p.apvts, pre + "shape");
            S.div = std::make_unique<ParamCombo> (p.apvts, pre + "div");
            S.mode = std::make_unique<ParamCombo> (p.apvts, pre + "mode");
            S.pol = std::make_unique<ParamCombo> (p.apvts, pre + "polarity");
            S.sync = std::make_unique<ParamToggle> (p.apvts, pre + "sync", "SYNC", T().accent3);
            S.rate = std::make_unique<Knob> (p.apvts, pre + "rate", "Rate", T().accent3);
            S.depth = std::make_unique<Knob> (p.apvts, pre + "depth", "Depth", T().accent3);
            S.fade = std::make_unique<Knob> (p.apvts, pre + "fade", "Fade", T().accent3);
            S.phase = std::make_unique<Knob> (p.apvts, pre + "phase", "Phase", T().accent3);
            for (Component* c : std::initializer_list<Component*> { S.shape.get(), S.div.get(), S.mode.get(), S.pol.get(), S.sync.get(), S.rate.get(), S.depth.get(), S.fade.get(), S.phase.get() })
                addChildComponent (c);
        }
        tabs.onChange = [this] (int k) { view.lfo = k; show(); };
        poll.fn = [this] { show(); view.repaint(); };
        poll.startTimerHz (20);
        show();
    }
    void paint (Graphics& g) override { drawCard (g, getLocalBounds().toFloat(), "LFO", T().accent3); }
    void resized() override
    {
        for (int k = 0; k < 3; ++k)
        {
            auto& S = sets[k];
            auto r = getLocalBounds().reduced (7, 4);
            auto title = r.removeFromTop (18);
            tabs.setBounds (title.removeFromRight (84));
            title.removeFromLeft (34);
            S.shape->setBounds (title.removeFromLeft (title.getWidth() - 4));
            r.removeFromTop (5);
            view.setBounds (r.removeFromTop (54));
            r.removeFromTop (4);
            auto row = r.removeFromTop (20);
            S.sync->setBounds (row.removeFromLeft (58)); row.removeFromLeft (3);
            S.mode->setBounds (row.removeFromLeft (64)); row.removeFromLeft (3);
            S.pol->setBounds (row);
            r.removeFromTop (3);
            auto kr = r.removeFromTop (50);
            const int w = kr.getWidth() / 4;
            auto first = kr.removeFromLeft (w);
            S.rate->setBounds (first); S.div->setBounds (first.withSizeKeepingCentre (first.getWidth(), 20));
            S.depth->setBounds (kr.removeFromLeft (w)); S.fade->setBounds (kr.removeFromLeft (w)); S.phase->setBounds (kr);
        }
    }
private:
    NovaProcessor& proc;
    Tabs tabs;
    LfoView view;
    struct Set { std::unique_ptr<ParamCombo> shape, div, mode, pol; std::unique_ptr<ParamToggle> sync; std::unique_ptr<Knob> rate, depth, fade, phase; } sets[3];
    Poller poll;
    void show()
    {
        for (int k = 0; k < 3; ++k)
        {
            auto& S = sets[k];
            const bool vis = k == tabs.selected;
            const bool sync = proc.getParam ("lfo" + String (k + 1) + "_sync") > 0.5f;
            for (Component* c : std::initializer_list<Component*> { S.shape.get(), S.mode.get(), S.pol.get(), S.sync.get(), S.depth.get(), S.fade.get(), S.phase.get() })
                if (c->isVisible() != vis) c->setVisible (vis);
            if (S.rate->isVisible() != (vis && ! sync)) S.rate->setVisible (vis && ! sync);
            if (S.div->isVisible() != (vis && sync)) S.div->setVisible (vis && sync);
        }
    }
};

//==============================================================================
class Scope : public Component, private Timer
{
public:
    explicit Scope (NovaProcessor& p) : proc (p) { startTimerHz (30); }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        g.setColour (t.lcd); g.fillRoundedRectangle (r, 8);
        g.setColour (t.line.withAlpha (0.35f));
        for (int k = 1; k < 8; ++k) g.drawVerticalLine ((int) (r.getX() + r.getWidth() * k / 8.f), r.getY() + 4, r.getBottom() - 4);
        for (int k = 1; k < 4; ++k) g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * k / 4.f), r.getX() + 4, r.getRight() - 4);
        // trigger on a rising zero crossing so the trace stands still
        const int N = nova::Synth::kScopeSize, show = 700;
        const int wp = proc.synth.scopePos.load();
        int start = (wp - show - 600 + N * 4) % N;
        for (int k = 0; k < 600; ++k)
        {
            const int a = (start + k) % N, b = (start + k + 1) % N;
            if (proc.synth.scope[a] <= 0 && proc.synth.scope[b] > 0) { start = b; break; }
        }
        Path p;
        float mx = 0.05f;
        for (int k = 0; k < show; ++k) mx = jmax (mx, std::abs (proc.synth.scope[(start + k) % N]));
        const float gain = jmin (8.f, 0.9f / mx);
        auto a = r.reduced (6, 8);
        for (int k = 0; k < show; ++k)
        {
            const float v = proc.synth.scope[(start + k) % N] * gain;
            const float x = a.getX() + a.getWidth() * k / (float) (show - 1), y = a.getCentreY() - v * a.getHeight() * 0.5f;
            if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (t.accent.withAlpha (0.25f)); g.strokePath (p, PathStrokeType (6.f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setGradientFill (t.rainbow (a.getX(), a.getCentreY(), a.getRight(), a.getCentreY()));
        g.strokePath (p, PathStrokeType (2.f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (t.dim); g.setFont (uiFont (9.f, true));
        g.drawText ("SCOPE", r.reduced (8, 4), Justification::topLeft, false);
        g.drawText (String (proc.synth.activeVoices.load()) + " VOICES", r.reduced (8, 4), Justification::topRight, false);
    }
private:
    NovaProcessor& proc;
    void timerCallback() override { repaint(); }
};
} // namespace novaui
