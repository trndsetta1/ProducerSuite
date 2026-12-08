// LUXE TUNE - premium editor.
//   header   preset browser | LUXE TUNE | pitch engine status | skin
//   strip    Tracking | Input Type + Learn Key | Key | Scale | info + Live / Studio | Modern / Classic | Formant | Transpose | Detune | Mix
//   main     CLASSIC: Retune Speed, Naturalize, Transition, Pitch Flex, Vibrato Flow | pitch display + Hold | vibrato
//            MODERN : big Retune Speed + Transition | Pitch Flex | pitch display + Hold | Vibrato Flow | big Naturalize
//   lower    ADVANCED off: pitch scope (input vs tuned)   ADVANCED on: the vocal FX chain
//   keys     4 octaves; click = remove a note, right-click = bypass a note
//   footer   Bypass | latency | Advanced
#include "juce/SuiteProcessor.h"
#include "TuneApi.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1120, kH = 760;

struct Theme
{
    juce::Colour bgTop, bgBot, panelTop, panelBot, edge, ink, dim, faint, accent, accent2, well, knobHi, knobLo, keyWhite, keyBlack;
};
Theme makeTheme (int skin)
{
    if (skin == 1)   // Platinum
        return { juce::Colour (0xffe3e6eb), juce::Colour (0xffb8bdc6), juce::Colour (0xfff4f5f7), juce::Colour (0xffdfe2e7), juce::Colour (0xff9aa1ad),
                 juce::Colour (0xff1d2128), juce::Colour (0xff545b67), juce::Colour (0xff8b929e), juce::Colour (0xff2f7fd6), juce::Colour (0xff9a7536),
                 juce::Colour (0xffcfd3da), juce::Colour (0xfffdfdfd), juce::Colour (0xffaeb4be), juce::Colour (0xfffafafa), juce::Colour (0xff262a31) };
    if (skin == 2)   // Royal
        return { juce::Colour (0xff142046), juce::Colour (0xff060a18), juce::Colour (0xff1a2752), juce::Colour (0xff0f1834), juce::Colour (0xff3a4b80),
                 juce::Colour (0xfff3ecdc), juce::Colour (0xffb7b2a6), juce::Colour (0xff6f7590), juce::Colour (0xffe6c27a), juce::Colour (0xff9fb7ff),
                 juce::Colour (0xff070b1a), juce::Colour (0xff3a4570), juce::Colour (0xff0b1026), juce::Colour (0xfff3ecdc), juce::Colour (0xff0b1026) };
    // Obsidian
    return { juce::Colour (0xff1a1d25), juce::Colour (0xff08090c), juce::Colour (0xff20242d), juce::Colour (0xff15181f), juce::Colour (0xff343a47),
             juce::Colour (0xffeceff4), juce::Colour (0xff9aa3b2), juce::Colour (0xff5d6575), juce::Colour (0xff7fd8ff), juce::Colour (0xffe8c98a),
             juce::Colour (0xff07080b), juce::Colour (0xff3b414d), juce::Colour (0xff0c0e12), juce::Colour (0xffe9ecf1), juce::Colour (0xff101216) };
}
Theme T = makeTheme (0);
int gSkin = 0;

const char* kNotes[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* kScaleNames[12] = { "Chromatic", "Major", "Minor", "Harmonic Minor", "Melodic Minor", "Major Pentatonic",
                                "Minor Pentatonic", "Blues", "Dorian", "Phrygian", "Lydian", "Mixolydian" };
const int kScaleMask[12] = { 0xFFF, 0xAB5, 0x5AD, 0x9AD, 0xAAD, 0x295, 0x4A9, 0x4E9, 0x6AD, 0x5AB, 0xAD5, 0x6B5 };

juce::Font uiFont (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font thinFont (float h) { return juce::Font (juce::FontOptions ("Segoe UI Light", h, juce::Font::plain)); }

float getParam (SuiteProcessor& p, const juce::String& id) { if (auto* v = p.apvts.getRawParameterValue (id)) return v->load(); return 0.0f; }
void setParam (SuiteProcessor& p, const juce::String& id, float plain)
{
    if (auto* prm = p.apvts.getParameter (id)) { prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 (plain)); prm->endChangeGesture(); }
}
juce::String spaced (const juce::String& t) { juce::String s; for (int i = 0; i < t.length(); ++i) s << juce::String::charToString (t[i]) << (i + 1 < t.length() ? " " : ""); return s; }

void panel (juce::Graphics& g, juce::Rectangle<float> r, float rad = 12.0f)
{
    juce::Path p; p.addRoundedRectangle (r, rad);
    juce::DropShadow (juce::Colours::black.withAlpha (gSkin == 1 ? 0.25f : 0.55f), 18, { 0, 8 }).drawForPath (g, p);
    g.setGradientFill (juce::ColourGradient (T.panelTop, 0, r.getY(), T.panelBot, 0, r.getBottom(), false));
    g.fillPath (p);
    g.setColour (T.edge.withAlpha (0.9f)); g.strokePath (p, juce::PathStrokeType (1.0f));
    g.setColour (juce::Colours::white.withAlpha (gSkin == 1 ? 0.7f : 0.07f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + rad, r.getRight() - rad);
}
void label (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, juce::Justification j = juce::Justification::centred, float h = 9.5f)
{
    g.setColour (T.dim); g.setFont (uiFont (h)); g.drawText (spaced (t.toUpperCase()), r, j);
}

//==============================================================================
class LuxeLnF : public juce::LookAndFeel_V4
{
public:
    void refresh()
    {
        setColour (juce::PopupMenu::backgroundColourId, T.panelBot);
        setColour (juce::PopupMenu::textColourId, T.ink);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, T.accent);
        setColour (juce::PopupMenu::highlightedTextColourId, gSkin == 1 ? juce::Colours::white : juce::Colour (0xff07080b));
        setColour (juce::ComboBox::textColourId, T.ink);
        setColour (juce::Label::textColourId, T.ink);
        setColour (juce::BubbleComponent::backgroundColourId, T.panelBot);
        setColour (juce::BubbleComponent::outlineColourId, T.accent);
        setColour (juce::TooltipWindow::textColourId, T.ink);
        setColour (juce::TooltipWindow::backgroundColourId, T.panelBot);
        setColour (juce::TooltipWindow::outlineColourId, T.edge);
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto c = r.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const bool hot = s.isMouseOverOrDragging();
        const bool bip = s.getMinimum() < 0 && s.getMaximum() > 0;
        const float from = bip ? a0 + (a1 - a0) * (float) ((0 - s.getMinimum()) / (s.getMaximum() - s.getMinimum())) : a0;
        const float big = R > 34 ? 1.0f : 0.0f;
        // tick ring
        const int ticks = R > 34 ? 31 : 21;
        for (int i = 0; i < ticks; ++i)
        {
            const float a = a0 + (a1 - a0) * (float) i / (float) (ticks - 1);
            const juce::Point<float> d (std::sin (a), -std::cos (a));
            const bool lit = (a >= juce::jmin (from, ang) - 0.001f && a <= juce::jmax (from, ang) + 0.001f);
            g.setColour (lit ? T.accent.withAlpha (hot ? 1.0f : 0.85f) : T.faint.withAlpha (0.45f));
            g.drawLine ({ c + d * (R - 1.0f), c + d * (R - (i % 5 == 0 ? 5.0f : 3.0f) - big) }, lit ? 1.6f : 1.0f);
        }
        // body
        const float bodyR = R - 8.0f - big * 2.0f;
        juce::Path body; body.addEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2);
        juce::DropShadow (juce::Colours::black.withAlpha (gSkin == 1 ? 0.35f : 0.75f), (int) (bodyR * 0.5f), { 0, (int) (bodyR * 0.18f) }).drawForPath (g, body);
        juce::ColourGradient bg (T.knobHi, c.x - bodyR * 0.5f, c.y - bodyR, T.knobLo, c.x + bodyR * 0.4f, c.y + bodyR, true);
        g.setGradientFill (bg); g.fillPath (body);
        // machined face
        const float faceR = bodyR * 0.78f;
        juce::ColourGradient fg (T.knobLo.interpolatedWith (T.knobHi, 0.55f), c.x, c.y - faceR, T.knobLo.interpolatedWith (T.knobHi, 0.15f), c.x, c.y + faceR, false);
        g.setGradientFill (fg); g.fillEllipse (c.x - faceR, c.y - faceR, faceR * 2, faceR * 2);
        g.setColour (juce::Colours::white.withAlpha (gSkin == 1 ? 0.8f : 0.12f)); g.drawEllipse (c.x - bodyR + 0.5f, c.y - bodyR + 0.5f, bodyR * 2 - 1, bodyR * 2 - 1, 0.8f);
        // indicator
        const juce::Point<float> d (std::sin (ang), -std::cos (ang));
        const auto p1 = c + d * (faceR * 0.92f), p0 = c + d * (faceR * 0.45f);
        g.setColour (T.accent.withAlpha (0.35f)); g.drawLine ({ p0, p1 }, 5.0f);
        g.setColour (T.accent.brighter (0.3f)); g.drawLine ({ p0, p1 }, 2.0f);
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.0f, 1.5f);
        if (down) r.translate (0, 0.8f);
        const bool on = b.getToggleState() || (bool) b.getProperties()["hot"];
        const float rad = juce::jmin (7.0f, r.getHeight() * 0.32f);
        juce::Path p; p.addRoundedRectangle (r, rad);
        if (on)
        {
            juce::DropShadow (T.accent.withAlpha (0.45f), 10, {}).drawForPath (g, p);
            g.setGradientFill (juce::ColourGradient (T.accent.brighter (0.2f), 0, r.getY(), T.accent.darker (0.25f), 0, r.getBottom(), false));
        }
        else g.setGradientFill (juce::ColourGradient (T.panelTop.brighter (over ? 0.12f : 0.04f), 0, r.getY(), T.panelBot.darker (0.1f), 0, r.getBottom(), false));
        g.fillPath (p);
        g.setColour (on ? T.accent.brighter (0.4f) : T.edge.brighter (over ? 0.3f : 0.0f)); g.strokePath (p, juce::PathStrokeType (1.0f));
        if (! b.isEnabled()) { g.setColour (T.panelBot.withAlpha (0.6f)); g.fillPath (p); }
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        const bool on = b.getToggleState() || (bool) b.getProperties()["hot"];
        g.setColour (on ? (gSkin == 1 ? juce::Colours::white : juce::Colour (0xff07080b)) : T.ink);
        g.setFont (uiFont (juce::jmin (11.5f, (float) b.getHeight() * 0.45f)));
        auto r = b.getLocalBounds(); if (down) r.translate (0, 1);
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
    }
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        juce::Path p; p.addRoundedRectangle (r, 6.0f);
        g.setGradientFill (juce::ColourGradient (T.well.brighter (gSkin == 1 ? 0.0f : 0.06f), 0, 0, T.well, 0, (float) h, false));
        g.fillPath (p);
        g.setColour (box.isMouseOver() ? T.accent : T.edge); g.strokePath (p, juce::PathStrokeType (1.0f));
        juce::Path a; const float ax = (float) w - 13.0f, ay = (float) h * 0.5f;
        a.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
        g.setColour (T.accent); g.fillPath (a);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return uiFont (11.5f); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& l) override { l.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2); l.setFont (getComboBoxFont (box)); }
    juce::Font getPopupMenuFont() override { return uiFont (12.5f, false); }
};

//============================================================================== widgets
class Knob : public juce::Component
{
public:
    Knob (SuiteProcessor& p, const juce::String& id, const juce::String& title, bool large = false) : name (title), big (large)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.22f, juce::MathConstants<float>::pi * 2.78f, true);
        s.setPopupDisplayEnabled (true, true, nullptr);
        addAndMakeVisible (s);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, s);
        const int idx = paramIndex (p.def, id.toStdString());
        if (idx >= 0) s.setDoubleClickReturnValue (true, (double) p.def.params[(size_t) idx].def);
        s.onValueChange = [this] { repaint(); };
    }
    std::function<juce::String (double)> format;
    void resized() override
    {
        const int top = 16, bottom = 18;
        const int k = juce::jmin (getWidth() - 4, getHeight() - top - bottom);
        s.setBounds ((getWidth() - k) / 2, top, k, k);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (T.ink); g.setFont (uiFont (big ? 11.5f : 10.0f));
        g.drawText (name.toUpperCase(), getLocalBounds().removeFromTop (15), juce::Justification::centred);
        // value pill
        auto vr = juce::Rectangle<int> (0, s.getBottom() + 1, getWidth(), 16).withSizeKeepingCentre (juce::jmin (getWidth() - 2, 62), 15).toFloat();
        g.setColour (T.well); g.fillRoundedRectangle (vr, 4.0f);
        g.setColour (T.edge.withAlpha (0.8f)); g.drawRoundedRectangle (vr, 4.0f, 0.8f);
        g.setColour (T.accent.brighter (gSkin == 1 ? 0.0f : 0.25f)); g.setFont (uiFont (9.5f));
        g.drawText (format ? format (s.getValue()) : s.getTextFromValue (s.getValue()), vr, juce::Justification::centred);
    }
    juce::Slider s;
private:
    juce::String name;
    bool big;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class ChoiceBox : public juce::ComboBox
{
public:
    ChoiceBox (SuiteProcessor& p, const juce::String& id)
    {
        const int idx = paramIndex (p.def, id.toStdString());
        if (idx >= 0) { int k = 1; for (auto& c : p.def.params[(size_t) idx].choices) addItem (juce::String (c), k++); }
        att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, id, *this);
    }
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

class ToggleBtn : public juce::TextButton
{
public:
    ToggleBtn (SuiteProcessor& p, const juce::String& id, const juce::String& text) : juce::TextButton (text)
    {
        setClickingTogglesState (true);
        att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, id, *this);
    }
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
};

// two or more buttons bound to a choice parameter
class Seg : public juce::Component, public juce::SettableTooltipClient
{
public:
    Seg (SuiteProcessor& p, const juce::String& id, juce::StringArray l, bool radio = false) : labels (std::move (l)), radioStyle (radio)
    {
        if (auto* prm = p.apvts.getParameter (id))
        {
            att = std::make_unique<juce::ParameterAttachment> (*prm, [this] (float v) { sel = juce::roundToInt (v); repaint(); if (onChange) onChange (sel); });
            att->sendInitialUpdate();
        }
    }
    std::function<void (int)> onChange;
    void paint (juce::Graphics& g) override
    {
        const int n = labels.size();
        if (radioStyle)
        {
            const float h = (float) getHeight() / (float) n;
            for (int i = 0; i < n; ++i)
            {
                auto r = juce::Rectangle<float> (0, h * (float) i, (float) getWidth(), h);
                auto dot = juce::Rectangle<float> (10, 10).withCentre ({ 8.0f, r.getCentreY() });
                g.setColour (T.well); g.fillEllipse (dot);
                g.setColour (T.edge); g.drawEllipse (dot, 1.0f);
                if (i == sel) { g.setColour (T.accent); g.fillEllipse (dot.reduced (2.5f)); }
                g.setColour (i == sel ? T.ink : T.dim); g.setFont (uiFont (10.5f, i == sel));
                g.drawText (labels[i], r.withTrimmedLeft (18), juce::Justification::centredLeft);
            }
            return;
        }
        auto all = getLocalBounds().toFloat().reduced (0.5f);
        juce::Path frame; frame.addRoundedRectangle (all, 6.0f);
        g.setColour (T.well); g.fillPath (frame);
        g.setColour (T.edge); g.strokePath (frame, juce::PathStrokeType (1.0f));
        const float w = all.getWidth() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            auto r = juce::Rectangle<float> (all.getX() + w * (float) i, all.getY(), w, all.getHeight()).reduced (2.0f);
            if (i == sel)
            {
                juce::Path pp; pp.addRoundedRectangle (r, 4.5f);
                g.setGradientFill (juce::ColourGradient (T.accent.brighter (0.2f), 0, r.getY(), T.accent.darker (0.25f), 0, r.getBottom(), false));
                g.fillPath (pp);
            }
            g.setColour (i == sel ? (gSkin == 1 ? juce::Colours::white : juce::Colour (0xff07080b)) : T.dim);
            g.setFont (uiFont (10.5f));
            g.drawText (labels[i].toUpperCase(), r, juce::Justification::centred);
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int n = labels.size();
        const int i = radioStyle ? juce::jlimit (0, n - 1, e.y * n / juce::jmax (1, getHeight())) : juce::jlimit (0, n - 1, e.x * n / juce::jmax (1, getWidth()));
        if (att && e.mouseWasClicked()) att->setValueAsCompleteGesture ((float) i);
    }
private:
    juce::StringArray labels;
    bool radioStyle;
    int sel = 0;
    std::unique_ptr<juce::ParameterAttachment> att;
};

//============================================================================== pitch display
class PitchDisplay : public juce::Component
{
public:
    void set (const TuneDisplay& d, bool hold, float refA)
    {
        disp = d; held = hold; a4 = refA;
        sheen += 0.006f; if (sheen > 1) sheen -= 1;
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f - 6.0f;
        const auto c = r.getCentre();
        // outer bezel
        juce::Path bez; bez.addEllipse (c.x - R, c.y - R, R * 2, R * 2);
        juce::DropShadow (juce::Colours::black.withAlpha (gSkin == 1 ? 0.35f : 0.8f), 24, { 0, 10 }).drawForPath (g, bez);
        g.setGradientFill (juce::ColourGradient (T.knobHi, c.x, c.y - R, T.knobLo, c.x, c.y + R, false)); g.fillPath (bez);
        // glass
        const float G = R - 10.0f;
        juce::ColourGradient glass (T.well.brighter (0.12f), c.x, c.y - G, T.well, c.x, c.y + G, false);
        g.setGradientFill (glass); g.fillEllipse (c.x - G, c.y - G, G * 2, G * 2);
        // cents scale: -50 .. +50 over 240 degrees
        const float a0 = -juce::MathConstants<float>::pi * 0.666f, a1 = juce::MathConstants<float>::pi * 0.666f;
        for (int i = -50; i <= 50; i += 5)
        {
            const float a = juce::jmap ((float) i, -50.0f, 50.0f, a0, a1);
            const juce::Point<float> d (std::sin (a), -std::cos (a));
            const bool major = i % 25 == 0;
            g.setColour ((i == 0 ? T.accent2 : T.faint).withAlpha (major ? 0.95f : 0.5f));
            g.drawLine ({ c + d * (G - 4), c + d * (G - (major ? 14.0f : 9.0f)) }, major ? 1.6f : 1.0f);
        }
        g.setColour (T.dim); g.setFont (uiFont (8.5f));
        for (int i : { -50, 0, 50 })
        {
            const float a = juce::jmap ((float) i, -50.0f, 50.0f, a0, a1);
            const juce::Point<float> d (std::sin (a), -std::cos (a));
            auto pt = c + d * (G - 24);
            g.drawText (i == 0 ? "0" : (i > 0 ? "+50" : "-50"), juce::Rectangle<float> (30, 12).withCentre (pt), juce::Justification::centred);
        }
        // correction arc
        if (disp.voiced && disp.target >= 0)
        {
            const float cents = juce::jlimit (-50.0f, 50.0f, disp.cents);
            const float a = juce::jmap (cents, -50.0f, 50.0f, a0, a1);
            juce::Path arc; arc.addCentredArc (c.x, c.y, G - 20, G - 20, 0, juce::jmin (0.0f, a), juce::jmax (0.0f, a), true);
            g.setColour (T.accent.withAlpha (0.25f)); g.strokePath (arc, juce::PathStrokeType (9.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (T.accent); g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const juce::Point<float> d (std::sin (a), -std::cos (a));
            g.setColour (T.ink); g.drawLine ({ c + d * (G - 34), c + d * (G - 6) }, 2.0f);
        }
        // rotating sheen
        {
            const float sa = sheen * juce::MathConstants<float>::twoPi;
            juce::ColourGradient sh (juce::Colours::white.withAlpha (gSkin == 1 ? 0.10f : 0.05f), c.x + std::cos (sa) * G, c.y + std::sin (sa) * G,
                                     juce::Colours::transparentWhite, c.x - std::cos (sa) * G * 0.3f, c.y - std::sin (sa) * G * 0.3f, false);
            g.setGradientFill (sh); g.fillEllipse (c.x - G, c.y - G, G * 2, G * 2);
        }
        // the note
        const bool on = disp.voiced && disp.target >= 0;
        juce::String note = on ? juce::String (kNotes[disp.target % 12]) : juce::String ("--");
        g.setColour (on ? T.ink : T.faint);
        g.setFont (thinFont (G * 0.62f));
        g.drawText (note, juce::Rectangle<float> (c.x - G, c.y - G * 0.42f, G * 2, G * 0.66f), juce::Justification::centred);
        if (on)
        {
            g.setColour (T.dim); g.setFont (uiFont (10.0f));
            g.drawText (juce::String (disp.target / 12 - 1), juce::Rectangle<float> (c.x + G * 0.28f, c.y - G * 0.38f, 30, 14), juce::Justification::centredLeft);
        }
        g.setFont (uiFont (10.0f));
        g.setColour (T.accent);
        const juce::String sub = on ? (juce::String (disp.cents >= 0 ? "+" : "") + juce::String (juce::roundToInt (disp.cents)) + " CENTS") : juce::String ("NO INPUT");
        g.drawText (sub, juce::Rectangle<float> (c.x - G, c.y + G * 0.24f, G * 2, 14), juce::Justification::centred);
        g.setColour (T.dim); g.setFont (uiFont (8.5f));
        g.drawText (held ? "HOLD" : ("A4 = " + juce::String (a4, 1) + " HZ"), juce::Rectangle<float> (c.x - G, c.y + G * 0.42f, G * 2, 12), juce::Justification::centred);
    }
private:
    TuneDisplay disp;
    bool held = false;
    float a4 = 440, sheen = 0;
};

// correction meter: how far the pitch is being moved (centre = none)
class CorrMeter : public juce::Component
{
public:
    void set (float semis) { v = semis; repaint(); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (T.well); g.fillRoundedRectangle (r, 3.0f);
        g.setColour (T.edge); g.drawRoundedRectangle (r, 3.0f, 0.8f);
        const float x = juce::jlimit (-1.0f, 1.0f, v);
        const float cx = r.getCentreX();
        auto bar = x >= 0 ? r.withX (cx).withWidth (x * r.getWidth() * 0.5f) : r.withX (cx + x * r.getWidth() * 0.5f).withWidth (-x * r.getWidth() * 0.5f);
        g.setColour (T.accent); g.fillRoundedRectangle (bar.reduced (0, 1.5f), 2.0f);
        g.setColour (T.accent2); g.fillRect (cx - 0.5f, r.getY(), 1.0f, r.getHeight());
    }
private:
    float v = 0;
};

// pitch scope: input (thin) vs tuned output (accent) over a note grid
class Scope : public juce::Component
{
public:
    void set (const TuneDisplay& d) { disp = d; repaint(); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (T.well); g.fillRoundedRectangle (r, 8.0f);
        const int N = (int) disp.inTrail.size();
        float lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < N; ++i) { const float a = disp.outTrail[(size_t) i]; if (a > 0) { lo = std::min (lo, a); hi = std::max (hi, a); } }
        if (lo > hi) { lo = 55; hi = 67; }
        float mid = 0.5f * (lo + hi), span = std::max (12.0f, hi - lo + 4.0f);
        lo = mid - span * 0.5f; hi = mid + span * 0.5f;
        auto yOf = [&] (float m) { return r.getBottom() - 6 - (m - lo) / (hi - lo) * (r.getHeight() - 12); };
        for (int n = (int) std::ceil (lo); n <= (int) hi; ++n)
        {
            const bool black = juce::String ("0101001010100").substring (n % 12, n % 12 + 1) == "1";
            g.setColour (T.faint.withAlpha (n % 12 == 0 ? 0.45f : black ? 0.08f : 0.16f));
            g.drawHorizontalLine ((int) yOf ((float) n), r.getX() + 34, r.getRight() - 6);
            if (! black) { g.setColour (T.dim.withAlpha (0.8f)); g.setFont (uiFont (8.0f)); g.drawText (juce::String (kNotes[n % 12]) + juce::String (n / 12 - 1), (int) r.getX() + 4, (int) yOf ((float) n) - 6, 28, 12, juce::Justification::centredLeft); }
        }
        auto trace = [&] (const std::array<float, 128>& tr, juce::Colour col, float w)
        {
            juce::Path p; bool pen = false;
            for (int i = 0; i < N; ++i)
            {
                const float v = tr[(size_t) ((disp.trailPos + 1 + i) % N)];
                const float x = r.getX() + 34 + (r.getWidth() - 40) * (float) i / (float) (N - 1);
                if (v <= 0) { pen = false; continue; }
                if (! pen) { p.startNewSubPath (x, yOf (v)); pen = true; } else p.lineTo (x, yOf (v));
            }
            g.setColour (col); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        trace (disp.inTrail, T.dim.withAlpha (0.7f), 1.2f);
        trace (disp.outTrail, T.accent.withAlpha (0.35f), 5.0f);
        trace (disp.outTrail, T.accent, 2.0f);
        g.setColour (T.dim); g.setFont (uiFont (8.5f));
        g.drawText (spaced ("INPUT"), getLocalBounds().reduced (10, 6), juce::Justification::topRight);
        g.setColour (T.accent);
        g.drawText (spaced ("TUNED"), getLocalBounds().reduced (10, 6).translated (0, 12), juce::Justification::topRight);
    }
private:
    TuneDisplay disp;
};

//============================================================================== keyboard
class Keys : public juce::Component
{
public:
    explicit Keys (SuiteProcessor& p) : proc (p) {}
    void set (int inNote, int target, int keyIdx, int scaleIdx)
    {
        std::array<int, 12> st {};
        for (int pc = 0; pc < 12; ++pc) st[(size_t) pc] = juce::roundToInt (getParam (proc, "note" + juce::String (pc)));
        if (inNote != curIn || target != curTarget || keyIdx != key || scaleIdx != scale || st != states)
        { curIn = inNote; curTarget = target; key = keyIdx; scale = scaleIdx; states = st; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        const int first = 36, octaves = 4;
        const int whites = octaves * 7;
        const float ww = (float) getWidth() / (float) whites, h = (float) getHeight();
        static const int wpc[7] = { 0, 2, 4, 5, 7, 9, 11 };
        auto inScale = [&] (int pc) { return ((kScaleMask[scale] >> ((pc - key + 12) % 12)) & 1) != 0; };
        auto tint = [&] (juce::Graphics& gg, juce::Rectangle<float> r, int note)
        {
            const int pc = note % 12, st = states[(size_t) pc];
            if (note == curTarget) { gg.setColour (T.accent2.withAlpha (0.85f)); gg.fillRect (r.withTop (r.getBottom() - r.getHeight() * 0.32f)); }
            if (note == curIn) { gg.setColour (T.accent.withAlpha (0.75f)); gg.fillRect (r.withTop (r.getBottom() - r.getHeight() * 0.16f)); }
            if (! inScale (pc) || st == 1) { gg.setColour (juce::Colours::black.withAlpha (st == 1 ? 0.45f : 0.22f)); gg.fillRect (r); }
            if (st == 2) { gg.setColour (T.accent.withAlpha (0.22f)); gg.fillRect (r); }
        };
        for (int i = 0; i < whites; ++i)
        {
            const int note = first + (i / 7) * 12 + wpc[i % 7];
            auto r = juce::Rectangle<float> (ww * (float) i, 0, ww, h).reduced (0.6f, 0);
            g.setGradientFill (juce::ColourGradient (T.keyWhite, 0, 0, T.keyWhite.darker (0.12f), 0, h, false));
            g.fillRoundedRectangle (r, 2.5f);
            tint (g, r, note);
            g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (r, 2.5f, 0.6f);
            const int pc = note % 12;
            if (states[(size_t) pc] == 1) { g.setColour (juce::Colour (0xffd04848)); g.setFont (uiFont (10.0f)); g.drawText ("X", r.withTrimmedTop (h * 0.45f).withHeight (14), juce::Justification::centred); }
            if (states[(size_t) pc] == 2) { g.setColour (T.accent.darker (0.3f)); g.setFont (uiFont (7.5f)); g.drawText ("BYP", r.withTrimmedTop (h * 0.45f).withHeight (14), juce::Justification::centred); }
            if (pc == 0) { g.setColour (juce::Colours::black.withAlpha (0.5f)); g.setFont (uiFont (8.0f)); g.drawText ("C" + juce::String (note / 12 - 1), r.withTrimmedBottom (2), juce::Justification::centredBottom); }
        }
        static const int bpcAfterWhite[7] = { 1, 3, -1, 6, 8, 10, -1 };
        for (int i = 0; i < whites; ++i)
        {
            const int b = bpcAfterWhite[i % 7];
            if (b < 0) continue;
            const int note = first + (i / 7) * 12 + b;
            auto r = juce::Rectangle<float> (ww * ((float) i + 0.68f), 0, ww * 0.64f, h * 0.6f);
            g.setGradientFill (juce::ColourGradient (T.keyBlack.brighter (0.25f), 0, 0, T.keyBlack, 0, r.getBottom(), false));
            g.fillRoundedRectangle (r, 2.0f);
            tint (g, r, note);
            const int pc = note % 12;
            if (states[(size_t) pc] == 1) { g.setColour (juce::Colour (0xffff6b6b)); g.setFont (uiFont (9.0f)); g.drawText ("X", r.withTrimmedTop (r.getHeight() * 0.4f).withHeight (12), juce::Justification::centred); }
            if (states[(size_t) pc] == 2) { g.setColour (T.accent); g.setFont (uiFont (6.5f)); g.drawText ("BYP", r.withTrimmedTop (r.getHeight() * 0.4f).withHeight (12), juce::Justification::centred); }
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int pc = pcAt (e.position);
        if (pc < 0) return;
        const int st = states[(size_t) pc];
        const int next = e.mods.isPopupMenu() ? (st == 2 ? 0 : 2) : (st == 1 ? 0 : 1);
        setParam (proc, "note" + juce::String (pc), (float) next);
    }
private:
    int pcAt (juce::Point<float> p) const
    {
        const int whites = 28;
        const float ww = (float) getWidth() / (float) whites, h = (float) getHeight();
        static const int wpc[7] = { 0, 2, 4, 5, 7, 9, 11 };
        static const int bpcAfterWhite[7] = { 1, 3, -1, 6, 8, 10, -1 };
        if (p.y < h * 0.6f)
            for (int i = 0; i < whites; ++i)
            {
                const int b = bpcAfterWhite[i % 7];
                if (b >= 0 && juce::Rectangle<float> (ww * ((float) i + 0.68f), 0, ww * 0.64f, h * 0.6f).contains (p)) return b;
            }
        const int i = juce::jlimit (0, whites - 1, (int) (p.x / ww));
        return wpc[i % 7];
    }
    SuiteProcessor& proc;
    int curIn = -1, curTarget = -1, key = 0, scale = 0;
    std::array<int, 12> states {};
};

//============================================================================== the whole face
class Content : public juce::Component, private juce::Timer
{
public:
    Content (SuiteProcessor& p, LuxeLnF& l)
        : proc (p), lnf (l), api (dynamic_cast<TuneApi*> (&p.getEngine())), keys (p),
          inputType (p, "inputtype"), key (p, "key"), scale (p, "scale"), vibShape (p, "vibshape"), skin (p, "skin"),
          micModel (p, "micmodel"), eqPreset (p, "eqpreset"), comp (p, "comp"), dlyTime (p, "delaytime"), dlyFilt (p, "filtermode"),
          liveSeg (p, "livemode", { "Live", "Studio" }), viewSeg (p, "view", { "Modern", "Classic" }, true),
          formant (p, "formant", "FORMANT"), hold (p, "hold", "HOLD"), bypass (p, "bypass", "BYPASS"), advanced (p, "advanced", "ADVANCED"),
          restore (p, "stereorestore", "RESTORE"), polarity (p, "polarity", "POLARITY"), throwB (p, "throw", "THROW"), stereoB (p, "delaystereo", "STEREO")
    {
        for (auto* c : std::initializer_list<juce::Component*> { &display, &meter, &scope, &keys, &inputType, &key, &scale, &vibShape, &skin, &liveSeg, &viewSeg,
                                                                  &formant, &hold, &bypass, &advanced, &presets, &prevP, &nextP, &learn })
            addAndMakeVisible (*c);
        inputType.setTooltip ("The kind of voice / instrument - sets the pitch range the tracker listens for");
        learn.setTooltip ("Sing or play the vocal for a few seconds, then click again: the key and scale are set for you");
        formant.setTooltip ("Keep the natural voice character (formants) when the pitch moves");
        hold.setTooltip ("Freeze the current target note");
        liveSeg.setTooltip ("Live: fastest tracking.  Studio: steadier tracking with octave-error protection");
        viewSeg.onChange = [this] (int) { layoutMain(); repaint(); };
        advanced.onClick = [this] { layoutLower(); repaint(); };
        learn.onClick = [this] { toggleLearn(); };
        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.onChange = [this] { if (presets.getSelectedId() > 0) proc.loadPreset (presets.getSelectedId() - 1); };
        prevP.onClick = [this] { stepPreset (-1); };
        nextP.onClick = [this] { stepPreset (1); };

        auto mk = [this] (std::vector<std::unique_ptr<Knob>>& v, const char* id, const char* t, bool big = false)
        { v.push_back (std::make_unique<Knob> (proc, id, t, big)); addAndMakeVisible (*v.back()); return v.back().get(); };
        // top strip: tracking, transpose, detune, mix
        kTracking = mk (strip, "tracking", "Tracking");
        kTranspose = mk (strip, "transpose", "Transpose");
        kDetune = mk (strip, "detune", "Detune");
        kMix = mk (strip, "mix", "Mix");
        kTracking->format = [] (double v) { return juce::String (juce::roundToInt (v)); };
        kTranspose->format = [] (double v) { const int st = juce::roundToInt (v); return (st > 0 ? "+" : "") + juce::String (st) + " st"; };
        kDetune->format = [] (double v) { return juce::String (v, 1) + " Hz"; };
        kMix->format = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
        // main
        kRetune = mk (mainK, "retune", "Retune Speed", true);
        kNatural = mk (mainK, "naturalize", "Naturalize", true);
        kTrans = mk (mainK, "transition", "Transition");
        kFlex = mk (mainK, "pitchflex", "Pitch Flex");
        kFlow = mk (mainK, "vibflow", "Vibrato Flow");
        kRetune->format = [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; };
        kNatural->format = kFlex->format = [] (double v) { return juce::String (juce::roundToInt (v)); };
        kTrans->format = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
        kFlow->format = [] (double v) { const int x = juce::roundToInt (v); return (x > 0 ? "+" : "") + juce::String (x); };
        kRate = mk (vibK, "vibrate", "Rate"); kDelay = mk (vibK, "vibdelay", "Onset Delay");
        kVar = mk (vibK, "vibvar", "Variation"); kOnset = mk (vibK, "vibonset", "Onset Rate");
        kRate->format = [] (double v) { return juce::String (v, 1) + " Hz"; };
        kDelay->format = kOnset->format = [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; };
        kVar->format = [] (double v) { return juce::String (juce::roundToInt (v)); };
        // FX
        struct F { const char* id; const char* t; };
        for (auto f : { F { "micsim", "Mic Sim" }, F { "hpf", "HPF" }, F { "eqlowhz", "Low Hz" }, F { "eqlow", "Low" }, F { "eqmidhz", "Mid Hz" }, F { "eqmid", "Mid" },
                        F { "eqhighhz", "High Hz" }, F { "eqhigh", "High" }, F { "dessfreq", "De-Ess Hz" }, F { "dess", "De-Ess" }, F { "sat", "Saturation" },
                        F { "gender", "Gender" }, F { "throat", "Throat" }, F { "width", "Width" } })
            mk (fxRow1, f.id, f.t);
        for (auto f : { F { "delay", "Delay" }, F { "feedback", "Feedback" }, F { "cutoff", "Cutoff" }, F { "reverb", "Reverb" }, F { "predelay", "Pre-Delay" },
                        F { "decay", "Decay" }, F { "highcut", "High Cut" }, F { "lowcut", "Low Cut" }, F { "vibpitch", "Vib Pitch" }, F { "vibamp", "Vib Amp" },
                        F { "vibformant", "Vib Formant" } })
            mk (fxRow2, f.id, f.t);
        fxRow1[1]->format = [] (double v) { return v <= 20.5 ? juce::String ("OFF") : juce::String (juce::roundToInt (v)) + " Hz"; };
        for (auto* c : std::initializer_list<juce::Component*> { &micModel, &eqPreset, &comp, &dlyTime, &dlyFilt, &restore, &polarity, &throwB, &stereoB })
            addChildComponent (*c);
        micModel.setTooltip ("Microphone model"); eqPreset.setTooltip ("EQ character"); comp.setTooltip ("Compressor ratio");
        dlyTime.setTooltip ("Delay time (synced to the song tempo)"); dlyFilt.setTooltip ("Delay filter");
        throwB.setTooltip ("Throw: only the end of each phrase goes into the delay");
        restore.setTooltip ("Bring back the stereo image of the input"); polarity.setTooltip ("Flip the polarity");
        skin.setTooltip ("Skin");
        setSize (kW, kH);
        layoutMain(); layoutLower();
        startTimerHz (30);
    }
    ~Content() override { stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        if (bg.isNull()) { bg = juce::Image (juce::Image::ARGB, kW * 2, kH * 2, true); juce::Graphics gi (bg); gi.addTransform (juce::AffineTransform::scale (2.0f)); paintStatic (gi); }
        g.drawImage (bg, juce::Rectangle<float> (0, 0, (float) kW, (float) kH));
        // engine status pill
        auto pill = juce::Rectangle<float> (kW - 18 - 128 - 8 - 150, 18, 150, 22);
        g.setColour (T.well); g.fillRoundedRectangle (pill, 11.0f);
        g.setColour (T.edge); g.drawRoundedRectangle (pill, 11.0f, 1.0f);
        const float pulse = 0.55f + 0.45f * std::sin ((float) frame * 0.12f);
        g.setColour ((dispNow.voiced ? juce::Colour (0xff4fe08a) : T.faint).withAlpha (dispNow.voiced ? pulse : 0.9f));
        g.fillEllipse (pill.getX() + 10, pill.getCentreY() - 4, 8, 8);
        g.setColour (T.ink); g.setFont (uiFont (9.5f));
        g.drawText (spaced ("PITCH ENGINE LIVE"), pill.withTrimmedLeft (22), juce::Justification::centredLeft);
        // info window (top strip)
        auto info = infoArea.toFloat();
        const int k = juce::roundToInt (getParam (proc, "key")), sc = juce::roundToInt (getParam (proc, "scale"));
        // Chromatic = snap to the nearest of all 12 notes, which pulls off-pitch notes to the wrong neighbour:
        // nudge the user to set the song's key
        g.setColour (sc == 0 ? T.accent2.withAlpha (0.6f + 0.4f * std::sin ((float) frame * 0.08f) * std::sin ((float) frame * 0.08f)) : T.dim);
        g.setFont (uiFont (8.5f));
        g.drawText (spaced (sc == 0 ? "SET KEY + SCALE" : "CURRENT KEY"), info.withHeight (18).translated (0, 2), juce::Justification::centred);
        g.setColour (T.ink); g.setFont (uiFont (15.0f));
        g.drawText (sc == 0 ? juce::String ("Chromatic") : juce::String (kNotes[juce::jlimit (0, 11, k)]) + " " + kScaleNames[juce::jlimit (0, 11, sc)], info.withTrimmedTop (16).withHeight (20), juce::Justification::centred);
        // learn status / messages
        if (status.isNotEmpty())
        {
            g.setColour (T.accent2.withAlpha (juce::jlimit (0.0f, 1.0f, statusAlpha))); g.setFont (uiFont (10.0f));
            g.drawText (status, footer.withTrimmedLeft (120).withTrimmedRight (130), juce::Justification::centred);
        }
        // footer: latency + meters
        g.setColour (T.dim); g.setFont (uiFont (9.0f));
        g.drawText (spaced ("LATENCY " + juce::String (dispNow.latencyMs) + " MS") + "  (" + spaced ("AUTO-COMPENSATED") + ")", footer.withTrimmedLeft (120), juce::Justification::centredLeft);
        auto mtr = [&] (juce::Rectangle<float> r, float v, const char* t)
        {
            g.setColour (T.well); g.fillRoundedRectangle (r, 2.0f);
            const float w = r.getWidth() * juce::jlimit (0.0f, 1.0f, std::sqrt (v));
            g.setColour (v > 0.95f ? juce::Colour (0xffff5a5a) : T.accent); g.fillRoundedRectangle (r.withWidth (w), 2.0f);
            g.setColour (T.dim); g.setFont (uiFont (7.5f)); g.drawText (t, r.translated (-24, 0).withWidth (20), juce::Justification::centredRight);
        };
        mtr ({ (float) footer.getRight() - 260, (float) footer.getY() + 7, 90, 5 }, dispNow.level, "IN");
        mtr ({ (float) footer.getRight() - 260, (float) footer.getY() + 16, 90, 5 }, dispNow.outLevel, "OUT");
    }

    void paintStatic (juce::Graphics& g)
    {
        g.setGradientFill (juce::ColourGradient (T.bgTop, 0, 0, T.bgBot, 0, (float) kH, false)); g.fillAll();
        // brushed texture
        juce::Random rnd (7);
        for (int y = 0; y < kH; y += 2) { g.setColour ((gSkin == 1 ? juce::Colours::white : juce::Colours::black).withAlpha (0.015f + 0.02f * rnd.nextFloat())); g.drawHorizontalLine (y, 0, (float) kW); }
        // header bar
        auto hdr = juce::Rectangle<float> (0, 0, (float) kW, 58);
        g.setGradientFill (juce::ColourGradient (T.panelTop.brighter (0.05f), 0, 0, T.panelBot, 0, 58, false)); g.fillRect (hdr);
        g.setColour (T.accent2.withAlpha (0.6f)); g.fillRect (0.0f, 57.0f, (float) kW, 1.0f);
        // logo
        g.setFont (thinFont (30.0f));
        juce::GlyphArrangement ga; ga.addLineOfText (juce::Font (juce::FontOptions ("Segoe UI Light", 30.0f, juce::Font::plain)).withExtraKerningFactor (0.25f), "LUXE", 0, 0);
        juce::Path lp; ga.createPath (lp);
        juce::GlyphArrangement gb; gb.addLineOfText (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)).withExtraKerningFactor (0.25f), "TUNE", 0, 0);
        juce::Path tp; gb.createPath (tp);
        const float lw = lp.getBounds().getWidth(), tw = tp.getBounds().getWidth(), total = lw + 14 + tw;
        lp.applyTransform (juce::AffineTransform::translation ((kW - total) * 0.5f - lp.getBounds().getX(), 40));
        tp.applyTransform (juce::AffineTransform::translation ((kW - total) * 0.5f + lw + 14 - tp.getBounds().getX(), 40));
        g.setColour (T.ink); g.fillPath (lp);
        g.setGradientFill (juce::ColourGradient (T.accent2.brighter (0.3f), 0, 18, T.accent2.darker (0.3f), 0, 42, false)); g.fillPath (tp);
        g.setColour (T.dim); g.setFont (uiFont (7.5f));
        g.drawText (spaced ("VOCAL PITCH CORRECTION"), 0, 44, kW, 12, juce::Justification::centred);
        // panels
        panel (g, stripArea.toFloat());
        panel (g, mainArea.toFloat());
        panel (g, lowerArea.toFloat());
        // strip labels
        label (g, { inputType.getX(), stripArea.getY() + 8, inputType.getWidth(), 14 }, "Input Type");
        label (g, { key.getX(), stripArea.getY() + 8, key.getWidth(), 14 }, "Key");
        label (g, { scale.getX(), stripArea.getY() + 8, scale.getWidth(), 14 }, "Scale");
        g.setColour (T.well); g.fillRoundedRectangle (infoArea.toFloat().expanded (0, 2), 6.0f);
        g.setColour (T.edge); g.drawRoundedRectangle (infoArea.toFloat().expanded (0, 2), 6.0f, 1.0f);
        // main section titles
        const bool classic = getParam (proc, "view") > 0.5f;
        if (classic)
        {
            label (g, { vibArea.getX(), mainArea.getY() + 10, vibArea.getWidth(), 14 }, "Vibrato");
            g.setColour (T.edge); g.drawVerticalLine (vibArea.getX() - 12, (float) mainArea.getY() + 16, (float) mainArea.getBottom() - 16);
            g.drawVerticalLine (leftArea.getRight() + 8, (float) mainArea.getY() + 16, (float) mainArea.getBottom() - 16);
            label (g, { leftArea.getX(), mainArea.getY() + 10, leftArea.getWidth(), 14 }, "Correction");
        }
        if (getParam (proc, "advanced") > 0.5f)
        {
            label (g, { lowerArea.getX() + 16, lowerArea.getY() + 6, 300, 14 }, "Advanced  -  Vocal Chain", juce::Justification::centredLeft);
            g.setColour (T.edge); g.drawHorizontalLine (lowerArea.getY() + 104, (float) lowerArea.getX() + 14, (float) lowerArea.getRight() - 14);
        }
        else label (g, { lowerArea.getX() + 16, lowerArea.getY() + 6, 300, 14 }, "Pitch Scope", juce::Justification::centredLeft);
        // keyboard frame
        auto kf = keys.getBounds().toFloat().expanded (6, 6);
        g.setColour (T.well); g.fillRoundedRectangle (kf, 8.0f);
        g.setColour (T.edge); g.drawRoundedRectangle (kf, 8.0f, 1.0f);
        g.setColour (T.dim); g.setFont (uiFont (8.0f));
        g.drawText (spaced ("CLICK A KEY = REMOVE NOTE    RIGHT-CLICK = BYPASS NOTE"), keys.getX(), keys.getY() - 17, keys.getWidth(), 12, juce::Justification::centredRight);
    }

    void resized() override
    {
        presets.setBounds (54, 16, 230, 26); prevP.setBounds (18, 16, 32, 26); nextP.setBounds (288, 16, 32, 26);
        skin.setBounds (kW - 18 - 128, 16, 128, 26);
        stripArea = { 18, 68, kW - 36, 92 };
        const int sy = stripArea.getY();
        kTracking->setBounds (30, sy + 6, 70, 82);
        inputType.setBounds (112, sy + 26, 128, 24); learn.setBounds (112, sy + 56, 128, 24);
        key.setBounds (252, sy + 26, 70, 24);
        scale.setBounds (334, sy + 26, 150, 24);
        infoArea = { 500, sy + 12, 190, 38 };
        liveSeg.setBounds (510, sy + 56, 170, 24);
        viewSeg.setBounds (704, sy + 22, 90, 44);
        formant.setBounds (806, sy + 32, 84, 26);
        kTranspose->setBounds (900, sy + 6, 66, 82); kDetune->setBounds (970, sy + 6, 66, 82); kMix->setBounds (1036, sy + 6, 66, 82);
        mainArea = { 18, 170, kW - 36, 300 };
        lowerArea = { 18, 480, kW - 36, 166 };
        keys.setBounds (30, 678, kW - 60, 46);
        footer = { 18, 730, kW - 36, 26 };
        bypass.setBounds (footer.getX(), footer.getY() + 2, 96, 22);
        advanced.setBounds (footer.getRight() - 110, footer.getY() + 2, 110, 22);
        layoutMain(); layoutLower();
        bg = {};
    }

private:
    void layoutMain()
    {
        if (mainArea.isEmpty()) return;
        const bool classic = getParam (proc, "view") > 0.5f;
        const int x0 = mainArea.getX(), y0 = mainArea.getY(), w = mainArea.getWidth(), h = mainArea.getHeight();
        const int dispD = 236;
        display.setBounds (x0 + (w - dispD) / 2, y0 + 12, dispD, dispD);
        meter.setBounds (x0 + (w - 200) / 2, y0 + 12 + dispD + 6, 200, 8);
        hold.setBounds (x0 + (w - 90) / 2, y0 + h - 30, 90, 24);
        if (classic)
        {
            leftArea = { x0 + 16, y0, 380, h };
            vibArea = { x0 + w - 16 - 330, y0, 330, h };
            kRetune->setBounds (x0 + 30, y0 + 34, 150, 140);
            kNatural->setBounds (x0 + 210, y0 + 34, 150, 140);
            kTrans->setBounds (x0 + 24, y0 + 184, 110, 104);
            kFlex->setBounds (x0 + 144, y0 + 184, 110, 104);
            kFlow->setBounds (x0 + 264, y0 + 184, 110, 104);
            vibShape.setBounds (vibArea.getX() + (vibArea.getWidth() - 150) / 2, y0 + 32, 150, 24);
            kRate->setBounds (vibArea.getX() + 10, y0 + 66, 150, 110);
            kDelay->setBounds (vibArea.getX() + 170, y0 + 66, 150, 110);
            kVar->setBounds (vibArea.getX() + 10, y0 + 180, 150, 110);
            kOnset->setBounds (vibArea.getX() + 170, y0 + 180, 150, 110);
            for (auto* c : std::initializer_list<juce::Component*> { kRate, kDelay, kVar, kOnset, &vibShape }) c->setVisible (true);
        }
        else
        {
            for (auto* c : std::initializer_list<juce::Component*> { kRate, kDelay, kVar, kOnset, &vibShape }) c->setVisible (false);
            kRetune->setBounds (x0 + 30, y0 + 40, 180, 170);
            kTrans->setBounds (x0 + 210, y0 + 170, 100, 110);
            kFlex->setBounds (x0 + 300, y0 + 70, 120, 120);
            kFlow->setBounds (x0 + w - 300 - 120, y0 + 70, 120, 120);
            kNatural->setBounds (x0 + w - 30 - 180, y0 + 40, 180, 170);
        }
        bg = {};
    }
    void layoutLower()
    {
        if (lowerArea.isEmpty()) return;
        const bool adv = getParam (proc, "advanced") > 0.5f;
        scope.setVisible (! adv);
        scope.setBounds (lowerArea.reduced (14, 0).withTrimmedTop (24).withTrimmedBottom (12));
        for (auto& k : fxRow1) k->setVisible (adv);
        for (auto& k : fxRow2) k->setVisible (adv);
        for (auto* c : std::initializer_list<juce::Component*> { &micModel, &eqPreset, &comp, &dlyTime, &dlyFilt, &restore, &polarity, &throwB, &stereoB })
            c->setVisible (adv);
        if (adv)
        {
            const int x0 = lowerArea.getX() + 10, y1 = lowerArea.getY() + 22, y2 = lowerArea.getY() + 108;
            // row 1: mic model + 14 knobs + comp
            micModel.setBounds (x0 + 4, y1 + 20, 118, 22);
            const int kw = 62;
            int x = x0 + 128;
            for (size_t i = 0; i < fxRow1.size(); ++i) { fxRow1[i]->setBounds (x, y1, kw, 78); x += kw; }
            comp.setBounds (x + 4, y1 + 20, 70, 22);
            eqPreset.setBounds (x0 + 4, y1 + 50, 118, 22);
            // row 2: delay + reverb + vibrato amounts
            dlyTime.setBounds (x0 + 4, y2 + 8, 80, 22);
            dlyFilt.setBounds (x0 + 4, y2 + 34, 80, 22);
            throwB.setBounds (x0 + 90, y2 + 8, 70, 22);
            stereoB.setBounds (x0 + 90, y2 + 34, 70, 22);
            x = x0 + 166;
            for (size_t i = 0; i < fxRow2.size(); ++i) { fxRow2[i]->setBounds (x, y2 - 6, kw, 64); x += kw + (i == 2 || i == 7 ? 10 : 0); }
            restore.setBounds (x + 6, y2 + 8, 84, 22);
            polarity.setBounds (x + 6, y2 + 34, 84, 22);
        }
        bg = {};
    }
    void stepPreset (int d)
    {
        const int n = (int) proc.def.presets.size();
        const int cur = juce::jmax (0, presets.getSelectedId() - 1);
        proc.loadPreset ((cur + d + n) % n);
        presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    }
    void toggleLearn()
    {
        if (api == nullptr) return;
        if (! learning) { api->startLearn(); learning = true; learn.getProperties().set ("hot", true); showStatus ("Listening - play the vocal, then click LEARN KEY again"); }
        else
        {
            api->stopLearn(); learning = false; learn.getProperties().set ("hot", false);
            TuneDisplay d; api->getDisplay (d);
            if (d.learnReady)
            {
                setParam (proc, "key", (float) d.learnKey); setParam (proc, "scale", (float) d.learnScale);
                showStatus (juce::String ("Key found: ") + kNotes[d.learnKey] + " " + kScaleNames[d.learnScale] + "  (" + juce::String (juce::roundToInt (d.learnConfidence * 100)) + "% match)");
            }
            else showStatus ("Didn't hear enough notes - play a bit more of the vocal and try again");
        }
        learn.repaint();
    }
    void showStatus (const juce::String& s) { status = s; statusAlpha = 6.0f; repaint (footer); }
    void timerCallback() override
    {
        ++frame;
        const int sk = juce::jlimit (0, 2, juce::roundToInt (getParam (proc, "skin")));
        if (sk != gSkin) { gSkin = sk; T = makeTheme (sk); lnf.refresh(); bg = {}; repaintAll (this); }
        const bool cls = getParam (proc, "view") > 0.5f, adv = getParam (proc, "advanced") > 0.5f;
        if (cls != shownClassic) { shownClassic = cls; layoutMain(); repaint(); }
        if (adv != shownAdv) { shownAdv = adv; layoutLower(); repaint(); }
        if (api)
        {
            api->getDisplay (dispNow);
            display.set (dispNow, getParam (proc, "hold") > 0.5f, getParam (proc, "detune"));
            meter.set (dispNow.voiced ? dispNow.correction : 0.0f);
            if (! adv) scope.set (dispNow);
            keys.set (dispNow.voiced ? juce::roundToInt (dispNow.inNote) : -1, dispNow.target, juce::roundToInt (getParam (proc, "key")), juce::roundToInt (getParam (proc, "scale")));
            if (learning) learn.setButtonText ("LISTENING " + juce::String (dispNow.learnSeconds, 1) + "s");
            else learn.setButtonText ("LEARN KEY");
        }
        if (statusAlpha > 0) { statusAlpha -= 1.0f / 30.0f; if (statusAlpha <= 0) status.clear(); }
        if (presets.getSelectedId() != proc.getCurrentProgram() + 1) presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
        repaint (infoArea.expanded (4)); repaint (footer); repaint (juce::Rectangle<int> (kW - 330, 14, 170, 30));
    }
    static void repaintAll (juce::Component* c) { c->repaint(); for (auto* ch : c->getChildren()) repaintAll (ch); }

    SuiteProcessor& proc;
    LuxeLnF& lnf;
    TuneApi* api;
    PitchDisplay display;
    CorrMeter meter;
    Scope scope;
    Keys keys;
    ChoiceBox inputType, key, scale, vibShape, skin, micModel, eqPreset, comp, dlyTime, dlyFilt;
    Seg liveSeg, viewSeg;
    ToggleBtn formant, hold, bypass, advanced, restore, polarity, throwB, stereoB;
    juce::ComboBox presets;
    juce::TextButton prevP { "<" }, nextP { ">" }, learn { "LEARN KEY" };
    std::vector<std::unique_ptr<Knob>> strip, mainK, vibK, fxRow1, fxRow2;
    Knob *kTracking = nullptr, *kTranspose = nullptr, *kDetune = nullptr, *kMix = nullptr, *kRetune = nullptr, *kNatural = nullptr,
         *kTrans = nullptr, *kFlex = nullptr, *kFlow = nullptr, *kRate = nullptr, *kDelay = nullptr, *kVar = nullptr, *kOnset = nullptr;
    juce::Rectangle<int> stripArea, mainArea, lowerArea, infoArea, leftArea, vibArea, footer;
    juce::Image bg;
    TuneDisplay dispNow;
    juce::String status;
    float statusAlpha = 0;
    bool learning = false, shownClassic = true, shownAdv = false;
    int frame = 0;
};

//==============================================================================
class LuxeEditor : public juce::AudioProcessorEditor
{
public:
    explicit LuxeEditor (SuiteProcessor& p) : juce::AudioProcessorEditor (&p)
    {
        gSkin = juce::jlimit (0, 2, juce::roundToInt (getParam (p, "skin")));
        T = makeTheme (gSkin);
        lnf.refresh();
        setLookAndFeel (&lnf);
        content = std::make_unique<Content> (p, lnf);
        addAndMakeVisible (*content);
        tooltips.setLookAndFeel (&lnf);
        setResizable (true, true);
        setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / (double) kH);
        setSize (kW, kH);
    }
    ~LuxeEditor() override { content = nullptr; tooltips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override { g.fillAll (T.bgBot); }
    void resized() override
    {
        const float s = (float) getWidth() / (float) kW;
        content->setTransform (juce::AffineTransform::scale (s));
        content->setBounds (0, 0, kW, kH);
    }
private:
    LuxeLnF lnf;
    std::unique_ptr<Content> content;
    juce::TooltipWindow tooltips { this, 600 };
};
} // namespace

juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor& p) { return new LuxeEditor (p); }

// settings that belong to the song / the singer / the user's layout: presets leave them alone
bool suitePresetKeeps (const std::string& id)
{
    static const char* keep[] = { "key", "scale", "inputtype", "tracking", "livemode", "detune", "skin", "view", "advanced", "bypass", "hold" };
    for (auto* k : keep) if (id == k) return true;
    return id.rfind ("note", 0) == 0;   // note0..note11 (removed / bypassed keyboard notes)
}
} // namespace suite
