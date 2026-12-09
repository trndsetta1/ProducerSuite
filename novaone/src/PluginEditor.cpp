#include "PluginEditor.h"
#include "ui/Pages.h"

using namespace juce;
using namespace novaui;

namespace
{
//==============================================================================
class Meter : public Component, private Timer
{
public:
    explicit Meter (NovaProcessor& p) : proc (p) { startTimerHz (30); }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        const float v[2] = { proc.synth.meterL.load(), proc.synth.meterR.load() };
        for (int c = 0; c < 2; ++c)
        {
            auto bar = r.removeFromTop (r.getHeight() / (2 - c)).reduced (0, 1);
            g.setColour (t.lcd); g.fillRoundedRectangle (bar, 2);
            const float db = jlimit (-60.f, 3.f, Decibels::gainToDecibels (v[c], -60.f));
            const float w = bar.getWidth() * (db + 60.f) / 63.f;
            g.setGradientFill (ColourGradient (t.good, bar.getX(), 0, t.accent, bar.getRight(), 0, false));
            g.fillRoundedRectangle (bar.withWidth (w), 2);
        }
    }
private:
    NovaProcessor& proc;
    void timerCallback() override { repaint(); }
};

//==============================================================================
class Wheel : public Component
{
public:
    Wheel (const String& n, bool spring) : name (n), springBack (spring) {}
    std::function<void (float)> onChange;
    float value = 0;                 // -1..1 (pitch) or 0..1 (mod)
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        auto slot = r.withTrimmedBottom (14).reduced (4, 2);
        g.setColour (Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (slot, 6);
        auto wheel = slot.reduced (3);
        g.setGradientFill (ColourGradient (t.panel2.brighter (0.2f), wheel.getX(), 0, t.panel.darker (0.5f), wheel.getRight(), 0, false));
        g.fillRoundedRectangle (wheel, 5);
        // ridges
        const float norm = springBack ? (value + 1.f) * 0.5f : value;
        const float off = norm * 40.f;
        g.setColour (Colours::white.withAlpha (0.12f));
        for (float y = wheel.getY() + std::fmod (off, 8.f); y < wheel.getBottom(); y += 8.f) g.drawHorizontalLine ((int) y, wheel.getX() + 2, wheel.getRight() - 2);
        const float y = wheel.getBottom() - norm * wheel.getHeight();
        auto mark = Rectangle<float> (wheel.getX(), y - 3, wheel.getWidth(), 6);
        g.setGradientFill (t.rainbow (mark.getX(), y, mark.getRight(), y));
        g.fillRoundedRectangle (mark, 3);
        glow (g, springBack ? t.accent3 : t.accent, mark, 16, 0.4f);
        g.setColour (t.dim); g.setFont (uiFont (9.f, true));
        g.drawText (name, r.removeFromBottom (12), Justification::centred, false);
    }
    void mouseDown (const MouseEvent& e) override { startVal = value; mouseDrag (e); }
    void mouseDrag (const MouseEvent& e) override
    {
        const float h = (float) getHeight() - 20.f;
        const float delta = -(float) e.getDistanceFromDragStartY() / h * (springBack ? 2.f : 1.f);
        set (jlimit (springBack ? -1.f : 0.f, 1.f, startVal + delta));
    }
    void mouseUp (const MouseEvent&) override { if (springBack) set (0.f); }
    void mouseDoubleClick (const MouseEvent&) override { set (0.f); }
    void set (float v) { value = v; if (onChange) onChange (v); repaint(); }
private:
    String name; bool springBack; float startVal = 0;
};

//==============================================================================
class Keys : public MidiKeyboardComponent
{
public:
    Keys (MidiKeyboardState& s) : MidiKeyboardComponent (s, horizontalKeyboard)
    {
        setScrollButtonsVisible (false);
        setAvailableRange (24, 108);
        setLowestVisibleKey (36);
        setOctaveForMiddleC (4);
        setKeyPressBaseOctave (5);
        setColour (keySeparatorLineColourId, Colours::transparentBlack);
        setColour (shadowColourId, Colours::transparentBlack);
        setColour (upDownButtonBackgroundColourId, Colours::transparentBlack);
    }
    void drawWhiteNote (int note, Graphics& g, Rectangle<float> area, bool down, bool over, Colour, Colour) override
    {
        const auto& t = T();
        auto r = area.reduced (1.f, 0).withTrimmedBottom (2);
        if (down) g.setGradientFill (t.rainbow (r.getX(), r.getBottom(), r.getRight(), r.getY()));
        else g.setGradientFill (ColourGradient (Colour (0xfff7f2ff), r.getX(), r.getY(), Colour (over ? 0xffe5d6ff : 0xffd9c9f5), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 4.f);
        g.setColour (Colours::black.withAlpha (0.25f)); g.drawRoundedRectangle (r, 4.f, 1.f);
        if (note % 12 == 0)
        {
            g.setColour (Colour (0xff6c4bb3)); g.setFont (uiFont (9.f, true));
            g.drawText ("C" + String (note / 12 - 1), r.removeFromBottom (16), Justification::centred, false);
        }
        if (down) glow (g, t.accent, r.removeFromBottom (10), 22, 0.5f);
    }
    void drawBlackNote (int, Graphics& g, Rectangle<float> area, bool down, bool over, Colour) override
    {
        const auto& t = T();
        auto r = area.withTrimmedBottom (2);
        if (down) g.setGradientFill (ColourGradient (t.accent, r.getX(), r.getY(), t.accent2, r.getX(), r.getBottom(), false));
        else g.setGradientFill (ColourGradient (Colour (over ? 0xff4a2a8a : 0xff2a1356), r.getX(), r.getY(), Colour (0xff0b0420), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 3.f);
        g.setColour (Colours::white.withAlpha (0.15f)); g.fillRoundedRectangle (r.reduced (r.getWidth() * 0.2f, 2).withHeight (r.getHeight() * 0.6f), 2.f);
    }
};

//==============================================================================
class PresetBar : public Component
{
public:
    explicit PresetBar (NovaProcessor& p) : proc (p)
    {
        for (auto* b : { &prev, &next, &fav, &save, &browse }) addAndMakeVisible (b);
        prev.setButtonText ("<"); next.setButtonText (">");
        fav.setButtonText (String::fromUTF8 ("\xe2\x98\x85")); fav.setTooltip ("Add to / remove from favourites");
        save.setButtonText ("SAVE"); browse.setButtonText ("BROWSE");
        prev.onClick = [this] { proc.stepPreset (-1, subset ? subset() : nullptr); };
        next.onClick = [this] { proc.stepPreset (+1, subset ? subset() : nullptr); };
        fav.onClick = [this] { proc.toggleFavourite (proc.presetName); repaint(); };
        save.onClick = [this] { saveDialog(); };
    }
    std::function<const std::vector<int>*()> subset;
    TextButton browse;
    void paint (Graphics& g) override
    {
        const auto& t = T();
        g.setColour (t.lcd); g.fillRoundedRectangle (lcd, 8);
        g.setColour (t.line); g.drawRoundedRectangle (lcd, 8, 1);
        g.setColour (t.accent3); g.setFont (monoFont (15.f, true));
        g.drawText (proc.presetName, lcd.reduced (12, 4).withTrimmedBottom (14), Justification::centredLeft, true);
        g.setColour (t.dim); g.setFont (uiFont (10.f));
        g.drawText (proc.presetBank + (proc.presetType.isNotEmpty() ? "  |  " + proc.presetType : String()), lcd.reduced (12, 5), Justification::bottomLeft, true);
        fav.setColour (TextButton::textColourOffId, proc.isFavourite (proc.presetName) ? t.warn : t.dim);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 6);
        prev.setBounds (r.removeFromLeft (28)); r.removeFromLeft (3); next.setBounds (r.removeFromLeft (28)); r.removeFromLeft (6);
        browse.setBounds (r.removeFromRight (74)); r.removeFromRight (4);
        save.setBounds (r.removeFromRight (56)); r.removeFromRight (4);
        fav.setBounds (r.removeFromRight (30)); r.removeFromRight (6);
        lcd = r.toFloat();
    }
private:
    NovaProcessor& proc;
    TextButton prev, next, fav, save;
    Rectangle<float> lcd;
    void saveDialog()
    {
        auto* w = new AlertWindow ("Save preset", "Name your sound:", MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", proc.presetName == "INIT" ? "MY SOUND" : proc.presetName);
        w->addComboBox ("type", { "BASS", "LEAD", "PAD", "KEYS", "PLUCK", "ARP", "BELL", "BRASS", "CHORD", "FX", "ONE NOTE" }, "Type");
        w->addButton ("Save", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int r)
        {
            if (r == 1)
            {
                const String name = w->getTextEditorContents ("name").trim().toUpperCase();
                if (name.isNotEmpty()) proc.saveUserPreset (name, w->getComboBoxComponent ("type")->getText());
            }
        }), true);
    }
};

//==============================================================================
class MacroStrip : public Component
{
public:
    explicit MacroStrip (NovaProcessor& p) : proc (p)
    {
        for (int k = 0; k < 4; ++k)
        {
            knobs.add (new Knob (p.apvts, "macro" + String (k + 1), {}, T().section (k)));
            addAndMakeVisible (knobs.getLast());
            auto* l = labels.add (new Label ({}, p.macroNames[k]));
            l->setEditable (false, true);
            l->setJustificationType (Justification::centred);
            l->setFont (uiFont (10.f, true));
            l->setColour (Label::textColourId, T().ink);
            l->setTooltip ("Double-click to rename. Assign macros in the MATRIX page.");
            l->onTextChange = [this, k, l] { proc.macroNames[k] = l->getText().toUpperCase().substring (0, 12); };
            addAndMakeVisible (l);
        }
    }
    void refresh() { for (int k = 0; k < 4; ++k) labels[k]->setText (proc.macroNames[k].toUpperCase(), dontSendNotification); }
    void paint (Graphics& g) override
    {
        g.setColour (T().dim); g.setFont (uiFont (9.f, true));
        for (int k = 0; k < 4; ++k) g.drawText ("MACRO " + String (k + 1), knobs[k]->getBounds().translated (0, -10).withHeight (10), Justification::centred, false);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        const int w = r.getWidth() / 4;
        for (int k = 0; k < 4; ++k)
        {
            auto c = r.removeFromLeft (w);
            labels[k]->setBounds (c.removeFromBottom (14));
            c.removeFromTop (10);
            knobs[k]->setBounds (c.withSizeKeepingCentre (jmin (c.getWidth(), c.getHeight()), c.getHeight()));
        }
    }
private:
    NovaProcessor& proc;
    OwnedArray<Knob> knobs;
    OwnedArray<Label> labels;
};

//==============================================================================
class OneStrip : public Component, public DragAndDropContainer
{
public:
    explicit OneStrip (NovaProcessor& p) : proc (p), on (p.apvts, "one_on", "ON", T().warn), mood (p.apvts, "one_mood")
    {
        for (Component* c : std::initializer_list<Component*> { &on, &mood, &dice, &edit, &exportBtn, &prevMood, &nextMood }) addAndMakeVisible (c);
        dice.setButtonText ("DICE"); dice.setTooltip ("Roll a new melody");
        dice.onClick = [this] { proc.rollDice(); };
        edit.setButtonText ("EDIT");
        exportBtn.setButtonText ("EXPORT MIDI"); exportBtn.setTooltip ("Click to save a .mid file, or drag it into your DAW");
        exportBtn.onClick = [this] { proc.exportOneNoteMidi().revealToUser(); };
        exportBtn.addMouseListener (this, false);
        prevMood.setButtonText ("<"); nextMood.setButtonText (">");
        prevMood.onClick = [this] { proc.setParam ("one_mood", (float) (((int) proc.getParam ("one_mood") + 4) % 5)); };
        nextMood.onClick = [this] { proc.setParam ("one_mood", (float) (((int) proc.getParam ("one_mood") + 1) % 5)); };
    }
    TextButton edit;
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.eventComponent == &exportBtn && e.getDistanceFromDragStart() > 8 && ! dragging)
        {
            dragging = true;
            performExternalDragDropOfFiles ({ proc.exportOneNoteMidi().getFullPathName() }, false, nullptr, [this] { dragging = false; });
        }
    }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        g.setColour (t.lcd); g.fillRoundedRectangle (lcd, 8);
        g.setColour (proc.getParam ("one_on") > 0.5f ? t.warn : t.line); g.drawRoundedRectangle (lcd, 8, 1);
        const int root = proc.oneNote.displayRoot.load();
        int sc = proc.oneNote.displayScale.load();
        String key = root < 0 ? String ("READY") : String (nova::noteName (root)) + " " + String (nova::scaleNames()[(size_t) jlimit (0, 9, sc)]).toUpperCase();
        g.setColour (t.warn); g.setFont (monoFont (12.5f, true));
        g.drawText ("ONE NOTE ENGINE - " + key, lcd.reduced (10, 3).removeFromTop (lcd.getHeight() * 0.5f), Justification::centredLeft, true);
        if (proc.oneNote.playing.load())
        {
            auto bar = lcd.reduced (10, 4).removeFromBottom (3);
            g.setColour (t.line); g.fillRect (bar);
            g.setColour (t.warn); g.fillRect (bar.withWidth (bar.getWidth() * proc.oneNote.displayPhase.load()));
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 4);
        on.setBounds (r.removeFromLeft (48).reduced (0, 12)); r.removeFromLeft (6);
        exportBtn.setBounds (r.removeFromRight (92).reduced (0, 12)); r.removeFromRight (4);
        edit.setBounds (r.removeFromRight (46).reduced (0, 12)); r.removeFromRight (4);
        dice.setBounds (r.removeFromRight (50).reduced (0, 12)); r.removeFromRight (6);
        lcd = r.toFloat();
        auto bottom = r.reduced (8, 4).removeFromBottom (r.getHeight() / 2 - 2).withTrimmedBottom (4);
        prevMood.setBounds (bottom.removeFromLeft (20)); nextMood.setBounds (bottom.removeFromRight (20));
        mood.setBounds (bottom.reduced (3, 0));
    }
private:
    NovaProcessor& proc;
    ParamToggle on;
    ParamCombo mood;
    TextButton dice, exportBtn, prevMood, nextMood;
    Rectangle<float> lcd;
    bool dragging = false;
};
} // namespace

//==============================================================================
struct NovaEditor::Content : public Component, private Timer
{
    NovaProcessor& proc;
    // header
    TextButton tabSynth { "SYNTH" }, tabMatrix { "MATRIX" }, tabFx { "FX" }, tabOne { "ONE NOTE" };
    ParamToggle hq;
    Knob master;
    Meter meter;
    // synth page
    Component synthPage;
    std::unique_ptr<OscPanel> osc[3];
    VoicePanel voice;
    std::unique_ptr<FilterPanel> flt[3];
    ArpPanel arp;
    EnvPanel env;
    LfoPanel lfo;
    Scope scope;
    // other pages
    MatrixPage matrix;
    FxPage fx;
    OnePage one;
    Browser browser;
    // strip + keyboard
    PresetBar presets;
    MacroStrip macros;
    OneStrip oneStrip;
    Wheel pitch { "PITCH", true }, mod { "MOD", false };
    Keys keys;
    int page = 0;
    String lastPresetName;

    explicit Content (NovaProcessor& p)
        : proc (p), hq (p.apvts, "hq", "HQ", T().good), master (p.apvts, "master_vol", {}, T().accent), meter (p),
          voice (p), arp (p), env (p), lfo (p), scope (p), matrix (p), fx (p), one (p), browser (p),
          presets (p), macros (p), oneStrip (p), keys (p.keyboardState)
    {
        for (int k = 0; k < 3; ++k)
        {
            osc[k] = std::make_unique<OscPanel> (p, k); synthPage.addAndMakeVisible (*osc[k]);
            flt[k] = std::make_unique<FilterPanel> (p, k); synthPage.addAndMakeVisible (*flt[k]);
        }
        for (Component* c : std::initializer_list<Component*> { &voice, &arp, &env, &lfo, &scope }) synthPage.addAndMakeVisible (c);
        for (Component* c : std::initializer_list<Component*> { &tabSynth, &tabMatrix, &tabFx, &tabOne, &hq, &master, &meter, &synthPage, &matrix, &fx, &one,
                                                                 &presets, &macros, &oneStrip, &pitch, &mod, &keys })
            addAndMakeVisible (c);
        addChildComponent (browser);
        master.slider.setTooltip ("Master volume");
        hq.setTooltip ("HQ: run the voices at 2x sample rate (cleaner filters & high notes, more CPU)");
        int k = 0;
        for (auto* b : { &tabSynth, &tabMatrix, &tabFx, &tabOne })
        {
            b->setClickingTogglesState (true); b->setRadioGroupId (1);
            const int idx = k++;
            b->onClick = [this, idx] { showPage (idx); };
        }
        tabSynth.setToggleState (true, dontSendNotification);
        presets.browse.onClick = [this] { toggleBrowser(); };
        presets.subset = [this]() -> const std::vector<int>* { return &browser.currentRows(); };
        browser.onClose = [this] { browser.setVisible (false); };
        oneStrip.edit.onClick = [this] { tabOne.setToggleState (true, sendNotification); };
        pitch.onChange = [this] (float v) { proc.uiBend.store (v); };
        mod.onChange = [this] (float v) { proc.uiModWheel.store (v); };
        proc.onPresetChanged = [this] { macros.refresh(); presets.repaint(); browser.repaint(); };
        macros.refresh();
        showPage (0);
        startTimerHz (15);
    }
    ~Content() override { proc.onPresetChanged = nullptr; }

    void showPage (int idx)
    {
        page = idx;
        synthPage.setVisible (idx == 0); matrix.setVisible (idx == 1); fx.setVisible (idx == 2); one.setVisible (idx == 3);
        browser.setVisible (false);
    }
    void toggleBrowser()
    {
        browser.setVisible (! browser.isVisible());
        if (browser.isVisible()) { browser.refilter(); browser.toFront (true); browser.focusTable(); }
    }

    void timerCallback() override
    {
        if (proc.presetName != lastPresetName) { lastPresetName = proc.presetName; presets.repaint(); macros.refresh(); }
        oneStrip.repaint();
    }

    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        g.fillAll (t.bg);
        glow (g, t.accent, { r.getWidth() * 0.15f, 30, 1, 1 }, r.getWidth() * 0.45f, 0.22f);
        glow (g, t.accent3, { r.getWidth() * 0.85f, r.getHeight() * 0.35f, 1, 1 }, r.getWidth() * 0.4f, 0.16f);
        glow (g, t.accent2, { r.getWidth() * 0.5f, r.getHeight() * 1.05f, 1, 1 }, r.getWidth() * 0.5f, 0.2f);
        // instrument body with neon side cheeks (instead of wood)
        auto body = r.reduced (4, 4);
        auto cheekL = body.removeFromLeft (8), cheekR = body.removeFromRight (8);
        for (auto c : { cheekL, cheekR })
        {
            g.setGradientFill (ColourGradient (t.accent, c.getX(), c.getY(), t.violet, c.getX(), c.getBottom(), false));
            g.fillRoundedRectangle (c, 4);
        }
        g.setColour (t.body.withAlpha (0.55f)); g.fillRoundedRectangle (body, 10);
        // header
        auto head = getLocalBounds().toFloat().reduced (14, 6).removeFromTop (36);
        Path logo; GlyphArrangement ga;
        ga.addLineOfText (uiFont (26.f, true), "NOVA", head.getX() + 6, head.getCentreY() + 9);
        ga.createPath (logo);
        g.setGradientFill (t.rainbow (head.getX(), head.getY(), head.getX() + 90, head.getBottom()));
        g.fillPath (logo);
        g.setColour (t.ink); g.setFont (uiFont (26.f));
        g.drawText ("ONE", Rectangle<float> (head.getX() + 80, head.getY(), 70, head.getHeight()), Justification::centredLeft, false);
        g.setColour (t.dim); g.setFont (uiFont (9.f, true));
        g.drawText ("MASTER", master.getBounds().toFloat().translated (-48, 0).withWidth (46), Justification::centredRight, false);
        g.drawText (String (proc.lastBpm.load(), 0) + " BPM", meter.getBounds().toFloat().translated (0, 11), Justification::centred, false);
        // keyboard bed
        auto bed = keyBed.toFloat();
        g.setGradientFill (ColourGradient (Colour (0xff1a0b3c), bed.getX(), bed.getY(), Colour (0xff07021a), bed.getX(), bed.getBottom(), false));
        g.fillRoundedRectangle (bed, 10);
        g.setGradientFill (t.rainbow (bed.getX(), bed.getY(), bed.getRight(), bed.getY()));
        g.fillRect (bed.getX() + 10, bed.getY(), bed.getWidth() - 20, 2.f);
    }

    Rectangle<int> keyBed;

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 6);
        auto head = r.removeFromTop (38);
        head.removeFromLeft (170);
        auto tabs = head.removeFromLeft (420).reduced (0, 6);
        const int tw = tabs.getWidth() / 4;
        for (auto* b : { &tabSynth, &tabMatrix, &tabFx, &tabOne }) b->setBounds (tabs.removeFromLeft (tw).reduced (2, 0));
        meter.setBounds (head.removeFromRight (120).reduced (0, 9).withTrimmedBottom (6));
        head.removeFromRight (8);
        master.setBounds (head.removeFromRight (36));
        head.removeFromRight (56);
        hq.setBounds (head.removeFromRight (58).reduced (0, 8));

        r.removeFromTop (4);
        auto pageArea = r.removeFromTop (440);
        for (Component* c : std::initializer_list<Component*> { &synthPage, &matrix, &fx, &one }) c->setBounds (pageArea);
        browser.setBounds (pageArea.withHeight (pageArea.getHeight() + 70));
        layoutSynth (pageArea.withZeroOrigin());

        r.removeFromTop (6);
        auto strip = r.removeFromTop (62);
        presets.setBounds (strip.removeFromLeft (420)); strip.removeFromLeft (14);
        macros.setBounds (strip.removeFromLeft (300)); strip.removeFromLeft (14);
        oneStrip.setBounds (strip);

        r.removeFromTop (6);
        keyBed = r;
        auto kb = r.reduced (8, 10).withTrimmedTop (4);
        auto wheels = kb.removeFromLeft (90);
        pitch.setBounds (wheels.removeFromLeft (44)); mod.setBounds (wheels.removeFromLeft (44));
        kb.removeFromLeft (8);
        keys.setBounds (kb);
        const int whiteKeys = 7 * 6 + 1;     // C2 .. C8 visible
        keys.setKeyWidth ((float) kb.getWidth() / (float) whiteKeys);
        keys.setLowestVisibleKey (36);
    }

    void layoutSynth (Rectangle<int> r)
    {
        // oscillators (full height), then voice + filters with the scope underneath
        auto oscArea = r.removeFromLeft (546);
        const int ow = (oscArea.getWidth() - 12) / 3;
        for (int k = 0; k < 3; ++k) { osc[k]->setBounds (oscArea.removeFromLeft (ow)); oscArea.removeFromLeft (6); }
        r.removeFromLeft (0);
        auto mid = r.removeFromLeft (404);
        scope.setBounds (mid.removeFromBottom (96).withTrimmedTop (6));
        voice.setBounds (mid.removeFromLeft (92)); mid.removeFromLeft (6);
        const int fw = (mid.getWidth() - 8) / 3;
        for (int k = 0; k < 3; ++k) { flt[k]->setBounds (mid.removeFromLeft (fw)); mid.removeFromLeft (4); }
        r.removeFromLeft (6);
        arp.setBounds (r.removeFromTop (98)); r.removeFromTop (6);
        env.setBounds (r.removeFromTop (156)); r.removeFromTop (6);
        lfo.setBounds (r);
    }
};

//==============================================================================
NovaEditor::NovaEditor (NovaProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&look);
    LookAndFeel::setDefaultLookAndFeel (&look);
    content = std::make_unique<Content> (p);
    addAndMakeVisible (*content);
    setResizable (true, true);
    setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / kH);
    setSize (kW, kH);
}

NovaEditor::~NovaEditor()
{
    LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void NovaEditor::paint (Graphics& g) { g.fillAll (T().bg); }

void NovaEditor::resized()
{
    const float s = (float) getWidth() / (float) kW;
    content->setBounds (0, 0, kW, kH);
    content->setTransform (AffineTransform::scale (s));
}
