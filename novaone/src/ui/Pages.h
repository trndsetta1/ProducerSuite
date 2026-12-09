// NOVA ONE - modulation matrix, FX, One Note Engine pages and the preset browser
#pragma once
#include "SynthPanels.h"

namespace novaui
{
//==============================================================================
class DestCombo : public ComboBox
{
public:
    DestCombo (APVTS& s, const String& id)
    {
        const auto& names = nova::modDestNames();
        auto heading = [&] (int idx) -> String
        {
            if (idx == 1) return "Oscillators";
            if (idx == nova::MD_FltBase) return "Filters";
            if (idx == nova::MD_EnvBase) return "Envelopes";
            if (idx == nova::MD_LfoBase) return "LFOs";
            if (idx == nova::MD_VoiceVol) return "Voice";
            if (idx == nova::MD_GlobalBase) return "FX & Master";
            return {};
        };
        for (int k = 0; k < (int) names.size(); ++k)
        {
            const auto h = heading (k);
            if (h.isNotEmpty()) addSectionHeading (h);
            addItem (names[(size_t) k], k + 1);
        }
        att = std::make_unique<APVTS::ComboBoxAttachment> (s, id, *this);
    }
private:
    std::unique_ptr<APVTS::ComboBoxAttachment> att;
};

class MatrixRow : public Component
{
public:
    MatrixRow (NovaProcessor& p, int slot)
        : proc (p), k (slot), src (p.apvts, "mod" + String (slot + 1) + "_src"), dst (p.apvts, "mod" + String (slot + 1) + "_dst"),
          amt (p.apvts, "mod" + String (slot + 1) + "_amt")
    {
        addAndMakeVisible (src); addAndMakeVisible (dst); addAndMakeVisible (amt); addAndMakeVisible (clear);
        clear.setButtonText ("X"); clear.setTooltip ("Clear this slot");
        clear.onClick = [this] { const String m = "mod" + String (k + 1) + "_"; proc.setParam (m + "src", 0); proc.setParam (m + "dst", 0); proc.setParam (m + "amt", 0); };
    }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        const bool active = proc.getParam ("mod" + String (k + 1) + "_src") > 0.5f && proc.getParam ("mod" + String (k + 1) + "_dst") > 0.5f;
        auto r = getLocalBounds().toFloat().reduced (0, 1);
        g.setColour (active ? t.accent.withAlpha (0.12f) : t.lcd.withAlpha (0.5f)); g.fillRoundedRectangle (r, 5);
        g.setColour (active ? t.accent : t.dim); g.setFont (monoFont (12.f, true));
        g.drawText (String (k + 1).paddedLeft ('0', 2), r.removeFromLeft (30), Justification::centred, false);
        g.setColour (t.dim); g.drawText (">", arrow, Justification::centred, false);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 3);
        r.removeFromLeft (32);
        src.setBounds (r.removeFromLeft (130)); arrow = r.removeFromLeft (18).toFloat();
        dst.setBounds (r.removeFromLeft (180)); r.removeFromLeft (8);
        clear.setBounds (r.removeFromRight (24)); r.removeFromRight (4);
        amt.setBounds (r);
    }
private:
    NovaProcessor& proc; int k;
    ParamCombo src; DestCombo dst; AmountSlider amt; TextButton clear;
    Rectangle<float> arrow;
};

class MatrixPage : public Component
{
public:
    explicit MatrixPage (NovaProcessor& p)
    {
        for (int k = 0; k < nova::kModSlots; ++k) addAndMakeVisible (rows.add (new MatrixRow (p, k)));
        poll.fn = [this] { for (auto* r : rows) r->repaint(); };
        poll.startTimerHz (4);
    }
    void paint (Graphics& g) override
    {
        drawCard (g, getLocalBounds().toFloat(), "MODULATION MATRIX  -  24 SLOTS", T().accent);
        g.setColour (T().dim); g.setFont (uiFont (11.f));
        g.drawText ("Route any of 18 sources to 70+ destinations. Macros, wheels, velocity, envelopes and the three drawable LFOs all live here.",
                    getLocalBounds().reduced (14, 0).removeFromBottom (24), Justification::centredLeft, true);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 6);
        r.removeFromTop (24); r.removeFromBottom (22);
        auto left = r.removeFromLeft (r.getWidth() / 2 - 8); r.removeFromLeft (16);
        const int h = left.getHeight() / 12;
        for (int k = 0; k < rows.size(); ++k)
        {
            auto& col = k < 12 ? left : r;
            rows[k]->setBounds (col.getX(), col.getY() + (k % 12) * h, col.getWidth(), h);
        }
    }
private:
    OwnedArray<MatrixRow> rows;
    Poller poll;
};

//==============================================================================
class FxPage : public Component
{
public:
    explicit FxPage (NovaProcessor& p)
    {
        for (int k = 0; k < 5; ++k) { pedals.push_back (makePedal (p.apvts, k)); addAndMakeVisible (*pedals.back()); }
    }
    void paint (Graphics& g) override
    {
        drawCard (g, getLocalBounds().toFloat(), "FX PEDALBOARD  -  SAT-77 > FLUTTERFLX > DUALWAVE > DUB-09 > AFTERGLOW", T().accent2);
        // patch cables between pedals
        g.setColour (T().accent3.withAlpha (0.7f));
        for (size_t k = 0; k + 1 < pedals.size(); ++k)
        {
            auto a = pedals[k]->getBounds().toFloat(), b = pedals[k + 1]->getBounds().toFloat();
            Path c; c.startNewSubPath (a.getRight() - 6, a.getY() + 60);
            c.cubicTo (a.getRight() + 6, a.getY() + 90, b.getX() - 6, b.getY() + 30, b.getX() + 6, b.getY() + 60);
            g.strokePath (c, PathStrokeType (3.f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 6);
        r.removeFromTop (26);
        const int w = r.getWidth() / 5;
        for (auto& p : pedals) p->setBounds (r.removeFromLeft (w).reduced (6, 2));
    }
private:
    std::vector<std::unique_ptr<Pedal>> pedals;
};

//==============================================================================
class PatternView : public Component, private Timer
{
public:
    explicit PatternView (NovaProcessor& p) : proc (p) { startTimerHz (30); rebuild(); }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat();
        g.setColour (t.lcd); g.fillRoundedRectangle (r, 8);
        auto a = r.reduced (34, 14).withTrimmedTop (10);
        if (pat.empty()) return;
        const double beats = totalBeats;
        int lo = 127, hi = 0;
        for (auto& n : pat) { lo = jmin (lo, n.semis); hi = jmax (hi, n.semis); }
        lo -= 2; hi += 2;
        const float rowH = a.getHeight() / (float) jmax (1, hi - lo + 1);
        // grid
        for (int k = 0; k <= (int) beats * 4; ++k)
        {
            const float x = a.getX() + a.getWidth() * (float) (k / (beats * 4));
            g.setColour (t.line.withAlpha (k % 16 == 0 ? 0.9f : (k % 4 == 0 ? 0.45f : 0.15f)));
            g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
        }
        for (int s = lo; s <= hi; ++s)
            if (((s % 12) + 12) % 12 == 0)
            {
                const float y = a.getBottom() - (float) (s - lo + 1) * rowH;
                g.setColour (t.line.withAlpha (0.35f)); g.drawHorizontalLine ((int) (y + rowH), a.getX(), a.getRight());
                g.setColour (t.dim); g.setFont (uiFont (9.f));
                const int root = proc.oneNote.displayRoot.load() < 0 ? 60 : proc.oneNote.displayRoot.load();
                g.drawText (String (nova::noteName (root)) + String ((root + s) / 12 - 1), Rectangle<float> (r.getX() + 2, y, 30, rowH + 2), Justification::centredLeft, false);
            }
        static const Colour lc[4] = { Colour (0xff00e5ff), Colour (0xffff2bd6), Colour (0xffff8a1f), Colour (0xff39ff88) };
        const auto os = proc.currentOneNoteSettings();
        for (auto& n : pat)
        {
            const float x = a.getX() + a.getWidth() * (float) (n.start / beats), w = jmax (3.f, a.getWidth() * (float) (n.len / beats) - 1);
            const float y = a.getBottom() - (float) (n.semis - lo + 1) * rowH;
            const bool muted = os.mute[jlimit (0, 3, n.layer)];
            auto nr = Rectangle<float> (x, y + 1, w, jmax (2.f, rowH - 2));
            g.setColour (lc[jlimit (0, 3, n.layer)].withAlpha (muted ? 0.15f : 0.35f + 0.6f * n.vel));
            g.fillRoundedRectangle (nr, 2.f);
        }
        if (proc.oneNote.playing.load())
        {
            const float x = a.getX() + a.getWidth() * proc.oneNote.displayPhase.load();
            g.setColour (t.warn); g.fillRect (x - 1, a.getY(), 2.f, a.getHeight());
            glow (g, t.warn, Rectangle<float> (x - 2, a.getY(), 4, 4), 14, 0.6f);
        }
        g.setFont (uiFont (10.f, true));
        auto leg = r.reduced (40, 2).removeFromTop (12);
        const char* names[] = { "MELODY", "CHORDS", "BASS", "COUNTER" };
        for (int k = 0; k < 4; ++k)
        {
            auto cell = leg.removeFromLeft (90);
            g.setColour (lc[k]); g.fillRoundedRectangle (cell.removeFromLeft (10).reduced (0, 2), 2);
            g.setColour (os.mute[k] ? t.dim.withAlpha (0.5f) : t.ink); g.drawText (names[k], cell.withTrimmedLeft (4), Justification::centredLeft, false);
        }
    }
private:
    NovaProcessor& proc;
    std::vector<nova::PatNote> pat;
    double totalBeats = 16;
    String sig;
    void rebuild()
    {
        int used = 0;
        pat = proc.previewPattern (used);
        const int bars = (int) proc.getParam ("one_bars");
        totalBeats = (bars <= 0 ? 1 : (bars == 1 ? 2 : 4)) * 4.0;
    }
    void timerCallback() override
    {
        const auto os = proc.currentOneNoteSettings();
        const String s = String (os.mood) + "/" + String (os.scale) + "/" + String (os.bars) + "/" + String (os.seed) + "/" + String (os.density, 3) + "/"
                       + String (os.variation, 3) + "/" + String (os.octave) + "/" + String ((int) os.mute[0]) + String ((int) os.mute[1]) + String ((int) os.mute[2]) + String ((int) os.mute[3]);
        if (s != sig) { sig = s; rebuild(); }
        repaint();
    }
};

// a button bound to a boolean "mute" parameter, lit while the layer plays
class LayerButton : public TextButton, private Timer
{
public:
    LayerButton (NovaProcessor& p, const String& muteId, const String& label, Colour c) : TextButton (label), proc (p), id (muteId), colour (c)
    {
        setClickingTogglesState (false);
        onClick = [this] { proc.setParam (id, proc.getParam (id) > 0.5f ? 0.f : 1.f); };
        startTimerHz (10);
    }
    void paintButton (Graphics& g, bool over, bool) override
    {
        const bool playing = proc.getParam (id) < 0.5f;
        auto r = getLocalBounds().toFloat().reduced (1);
        g.setColour (playing ? colour.withAlpha (0.25f) : T().lcd); g.fillRoundedRectangle (r, 6);
        g.setColour (playing ? colour : T().line.brighter (over ? 0.3f : 0.f)); g.drawRoundedRectangle (r, 6, 1.4f);
        g.setColour (playing ? T().ink : T().dim); g.setFont (uiFont (11.f, true));
        g.drawText (getButtonText(), r, Justification::centred, false);
    }
private:
    NovaProcessor& proc; String id; Colour colour; bool last = false;
    void timerCallback() override { const bool v = proc.getParam (id) > 0.5f; if (v != last) { last = v; repaint(); } }
};

class OnePage : public Component, public DragAndDropContainer
{
public:
    explicit OnePage (NovaProcessor& p)
        : proc (p), on (p.apvts, "one_on", "ONE NOTE ENGINE", T().warn), scale (p.apvts, "one_scale"), bars (p.apvts, "one_bars"), speed (p.apvts, "one_speed"),
          octave (p.apvts, "one_octave", "MEL OCT"), bpm (p.apvts, "bpm", "BPM"),
          density (p.apvts, "one_density", "Density", T().warn), variation (p.apvts, "one_variation", "Variation", T().warn), swing (p.apvts, "one_swing", "Swing", T().warn),
          mel (p, "one_mute_mel", "MELODY", Colour (0xff00e5ff)), chd (p, "one_mute_chd", "CHORDS", Colour (0xffff2bd6)),
          bas (p, "one_mute_bas", "BASS", Colour (0xffff8a1f)), ctr (p, "one_mute_arp", "COUNTER", Colour (0xff39ff88)),
          view (p)
    {
        for (Component* c : std::initializer_list<Component*> { &on, &scale, &bars, &speed, &octave, &bpm, &density, &variation, &swing, &mel, &chd, &bas, &ctr, &view, &dice, &exportBtn })
            addAndMakeVisible (c);
        const auto& moods = nova::moodNames();
        for (int k = 0; k < (int) moods.size(); ++k)
        {
            auto* b = moodButtons.add (new TextButton (String (moods[(size_t) k]).toUpperCase()));
            b->setClickingTogglesState (true); b->setRadioGroupId (777);
            b->onClick = [this, k] { proc.setParam ("one_mood", (float) k); };
            addAndMakeVisible (b);
        }
        dice.setButtonText ("ROLL THE DICE");
        dice.setTooltip ("Generate a brand new melody, chord pattern and bass line");
        dice.onClick = [this] { proc.rollDice(); };
        exportBtn.setButtonText ("EXPORT MIDI");
        exportBtn.setTooltip ("Click to save the pattern as a .mid file, or drag it straight into your DAW");
        exportBtn.onClick = [this]
        {
            auto f = proc.exportOneNoteMidi();
            f.revealToUser();
        };
        exportBtn.addMouseListener (this, false);
        poll.fn = [this] { syncMood(); repaint (header.toNearestInt()); };
        poll.startTimerHz (10);
        syncMood();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.eventComponent == &exportBtn && e.getDistanceFromDragStart() > 8 && ! dragging)
        {
            dragging = true;
            auto f = proc.exportOneNoteMidi();
            performExternalDragDropOfFiles ({ f.getFullPathName() }, false, nullptr, [this] { dragging = false; });
        }
    }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        drawCard (g, left.toFloat(), "ONE NOTE ENGINE", t.warn);
        drawCard (g, right.toFloat(), "", t.warn, false);
        // big key display
        g.setColour (t.lcd); g.fillRoundedRectangle (header, 8);
        int used = proc.oneNote.displayScale.load();
        if (used <= 0) { int u = 0; proc.previewPattern (u); used = u; }
        const int root = proc.oneNote.displayRoot.load();
        const String key = (root < 0 ? String ("PRESS A KEY") : String (nova::noteName (root)) + " " + String (nova::scaleNames()[(size_t) jlimit (0, 9, used)]).toUpperCase());
        g.setColour (t.warn); g.setFont (monoFont (20.f, true));
        g.drawText (key, header.reduced (14, 0), Justification::centredLeft, false);
        g.setColour (t.dim); g.setFont (uiFont (11.f));
        g.drawText ("Seed " + String ((int) proc.getParam ("one_seed")) + "   |   " + String (proc.lastBpm.load(), 0) + " BPM   |   "
                    + (proc.oneNote.playing.load() ? "PLAYING" : "hold any key to play"), header.reduced (14, 0), Justification::centredRight, false);
        g.setColour (t.dim); g.setFont (uiFont (9.5f, true));
        g.drawText ("MOOD", moodLabel, Justification::centredLeft, false);
        g.drawText ("LAYERS", layerLabel, Justification::centredLeft, false);
        g.drawText ("SCALE / LENGTH / SPEED", comboLabel, Justification::centredLeft, false);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        left = r.removeFromLeft (300); r.removeFromLeft (8); right = r;
        auto L = left.reduced (10, 6);
        L.removeFromTop (22);
        on.setBounds (L.removeFromTop (24)); L.removeFromTop (8);
        moodLabel = L.removeFromTop (12).toFloat();
        auto mr = L.removeFromTop (54);
        for (int k = 0; k < moodButtons.size(); ++k)
        {
            auto row = k < 3 ? mr.withHeight (25) : mr.withTrimmedTop (29).withHeight (25);
            const int n = k < 3 ? 3 : 2, idx = k < 3 ? k : k - 3;
            const int w = row.getWidth() / n;
            moodButtons[k]->setBounds (row.getX() + idx * w + 1, row.getY(), w - 2, row.getHeight());
        }
        L.removeFromTop (8);
        comboLabel = L.removeFromTop (12).toFloat();
        scale.setBounds (L.removeFromTop (22)); L.removeFromTop (4);
        auto cr = L.removeFromTop (22);
        bars.setBounds (cr.removeFromLeft (cr.getWidth() / 2 - 2)); cr.removeFromLeft (4); speed.setBounds (cr);
        L.removeFromTop (6);
        auto vb = L.removeFromTop (30);
        octave.setBounds (vb.removeFromLeft (vb.getWidth() / 2 - 2)); vb.removeFromLeft (4); bpm.setBounds (vb);
        L.removeFromTop (4);
        auto kr = L.removeFromTop (58);
        const int kw = kr.getWidth() / 3;
        density.setBounds (kr.removeFromLeft (kw)); variation.setBounds (kr.removeFromLeft (kw)); swing.setBounds (kr);
        L.removeFromTop (4);
        layerLabel = L.removeFromTop (12).toFloat();
        auto lr = L.removeFromTop (26);
        const int lw = lr.getWidth() / 4;
        for (auto* b : { (Component*) &mel, (Component*) &chd, (Component*) &bas, (Component*) &ctr }) b->setBounds (lr.removeFromLeft (lw).reduced (2, 0));

        auto R = right.reduced (10, 8);
        auto top = R.removeFromTop (46);
        exportBtn.setBounds (top.removeFromRight (130).reduced (0, 6)); top.removeFromRight (8);
        dice.setBounds (top.removeFromRight (150).reduced (0, 6)); top.removeFromRight (8);
        header = top.toFloat();
        R.removeFromTop (8);
        view.setBounds (R);
    }
private:
    NovaProcessor& proc;
    ParamToggle on;
    ParamCombo scale, bars, speed;
    ValueBox octave, bpm;
    Knob density, variation, swing;
    LayerButton mel, chd, bas, ctr;
    PatternView view;
    OwnedArray<TextButton> moodButtons;
    TextButton dice, exportBtn;
    Poller poll;
    bool dragging = false;
    Rectangle<int> left, right;
    Rectangle<float> header, moodLabel, layerLabel, comboLabel;
    void syncMood()
    {
        const int m = (int) proc.getParam ("one_mood");
        if (m >= 0 && m < moodButtons.size() && ! moodButtons[m]->getToggleState()) moodButtons[m]->setToggleState (true, dontSendNotification);
    }
};

//==============================================================================
class Browser : public Component, public TableListBoxModel, private TextEditor::Listener
{
public:
    explicit Browser (NovaProcessor& p) : proc (p)
    {
        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty ("Search presets...", T().dim);
        search.addListener (this);
        search.setFont (uiFont (14.f));
        addAndMakeVisible (table);
        table.setModel (this);
        table.setRowHeight (24);
        table.setColour (ListBox::outlineColourId, T().line);
        table.setOutlineThickness (1);
        auto& h = table.getHeader();
        h.addColumn ("NAME", 1, 300); h.addColumn ("AUTHOR", 2, 150); h.addColumn ("BANK", 3, 150); h.addColumn ("TYPE", 4, 100); h.addColumn (String::fromUTF8 ("\xe2\x98\x85"), 5, 40);
        h.setStretchToFitActive (true);
        const StringArray cats { "All Presets", "Favorites", "One Note Engine", "", "Signature", "Classic Analog", "Contemporary", "Experimental", "User Presets" };
        for (int k = 0; k < cats.size(); ++k)
        {
            if (cats[k].isEmpty()) continue;
            auto* b = catButtons.add (new TextButton (cats[k]));
            b->setClickingTogglesState (true); b->setRadioGroupId (909);
            b->onClick = [this, b] { category = b->getButtonText(); refilter(); };
            addAndMakeVisible (b);
        }
        catButtons[0]->setToggleState (true, dontSendNotification);
        typeBox.addItem ("All Types", 1);
        StringArray types { "BASS", "LEAD", "PAD", "KEYS", "PLUCK", "ARP", "BELL", "BRASS", "CHORD", "FX", "ONE NOTE", "USER" };
        for (int k = 0; k < types.size(); ++k) typeBox.addItem (types[k], k + 2);
        typeBox.setSelectedId (1, dontSendNotification);
        typeBox.onChange = [this] { refilter(); };
        addAndMakeVisible (typeBox);
        for (auto* b : { &shuffle, &openFolder, &rescan, &init, &close })
        {
            addAndMakeVisible (b);
        }
        shuffle.setButtonText ("SHUFFLE"); shuffle.setTooltip ("Load a random preset from the current list");
        shuffle.onClick = [this] { if (! rows.empty()) { const int k = Random::getSystemRandom().nextInt ((int) rows.size()); table.selectRow (k); table.scrollToEnsureRowIsOnscreen (k); } };
        openFolder.setButtonText ("OPEN USER FOLDER"); openFolder.onClick = [] { NovaProcessor::userPresetFolder().startAsProcess(); };
        rescan.setButtonText ("RESCAN"); rescan.onClick = [this] { proc.rescanUserPresets(); refilter(); };
        init.setButtonText ("INIT PATCH"); init.onClick = [this] { proc.loadInitPatch(); table.repaint(); };
        close.setButtonText ("CLOSE"); close.onClick = [this] { if (onClose) onClose(); };
        refilter();
    }
    std::function<void()> onClose;
    const std::vector<int>& currentRows() const { return rows; }

    void paint (Graphics& g) override
    {
        const auto& t = T();
        g.setColour (t.bg.withAlpha (0.96f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 12);
        g.setColour (t.accent); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 12, 1.5f);
        g.setColour (t.ink); g.setFont (uiFont (16.f, true));
        g.drawText ("PRESET BROWSER", getLocalBounds().reduced (16, 10).removeFromTop (24), Justification::centredLeft, false);
        g.setColour (t.dim); g.setFont (uiFont (9.5f, true));
        g.drawText ("BROWSE", browseLabel, Justification::centredLeft, false);
        g.drawText ("SOUND BANKS", bankLabel, Justification::centredLeft, false);
        g.setFont (uiFont (11.f));
        g.drawText (String ((int) rows.size()) + " presets   |   Up/Down to browse   |   Enter / double-click to load", footer, Justification::centredLeft, false);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 10);
        auto top = r.removeFromTop (26);
        close.setBounds (top.removeFromRight (80));
        top.removeFromRight (8);
        typeBox.setBounds (top.removeFromRight (130)); top.removeFromRight (8);
        shuffle.setBounds (top.removeFromRight (90)); top.removeFromRight (8);
        top.removeFromLeft (170);
        search.setBounds (top);
        r.removeFromTop (8);
        footer = r.removeFromBottom (26).toFloat();
        auto fb = footer.toNearestInt();
        openFolder.setBounds (fb.removeFromRight (150).reduced (0, 2)); fb.removeFromRight (6);
        rescan.setBounds (fb.removeFromRight (80).reduced (0, 2)); fb.removeFromRight (6);
        init.setBounds (fb.removeFromRight (90).reduced (0, 2));
        auto side = r.removeFromLeft (170); r.removeFromLeft (10);
        browseLabel = side.removeFromTop (14).toFloat();
        for (int k = 0; k < catButtons.size(); ++k)
        {
            if (k == 2) { side.removeFromTop (8); bankLabel = side.removeFromTop (14).toFloat(); }
            catButtons[k]->setBounds (side.removeFromTop (26).reduced (0, 2));
        }
        table.setBounds (r);
    }

    // TableListBoxModel
    int getNumRows() override { return (int) rows.size(); }
    void paintRowBackground (Graphics& g, int row, int w, int h, bool selected) override
    {
        const auto& t = T();
        const bool current = row < (int) rows.size() && rows[(size_t) row] == proc.currentPresetIndex;
        if (selected || current) { g.setGradientFill (ColourGradient (t.accent.withAlpha (0.45f), 0, 0, t.accent2.withAlpha (0.2f), (float) w, 0, false)); g.fillRect (0, 0, w, h); }
        else if (row % 2) { g.setColour (t.panel.withAlpha (0.5f)); g.fillRect (0, 0, w, h); }
    }
    void paintCell (Graphics& g, int row, int col, int w, int h, bool) override
    {
        if (row >= (int) rows.size()) return;
        const auto& e = proc.getPresetList()[(size_t) rows[(size_t) row]];
        const auto& t = T();
        String txt;
        switch (col) { case 1: txt = e.name; break; case 2: txt = e.author; break; case 3: txt = e.bank; break; case 4: txt = e.type; break;
                       default: txt = proc.isFavourite (e.name) ? String::fromUTF8 ("\xe2\x98\x85") : String::fromUTF8 ("\xe2\x98\x86"); }
        g.setColour (col == 5 ? (proc.isFavourite (e.name) ? t.warn : t.dim) : (col == 1 ? t.ink : t.dim));
        g.setFont (col == 1 ? uiFont (13.f, true) : uiFont (12.f));
        g.drawText (txt, 6, 0, w - 8, h, col == 5 ? Justification::centred : Justification::centredLeft, true);
    }
    void cellClicked (int row, int col, const MouseEvent&) override
    {
        if (col == 5 && row < (int) rows.size()) { proc.toggleFavourite (proc.getPresetList()[(size_t) rows[(size_t) row]].name); if (category == "Favorites") refilter(); table.repaint(); }
    }
    void selectedRowsChanged (int row) override
    {
        if (row >= 0 && row < (int) rows.size() && ! suppressLoad) { proc.loadPreset (proc.getPresetList()[(size_t) rows[(size_t) row]]); table.repaint(); }
    }
    void returnKeyPressed (int row) override { selectedRowsChanged (row); if (onClose) onClose(); }
    void cellDoubleClicked (int row, int, const MouseEvent&) override { selectedRowsChanged (row); if (onClose) onClose(); }

    void refilter()
    {
        const auto& list = proc.getPresetList();
        const String q = search.getText().trim().toLowerCase();
        const String type = typeBox.getSelectedId() > 1 ? typeBox.getText() : String();
        rows.clear();
        for (int k = 0; k < (int) list.size(); ++k)
        {
            const auto& e = list[(size_t) k];
            if (category == "Favorites" && ! proc.isFavourite (e.name)) continue;
            if (category != "All Presets" && category != "Favorites" && e.bank != category) continue;
            if (type.isNotEmpty() && e.type != type) continue;
            if (q.isNotEmpty() && ! (e.name.toLowerCase().contains (q) || e.type.toLowerCase().contains (q) || e.bank.toLowerCase().contains (q))) continue;
            rows.push_back (k);
        }
        suppressLoad = true;
        table.updateContent();
        table.deselectAllRows();
        for (int k = 0; k < (int) rows.size(); ++k) if (rows[(size_t) k] == proc.currentPresetIndex) { table.selectRow (k); table.scrollToEnsureRowIsOnscreen (k); }
        suppressLoad = false;
        repaint();
    }
    void focusTable() { table.grabKeyboardFocus(); }

private:
    NovaProcessor& proc;
    TextEditor search;
    TableListBox table;
    OwnedArray<TextButton> catButtons;
    ComboBox typeBox;
    TextButton shuffle, openFolder, rescan, init, close;
    String category { "All Presets" };
    std::vector<int> rows;
    bool suppressLoad = false;
    Rectangle<float> footer, browseLabel, bankLabel;
    void textEditorTextChanged (TextEditor&) override { refilter(); }
    void textEditorReturnKeyPressed (TextEditor&) override { table.grabKeyboardFocus(); }
};
} // namespace novaui
