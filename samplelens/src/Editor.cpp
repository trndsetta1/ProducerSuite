#include "Editor.h"
#include "FileTools.h"
#include <set>
#include <iterator>
#include <map>

using namespace juce;

//==============================================================================
// Theme
struct Theme
{
    bool dark = true;
    Colour bg, panel, panel2, line, ink, dim, accent, accent2, accent3, sel, rec, good, warn;
    void set (bool d)
    {
        dark = d;
        if (d)
        {
            bg = Colour (0xff12082e); panel = Colour (0xff1c0f44); panel2 = Colour (0xff2a1863); line = Colour (0xff4a2f96);
            ink = Colour (0xfffdf8ff); dim = Colour (0xffb8a6ec); accent = Colour (0xffff2bd6); accent2 = Colour (0xffff8a1f);
            accent3 = Colour (0xff00e5ff); sel = Colour (0xff00e5ff); rec = Colour (0xffff2e63); good = Colour (0xff39ff88); warn = Colour (0xffffe23f);
        }
        else
        {
            bg = Colour (0xfffff3fb); panel = Colour (0xffffffff); panel2 = Colour (0xfff6e6ff); line = Colour (0xffe6c6f7);
            ink = Colour (0xff260a3d); dim = Colour (0xff7d4ea0); accent = Colour (0xffe80ec2); accent2 = Colour (0xffff6a00);
            accent3 = Colour (0xff00a8d6); sel = Colour (0xff00a8d6); rec = Colour (0xffe8114a); good = Colour (0xff00b860); warn = Colour (0xffe0a800);
        }
    }
    // rainbow gradient used for the waveform, knobs and highlights: cyan -> magenta -> orange
    ColourGradient rainbow (float x1, float y1, float x2, float y2) const
    {
        ColourGradient g (accent3, x1, y1, accent2, x2, y2, false);
        g.addColour (0.5, accent);
        return g;
    }
};
static Theme& T() { static Theme t; return t; }
static Font uiFont (float size, bool bold = false) { return Font (FontOptions (size, bold ? Font::bold : Font::plain)); }

//==============================================================================
struct SLLook : public LookAndFeel_V4
{
    void refresh()
    {
        const auto& t = T();
        setColour (ResizableWindow::backgroundColourId, t.bg);
        setColour (ComboBox::backgroundColourId, t.panel2);
        setColour (ComboBox::textColourId, t.ink);
        setColour (ComboBox::outlineColourId, t.line);
        setColour (ComboBox::arrowColourId, t.dim);
        setColour (PopupMenu::backgroundColourId, t.panel);
        setColour (PopupMenu::textColourId, t.ink);
        setColour (PopupMenu::highlightedBackgroundColourId, t.accent.withAlpha (0.85f));
        setColour (PopupMenu::highlightedTextColourId, Colours::white);
        setColour (TextButton::buttonColourId, t.panel2);
        setColour (TextButton::buttonOnColourId, t.accent);
        setColour (TextButton::textColourOffId, t.ink);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (Label::textColourId, t.ink);
        setColour (Slider::textBoxTextColourId, t.ink);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId, t.accent.withAlpha (0.4f));
        setColour (TextEditor::backgroundColourId, t.panel2);
        setColour (TextEditor::textColourId, t.ink);
        setColour (TextEditor::outlineColourId, t.line);
        setColour (TextEditor::focusedOutlineColourId, t.accent);
        setColour (TextEditor::highlightColourId, t.accent.withAlpha (0.35f));
        setColour (CaretComponent::caretColourId, t.accent);
        setColour (ToggleButton::textColourId, t.ink);
        setColour (ScrollBar::thumbColourId, t.line);
        setColour (ProgressBar::backgroundColourId, t.panel2);
        setColour (ProgressBar::foregroundColourId, t.accent);
        setColour (TooltipWindow::backgroundColourId, t.panel2);
        setColour (TooltipWindow::textColourId, t.ink);
        setColour (TooltipWindow::outlineColourId, t.line);
        setColour (ListBox::backgroundColourId, Colours::transparentBlack);
        setColour (AlertWindow::backgroundColourId, t.panel);
        setColour (AlertWindow::textColourId, t.ink);
        setColour (DocumentWindow::textColourId, t.ink);
    }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s) override
    {
        const auto& t = T();
        auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3);
        const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float arcR = r - 4;
        Path track; track.addCentredArc (cx, cy, arcR, arcR, 0, start, end, true);
        g.setColour (t.line); g.strokePath (track, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
        const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
        const float zero = bipolar ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
        const float ang = start + pos * (end - start);
        if (std::abs (ang - zero) > 0.01f)
        {
            Path val; val.addCentredArc (cx, cy, arcR, arcR, 0, jmin (zero, ang), jmax (zero, ang), true);
            g.setGradientFill (t.rainbow (cx - r, cy + r, cx + r, cy - r));
            g.strokePath (val, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        const float kr = r - 11;
        if (kr > 4)
        {
            g.setGradientFill (ColourGradient (t.panel2.brighter (t.dark ? 0.25f : 0.0f), cx, cy - kr, t.panel2.darker (t.dark ? 0.35f : 0.08f), cx, cy + kr, false));
            g.fillEllipse (cx - kr, cy - kr, kr * 2, kr * 2);
            g.setColour (t.line); g.drawEllipse (cx - kr, cy - kr, kr * 2, kr * 2, 1.0f);
            Path p; p.addRoundedRectangle (-1.6f, -kr + 3, 3.2f, kr * 0.5f, 1.6f);
            g.setColour (s.isEnabled() ? t.ink : t.dim);
            g.fillPath (p, AffineTransform::rotation (ang).translated (cx, cy));
        }
    }

    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider&) override
    {
        const auto& t = T();
        const float cy = (float) y + (float) h * 0.5f;
        auto track = Rectangle<float> ((float) x, cy - 2.5f, (float) w, 5.0f);
        g.setColour (t.line); g.fillRoundedRectangle (track, 2.5f);
        auto fill = track.withRight (pos);
        g.setGradientFill (t.rainbow ((float) x, cy, (float) (x + w), cy));
        g.fillRoundedRectangle (fill, 2.5f);
        g.setColour (t.ink); g.fillEllipse (pos - 7, cy - 7, 14, 14);
        g.setColour (t.accent); g.drawEllipse (pos - 7, cy - 7, 14, 14, 2.0f);
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
    {
        const auto& t = T();
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        if (on) g.setGradientFill (ColourGradient (t.accent, r.getX(), r.getY(), t.accent2, r.getRight(), r.getBottom(), false));
        else g.setColour (t.panel2.brighter (over ? (t.dark ? 0.18f : 0.0f) : 0.0f).darker (down ? 0.15f : (over && ! t.dark ? 0.04f : 0.0f)));
        g.fillRoundedRectangle (r, 7.0f);
        if (! on) { g.setColour (t.line); g.drawRoundedRectangle (r, 7.0f, 1.0f); }
    }
    Font getTextButtonFont (TextButton&, int h) override { return uiFont (jmin (13.5f, (float) h * 0.5f), true); }

    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
    {
        const auto& t = T();
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (t.panel2); g.fillRoundedRectangle (r, 7.0f);
        g.setColour (box.hasKeyboardFocus (true) ? t.accent : t.line); g.drawRoundedRectangle (r, 7.0f, 1.0f);
        Path a; const float ax = (float) w - 16, ay = (float) h * 0.5f;
        a.startNewSubPath (ax - 4, ay - 2); a.lineTo (ax, ay + 2); a.lineTo (ax + 4, ay - 2);
        g.setColour (t.dim); g.strokePath (a, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    Font getComboBoxFont (ComboBox&) override { return uiFont (13.0f); }
    void positionComboBoxText (ComboBox& box, Label& l) override { l.setBounds (6, 1, box.getWidth() - 26, box.getHeight() - 2); l.setFont (getComboBoxFont (box)); }
    Font getPopupMenuFont() override { return uiFont (14.0f); }
    void drawPopupMenuBackground (Graphics& g, int w, int h) override
    {
        g.fillAll (T().panel);
        g.setColour (T().line); g.drawRect (0, 0, w, h, 1);
    }
    Font getLabelFont (Label& l) override { return l.getFont().getHeight() > 0 ? l.getFont() : uiFont (13.0f); }

    void drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool) override
    {
        const auto& t = T();
        const float h = (float) b.getHeight();
        auto pill = Rectangle<float> (2, h * 0.5f - 9, 34, 18);
        const bool on = b.getToggleState();
        if (on) g.setGradientFill (ColourGradient (t.accent, pill.getX(), pill.getY(), t.accent2, pill.getRight(), pill.getBottom(), false));
        else g.setColour (t.line.brighter (over ? 0.15f : 0.0f));
        g.fillRoundedRectangle (pill, 9);
        g.setColour (Colours::white);
        const float kx = on ? pill.getRight() - 16 : pill.getX() + 2;
        g.fillEllipse (kx, pill.getY() + 2, 14, 14);
        g.setColour (b.isEnabled() ? t.ink : t.dim);
        g.setFont (uiFont (13.0f));
        g.drawText (b.getButtonText(), Rectangle<float> (44, 0, (float) b.getWidth() - 44, h), Justification::centredLeft, true);
    }
};

//==============================================================================
// Icons
enum class Icon { Play, Pause, Stop, Loop, Reverse, Record, Open, Sun, Moon, Pin, Speaker, ZoomIn, ZoomOut, Fit, Wave, Spectro, Follow, Reset, Copy, Drag, Folder };

static Path makeIcon (Icon ic, Rectangle<float> r)
{
    Path p;
    const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight(), cx = r.getCentreX(), cy = r.getCentreY();
    switch (ic)
    {
        case Icon::Play: p.addTriangle (x + w * 0.22f, y + h * 0.12f, x + w * 0.22f, y + h * 0.88f, x + w * 0.9f, cy); break;
        case Icon::Pause: p.addRoundedRectangle (x + w * 0.18f, y + h * 0.12f, w * 0.22f, h * 0.76f, 2); p.addRoundedRectangle (x + w * 0.6f, y + h * 0.12f, w * 0.22f, h * 0.76f, 2); break;
        case Icon::Stop: p.addRoundedRectangle (x + w * 0.16f, y + h * 0.16f, w * 0.68f, h * 0.68f, 3); break;
        case Icon::Record: p.addEllipse (x + w * 0.15f, y + h * 0.15f, w * 0.7f, h * 0.7f); break;
        case Icon::Loop:
        {
            Path s; s.addCentredArc (cx, cy, w * 0.36f, h * 0.3f, 0, 0.5f, MathConstants<float>::twoPi - 0.25f, true);
            p = s; p.addTriangle (cx + w * 0.42f, cy - h * 0.05f, cx + w * 0.22f, cy - h * 0.05f, cx + w * 0.32f, cy + h * 0.18f);
            break;
        }
        case Icon::Reverse: p.addTriangle (x + w * 0.5f, y + h * 0.15f, x + w * 0.5f, y + h * 0.85f, x + w * 0.05f, cy); p.addTriangle (x + w * 0.95f, y + h * 0.15f, x + w * 0.95f, y + h * 0.85f, x + w * 0.5f, cy); break;
        case Icon::Open: case Icon::Folder:
            p.startNewSubPath (x + w * 0.08f, y + h * 0.25f); p.lineTo (x + w * 0.38f, y + h * 0.25f); p.lineTo (x + w * 0.48f, y + h * 0.35f);
            p.lineTo (x + w * 0.92f, y + h * 0.35f); p.lineTo (x + w * 0.92f, y + h * 0.82f); p.lineTo (x + w * 0.08f, y + h * 0.82f); p.closeSubPath(); break;
        case Icon::Sun:
            p.addEllipse (cx - w * 0.2f, cy - h * 0.2f, w * 0.4f, h * 0.4f);
            for (int i = 0; i < 8; ++i) { const float a = i * MathConstants<float>::pi / 4; p.addEllipse (cx + std::cos (a) * w * 0.38f - 1.6f, cy + std::sin (a) * h * 0.38f - 1.6f, 3.2f, 3.2f); }
            break;
        case Icon::Moon: { Path a; a.addEllipse (x + w * 0.12f, y + h * 0.12f, w * 0.76f, h * 0.76f); Path b; b.addEllipse (x + w * 0.38f, y + h * 0.02f, w * 0.66f, h * 0.66f);
            p = a; p.setUsingNonZeroWinding (false); p.addPath (b); break; }
        case Icon::Pin: p.addEllipse (cx - w * 0.22f, y + h * 0.08f, w * 0.44f, h * 0.44f); p.addTriangle (cx - w * 0.2f, y + h * 0.42f, cx + w * 0.2f, y + h * 0.42f, cx, y + h * 0.95f); break;
        case Icon::Speaker: p.addRectangle (x + w * 0.1f, y + h * 0.36f, w * 0.18f, h * 0.28f); p.addTriangle (x + w * 0.28f, y + h * 0.36f, x + w * 0.55f, y + h * 0.1f, x + w * 0.55f, y + h * 0.9f);
            p.addTriangle (x + w * 0.28f, y + h * 0.64f, x + w * 0.55f, y + h * 0.9f, x + w * 0.28f, y + h * 0.36f);
            p.addRoundedRectangle (x + w * 0.66f, y + h * 0.32f, w * 0.08f, h * 0.36f, 1); p.addRoundedRectangle (x + w * 0.82f, y + h * 0.2f, w * 0.08f, h * 0.6f, 1); break;
        case Icon::ZoomIn: case Icon::ZoomOut:
            p.addRoundedRectangle (x + w * 0.15f, cy - 1.5f, w * 0.7f, 3, 1.5f);
            if (ic == Icon::ZoomIn) p.addRoundedRectangle (cx - 1.5f, y + h * 0.15f, 3, h * 0.7f, 1.5f);
            break;
        case Icon::Fit: p.addTriangle (x + w * 0.05f, cy, x + w * 0.3f, y + h * 0.25f, x + w * 0.3f, y + h * 0.75f); p.addTriangle (x + w * 0.95f, cy, x + w * 0.7f, y + h * 0.25f, x + w * 0.7f, y + h * 0.75f);
            p.addRectangle (x + w * 0.3f, cy - 1.2f, w * 0.4f, 2.4f); break;
        case Icon::Wave: for (int i = 0; i < 7; ++i) { const float hh = h * (0.2f + 0.6f * std::abs (std::sin (i * 1.3f + 0.4f))); p.addRoundedRectangle (x + w * (0.08f + i * 0.13f), cy - hh / 2, w * 0.08f, hh, 1); } break;
        case Icon::Spectro: for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) if ((i + j * 3) % 5 != 0) p.addRectangle (x + w * (0.1f + i * 0.21f), y + h * (0.1f + j * 0.21f), w * 0.17f, h * 0.17f); break;
        case Icon::Follow: p.addRectangle (cx - 1.2f, y + h * 0.05f, 2.4f, h * 0.9f); p.addTriangle (cx + w * 0.1f, y + h * 0.3f, cx + w * 0.1f, y + h * 0.7f, cx + w * 0.45f, cy); break;
        case Icon::Reset: { Path s; s.addCentredArc (cx, cy, w * 0.34f, h * 0.34f, 0, -2.4f, 2.6f, true); p = s; p.addTriangle (cx - w * 0.42f, cy - h * 0.38f, cx - w * 0.06f, cy - h * 0.38f, cx - w * 0.28f, cy - h * 0.05f); break; }
        case Icon::Copy: p.addRoundedRectangle (x + w * 0.1f, y + h * 0.28f, w * 0.52f, h * 0.62f, 2); p.addRoundedRectangle (x + w * 0.38f, y + h * 0.08f, w * 0.52f, h * 0.62f, 2); break;
        case Icon::Drag: for (int i = 0; i < 3; ++i) for (int j = 0; j < 2; ++j) p.addEllipse (x + w * (0.25f + j * 0.35f) , y + h * (0.12f + i * 0.3f), w * 0.18f, h * 0.18f); break;
    }
    return p;
}
static bool iconIsStroke (Icon ic) { return ic == Icon::Loop || ic == Icon::Open || ic == Icon::Folder || ic == Icon::Reset; }

struct IconButton : public Button
{
    Icon icon; Icon altIcon; bool useAlt = false; bool round = false; Colour activeColour;
    IconButton (const String& name, Icon i, const String& tip) : Button (name), icon (i), altIcon (i)
    {
        setTooltip (tip); setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false);
    }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat().reduced (1);
        const bool on = getToggleState();
        const Colour ac = activeColour.isTransparent() ? t.accent : activeColour;
        if (round)
        {
            g.setGradientFill (ColourGradient (t.accent, r.getX(), r.getY(), t.accent2, r.getRight(), r.getBottom(), false));
            g.fillEllipse (r);
            if (over) { g.setColour (Colours::white.withAlpha (0.12f)); g.fillEllipse (r); }
        }
        else
        {
            g.setColour (on ? ac.withAlpha (t.dark ? 0.28f : 0.18f) : (over ? t.panel2.brighter (t.dark ? 0.15f : 0.0f).darker (t.dark ? 0.0f : 0.04f) : t.panel2));
            g.fillRoundedRectangle (r, 8);
            g.setColour (on ? ac.withAlpha (0.9f) : t.line);
            g.drawRoundedRectangle (r, 8, 1.0f);
        }
        const Icon ic = useAlt ? altIcon : icon;
        const float s = round ? r.getWidth() * 0.42f : jmin (r.getWidth(), r.getHeight()) * 0.5f;
        auto ir = Rectangle<float> (s, s).withCentre (r.getCentre()).translated (round && ic == Icon::Play ? s * 0.06f : 0, 0);
        auto path = makeIcon (ic, ir);
        Colour c = round ? Colours::white : (on ? (ac == t.rec ? t.rec : t.ink) : t.dim.brighter (over ? 0.35f : 0.0f));
        if (! isEnabled()) c = c.withAlpha (0.35f);
        if (down) c = c.withAlpha (0.7f);
        g.setColour (c);
        if (iconIsStroke (ic)) g.strokePath (path, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        else g.fillPath (path);
    }
};

//==============================================================================
// Shortcuts
enum Act { aPlayPause, aStop, aLoop, aReverse, aSelectAll, aClearSel, aZoomIn, aZoomOut, aZoomFit, aPitchUp, aPitchDown, aVariUp, aVariDown,
           aSpeedUp, aSpeedDown, aResetFx, aNudgeL, aNudgeR, aOctDown, aOctUp, aRecord, aExport, aOpen, aCopyInfo, aToggleView, aToggleTheme,
           aToggleKeys, aCount };
struct ActDef { const char* id; const char* name; const char* key; };
static const ActDef kActs[aCount] = {
    { "play", "Play / pause", "spacebar" }, { "stop", "Stop (back to start)", "return" }, { "loop", "Loop on / off", "q" },
    { "reverse", "Reverse on / off", "r" }, { "selall", "Select all", "ctrl + A" }, { "selclear", "Clear selection", "ctrl + D" },
    { "zoomin", "Zoom in", "=" }, { "zoomout", "Zoom out", "-" }, { "zoomfit", "Zoom to fit", "0" },
    { "pitchup", "Pitch +1 semitone", "cursor up" }, { "pitchdn", "Pitch -1 semitone", "cursor down" },
    { "variup", "Varispeed +1 semitone", "shift + cursor up" }, { "varidn", "Varispeed -1 semitone", "shift + cursor down" },
    { "speedup", "Speed faster", "ctrl + cursor up" }, { "speeddn", "Speed slower", "ctrl + cursor down" }, { "resetfx", "Reset pitch / speed", "backspace" },
    { "nudgel", "Move cursor left", "cursor left" }, { "nudger", "Move cursor right", "cursor right" },
    { "octdn", "Keyboard octave down", "z" }, { "octup", "Keyboard octave up", "x" }, { "record", "Record on / off", "ctrl + R" },
    { "export", "Export", "ctrl + E" }, { "open", "Open file", "ctrl + O" }, { "copyinfo", "Copy all info", "ctrl + shift + C" },
    { "view", "Waveform / spectrogram", "tab" }, { "theme", "Light / dark mode", "ctrl + T" }, { "keys", "Computer keyboard plays notes", "ctrl + K" } };

static KeyPress shortcutFor (int a)
{
    const auto saved = slSettings().getValue (String ("key_") + kActs[a].id);
    if (saved == "none") return {};
    return KeyPress::createFromDescription (saved.isNotEmpty() ? saved : String (kActs[a].key));
}

//==============================================================================
static void setParam (SampleLensProcessor& p, const char* id, float v)
{
    if (auto* prm = p.params.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        prm->endChangeGesture();
    }
}
static float getParam (SampleLensProcessor& p, const char* id) { return p.params.getRawParameterValue (id)->load(); }

static String timeLabel (double seconds, double spanSeconds)
{
    if (spanSeconds < 2.0) return String (seconds, 3) + "s";
    return filetools::formatDuration (seconds, spanSeconds < 20.0);
}

//==============================================================================
// Waveform / spectrogram view
struct WaveView : public Component
{
    SampleLensEditor& ed;
    SampleLensProcessor& proc;
    double viewStart = 0, viewLen = 1;
    bool spectro = false, follow = true;
    int64_t knownLength = -1;
    enum class Drag { none, select, resizeL, resizeR, pendingOut, seek } drag = Drag::none;
    int64_t anchor = 0;
    Point<int> downPos;
    bool moved = false;
    int hoverX = -1;
    static constexpr int kRuler = 22;

    WaveView (SampleLensEditor& e) : ed (e), proc (e.proc) { setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false); }

    int gutter() const { auto s = proc.getSample(); return (s != nullptr && s->numChannels > 1) ? 34 : 0; }
    Rectangle<int> lanesArea() const { return getLocalBounds().withTrimmedTop (kRuler).withTrimmedLeft (gutter()); }
    double xToSample (float x) const { const auto a = lanesArea(); return viewStart + ((double) x - a.getX()) / jmax (1, a.getWidth()) * viewLen; }
    float sampleToX (double s) const { const auto a = lanesArea(); return (float) (a.getX() + (s - viewStart) / viewLen * a.getWidth()); }

    void resetView (int64_t len) { knownLength = len; viewStart = 0; viewLen = (double) jmax<int64_t> (1, len); }
    void clampView()
    {
        auto s = proc.getSample(); if (s == nullptr) return;
        const double len = (double) s->length;
        viewLen = jlimit (jmin (len, 64.0), len, viewLen);
        viewStart = jlimit (0.0, jmax (0.0, len - viewLen), viewStart);
    }
    void zoomAround (double factor, double sampleAnchor)
    {
        const double frac = (sampleAnchor - viewStart) / viewLen;
        viewLen *= factor; clampView();
        viewStart = sampleAnchor - frac * viewLen; clampView();
        repaint();
    }

    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto full = getLocalBounds().toFloat();
        g.setColour (t.panel.withAlpha (t.dark ? 0.8f : 0.86f)); g.fillRoundedRectangle (full, 12);
        g.setColour (t.line); g.drawRoundedRectangle (full.reduced (0.5f), 12, 1);
        auto s = proc.getSample();
        if (s == nullptr)
        {
            g.setColour (t.dim);
            g.setFont (uiFont (20, true));
            g.drawText (proc.isLoading() ? "Loading..." : "Drop an audio file here", getLocalBounds().withTrimmedBottom (40), Justification::centred);
            g.setFont (uiFont (14));
            const String hint = proc.isStandaloneApp ? "or select a file in File Explorer and press Space  -  WAV, AIFF, FLAC, OGG, MP3"
                                                     : "or click Open  -  WAV, AIFF, FLAC, OGG, MP3";
            g.drawText (proc.getLoadError().isNotEmpty() ? proc.getLoadError() : hint, getLocalBounds().withTrimmedTop (40), Justification::centred);
            return;
        }
        if (knownLength != s->length) resetView (s->length);
        const auto area = lanesArea();
        const double sr = s->sampleRate;
        g.saveState();
        g.reduceClipRegion (getLocalBounds().reduced (1));

        // ruler
        {
            auto rr = getLocalBounds().removeFromTop (kRuler).withTrimmedLeft (gutter());
            g.setColour (t.panel2.withAlpha (0.6f)); g.fillRect (rr);
            const double secs = viewLen / sr;
            static const double steps[] = { 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600 };
            double step = steps[0];
            for (auto st : steps) { step = st; if (st / secs * area.getWidth() >= 90) break; }
            g.setFont (uiFont (11));
            const double t0 = viewStart / sr, t1 = (viewStart + viewLen) / sr;
            for (double tt = std::ceil (t0 / step) * step; tt <= t1; tt += step)
            {
                const float x = sampleToX (tt * sr);
                g.setColour (t.line); g.drawVerticalLine ((int) x, (float) rr.getBottom() - 6, (float) rr.getBottom());
                g.setColour (t.dim); g.drawText (timeLabel (tt, secs), (int) x + 4, rr.getY() + 2, 80, rr.getHeight() - 6, Justification::centredLeft);
            }
        }

        // selection
        const int64_t ss = proc.getSelStart(), se = proc.getSelEnd();
        if (se > ss)
        {
            const float x0 = jmax ((float) area.getX(), sampleToX ((double) ss)), x1 = jmin ((float) area.getRight(), sampleToX ((double) se));
            if (x1 > x0)
            {
                g.setColour (t.sel.withAlpha (t.dark ? 0.16f : 0.13f)); g.fillRect (Rectangle<float> (x0, 0, x1 - x0, (float) getHeight()));
                g.setColour (t.sel); g.fillRect (x0, 0.0f, 2.0f, (float) getHeight()); g.fillRect (x1 - 2, 0.0f, 2.0f, (float) getHeight());
            }
        }

        const int nc = s->numChannels;
        const int lanes = jmin (nc, 8);
        const float laneH = (float) area.getHeight() / (float) lanes;
        if (spectro && s->spectrogram.isValid())
        {
            const int iw = s->spectrogram.getWidth(), ih = s->spectrogram.getHeight();
            const int sx = jlimit (0, iw - 1, (int) (viewStart / (double) s->length * iw));
            const int sw = jlimit (1, iw - sx, (int) std::ceil (viewLen / (double) s->length * iw));
            g.setOpacity (1.0f);
            g.drawImage (s->spectrogram, area.getX(), area.getY(), area.getWidth(), area.getHeight(), sx, 0, sw, ih);
            g.setColour (Colours::white.withAlpha (0.55f)); g.setFont (uiFont (10.5f));
            for (double f : { 100.0, 1000.0, 10000.0 })
            {
                const double y = std::log (f / 25.0) / std::log ((sr / 2) / 25.0);
                if (y <= 0 || y >= 1) continue;
                const int py = area.getBottom() - (int) (y * area.getHeight());
                g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), area.getX() + 4, py - 7, 40, 14, Justification::centredLeft);
            }
        }
        else
        {
            for (int c = 0; c < lanes; ++c)
            {
                auto lane = Rectangle<float> ((float) area.getX(), area.getY() + c * laneH, (float) area.getWidth(), laneH);
                drawLane (g, *s, c, lane);
                if (c > 0) { g.setColour (t.line); g.drawHorizontalLine ((int) lane.getY(), lane.getX(), lane.getRight()); }
            }
        }
        // channel gutter (mute / solo)
        if (gutter() > 0)
        {
            for (int c = 0; c < lanes; ++c)
            {
                auto lane = Rectangle<int> (0, area.getY() + (int) (c * laneH), gutter(), (int) laneH);
                g.setColour (t.panel2); g.fillRect (lane.reduced (2, 1));
                auto m = muteRect (c), so = soloRect (c);
                g.setColour (proc.isChannelMuted (c) ? t.accent2 : t.line); g.fillRoundedRectangle (m.toFloat(), 3);
                g.setColour (proc.isChannelSoloed (c) ? t.warn : t.line); g.fillRoundedRectangle (so.toFloat(), 3);
                g.setColour (t.ink); g.setFont (uiFont (10, true));
                g.drawText ("M", m, Justification::centred); g.drawText ("S", so, Justification::centred);
                g.setColour (t.dim); g.setFont (uiFont (10));
                g.drawText (String (c + 1), lane.withHeight (14).translated (0, 2), Justification::centred);
            }
        }
        // slices
        if ((int) getParam (proc, "smode") == 2)
        {
            const auto sl = proc.getSlices();
            g.setFont (uiFont (10, true));
            for (size_t i = 0; i < sl.size(); ++i)
            {
                const float x = sampleToX ((double) sl[i]);
                if (x < area.getX() || x > area.getRight()) continue;
                g.setColour (t.warn.withAlpha (0.8f)); g.fillRect (x, (float) kRuler, 1.5f, (float) getHeight() - kRuler);
                const int root = (int) getParam (proc, "root") + (int) i;
                g.setColour (t.warn); g.drawText (MidiMessage::getMidiNoteName (root, true, true, 4), (int) x + 3, kRuler + 2, 40, 12, Justification::centredLeft);
            }
        }
        // cursor + playhead
        {
            const float cx = sampleToX ((double) proc.getCursor());
            if (! proc.isPlaying() && cx >= area.getX() && cx <= area.getRight())
            {
                g.setColour (t.ink.withAlpha (0.6f));
                for (float y = (float) kRuler; y < getHeight(); y += 6) g.fillRect (cx, y, 1.0f, 3.0f);
            }
            const float px = sampleToX (proc.getPlayheadSamples());
            if (proc.isPlaying() && px >= area.getX() && px <= area.getRight())
            {
                g.setColour (t.accent2); g.fillRect (px - 1, (float) kRuler, 2.0f, (float) getHeight() - kRuler);
                Path tri; tri.addTriangle (px - 6, 0, px + 6, 0, px, 9); g.fillPath (tri);
            }
        }
        // hover time
        if (hoverX >= area.getX())
        {
            const double hs = xToSample ((float) hoverX);
            g.setColour (t.ink.withAlpha (0.25f)); g.drawVerticalLine (hoverX, (float) kRuler, (float) getHeight());
            auto txt = filetools::formatDuration (jmax (0.0, hs) / sr);
            g.setFont (uiFont (11, true));
            auto box = Rectangle<int> (hoverX + 6, getHeight() - 22, 76, 18);
            if (box.getRight() > getWidth() - 4) box.setX (hoverX - 82);
            g.setColour (t.bg.withAlpha (0.85f)); g.fillRoundedRectangle (box.toFloat(), 4);
            g.setColour (t.ink); g.drawText (txt, box, Justification::centred);
        }
        g.restoreState();
    }

    Rectangle<int> muteRect (int c) const { const auto a = lanesArea(); const float laneH = (float) a.getHeight() / (float) jmin (8, jmax (1, proc.getSample() ? proc.getSample()->numChannels : 1)); const int y = a.getY() + (int) (c * laneH + laneH * 0.5f); return { 6, y - 10, 22, 14 }; }
    Rectangle<int> soloRect (int c) const { return muteRect (c).translated (0, 17); }

    void drawLane (Graphics& g, const LoadedSample& s, int ch, Rectangle<float> lane)
    {
        const auto& t = T();
        const bool off = proc.isChannelMuted (ch) || (anySolo (s) && ! proc.isChannelSoloed (ch));
        const float mid = lane.getCentreY(), half = lane.getHeight() * 0.46f;
        g.setColour (t.line.withAlpha (0.6f)); g.drawHorizontalLine ((int) mid, lane.getX(), lane.getRight());
        const int W = (int) lane.getWidth();
        if (W <= 0) return;
        const double spp = viewLen / W;
        const float* raw = s.original.getReadPointer (ch);
        const auto& pk = s.peaks[(size_t) ch];
        Path top, bot;
        std::vector<float> lo ((size_t) W), hi ((size_t) W);
        for (int x = 0; x < W; ++x)
        {
            const double a = viewStart + x * spp, b = a + spp;
            float mn = 0, mx = 0;
            if (spp >= LoadedSample::kPeakBlock)
            {
                const size_t ba = (size_t) jmax (0.0, a / LoadedSample::kPeakBlock), bb = (size_t) jmin ((double) pk.size(), std::ceil (b / LoadedSample::kPeakBlock));
                for (size_t i = ba; i < bb; ++i) { mn = jmin (mn, pk[i].first); mx = jmax (mx, pk[i].second); }
            }
            else
            {
                const int64_t ia = jlimit<int64_t> (0, s.length - 1, (int64_t) std::floor (a)), ib = jlimit<int64_t> (0, s.length - 1, (int64_t) std::ceil (b));
                mn = mx = raw[ia];
                for (int64_t i = ia; i <= ib; ++i) { mn = jmin (mn, raw[i]); mx = jmax (mx, raw[i]); }
            }
            lo[(size_t) x] = mn; hi[(size_t) x] = mx;
        }
        top.startNewSubPath (lane.getX(), mid - hi[0] * half);
        for (int x = 1; x < W; ++x) top.lineTo (lane.getX() + x, mid - jmax (hi[(size_t) x], lo[(size_t) x] + 0.002f) * half);
        for (int x = W - 1; x >= 0; --x) top.lineTo (lane.getX() + x, mid - lo[(size_t) x] * half);
        top.closeSubPath();
        if (off) g.setColour (t.dim.withAlpha (0.35f));
        else g.setGradientFill (t.rainbow (lane.getX(), lane.getY(), lane.getRight(), lane.getBottom()));
        g.fillPath (top);
        if (! off && t.dark) { g.setColour (Colours::white.withAlpha (0.08f)); g.strokePath (top, PathStrokeType (1.0f)); }
    }
    bool anySolo (const LoadedSample& s) const { for (int c = 0; c < s.numChannels; ++c) if (proc.isChannelSoloed (c)) return true; return false; }

    //==========================================================================
    void mouseMove (const MouseEvent& e) override
    {
        hoverX = e.x; repaint();
        const int64_t ss = proc.getSelStart(), se = proc.getSelEnd();
        if (se > ss && e.y > kRuler)
        {
            const float x0 = sampleToX ((double) ss), x1 = sampleToX ((double) se);
            if (std::abs (e.x - x0) < 6 || std::abs (e.x - x1) < 6) { setMouseCursor (MouseCursor::LeftRightResizeCursor); return; }
            if (e.x > x0 && e.x < x1) { setMouseCursor (MouseCursor::DraggingHandCursor); return; }
        }
        setMouseCursor (e.x < gutter() ? MouseCursor::PointingHandCursor : MouseCursor::IBeamCursor);
    }
    void mouseExit (const MouseEvent&) override { hoverX = -1; repaint(); }

    void mouseDown (const MouseEvent& e) override
    {
        auto s = proc.getSample();
        if (s == nullptr) { ed.openFileDialog(); return; }
        downPos = e.getPosition(); moved = false;
        if (e.x < gutter())
        {
            const int lanes = jmin (8, s->numChannels);
            for (int c = 0; c < lanes; ++c)
            {
                if (muteRect (c).contains (e.getPosition())) { proc.setChannelMute (c, ! proc.isChannelMuted (c)); repaint(); return; }
                if (soloRect (c).contains (e.getPosition())) { proc.setChannelSolo (c, ! proc.isChannelSoloed (c)); repaint(); return; }
            }
            return;
        }
        const int64_t ss = proc.getSelStart(), se = proc.getSelEnd();
        const double at = jlimit (0.0, (double) s->length, xToSample ((float) e.x));
        if (e.y < kRuler) { drag = Drag::seek; proc.setCursor ((int64_t) at); return; }
        if (se > ss)
        {
            const float x0 = sampleToX ((double) ss), x1 = sampleToX ((double) se);
            if (std::abs (e.x - x0) < 6) { drag = Drag::resizeL; anchor = se; return; }
            if (std::abs (e.x - x1) < 6) { drag = Drag::resizeR; anchor = ss; return; }
            if (e.x > x0 && e.x < x1 && ! e.mods.isShiftDown()) { drag = Drag::pendingOut; return; }
        }
        if (e.mods.isShiftDown() && se > ss)
        {
            // extend the existing selection
            drag = at < (double) (ss + se) / 2 ? Drag::resizeL : Drag::resizeR;
            anchor = drag == Drag::resizeL ? se : ss;
            mouseDrag (e);
            return;
        }
        drag = Drag::select; anchor = (int64_t) at;
    }

    void mouseDrag (const MouseEvent& e) override
    {
        auto s = proc.getSample(); if (s == nullptr) return;
        if (e.getDistanceFromDragStart() > 3) moved = true;
        const int64_t at = (int64_t) jlimit (0.0, (double) s->length, xToSample ((float) e.x));
        hoverX = e.x;
        switch (drag)
        {
            case Drag::seek: proc.setCursor (at); break;
            case Drag::select: case Drag::resizeL: case Drag::resizeR:
                if (moved) proc.setSelection (jmin (anchor, at), jmax (anchor, at));
                // auto-scroll at the edges
                if (e.x > getWidth() - 8) { viewStart += viewLen * 0.02; clampView(); }
                if (e.x < gutter() + 8) { viewStart -= viewLen * 0.02; clampView(); }
                break;
            case Drag::pendingOut:
                if (e.getDistanceFromDragStart() > 6) { drag = Drag::none; ed.startDragOut (true, this); }
                break;
            case Drag::none: break;
        }
        repaint();
    }

    void mouseUp (const MouseEvent& e) override
    {
        auto s = proc.getSample(); if (s == nullptr) return;
        const int64_t at = (int64_t) jlimit (0.0, (double) s->length, xToSample ((float) e.x));
        if ((drag == Drag::select || drag == Drag::pendingOut) && ! moved)
        {
            // plain click: clear the selection and move the cursor here
            if (drag == Drag::select || ! e.mods.isAnyModifierKeyDown()) proc.setSelection (0, 0);
            proc.setCursor (at);
        }
        else if ((drag == Drag::select || drag == Drag::resizeL || drag == Drag::resizeR) && moved)
        {
            proc.setCursor (proc.getSelStart());
            ed.prerenderSelection();
        }
        drag = Drag::none;
        repaint();
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto s = proc.getSample(); if (s == nullptr || e.x < gutter()) return;
        const int64_t at = (int64_t) xToSample ((float) e.x);
        if ((int) getParam (proc, "smode") == 2)
        {
            const auto sl = proc.getSlices();
            for (size_t i = 0; i < sl.size(); ++i)
            {
                const int64_t a = sl[i], b = i + 1 < sl.size() ? sl[i + 1] : s->length;
                if (at >= a && at < b) { proc.setSelection (a, b); proc.setCursor (a); return; }
            }
        }
        proc.setSelection (0, s->length);
        proc.setCursor (0);
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        auto s = proc.getSample(); if (s == nullptr) return;
        if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        {
            const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
            viewStart -= d * viewLen * 0.5; clampView(); repaint();
            return;
        }
        zoomAround (w.deltaY > 0 ? 0.8 : 1.25, xToSample ((float) e.x));
    }
    void mouseMagnify (const MouseEvent& e, float scale) override { zoomAround (1.0 / jmax (0.1f, scale), xToSample ((float) e.x)); }

    void followPlayhead()
    {
        if (! follow || ! proc.isPlaying() || drag != Drag::none) return;
        auto s = proc.getSample(); if (s == nullptr || viewLen >= (double) s->length) return;
        const double p = proc.getPlayheadSamples();
        if (p < viewStart || p > viewStart + viewLen * 0.97) { viewStart = p - viewLen * 0.05; clampView(); }
    }
};

//==============================================================================
// Knob with label and editable value
struct Knob : public Component
{
    Slider slider; Label name;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
    Knob (SampleLensProcessor& p, const char* id, const String& title, double resetTo)
    {
        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        slider.setTextBoxStyle (Slider::TextBoxBelow, false, 90, 18);
        slider.setWantsKeyboardFocus (false);
        slider.setMouseClickGrabsKeyboardFocus (false);
        slider.setPopupDisplayEnabled (false, false, nullptr);
        addAndMakeVisible (slider);
        att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.params, id, slider);
        slider.setDoubleClickReturnValue (true, resetTo);
        name.setText (title.toUpperCase(), dontSendNotification);
        name.setJustificationType (Justification::centred);
        name.setFont (uiFont (11, true));
        name.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (name);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        name.setBounds (r.removeFromTop (16));
        slider.setBounds (r);
    }
    void refreshColours() { name.setColour (Label::textColourId, T().dim); slider.setColour (Slider::textBoxTextColourId, T().ink); }
};

//==============================================================================
// Side panels
struct PanelBase : public Component
{
    SampleLensEditor& ed; SampleLensProcessor& proc;
    PanelBase (SampleLensEditor& e) : ed (e), proc (e.proc) {}
    virtual void refresh() {}
    virtual void tick() {}
    static void heading (Graphics& g, const String& text, Rectangle<int> r)
    {
        g.setColour (T().dim); g.setFont (uiFont (11, true));
        g.drawText (text.toUpperCase(), r, Justification::centredLeft);
    }
};

// ---- Info: metadata rows, click to copy
struct InfoList : public Component
{
    SampleLensEditor& ed;
    Array<std::pair<String, String>> rows;
    int flashRow = -1; uint32 flashUntil = 0;
    static constexpr int kRow = 34;
    explicit InfoList (SampleLensEditor& e) : ed (e) {}
    void paint (Graphics& g) override
    {
        const auto& t = T();
        for (int i = 0; i < rows.size(); ++i)
        {
            auto r = Rectangle<int> (0, i * kRow, getWidth(), kRow);
            if (i == hover) { g.setColour (t.panel2); g.fillRoundedRectangle (r.toFloat().reduced (0, 1), 6); }
            g.setColour (t.dim); g.setFont (uiFont (11));
            g.drawText (rows[i].first, r.withTrimmedLeft (8).withHeight (14).translated (0, 3), Justification::centredLeft);
            g.setColour (t.ink); g.setFont (uiFont (13));
            g.drawText (rows[i].second, r.withTrimmedLeft (8).withTrimmedRight (28).withTrimmedTop (16), Justification::centredLeft, true);
            if (i == flashRow && Time::getMillisecondCounter() < flashUntil) { g.setColour (t.good); g.setFont (uiFont (11, true)); g.drawText ("Copied", r.withTrimmedRight (6), Justification::centredRight); }
            else if (i == hover) { g.setColour (t.dim); g.fillPath (makeIcon (Icon::Copy, Rectangle<float> ((float) getWidth() - 22, (float) r.getY() + 10, 14, 14))); }
        }
    }
    int hover = -1;
    void mouseMove (const MouseEvent& e) override { hover = e.y / kRow; repaint(); }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        const int i = e.y / kRow;
        if (i >= 0 && i < rows.size())
        {
            SystemClipboard::copyTextToClipboard (rows[i].second);
            flashRow = i; flashUntil = Time::getMillisecondCounter() + 1200;
            repaint();
            Timer::callAfterDelay (1300, [sp = Component::SafePointer<InfoList> (this)] { if (sp != nullptr) sp->repaint(); });
        }
    }
};

struct InfoPanel : public PanelBase
{
    Viewport vp; InfoList list; TextButton copyAll { "Copy all" }, reveal { "Show in folder" };
    explicit InfoPanel (SampleLensEditor& e) : PanelBase (e), list (e)
    {
        vp.setViewedComponent (&list, false); vp.setScrollBarsShown (true, false); vp.setScrollBarThickness (8);
        addAndMakeVisible (vp);
        for (auto* b : { &copyAll, &reveal }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
        copyAll.onClick = [this] { copyAllInfo(); };
        reveal.onClick = [this] { if (auto s = proc.getSample()) s->file.revealToUser(); };
    }
    void copyAllInfo()
    {
        String txt;
        for (auto& r : list.rows) txt << r.first << ": " << r.second << "\n";
        if (auto s = proc.getSample())
        {
            const auto& l = s->loudness;
            txt << "Integrated loudness: " << String (l.integrated, 1) << " LUFS\n" << "Loudness range: " << String (l.lra, 1) << " LU\n"
                << "True peak: " << String (l.truePeakDb, 1) << " dBTP\n";
        }
        SystemClipboard::copyTextToClipboard (txt);
        ed.flash ("All info copied to the clipboard");
    }
    void refresh() override
    {
        list.rows.clear();
        if (auto s = proc.getSample()) list.rows = s->info;
        list.setSize (jmax (10, vp.getWidth() - 10), list.rows.size() * InfoList::kRow);
        list.repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto bottom = r.removeFromBottom (34);
        copyAll.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2).reduced (0, 2).withTrimmedRight (4));
        reveal.setBounds (bottom.reduced (0, 2).withTrimmedLeft (4));
        vp.setBounds (r.withTrimmedBottom (6));
        list.setSize (jmax (10, vp.getWidth() - 10), list.rows.size() * InfoList::kRow);
    }
};

// ---- Loudness
struct LoudPanel : public PanelBase
{
    ComboBox target; ToggleButton preview { "Preview at target loudness" };
    struct Platform { const char* name; float lufs; };
    static constexpr Platform kTargets[] = { { "Spotify  (-14 LUFS)", -14 }, { "Apple Music  (-16 LUFS)", -16 }, { "YouTube  (-14 LUFS)", -14 },
        { "Amazon Music  (-14 LUFS)", -14 }, { "Tidal  (-14 LUFS)", -14 }, { "Deezer  (-15 LUFS)", -15 }, { "Podcast  (-16 LUFS)", -16 },
        { "Broadcast EBU R128  (-23 LUFS)", -23 }, { "Broadcast ATSC A/85  (-24 LUFS)", -24 }, { "Club / DJ  (-9 LUFS)", -9 } };
    explicit LoudPanel (SampleLensEditor& e) : PanelBase (e)
    {
        int id = 1; for (auto& p : kTargets) target.addItem (p.name, id++);
        target.setSelectedId (jlimit (1, (int) std::size (kTargets), slSettings().getIntValue ("loud_target", 1)), dontSendNotification);
        target.onChange = [this] { slSettings().setValue ("loud_target", target.getSelectedId()); applyPreview(); repaint(); };
        target.setWantsKeyboardFocus (false);
        preview.setWantsKeyboardFocus (false);
        preview.onClick = [this] { applyPreview(); };
        addAndMakeVisible (target); addAndMakeVisible (preview);
    }
    float targetLufs() const { return kTargets[(size_t) jlimit (0, (int) std::size (kTargets) - 1, target.getSelectedId() - 1)].lufs; }
    float gainToTarget() const
    {
        auto s = proc.getSample();
        if (s == nullptr || ! std::isfinite (s->loudness.integrated)) return 0;
        return targetLufs() - (float) s->loudness.integrated;
    }
    void applyPreview() { proc.previewGainDb = preview.getToggleState() ? jlimit (-40.0f, 40.0f, gainToTarget()) : 0.0f; repaint(); }
    void refresh() override { applyPreview(); repaint(); }
    void tick() override { repaint (meterArea); }
    Rectangle<int> meterArea;

    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds();
        auto s = proc.getSample();
        auto fmt = [] (double v, int d, const char* unit) { return std::isfinite (v) ? String (v, d) + unit : String ("--"); };
        // big integrated readout
        auto big = r.removeFromTop (92);
        g.setColour (t.panel2); g.fillRoundedRectangle (big.toFloat(), 10);
        heading (g, "Integrated loudness", big.reduced (12, 8).removeFromTop (14));
        g.setColour (t.ink); g.setFont (uiFont (36, true));
        g.drawText (s ? fmt (s->loudness.integrated, 1, "") : String ("--"), big.reduced (12, 0).withTrimmedTop (22).withTrimmedBottom (14), Justification::centredLeft);
        g.setColour (t.dim); g.setFont (uiFont (14, true));
        g.drawText ("LUFS", big.reduced (12, 0).withTrimmedTop (36).withTrimmedBottom (8), Justification::centredRight);
        r.removeFromTop (10);
        // grid of stats
        struct Stat { const char* label; String value; Colour c; };
        Array<Stat> st;
        if (s)
        {
            const auto& l = s->loudness;
            st.add ({ "Loudness range", fmt (l.lra, 1, " LU"), t.ink });
            st.add ({ "True peak", fmt (l.truePeakDb, 1, " dBTP"), l.truePeakDb > -1.0 ? t.accent2 : t.ink });
            st.add ({ "Sample peak", fmt (l.samplePeakDb, 1, " dBFS"), t.ink });
            st.add ({ "RMS", fmt (l.rmsDb, 1, " dBFS"), t.ink });
            st.add ({ "Max momentary", fmt (l.maxMomentary, 1, " LUFS"), t.ink });
            st.add ({ "Max short-term", fmt (l.maxShortTerm, 1, " LUFS"), t.ink });
        }
        const int cw = r.getWidth() / 2;
        for (int i = 0; i < st.size(); ++i)
        {
            auto cell = Rectangle<int> (r.getX() + (i % 2) * cw, r.getY() + (i / 2) * 46, cw - 6, 40);
            g.setColour (t.panel2.withAlpha (0.6f)); g.fillRoundedRectangle (cell.toFloat(), 8);
            heading (g, st[i].label, cell.reduced (10, 4).removeFromTop (14));
            g.setColour (st[i].c); g.setFont (uiFont (15, true));
            g.drawText (st[i].value, cell.reduced (10, 4).withTrimmedTop (16), Justification::centredLeft);
        }
        r.removeFromTop (3 * 46 + 4);
        // live meters
        meterArea = r.removeFromTop (70);
        auto m = meterArea;
        heading (g, "Live (output)", m.removeFromTop (16));
        auto bar = [&] (const char* label, double lufs, Rectangle<int> b)
        {
            g.setColour (t.dim); g.setFont (uiFont (11, true)); g.drawText (label, b.removeFromLeft (22), Justification::centredLeft);
            auto val = b.removeFromRight (78);
            auto tr = b.reduced (2, 6).toFloat();
            g.setColour (t.line); g.fillRoundedRectangle (tr, 3);
            const float f = std::isfinite (lufs) ? jlimit (0.0f, 1.0f, (float) (lufs + 60.0) / 60.0f) : 0.0f;
            g.setGradientFill (ColourGradient (t.accent3, tr.getX(), 0, t.accent2, tr.getRight(), 0, false));
            g.fillRoundedRectangle (tr.withWidth (tr.getWidth() * f), 3);
            const float tx = tr.getX() + tr.getWidth() * (targetLufs() + 60.0f) / 60.0f;
            g.setColour (t.ink); g.fillRect (tx - 1, tr.getY() - 3, 2.0f, tr.getHeight() + 6);
            g.setColour (t.ink); g.setFont (uiFont (12, true)); g.drawText (std::isfinite (lufs) && lufs > -70 ? String (lufs, 1) + " LUFS" : String ("--"), val, Justification::centredRight);
        };
        bar ("M", proc.getMomentary(), m.removeFromTop (24));
        bar ("S", proc.getShortTerm(), m.removeFromTop (24));
        r.removeFromTop (8);
        heading (g, "Target", r.removeFromTop (16));
        r.removeFromTop (34);   // combo
        r.removeFromTop (30);   // toggle
        if (s && std::isfinite (s->loudness.integrated))
        {
            const float gdb = gainToTarget();
            const double tpAfter = s->loudness.truePeakDb + gdb;
            g.setColour (t.ink); g.setFont (uiFont (13));
            g.drawText ("Gain to reach target: " + String (gdb >= 0 ? "+" : "") + String (gdb, 1) + " dB", r.removeFromTop (20), Justification::centredLeft);
            g.setColour (tpAfter > -1.0 ? t.accent2 : t.good);
            g.drawText (tpAfter > -1.0 ? "True peak would be " + String (tpAfter, 1) + " dBTP: needs limiting" : "True peak after gain: " + String (tpAfter, 1) + " dBTP",
                        r.removeFromTop (20), Justification::centredLeft);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (92 + 10 + 3 * 46 + 4 + 70 + 8 + 16);
        target.setBounds (r.removeFromTop (30));
        r.removeFromTop (4);
        preview.setBounds (r.removeFromTop (26));
    }
};

// ---- Keys: sampler / MIDI
struct KeysPanel : public PanelBase
{
    ComboBox mode, trig, slices;
    std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> modeA, trigA, slicesA;
    Knob root, attack, release, vel, sens;
    ToggleButton typing { "Computer keyboard plays notes" };
    OwnedArray<ToggleButton> midiIns;
    explicit KeysPanel (SampleLensEditor& e)
        : PanelBase (e), root (e.proc, "root", "Root", 60), attack (e.proc, "attack", "Attack", 2), release (e.proc, "release", "Release", 150),
          vel (e.proc, "velsens", "Velocity", 70), sens (e.proc, "sens", "Sensitivity", 50)
    {
        mode.addItemList ({ "Repitch (tape)", "Keytrack (keep length)", "Slices across keys" }, 1);
        trig.addItemList ({ "Gate (hold to play)", "One-shot" }, 1);
        slices.addItemList ({ "4 equal slices", "8 equal slices", "16 equal slices", "32 equal slices", "Transients (auto)" }, 1);
        for (auto* c : { &mode, &trig, &slices }) { c->setWantsKeyboardFocus (false); addAndMakeVisible (c); }
        modeA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.params, "smode", mode);
        trigA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.params, "trigger", trig);
        slicesA = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.params, "slices", slices);
        auto onSliceChange = [this] { proc.rebuildSlices(); resized(); repaint(); };
        mode.onChange = onSliceChange; slices.onChange = onSliceChange;
        for (auto* k : { &root, &attack, &release, &vel, &sens }) addAndMakeVisible (k);
        sens.slider.onDragEnd = [this] { proc.rebuildSlices(); };
        typing.setToggleState (slSettings().getBoolValue ("typing_keys", true), dontSendNotification);
        typing.onClick = [this] { slSettings().setValue ("typing_keys", typing.getToggleState()); };
        typing.setWantsKeyboardFocus (false);
        addAndMakeVisible (typing);
        buildMidiList();
    }
    void buildMidiList()
    {
        midiIns.clear();
        if (proc.deviceManager == nullptr) return;
        for (auto& d : MidiInput::getAvailableDevices())
        {
            auto* b = midiIns.add (new ToggleButton (d.name));
            b->setToggleState (proc.deviceManager->isMidiInputDeviceEnabled (d.identifier), dontSendNotification);
            const auto idf = d.identifier;
            b->onClick = [this, b, idf] { proc.deviceManager->setMidiInputDeviceEnabled (idf, b->getToggleState()); };
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (b);
        }
        resized();
    }
    void refresh() override { for (auto* k : { &root, &attack, &release, &vel, &sens }) k->refreshColours(); repaint(); }
    void paint (Graphics& g) override
    {
        heading (g, "Play the sample from MIDI or your keyboard", { 0, 0, getWidth(), 16 });
        heading (g, "Key mode", { 0, 22, getWidth(), 14 });
        heading (g, "Trigger", { 0, 74, getWidth(), 14 });
        if ((int) getParam (proc, "smode") == 2) heading (g, "Slices", { 0, 126, getWidth(), 14 });
        const auto& t = T();
        auto info = Rectangle<int> (0, typing.getBottom() + 4, getWidth(), 34);
        g.setColour (t.dim); g.setFont (uiFont (12));
        g.drawFittedText ("Notes: A W S E D F T G Y H U J K O L P   Octave: Z / X  (now C" + String (proc.keyboardOctave) + ")", info, Justification::topLeft, 2);
        if (proc.deviceManager != nullptr)
        {
            heading (g, "MIDI inputs", { 0, info.getBottom() + 4, getWidth(), 14 });
            if (midiIns.isEmpty()) { g.setColour (t.dim); g.setFont (uiFont (12)); g.drawText ("No MIDI devices found", 0, info.getBottom() + 20, getWidth(), 18, Justification::centredLeft); }
        }
        else
        {
            g.setColour (t.dim); g.setFont (uiFont (12));
            g.drawFittedText ("MIDI comes from your DAW track: put SampleLens on an instrument channel and play.", Rectangle<int> (0, info.getBottom() + 4, getWidth(), 34), Justification::topLeft, 2);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        mode.setBounds (0, 38, r.getWidth(), 28);
        trig.setBounds (0, 90, r.getWidth(), 28);
        const bool slice = (int) getParam (proc, "smode") == 2;
        slices.setVisible (slice);
        slices.setBounds (0, 142, r.getWidth(), 28);
        int y = slice ? 178 : 128;
        const bool showSens = slice && (int) getParam (proc, "slices") == 4;
        sens.setVisible (showSens);
        Array<Knob*> ks { &root, &attack, &release, &vel };
        if (showSens) ks.add (&sens);
        const int kw = r.getWidth() / ks.size();
        for (int i = 0; i < ks.size(); ++i) ks[i]->setBounds (i * kw, y, kw, 84);
        y += 90;
        typing.setBounds (0, y, r.getWidth(), 24);
        y += 24 + 4 + 34 + 4 + 18;
        for (auto* b : midiIns) { b->setBounds (0, y, r.getWidth(), 24); y += 26; }
    }
};

// ---- Export / convert
struct ExportPanel : public PanelBase, private Timer
{
    ComboBox format, bits, rate, chans, mp3rate, oggq, dest;
    ToggleButton applyFx { "Apply pitch / speed / reverse" }, selOnly { "Selection only (when selected)" };
    TextButton exportBtn { "Export" };
    OwnedArray<TextButton> quick;
    double progress = 0; ProgressBar bar { progress };
    String status; File lastOut; TextButton showOut { "Show" };
    std::atomic<float> prog { -1 };
    ThreadPool worker { 1 };
    std::unique_ptr<FileChooser> chooser;
    bool busy = false;

    explicit ExportPanel (SampleLensEditor& e) : PanelBase (e)
    {
        auto& s = slSettings();
        for (int i = 0; i < 5; ++i) format.addItem (String (filetools::kFormatNames[i]) + (i == 4 && ! filetools::mp3Available() ? " (unavailable)" : ""), i + 1);
        format.setSelectedId (s.getIntValue ("exp_format", 0) + 1, dontSendNotification);
        bits.addItem ("16-bit", 16); bits.addItem ("24-bit", 24); bits.addItem ("32-bit float", 32);
        bits.setSelectedId (s.getIntValue ("exp_bits", 24), dontSendNotification);
        rate.addItem ("Keep sample rate", 1); rate.addItem ("44.1 kHz", 44100); rate.addItem ("48 kHz", 48000); rate.addItem ("88.2 kHz", 88200); rate.addItem ("96 kHz", 96000);
        rate.setSelectedId (s.getIntValue ("exp_rate", 1), dontSendNotification);
        chans.addItem ("Keep channels", 1); chans.addItem ("Mono", 2); chans.addItem ("Stereo", 3);
        chans.setSelectedId (s.getIntValue ("exp_ch", 1), dontSendNotification);
        for (int k : { 128, 160, 192, 256, 320 }) mp3rate.addItem (String (k) + " kbps", k);
        mp3rate.setSelectedId (s.getIntValue ("exp_mp3", 320), dontSendNotification);
        {
            OggVorbisAudioFormat ogg; const auto q = ogg.getQualityOptions();
            for (int i = 0; i < q.size(); ++i) oggq.addItem ("Quality: " + q[i], i + 1);
            oggq.setSelectedId (jlimit (1, jmax (1, q.size()), s.getIntValue ("exp_ogg", 8)), dontSendNotification);
        }
        dest.addItem ("Save next to the original", 1); dest.addItem ("Save to Desktop", 2); dest.addItem ("Save to Documents\\SampleLens\\Exports", 3); dest.addItem ("Ask every time", 4);
        dest.setSelectedId (s.getIntValue ("exp_dest", 1), dontSendNotification);
        for (auto* c : { &format, &bits, &rate, &chans, &mp3rate, &oggq, &dest })
        {
            c->setWantsKeyboardFocus (false); addAndMakeVisible (c);
            c->onChange = [this] { save(); resized(); };
        }
        applyFx.setToggleState (s.getBoolValue ("exp_fx", true), dontSendNotification);
        selOnly.setToggleState (s.getBoolValue ("exp_sel", true), dontSendNotification);
        for (auto* b : { &applyFx, &selOnly }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); b->onClick = [this] { save(); }; }
        exportBtn.setWantsKeyboardFocus (false);
        exportBtn.setToggleState (true, dontSendNotification);   // drawn in the accent gradient
        exportBtn.setClickingTogglesState (false);
        exportBtn.onClick = [this] { runExport (currentOptions(), false); };
        addAndMakeVisible (exportBtn);
        for (int i = 0; i < 5; ++i)
        {
            auto* b = quick.add (new TextButton (filetools::kFormatNames[i]));
            b->setWantsKeyboardFocus (false);
            b->setTooltip (String ("Convert the whole file to ") + filetools::kFormatNames[i] + " (no effects), next to the original");
            b->onClick = [this, i] { auto o = currentOptions(); o.format = i; o.applyEffects = false; o.selectionOnly = false; runExport (o, true); };
            b->setEnabled (i != 4 || filetools::mp3Available());
            addAndMakeVisible (b);
        }
        addChildComponent (bar);
        showOut.setWantsKeyboardFocus (false);
        showOut.onClick = [this] { if (lastOut.exists()) lastOut.revealToUser(); };
        addChildComponent (showOut);
    }
    ~ExportPanel() override { worker.removeAllJobs (true, 60000); }

    void save()
    {
        auto& s = slSettings();
        s.setValue ("exp_format", format.getSelectedId() - 1); s.setValue ("exp_bits", bits.getSelectedId()); s.setValue ("exp_rate", rate.getSelectedId());
        s.setValue ("exp_ch", chans.getSelectedId()); s.setValue ("exp_mp3", mp3rate.getSelectedId()); s.setValue ("exp_ogg", oggq.getSelectedId());
        s.setValue ("exp_dest", dest.getSelectedId()); s.setValue ("exp_fx", applyFx.getToggleState()); s.setValue ("exp_sel", selOnly.getToggleState());
    }
    filetools::ExportOptions currentOptions() const
    {
        filetools::ExportOptions o;
        o.format = jlimit (0, 4, format.getSelectedId() - 1);
        o.bits = bits.getSelectedId();
        o.sampleRate = rate.getSelectedId() == 1 ? 0 : rate.getSelectedId();
        o.channels = chans.getSelectedId() - 1;
        o.mp3Kbps = mp3rate.getSelectedId();
        o.oggQuality = oggq.getSelectedId() - 1;
        o.applyEffects = applyFx.getToggleState();
        o.selectionOnly = selOnly.getToggleState();
        return o;
    }
    filetools::RenderJob makeJob() const
    {
        filetools::RenderJob j;
        j.sample = proc.getSample(); j.play = proc.getPlayData();
        if (j.sample) j.fx = proc.currentPlayParams (j.sample->sampleRate, j.sample->sampleRate);
        j.reverse = getParam (proc, "reverse") > 0.5f;
        j.selStart = proc.getSelStart(); j.selEnd = proc.getSelEnd();
        return j;
    }
    void runExport (filetools::ExportOptions o, bool quickConvert)
    {
        if (busy) return;
        auto job = makeJob();
        if (job.sample == nullptr) { ed.flash ("Open a file first"); return; }
        if (o.format == 4 && ! filetools::mp3Available()) { ed.flash ("MP3 export isn't available in this build"); return; }
        const bool sel = o.selectionOnly && job.selEnd > job.selStart;
        File out = filetools::defaultExportFile (job.sample->file, o, sel);
        const int d = quickConvert ? 1 : dest.getSelectedId();
        if (d == 2) out = File::getSpecialLocation (File::userDesktopDirectory).getNonexistentChildFile (out.getFileNameWithoutExtension(), out.getFileExtension(), false);
        if (d == 3)
        {
            auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("SampleLens").getChildFile ("Exports");
            dir.createDirectory();
            out = dir.getNonexistentChildFile (out.getFileNameWithoutExtension(), out.getFileExtension(), false);
        }
        if (d == 4)
        {
            chooser = std::make_unique<FileChooser> ("Export audio", out, String ("*") + filetools::kFormatExt[o.format]);
            chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                [this, job, o] (const FileChooser& fc)
                {
                    auto f = fc.getResult();
                    if (f == File()) return;
                    if (f.getFileExtension().isEmpty()) f = f.withFileExtension (filetools::kFormatExt[o.format]);
                    start (job, o, f);
                });
            return;
        }
        start (job, o, out);
    }
    void start (filetools::RenderJob job, filetools::ExportOptions o, File out)
    {
        busy = true; prog = 0; progress = 0;
        status = "Exporting " + out.getFileName() + "...";
        bar.setVisible (true); showOut.setVisible (false);
        exportBtn.setEnabled (false);
        startTimerHz (20);
        resized(); repaint();
        auto sp = Component::SafePointer<ExportPanel> (this);
        worker.addJob ([this, job, o, out, sp]
        {
            const auto res = filetools::exportAudio (job, o, out, [this] (float p) { prog = p; });
            MessageManager::callAsync ([sp, res, out]
            {
                if (sp == nullptr) return;
                sp->busy = false; sp->stopTimer(); sp->bar.setVisible (false); sp->exportBtn.setEnabled (true);
                if (res.wasOk()) { sp->status = "Saved " + out.getFileName(); sp->lastOut = out; sp->showOut.setVisible (true); sp->ed.flash ("Saved " + out.getFileName()); }
                else sp->status = "Export failed: " + res.getErrorMessage();
                sp->resized(); sp->repaint();
            });
        });
    }
    void timerCallback() override { progress = jmax (0.0f, prog.load()); bar.repaint(); }
    void refresh() override { repaint(); }
    void paint (Graphics& g) override
    {
        heading (g, "Quick convert (whole file, next to the original)", { 0, 0, getWidth(), 16 });
        heading (g, "Export", { 0, 64, getWidth(), 16 });
        const auto& t = T();
        g.setColour (status.startsWith ("Export failed") ? t.accent2 : t.dim);
        g.setFont (uiFont (12));
        g.drawFittedText (status, statusArea, Justification::centredLeft, 2);
        if (! filetools::mp3Available() && format.getSelectedId() == 5)
        {
            g.setColour (t.warn); g.drawText ("MP3 encoder not included in this build", statusArea.translated (0, -20), Justification::centredLeft);
        }
    }
    Rectangle<int> statusArea;
    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (20);
        auto q = r.removeFromTop (32);
        const int qw = q.getWidth() / jmax (1, quick.size());
        for (int i = 0; i < quick.size(); ++i) quick[i]->setBounds (q.getX() + i * qw, q.getY(), qw - 4, 30);
        r.removeFromTop (32);
        auto row = [&] (Component& c, int h = 28) { c.setBounds (r.removeFromTop (h)); r.removeFromTop (6); };
        row (format);
        const int f = format.getSelectedId() - 1;
        bits.setVisible (f <= 2); mp3rate.setVisible (f == 4); oggq.setVisible (f == 3);
        if (f <= 2) row (bits);
        if (f == 4) row (mp3rate);
        if (f == 3) row (oggq);
        row (rate); row (chans); row (dest);
        row (applyFx, 24); row (selOnly, 24);
        r.removeFromTop (4);
        exportBtn.setBounds (r.removeFromTop (36));
        r.removeFromTop (8);
        bar.setBounds (r.removeFromTop (bar.isVisible() ? 18 : 0));
        auto st = r.removeFromTop (40);
        showOut.setBounds (st.removeFromRight (showOut.isVisible() ? 64 : 0).withSizeKeepingCentre (60, 26));
        statusArea = st;
    }
};

// ---- Settings: app behaviour + remappable shortcuts
struct ShortcutList : public Component
{
    SampleLensEditor& ed; int capturing = -1; int hover = -1;
    static constexpr int kRow = 28;
    explicit ShortcutList (SampleLensEditor& e) : ed (e) { setSize (100, aCount * kRow); }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        for (int i = 0; i < aCount; ++i)
        {
            auto r = Rectangle<int> (0, i * kRow, getWidth(), kRow);
            if (i == hover || i == capturing) { g.setColour (i == capturing ? t.accent.withAlpha (0.25f) : t.panel2); g.fillRoundedRectangle (r.toFloat().reduced (0, 1), 6); }
            g.setColour (t.ink); g.setFont (uiFont (12.5f));
            g.drawText (kActs[i].name, r.withTrimmedLeft (8), Justification::centredLeft);
            auto chip = r.removeFromRight (120).reduced (4, 4);
            g.setColour (t.panel2.brighter (t.dark ? 0.1f : 0.0f)); g.fillRoundedRectangle (chip.toFloat(), 5);
            g.setColour (i == capturing ? t.accent2 : t.dim); g.setFont (uiFont (11.5f, true));
            const auto kp = shortcutFor (i);
            g.drawText (i == capturing ? String ("press a key...") : (kp.isValid() ? kp.getTextDescriptionWithIcons() : String ("(none)")), chip, Justification::centred, true);
        }
    }
    void mouseMove (const MouseEvent& e) override { hover = e.y / kRow; repaint(); }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const MouseEvent& e) override { capturing = jlimit (-1, aCount - 1, e.y / kRow); repaint(); ed.grabKeyboardFocus(); }
    bool capture (const KeyPress& k)
    {
        if (capturing < 0) return false;
        if (k == KeyPress::escapeKey) { capturing = -1; repaint(); return true; }
        for (int i = 0; i < aCount; ++i)
            if (i != capturing && shortcutFor (i) == k)
                slSettings().setValue (String ("key_") + kActs[i].id, String ("none"));   // steal the key
        slSettings().setValue (String ("key_") + kActs[capturing].id, k.getTextDescription());
        capturing = -1; repaint();
        return true;
    }
};

struct SettingsPanel : public PanelBase
{
    ToggleButton spacePreview { "Space-bar preview in File Explorer" }, followSel { "Follow the Explorer selection" },
                 autoPlay { "Play automatically when opened" }, startWin { "Start with Windows" }, closeTray { "Keep running in the tray when closed" };
    Viewport vp; ShortcutList list; TextButton resetKeys { "Reset shortcuts" }, audioBtn { "Audio device..." };
    explicit SettingsPanel (SampleLensEditor& e) : PanelBase (e), list (e)
    {
        auto& s = slSettings();
        struct B { ToggleButton* b; const char* key; bool def; };
        const B bs[] = { { &spacePreview, "space_preview", true }, { &followSel, "follow_selection", true }, { &autoPlay, "autoplay", true },
                         { &startWin, "start_with_windows", true }, { &closeTray, "close_to_tray", true } };
        for (auto& b : bs)
        {
            b.b->setToggleState (s.getBoolValue (b.key, b.def), dontSendNotification);
            const String k = b.key;
            b.b->onClick = [this, b2 = b.b, k] { slSettings().setValue (k, b2->getToggleState()); slSettings().saveIfNeeded(); };
            b.b->setWantsKeyboardFocus (false);
            if (proc.isStandaloneApp || k == "autoplay") addAndMakeVisible (b.b);
        }
        vp.setViewedComponent (&list, false); vp.setScrollBarsShown (true, false); vp.setScrollBarThickness (8);
        addAndMakeVisible (vp);
        resetKeys.setWantsKeyboardFocus (false);
        resetKeys.onClick = [this] { for (int i = 0; i < aCount; ++i) slSettings().removeValue (String ("key_") + kActs[i].id); list.repaint(); ed.flash ("Shortcuts reset"); };
        addAndMakeVisible (resetKeys);
        audioBtn.setWantsKeyboardFocus (false);
        audioBtn.onClick = [this] { if (proc.onAudioSettings) proc.onAudioSettings(); };
        if (proc.isStandaloneApp) addAndMakeVisible (audioBtn);
    }
    void paint (Graphics& g) override
    {
        heading (g, proc.isStandaloneApp ? "App" : "Playback", { 0, 0, getWidth(), 16 });
        heading (g, "Keyboard shortcuts (click one to change it)", { 0, shortcutsTop - 20, getWidth(), 16 });
    }
    int shortcutsTop = 0;
    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (20);
        for (auto* b : { &spacePreview, &followSel, &autoPlay, &startWin, &closeTray })
            if (b->isVisible()) { b->setBounds (r.removeFromTop (24)); r.removeFromTop (2); }
        if (audioBtn.isVisible()) { r.removeFromTop (4); audioBtn.setBounds (r.removeFromTop (28)); }
        r.removeFromTop (28);
        shortcutsTop = r.getY();
        auto bottom = r.removeFromBottom (32);
        resetKeys.setBounds (bottom.reduced (0, 2));
        vp.setBounds (r.withTrimmedBottom (6));
        list.setSize (jmax (10, vp.getWidth() - 10), aCount * ShortcutList::kRow);
    }
};

//==============================================================================
// Header chips / drag pill / record chip
struct DragPill : public Component, public SettableTooltipClient
{
    SampleLensEditor& ed; bool fileMode = false; String text;
    DragPill (SampleLensEditor& e, const String& t, bool whole) : ed (e), fileMode (whole), text (t) { setMouseCursor (MouseCursor::DraggingHandCursor); }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat().reduced (1);
        g.setColour (t.accent3.withAlpha (isMouseOver() ? 0.28f : 0.16f)); g.fillRoundedRectangle (r, r.getHeight() / 2);
        g.setColour (t.accent3); g.drawRoundedRectangle (r, r.getHeight() / 2, 1.2f);
        g.fillPath (makeIcon (Icon::Drag, Rectangle<float> (r.getX() + 8, r.getCentreY() - 7, 12, 14)));
        g.setColour (t.ink); g.setFont (uiFont (12, true));
        g.drawText (text, r.withTrimmedLeft (24).withTrimmedRight (8), Justification::centred, true);
    }
    void mouseEnter (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent&) override { repaint(); }
    void mouseDrag (const MouseEvent& e) override { if (e.getDistanceFromDragStart() > 4) ed.startDragOut (! fileMode && ed.proc.hasSelection(), this); }
};

struct RecChip : public Component, public SettableTooltipClient
{
    SampleLensEditor& ed; File file;
    explicit RecChip (SampleLensEditor& e) : ed (e) { setMouseCursor (MouseCursor::DraggingHandCursor); setTooltip ("Drag the recording anywhere, or click to open it"); }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat().reduced (1);
        g.setColour (t.rec.withAlpha (0.15f)); g.fillRoundedRectangle (r, r.getHeight() / 2);
        g.setColour (t.rec); g.drawRoundedRectangle (r, r.getHeight() / 2, 1.2f);
        g.fillEllipse (r.getX() + 9, r.getCentreY() - 4, 8, 8);
        g.setColour (t.ink); g.setFont (uiFont (12, true));
        g.drawText (file.getFileNameWithoutExtension().fromFirstOccurrenceOf ("Rec ", false, false), r.withTrimmedLeft (22).withTrimmedRight (6), Justification::centred, true);
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() > 4 && file.existsAsFile())
            DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    }
    void mouseUp (const MouseEvent& e) override { if (! e.mouseWasDraggedSinceMouseDown() && file.existsAsFile()) ed.proc.loadFile (file, false); }
};

//==============================================================================
struct SampleLensEditor::Impl
{
    SampleLensEditor& ed;
    SLLook look;
    TooltipWindow tips;
    WaveView wave;
    IconButton playB { "play", Icon::Play, "Play / pause (Space)" }, stopB { "stop", Icon::Stop, "Stop (Enter)" },
               loopB { "loop", Icon::Loop, "Loop (Q)" }, revB { "rev", Icon::Reverse, "Reverse (R)" }, recB { "rec", Icon::Record, "Record what you play (Ctrl+R)" },
               followB { "follow", Icon::Follow, "Follow the playhead" }, viewB { "view", Icon::Spectro, "Waveform / spectrogram (Tab)" },
               zinB { "zin", Icon::ZoomIn, "Zoom in (=)" }, zoutB { "zout", Icon::ZoomOut, "Zoom out (-)" }, fitB { "fit", Icon::Fit, "Zoom to fit (0)" },
               openB { "open", Icon::Open, "Open a file (Ctrl+O)" }, themeB { "theme", Icon::Sun, "Light / dark (Ctrl+T)" },
               pinB { "pin", Icon::Pin, "Keep on top" }, resetB { "reset", Icon::Reset, "Reset pitch and speed (Backspace)" };
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> loopA, revA;
    Slider volume;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> volA;
    Knob vari, pitch, fine, speed;
    DragPill dragSel, dragFile;
    RecChip recChip;
    MidiKeyboardComponent keyboard;
    // tabs
    InfoPanel info; LoudPanel loud; KeysPanel keys; ExportPanel exp; SettingsPanel settings;
    OwnedArray<TextButton> tabs;
    int tab = 0;
    String flashMsg; uint32 flashUntil = 0;
    std::set<int> heldNotes;
    std::map<int, int> keyNote;     // keyCode -> note
    std::unique_ptr<FileChooser> chooser;
    bool wasPlaying = false, wasRecording = false;
    // drag-out cache
    String dragKey; File dragFileCache;
    ThreadPool render { 1 };
    std::atomic<bool> prerendering { false };

    explicit Impl (SampleLensEditor& e)
        : ed (e), wave (e),
          vari (e.proc, "vari", "Varispeed", 0), pitch (e.proc, "pitch", "Pitch", 0), fine (e.proc, "fine", "Fine", 0), speed (e.proc, "stretch", "Speed", 0),
          dragSel (e, "Drag selection", false), dragFile (e, "Drag file", true), recChip (e),
          keyboard (e.proc.keyboardState, MidiKeyboardComponent::horizontalKeyboard),
          info (e), loud (e), keys (e), exp (e), settings (e)
    {}
};

//==============================================================================
SampleLensEditor::SampleLensEditor (SampleLensProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    T().set (slSettings().getBoolValue ("dark", true));
    impl = std::make_unique<Impl> (*this);
    auto& m = *impl;
    m.look.refresh();
    setLookAndFeel (&m.look);

    addAndMakeVisible (m.wave);
    for (auto* b : { &m.playB, &m.stopB, &m.loopB, &m.revB, &m.recB, &m.followB, &m.viewB, &m.zinB, &m.zoutB, &m.fitB, &m.openB, &m.themeB, &m.pinB, &m.resetB })
        addAndMakeVisible (b);
    m.playB.round = true;
    m.playB.altIcon = Icon::Pause;
    m.recB.activeColour = T().rec;
    m.loopB.setClickingTogglesState (true); m.revB.setClickingTogglesState (true);
    m.loopA = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.params, "loop", m.loopB);
    m.revA = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.params, "reverse", m.revB);
    m.followB.setClickingTogglesState (true); m.followB.setToggleState (true, dontSendNotification);
    m.followB.onClick = [this] { impl->wave.follow = impl->followB.getToggleState(); };
    m.viewB.onClick = [this] { impl->wave.spectro = ! impl->wave.spectro; impl->viewB.icon = impl->wave.spectro ? Icon::Wave : Icon::Spectro; impl->wave.repaint(); impl->viewB.repaint(); };
    m.playB.onClick = [this] { proc.togglePlay(); };
    m.stopB.onClick = [this] { proc.stop(); };
    m.recB.onClick = [this] { if (proc.isRecording()) proc.stopRecording(); else if (! proc.startRecording()) flash ("Couldn't start recording"); };
    m.zinB.onClick = [this] { zoom (0.5, 0.5); };
    m.zoutB.onClick = [this] { zoom (2.0, 0.5); };
    m.fitB.onClick = [this] { zoomFit(); };
    m.openB.onClick = [this] { openFileDialog(); };
    m.themeB.onClick = [this] { T().set (! T().dark); slSettings().setValue ("dark", T().dark); applyTheme(); };
    m.resetB.onClick = [this] { proc.resetEffects(); };
    m.pinB.setClickingTogglesState (true);
    m.pinB.setToggleState (proc.pinned, dontSendNotification);
    m.pinB.onClick = [this] { proc.pinned = impl->pinB.getToggleState(); if (proc.onPinChanged) proc.onPinChanged (proc.pinned); };
    m.pinB.setVisible (proc.isStandaloneApp);

    m.volume.setSliderStyle (Slider::LinearHorizontal);
    m.volume.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    m.volume.setWantsKeyboardFocus (false); m.volume.setMouseClickGrabsKeyboardFocus (false);
    m.volA = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.params, "volume", m.volume);
    m.volume.setDoubleClickReturnValue (true, 0.0);
    m.volume.setTooltip ("Volume (double-click: 0 dB)");
    addAndMakeVisible (m.volume);
    for (auto* k : { &m.vari, &m.pitch, &m.fine, &m.speed }) addAndMakeVisible (k);
    m.vari.slider.setTooltip ("Varispeed: speed and pitch together, like a turntable (double-click to reset)");
    m.pitch.slider.setTooltip ("Pitch in semitones; the length stays the same (double-click to reset)");
    m.fine.slider.setTooltip ("Fine tune in cents (double-click to reset)");
    m.speed.slider.setTooltip ("Speed (time-stretch); the pitch stays the same (double-click to reset)");
    addAndMakeVisible (m.dragSel); addAndMakeVisible (m.dragFile);
    m.dragSel.setTooltip ("Drag the selection (with your pitch / speed settings) into a DAW, folder or editor");
    m.dragFile.setTooltip ("Drag the whole file (with your pitch / speed settings)");
    addChildComponent (m.recChip);

    m.keyboard.setWantsKeyboardFocus (false);
    m.keyboard.setMouseClickGrabsKeyboardFocus (false);
    m.keyboard.setAvailableRange (12, 108);
    m.keyboard.setLowestVisibleKey (36);
    m.keyboard.setScrollButtonsVisible (true);
    addAndMakeVisible (m.keyboard);

    const char* tabNames[] = { "Info", "Loudness", "Keys", "Export", "Settings" };
    for (int i = 0; i < 5; ++i)
    {
        auto* b = m.tabs.add (new TextButton (tabNames[i]));
        b->setWantsKeyboardFocus (false);
        b->setRadioGroupId (77);
        b->setClickingTogglesState (true);
        b->onClick = [this, i] { impl->tab = i; slSettings().setValue ("tab", i); resized(); };
        addAndMakeVisible (b);
    }
    m.tab = jlimit (0, 4, slSettings().getIntValue ("tab", 0));
    m.tabs[m.tab]->setToggleState (true, dontSendNotification);
    for (auto* pnl : std::initializer_list<Component*> { &m.info, &m.loud, &m.keys, &m.exp, &m.settings }) addChildComponent (pnl);

    // computer keyboard -> notes
    const String keysStr ("awsedftgyhujkolp;'");
    for (int i = 0; i < keysStr.length(); ++i) m.keyNote[(int) keysStr[i]] = i;

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (900, 600, 3000, 2000);
    setSize (slSettings().getIntValue ("w", 1120), slSettings().getIntValue ("h", 720));

    proc.addChangeListener (this);
    applyTheme();
    changeListenerCallback (&proc);
    startTimerHz (30);
}

SampleLensEditor::~SampleLensEditor()
{
    slSettings().setValue ("w", getWidth()); slSettings().setValue ("h", getHeight());
    slSettings().saveIfNeeded();
    proc.removeChangeListener (this);
    stopTimer();
    impl->render.removeAllJobs (true, 20000);
    setLookAndFeel (nullptr);
    impl.reset();
}

void SampleLensEditor::applyTheme()
{
    auto& m = *impl;
    m.look.refresh();
    m.recB.activeColour = T().rec;
    m.themeB.icon = T().dark ? Icon::Sun : Icon::Moon;
    const auto& t = T();
    m.keyboard.setColour (MidiKeyboardComponent::whiteNoteColourId, t.dark ? Colour (0xffe9e6f7) : Colours::white);
    m.keyboard.setColour (MidiKeyboardComponent::blackNoteColourId, t.dark ? Colour (0xff1a1730) : Colour (0xff2b2645));
    m.keyboard.setColour (MidiKeyboardComponent::keySeparatorLineColourId, t.dark ? Colour (0xffb9b3d6) : t.line);
    m.keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, t.accent.withAlpha (0.3f));
    m.keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, t.accent2);
    m.keyboard.setColour (MidiKeyboardComponent::textLabelColourId, Colour (0xff6b6488));
    m.keyboard.setColour (MidiKeyboardComponent::shadowColourId, Colours::black.withAlpha (0.15f));
    m.keyboard.setColour (MidiKeyboardComponent::upDownButtonBackgroundColourId, t.panel2);
    m.keyboard.setColour (MidiKeyboardComponent::upDownButtonArrowColourId, t.dim);
    for (auto* k : { &m.vari, &m.pitch, &m.fine, &m.speed }) k->refreshColours();
    m.keys.refresh();
    sendLookAndFeelChange();
    repaint();
}

//==============================================================================
void SampleLensEditor::paint (Graphics& g)
{
    const auto& t = T();
    g.fillAll (t.bg);
    {
        // vibrant glows behind the cards
        const float w = (float) getWidth(), h = (float) getHeight();
        auto glow = [&] (Colour c, float x, float y, float r)
        {
            ColourGradient rg (c.withAlpha (t.dark ? 0.38f : 0.22f), x, y, c.withAlpha (0.0f), x + r, y, true);
            g.setGradientFill (rg); g.fillEllipse (x - r, y - r, r * 2, r * 2);
        };
        glow (t.accent, w * 0.12f, h * 0.05f, w * 0.45f);
        glow (t.accent3, w * 0.9f, h * 0.25f, w * 0.4f);
        glow (t.accent2, w * 0.45f, h * 1.0f, w * 0.5f);
    }
    auto& m = *impl;
    // header
    auto header = getLocalBounds().removeFromTop (60).reduced (16, 0);
    {
        // logo: lens + name
        auto logo = header.removeFromLeft (190);
        const float cy = (float) logo.getCentreY();
        Rectangle<float> lens (logo.getX() + 2.0f, cy - 13, 26, 26);
        g.setGradientFill (ColourGradient (t.accent, lens.getX(), lens.getY(), t.accent2, lens.getRight(), lens.getBottom(), false));
        g.drawEllipse (lens.reduced (2), 3.5f);
        Path handle; handle.startNewSubPath (lens.getRight() - 5, lens.getBottom() - 5); handle.lineTo (lens.getRight() + 4, lens.getBottom() + 4);
        g.setColour (t.accent2); g.strokePath (handle, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
        Path wv; for (int i = 0; i <= 14; ++i) { const float x = lens.getX() + 7 + i * 0.85f, y = cy + std::sin (i * 1.3f) * (4.5f - std::abs (i - 7) * 0.5f); if (i == 0) wv.startNewSubPath (x, y); else wv.lineTo (x, y); }
        g.setColour (t.accent3); g.strokePath (wv, PathStrokeType (1.6f));
        g.setColour (t.ink); g.setFont (uiFont (21, true));
        g.drawText ("SampleLens", logo.withTrimmedLeft (40).withTrimmedRight (36), Justification::centredLeft);
        auto badge = Rectangle<float> ((float) logo.getRight() - 36, cy - 9, 32, 18);
        g.setGradientFill (ColourGradient (t.accent, badge.getX(), 0, t.accent2, badge.getRight(), 0, false));
        g.fillRoundedRectangle (badge, 9);
        g.setColour (Colours::white); g.setFont (uiFont (10.5f, true)); g.drawText ("PRO", badge, Justification::centred);
    }
    header.removeFromLeft (18);
    header.removeFromRight (m.pinB.isVisible() ? 3 * 40 : 2 * 40);
    auto s = proc.getSample();
    {
        auto title = header.removeFromTop (34).withTrimmedTop (8);
        g.setColour (t.ink); g.setFont (uiFont (17, true));
        g.drawText (s ? s->file.getFileName() : (proc.isLoading() ? String ("Loading...") : String ("No file")), title, Justification::bottomLeft, true);
        // chips
        auto chipsRow = header.reduced (0, 4);
        if (s)
        {
            StringArray chips;
            chips.add (s->file.getFileExtension().substring (1).toUpperCase());
            chips.add (String (s->sampleRate / 1000.0, s->sampleRate == std::floor (s->sampleRate / 1000.0) * 1000.0 ? 0 : 1) + " kHz");
            const auto ext = s->file.getFileExtension().toLowerCase();
            if (ext != ".mp3" && ext != ".ogg" && ext != ".oga") chips.add (String (s->bitsPerSample) + (s->usesFloat ? "-bit float" : "-bit"));
            chips.add (filetools::channelLayoutName (s->numChannels));
            chips.add (filetools::formatDuration ((double) s->length / s->sampleRate));
            if (std::isfinite (s->loudness.integrated)) chips.add (String (s->loudness.integrated, 1) + " LUFS");
            int x = chipsRow.getX();
            g.setFont (uiFont (11.5f, true));
            for (auto& c : chips)
            {
                const int w = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), c) + 16;
                if (x + w > chipsRow.getRight()) break;
                auto cr = Rectangle<int> (x, chipsRow.getY(), w, 18).toFloat();
                g.setColour (t.panel2); g.fillRoundedRectangle (cr, 9);
                g.setColour (t.dim); g.drawText (c, cr, Justification::centred);
                x += w + 6;
            }
        }
    }
    // flash message
    if (m.flashMsg.isNotEmpty() && Time::getMillisecondCounter() < m.flashUntil)
    {
        g.setFont (uiFont (13, true));
        const int w = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), m.flashMsg) + 30;
        auto r = Rectangle<int> (w, 30).withCentre ({ m.wave.getBounds().getCentreX(), m.wave.getBottom() - 30 });
        g.setColour (t.ink.withAlpha (0.92f)); g.fillRoundedRectangle (r.toFloat(), 15);
        g.setColour (t.bg); g.drawText (m.flashMsg, r, Justification::centred);
    }
    // side panel card
    g.setColour (t.panel.withAlpha (t.dark ? 0.8f : 0.86f)); g.fillRoundedRectangle (sideCard.toFloat(), 12);
    g.setColour (t.line); g.drawRoundedRectangle (sideCard.toFloat().reduced (0.5f), 12, 1);
    // transport card + fx card
    for (auto r : { transportCard, fxCard })
    {
        g.setColour (t.panel.withAlpha (t.dark ? 0.8f : 0.86f)); g.fillRoundedRectangle (r.toFloat(), 12);
        g.setColour (t.line); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 12, 1);
    }
    // time readout
    {
        g.setColour (t.ink); g.setFont (uiFont (18, true));
        const double sr = s ? s->sampleRate : 44100;
        const double pos = (proc.isPlaying() ? proc.getPlayheadSamples() : (double) proc.getCursor()) / sr;
        auto ta = timeArea;
        g.drawText (filetools::formatDuration (pos), ta.removeFromTop (ta.getHeight() / 2 + 3), Justification::bottomLeft);
        g.setColour (t.dim); g.setFont (uiFont (11.5f));
        String sub = s ? "of " + filetools::formatDuration ((double) s->length / sr) : String ("--");
        if (proc.hasSelection()) sub << "   sel " << filetools::formatDuration ((double) (proc.getSelEnd() - proc.getSelStart()) / sr);
        if (proc.isRecording()) sub = "REC " + filetools::formatDuration (proc.getRecordingSeconds(), false);
        g.setColour (proc.isRecording() ? t.rec : t.dim);
        g.drawText (sub, ta, Justification::topLeft);
    }
    // output meter next to volume
    {
        auto mr = meterArea.toFloat();
        auto row = [&] (float v, Rectangle<float> r)
        {
            g.setColour (t.line); g.fillRoundedRectangle (r, 2);
            const float db = Decibels::gainToDecibels (v, -60.0f);
            const float f = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            g.setGradientFill (ColourGradient (t.accent3, r.getX(), 0, db > -1 ? t.accent2 : t.accent, r.getRight(), 0, false));
            g.fillRoundedRectangle (r.withWidth (r.getWidth() * f), 2);
        };
        row (proc.getPeakL(), mr.removeFromTop (mr.getHeight() / 2).reduced (0, 1.5f));
        row (proc.getPeakR(), mr.reduced (0, 1.5f));
    }
    // fx card headings
    g.setColour (t.dim); g.setFont (uiFont (11, true));
    g.drawText ("PITCH & SPEED", fxCard.reduced (14, 8).removeFromTop (14), Justification::centredLeft);
    g.drawText ("DRAG OUT", dragHeading, Justification::centredLeft);
}

void SampleLensEditor::resized()
{
    auto& m = *impl;
    auto r = getLocalBounds();
    auto header = r.removeFromTop (60).reduced (16, 12);
    {
        auto right = header.removeFromRight (m.pinB.isVisible() ? 3 * 40 : 2 * 40);
        m.openB.setBounds (right.removeFromLeft (36).withSizeKeepingCentre (34, 34)); right.removeFromLeft (4);
        m.themeB.setBounds (right.removeFromLeft (36).withSizeKeepingCentre (34, 34)); right.removeFromLeft (4);
        if (m.pinB.isVisible()) m.pinB.setBounds (right.removeFromLeft (36).withSizeKeepingCentre (34, 34));
    }
    r = r.reduced (16, 0).withTrimmedBottom (12);
    m.keyboard.setBounds (r.removeFromBottom (74));
    m.keyboard.setKeyWidth (jmax (12.0f, (float) m.keyboard.getWidth() / 52.0f));
    r.removeFromBottom (12);
    sideCard = r.removeFromRight (jlimit (300, 380, getWidth() / 3));
    r.removeFromRight (12);
    fxCard = r.removeFromBottom (128);
    r.removeFromBottom (12);
    transportCard = r.removeFromBottom (58);
    r.removeFromBottom (12);
    m.wave.setBounds (r);

    // transport
    {
        auto t = transportCard.reduced (12, 9);
        m.playB.setBounds (t.removeFromLeft (40)); t.removeFromLeft (8);
        for (auto* b : { &m.stopB, &m.loopB, &m.revB, &m.recB })
        { b->setBounds (t.removeFromLeft (36).withSizeKeepingCentre (36, 36)); t.removeFromLeft (6); }
        t.removeFromLeft (8);
        timeArea = t.removeFromLeft (150);
        auto right = t.removeFromRight (jmin (380, t.getWidth() / 2 + 120));
        for (auto* b : { &m.fitB, &m.zoutB, &m.zinB, &m.viewB, &m.followB })
        { b->setBounds (right.removeFromRight (34).withSizeKeepingCentre (34, 34)); right.removeFromRight (5); }
        right.removeFromRight (10);
        meterArea = right.removeFromRight (60).withSizeKeepingCentre (60, 12);
        right.removeFromRight (8);
        m.volume.setBounds (right.removeFromRight (jmin (130, right.getWidth())).withSizeKeepingCentre (jmin (130, right.getWidth()), 24));
        m.recChip.setBounds (t.removeFromLeft (jmin (170, t.getWidth())).withSizeKeepingCentre (jmin (170, t.getWidth()), 26));
    }
    // fx row
    {
        auto f = fxCard.reduced (14, 8);
        f.removeFromTop (14);
        auto dragCol = f.removeFromRight (170);
        dragHeading = dragCol.removeFromTop (18).withTrimmedLeft (4);
        m.dragSel.setBounds (dragCol.removeFromTop (32).reduced (4, 2));
        dragCol.removeFromTop (6);
        m.dragFile.setBounds (dragCol.removeFromTop (32).reduced (4, 2));
        m.resetB.setBounds (f.removeFromRight (40).withSizeKeepingCentre (32, 32));
        const int kw = f.getWidth() / 4;
        for (auto* k : { &m.vari, &m.pitch, &m.fine, &m.speed }) k->setBounds (f.removeFromLeft (kw).reduced (6, 0));
    }
    // side panel
    {
        auto s = sideCard.reduced (12);
        auto tabsRow = s.removeFromTop (30);
        const int tw = tabsRow.getWidth() / m.tabs.size();
        for (int i = 0; i < m.tabs.size(); ++i) m.tabs[i]->setBounds (tabsRow.getX() + i * tw, tabsRow.getY(), tw - (i < m.tabs.size() - 1 ? 4 : 0), 28);
        s.removeFromTop (12);
        Component* panels[] = { &m.info, &m.loud, &m.keys, &m.exp, &m.settings };
        for (int i = 0; i < 5; ++i) { panels[i]->setVisible (i == m.tab); panels[i]->setBounds (s); }
    }
}

//==============================================================================
void SampleLensEditor::timerCallback()
{
    auto& m = *impl;
    const bool playing = proc.isPlaying();
    if (playing != m.wasPlaying) { m.wasPlaying = playing; m.playB.useAlt = playing; m.playB.repaint(); }
    if (proc.isRecording() != m.wasRecording)
    {
        m.wasRecording = proc.isRecording();
        m.recB.setToggleState (m.wasRecording, dontSendNotification);
        if (! m.wasRecording && proc.getLastRecording().existsAsFile())
        {
            m.recChip.file = proc.getLastRecording(); m.recChip.setVisible (true); m.recChip.repaint();
            flash ("Recording saved: " + proc.getLastRecording().getFileName());
        }
    }
    m.wave.followPlayhead();
    m.wave.repaint();
    repaint (transportCard);
    if (m.tab == 1) m.loud.tick();
    if (m.flashMsg.isNotEmpty() && Time::getMillisecondCounter() > m.flashUntil + 100) { m.flashMsg.clear(); repaint(); }
    // keep note entry working: take focus back from buttons / sliders
    if (! hasKeyboardFocus (true) && isShowing() && getPeer() != nullptr && getPeer()->isFocused()) grabKeyboardFocus();
}

void SampleLensEditor::changeListenerCallback (ChangeBroadcaster*)
{
    auto& m = *impl;
    auto s = proc.getSample();
    if (s != nullptr && m.wave.knownLength != s->length) m.wave.resetView (s->length);
    m.info.refresh(); m.loud.refresh(); m.exp.refresh();
    m.wave.repaint();
    m.dragSel.setEnabled (proc.hasSelection());
    m.dragSel.setAlpha (proc.hasSelection() ? 1.0f : 0.45f);
    repaint();
}

void SampleLensEditor::flash (const String& msg)
{
    impl->flashMsg = msg; impl->flashUntil = Time::getMillisecondCounter() + 2200;
    repaint();
}

void SampleLensEditor::zoom (double factor, double frac)
{
    auto& w = impl->wave;
    w.zoomAround (factor, proc.isPlaying() ? proc.getPlayheadSamples() : w.viewStart + w.viewLen * frac);
}
void SampleLensEditor::zoomFit() { if (auto s = proc.getSample()) { impl->wave.resetView (s->length); impl->wave.repaint(); } }

void SampleLensEditor::openFileDialog()
{
    auto& m = *impl;
    auto last = File (slSettings().getValue ("last_dir"));
    m.chooser = std::make_unique<FileChooser> ("Open audio file", last.isDirectory() ? last : File::getSpecialLocation (File::userMusicDirectory), filetools::audioWildcard());
    m.chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.existsAsFile())
        {
            slSettings().setValue ("last_dir", f.getParentDirectory().getFullPathName());
            proc.loadFile (f, slSettings().getBoolValue ("autoplay", true));
        }
    });
}

bool SampleLensEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (filetools::isAudioFile (File (f))) return true;
    return false;
}
void SampleLensEditor::filesDropped (const StringArray& files, int, int)
{
    for (auto& f : files) if (filetools::isAudioFile (File (f))) { proc.loadFile (File (f), slSettings().getBoolValue ("autoplay", true)); return; }
}
void SampleLensEditor::mouseDown (const MouseEvent&) { grabKeyboardFocus(); }

//==============================================================================
static String dragKeyFor (SampleLensProcessor& p, bool sel)
{
    auto s = p.getSample(); if (s == nullptr) return {};
    String k = s->file.getFullPathName();
    k << "|" << (sel ? p.getSelStart() : 0) << "|" << (sel ? p.getSelEnd() : s->length);
    for (auto* id : { "vari", "pitch", "fine", "stretch", "reverse" }) k << "|" << String (getParam (p, id), 4);
    for (int c = 0; c < s->numChannels && c < 64; ++c) k << (p.isChannelMuted (c) ? "m" : "-") << (p.isChannelSoloed (c) ? "s" : "-");
    return k;
}

static File dragFolder()
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("SampleLens").getChildFile ("Drag Exports");
    dir.createDirectory();
    return dir;
}

static filetools::RenderJob jobFor (SampleLensProcessor& p, bool sel)
{
    filetools::RenderJob j;
    j.sample = p.getSample(); j.play = p.getPlayData();
    if (j.sample) j.fx = p.currentPlayParams (j.sample->sampleRate, j.sample->sampleRate);
    j.reverse = getParam (p, "reverse") > 0.5f;
    j.selStart = sel ? p.getSelStart() : 0; j.selEnd = sel ? p.getSelEnd() : 0;
    return j;
}

static bool effectsAreNeutral (SampleLensProcessor& p)
{
    for (auto* id : { "vari", "pitch", "fine", "stretch" }) if (std::abs (getParam (p, id)) > 1e-4f) return false;
    if (getParam (p, "reverse") > 0.5f) return false;
    auto s = p.getSample();
    if (s) for (int c = 0; c < s->numChannels && c < 64; ++c) if (p.isChannelMuted (c) || p.isChannelSoloed (c)) return false;
    return true;
}

void SampleLensEditor::prerenderSelection()
{
    auto& m = *impl;
    auto s = proc.getSample();
    if (s == nullptr || ! proc.hasSelection()) return;
    if ((double) (proc.getSelEnd() - proc.getSelStart()) / s->sampleRate > 90.0) return;
    const auto key = dragKeyFor (proc, true);
    if (key == m.dragKey && m.dragFileCache.existsAsFile()) return;
    auto job = jobFor (proc, true);
    filetools::ExportOptions o; o.format = 0; o.bits = 24; o.applyEffects = true; o.selectionOnly = true;
    const auto out = dragFolder().getNonexistentChildFile (s->file.getFileNameWithoutExtension() + " (selection)", ".wav", false);
    auto sp = Component::SafePointer<SampleLensEditor> (this);
    m.render.addJob ([job, o, out, key, sp]
    {
        const auto res = filetools::exportAudio (job, o, out);
        MessageManager::callAsync ([sp, res, out, key]
        {
            if (sp == nullptr) { out.deleteFile(); return; }
            if (res.wasOk())
            {
                if (sp->impl->dragFileCache.existsAsFile() && sp->impl->dragFileCache != out && sp->impl->dragKey != key)
                    sp->impl->dragFileCache.deleteFile();   // an unused earlier pre-render
                sp->impl->dragKey = key; sp->impl->dragFileCache = out;
            }
        });
    });
}

void SampleLensEditor::startDragOut (bool selectionOnly, Component* source)
{
    auto& m = *impl;
    auto s = proc.getSample();
    if (s == nullptr) return;
    if (selectionOnly && ! proc.hasSelection()) selectionOnly = false;
    File f;
    if (! selectionOnly && effectsAreNeutral (proc)) f = s->file;    // untouched whole file: drag the original
    else
    {
        const auto key = dragKeyFor (proc, selectionOnly);
        if (selectionOnly && key == m.dragKey && m.dragFileCache.existsAsFile()) f = m.dragFileCache;
        else
        {
            MouseCursor::showWaitCursor();
            auto job = jobFor (proc, selectionOnly);
            filetools::ExportOptions o; o.format = 0; o.bits = 24; o.applyEffects = true; o.selectionOnly = selectionOnly;
            const auto out = dragFolder().getNonexistentChildFile (s->file.getFileNameWithoutExtension() + (selectionOnly ? " (selection)" : " (processed)"), ".wav", false);
            const auto res = filetools::exportAudio (job, o, out);
            MouseCursor::hideWaitCursor();
            if (res.failed()) { flash (res.getErrorMessage()); return; }
            f = out;
            if (selectionOnly) { m.dragKey = key; m.dragFileCache = out; }
        }
    }
    // a pre-rendered file that gets dragged is now in use: never delete it
    if (f == m.dragFileCache) { m.dragKey.clear(); m.dragFileCache = File(); }
    DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, source);
}

//==============================================================================
bool SampleLensEditor::keyPressed (const KeyPress& k)
{
    auto& m = *impl;
    if (m.settings.list.capture (k)) return true;

    // note keys
    if (slSettings().getBoolValue ("typing_keys", true) && ! k.getModifiers().isCommandDown() && ! k.getModifiers().isAltDown() && ! k.getModifiers().isCtrlDown())
    {
        int kc = k.getKeyCode();
        if (kc > 0 && kc < 256) kc = (int) CharacterFunctions::toLowerCase ((juce_wchar) kc);
        auto it = m.keyNote.find (kc);
        bool isShortcut = false;
        for (int a = 0; a < aCount; ++a) if (shortcutFor (a) == k) { isShortcut = true; break; }
        if (it != m.keyNote.end() && ! isShortcut)
        {
            const int note = jlimit (0, 127, proc.keyboardOctave * 12 + 12 + it->second);
            if (m.heldNotes.insert (kc).second) proc.keyboardState.noteOn (1, note, 0.85f);
            return true;
        }
    }

    int act = -1;
    for (int a = 0; a < aCount; ++a) if (shortcutFor (a) == k) { act = a; break; }
    if (act < 0) return false;
    auto s = proc.getSample();
    const int64_t len = s ? s->length : 0;
    switch (act)
    {
        case aPlayPause: proc.togglePlay(); break;
        case aStop: proc.stop(); break;
        case aLoop: setParam (proc, "loop", getParam (proc, "loop") > 0.5f ? 0.0f : 1.0f); break;
        case aReverse: setParam (proc, "reverse", getParam (proc, "reverse") > 0.5f ? 0.0f : 1.0f); break;
        case aSelectAll: if (len > 0) proc.setSelection (0, len); break;
        case aClearSel: proc.setSelection (0, 0); break;
        case aZoomIn: zoom (0.5, 0.5); break;
        case aZoomOut: zoom (2.0, 0.5); break;
        case aZoomFit: zoomFit(); break;
        case aPitchUp: setParam (proc, "pitch", std::round (getParam (proc, "pitch")) + 1); break;
        case aPitchDown: setParam (proc, "pitch", std::round (getParam (proc, "pitch")) - 1); break;
        case aVariUp: setParam (proc, "vari", std::round (getParam (proc, "vari")) + 1); break;
        case aVariDown: setParam (proc, "vari", std::round (getParam (proc, "vari")) - 1); break;
        case aSpeedUp: setParam (proc, "stretch", getParam (proc, "stretch") + 0.1f); break;
        case aSpeedDown: setParam (proc, "stretch", getParam (proc, "stretch") - 0.1f); break;
        case aResetFx: proc.resetEffects(); break;
        case aNudgeL: case aNudgeR:
        {
            const double step = jmax (1.0, m.wave.viewLen / 40.0);
            const double base = proc.isPlaying() ? proc.getPlayheadSamples() : (double) proc.getCursor();
            proc.setCursor ((int64_t) jlimit (0.0, (double) jmax<int64_t> (0, len - 1), base + (act == aNudgeR ? step : -step)));
            break;
        }
        case aOctDown: proc.keyboardOctave = jmax (-1, proc.keyboardOctave - 1); flash ("Keyboard octave: C" + String (proc.keyboardOctave)); m.keys.repaint(); break;
        case aOctUp: proc.keyboardOctave = jmin (8, proc.keyboardOctave + 1); flash ("Keyboard octave: C" + String (proc.keyboardOctave)); m.keys.repaint(); break;
        case aRecord: m.recB.triggerClick(); break;
        case aExport: m.exp.runExport (m.exp.currentOptions(), false); break;
        case aOpen: openFileDialog(); break;
        case aCopyInfo: m.info.copyAllInfo(); break;
        case aToggleView: m.viewB.triggerClick(); break;
        case aToggleTheme: m.themeB.triggerClick(); break;
        case aToggleKeys:
        {
            const bool on = ! slSettings().getBoolValue ("typing_keys", true);
            slSettings().setValue ("typing_keys", on);
            m.keys.typing.setToggleState (on, dontSendNotification);
            flash (on ? "Computer keyboard plays notes" : "Computer keyboard notes off");
            break;
        }
        default: break;
    }
    return true;
}

bool SampleLensEditor::keyStateChanged (bool)
{
    auto& m = *impl;
    bool used = false;
    for (auto it = m.heldNotes.begin(); it != m.heldNotes.end();)
    {
        if (! KeyPress::isKeyCurrentlyDown (*it))
        {
            auto kn = m.keyNote.find (*it);
            if (kn != m.keyNote.end())
            {
                // release the note in every octave it could have been played in (octave may have changed meanwhile)
                for (int o = -1; o <= 8; ++o) { const int n = o * 12 + 12 + kn->second; if (n >= 0 && n < 128 && proc.keyboardState.isNoteOn (1, n)) proc.keyboardState.noteOff (1, n, 0.0f); }
            }
            it = m.heldNotes.erase (it);
            used = true;
        }
        else ++it;
    }
    return used;
}
