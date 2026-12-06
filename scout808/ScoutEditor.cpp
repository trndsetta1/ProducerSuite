// 808 SCOUT v3 - "Black & Gold" editor, laid out around the 808 Finder workflow:
//   header      LOAD + file name | logo | presets, REROLL, ORIGINAL
//   info bar    key (+ lock), tempo (source, /2, x2), length, notes, to check, genre, undo
//   note roll   piano keys, chord names, big waveform, gold 808 notes you can edit
//   808 ideas   six different 808 melodies for the song + NEW IDEAS
//   panels      DETECT | QUANTIZE + 808 RANGE | OCTAVE + NOTE NAMES | DRAG MIDI
//   sound strip 808 SOUND | MIX + REROLL
// Plugged in through SuiteProcessor::createEditor() when SUITE_CUSTOM_EDITOR is defined.
#include "juce/SuiteProcessor.h"
#include "ScoutApi.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1180, kH = 884;
const juce::Colour kGold (0xfff0c766), kGoldDim (0xff9b8a62), kGoldDark (0xff6f6448), kInk (0xfff4ead2),
                   kPanelTop (0xff1c1a1f), kPanelBot (0xff121114), kEdge (0xff2b2620), kWell (0xff0b0a0d),
                   kCheck (0xffffa53a);
const double kSnap[5] = { 0.0, 0.25, 0.5, 1.0, 1.0 };   // editing snap per QUANTIZE setting (BAR edits on beats)

juce::Font uiFont (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font logoFont (float h) { return juce::Font (juce::FontOptions ("Impact", h, juce::Font::plain)); }

juce::String noteName (int midi, int convention)
{
    static const char* nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int oct = (int) std::floor (midi / 12.0) - (convention == 0 ? 0 : convention == 1 ? 1 : 2);
    return juce::String (nn[((midi % 12) + 12) % 12]) + juce::String (oct);
}

juce::ColourGradient goldGradient (juce::Rectangle<float> r, bool vertical = false)
{
    juce::ColourGradient cg (juce::Colour (0xfffff3c4), r.getX(), r.getY(),
                             juce::Colour (0xffa8731c), vertical ? r.getX() : r.getRight(), r.getBottom(), false);
    cg.addColour (0.25, juce::Colour (0xffe5b84f));
    cg.addColour (0.50, juce::Colour (0xff8a5a12));
    cg.addColour (0.72, juce::Colour (0xfff6d77c));
    return cg;
}

void plate (juce::Graphics& g, juce::Rectangle<float> r, float rad)
{
    juce::Path p; p.addRoundedRectangle (r, rad);
    juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 22, { 0, 12 }).drawForPath (g, p);
    g.setGradientFill (juce::ColourGradient (kPanelTop, 0, r.getY(), kPanelBot, 0, r.getBottom(), false));
    g.fillPath (p);
    g.setColour (kEdge); g.strokePath (p, juce::PathStrokeType (1.0f));
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + rad, r.getRight() - rad);
}

void plateTitle (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t)
{
    g.setColour (juce::Colour (0xffc9a659));
    g.setFont (uiFont (10.5f));
    juce::String spaced; for (int i = 0; i < t.length(); ++i) spaced << juce::String::charToString (t[i]) << " ";
    g.drawText (spaced.trimEnd(), (int) r.getX() + 14, (int) r.getY() + 9, (int) r.getWidth() - 28, 14, juce::Justification::centredLeft);
}

float getParam (SuiteProcessor& p, const juce::String& id)
{
    if (auto* v = p.apvts.getRawParameterValue (id)) return v->load();
    return 0.0f;
}
void setParam (SuiteProcessor& p, const juce::String& id, float plain)
{
    if (auto* prm = p.apvts.getParameter (id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
        prm->endChangeGesture();
    }
}

//==============================================================================
class GoldLnF : public juce::LookAndFeel_V4
{
public:
    GoldLnF()
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff141216));
        setColour (juce::PopupMenu::textColourId, kInk);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, kGold.withAlpha (0.85f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xff2a1a02));
        setColour (juce::ComboBox::textColourId, kInk);
        setColour (juce::Label::textColourId, kInk);
        setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xff141216));
        setColour (juce::BubbleComponent::outlineColourId, kGold);
        setColour (juce::TooltipWindow::textColourId, kInk);
        setColour (juce::TextEditor::backgroundColourId, kWell);
        setColour (juce::TextEditor::textColourId, kInk);
        setColour (juce::TextEditor::highlightColourId, kGold.withAlpha (0.4f));
        setColour (juce::TextEditor::outlineColourId, kGold);
        setColour (juce::TextEditor::focusedOutlineColourId, kGold);
        setColour (juce::CaretComponent::caretColourId, kGold);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float a0, float a1, juce::Slider& s) override
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto c = r.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const bool hot = s.isMouseOverOrDragging();

        juce::Path track; track.addCentredArc (c.x, c.y, R - 2, R - 2, 0, a0, a1, true);
        g.setColour (kGold.withAlpha (0.10f)); g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (pos > 0.002f)
        {
            juce::Path val; val.addCentredArc (c.x, c.y, R - 2, R - 2, 0, a0, ang, true);
            g.setColour (kGold.withAlpha (hot ? 0.35f : 0.22f)); g.strokePath (val, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (kGold); g.strokePath (val, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const float bodyR = R - 7.0f;
        juce::Path body; body.addEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2);
        juce::DropShadow (juce::Colours::black.withAlpha (0.85f), 9, { 0, 5 }).drawForPath (g, body);
        g.setColour (juce::Colour (0xff141216)); g.fillPath (body);
        for (int i = 0; i < 48; ++i)
        {
            const float t = juce::MathConstants<float>::twoPi * (float) i / 48.0f;
            g.setColour ((i % 2) ? juce::Colour (0xff26232a) : juce::Colour (0xff0a090c));
            g.drawLine (c.x + std::sin (t) * bodyR * 0.72f, c.y - std::cos (t) * bodyR * 0.72f,
                        c.x + std::sin (t) * bodyR, c.y - std::cos (t) * bodyR, 1.5f);
        }
        g.setColour (juce::Colour (0xff3a3226)); g.drawEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2, 1.4f);
        const float faceR = bodyR * 0.68f;
        juce::ColourGradient fg (juce::Colour (0xfffff3c4), c.x - faceR * 0.35f, c.y - faceR * 0.45f,
                                 juce::Colour (0xff7a4e0e), c.x + faceR, c.y + faceR, true);
        fg.addColour (0.45, juce::Colour (0xffd9a23c));
        g.setGradientFill (fg);
        g.fillEllipse (c.x - faceR, c.y - faceR, faceR * 2, faceR * 2);
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawEllipse (c.x - faceR, c.y - faceR, faceR * 2, faceR * 2, 1.0f);
        const juce::Point<float> d (std::sin (ang), -std::cos (ang));
        auto p0 = c + d * (bodyR * 0.28f), p1 = c + d * (bodyR * 0.95f);
        g.setColour (kGold.withAlpha (0.4f)); g.drawLine ({ p0, p1 }, 5.0f);
        g.setColour (juce::Colour (0xfffff3c4)); g.drawLine ({ p0, p1 }, 2.6f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.5f, 2.0f);
        if (down) r.translate (0, 1.0f);
        const bool hot = (bool) b.getProperties()["hot"] || b.getToggleState();
        const float rad = juce::jmin (9.0f, r.getHeight() * 0.3f);
        juce::Path outer; outer.addRoundedRectangle (r, rad);
        if (! down) juce::DropShadow (juce::Colours::black.withAlpha (0.75f), 10, { 0, 5 }).drawForPath (g, outer);
        g.setGradientFill (goldGradient (r));
        g.fillPath (outer);
        auto in = r.reduced (1.8f);
        juce::Path inner; inner.addRoundedRectangle (in, rad - 1.5f);
        if (hot)
        {
            juce::ColourGradient hg (juce::Colour (0xffffe7a0), 0, in.getY(), juce::Colour (0xffa16d14), 0, in.getBottom(), false);
            hg.addColour (0.55, juce::Colour (0xffd9a23c));
            g.setGradientFill (hg);
        }
        else
            g.setGradientFill (juce::ColourGradient (juce::Colour (over ? 0xff36312a : 0xff2a2620), 0, in.getY(),
                                                     juce::Colour (0xff111013), 0, in.getBottom(), false));
        g.fillPath (inner);
        g.setColour (juce::Colours::white.withAlpha (hot ? 0.6f : 0.12f));
        g.drawHorizontalLine ((int) in.getY() + 1, in.getX() + rad, in.getRight() - rad);
        if (! b.isEnabled()) { g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillPath (outer); }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        const bool hot = (bool) b.getProperties()["hot"] || b.getToggleState();
        g.setColour (hot ? juce::Colour (0xff2a1a02) : kInk);
        const float fh = juce::jmin (12.5f, (float) b.getHeight() * 0.42f);
        g.setFont (uiFont (fh));
        auto r = b.getLocalBounds();
        if (down) r.translate (0, 1);
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
        const bool big = (bool) box.getProperties()["gold"];
        if (big)
        {
            juce::Path o; o.addRoundedRectangle (r.reduced (1, 2), 9.0f);
            juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 10, { 0, 5 }).drawForPath (g, o);
            g.setGradientFill (goldGradient (r)); g.fillPath (o);
            juce::Path in; in.addRoundedRectangle (r.reduced (3, 4), 7.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2620), 0, 0, juce::Colour (0xff111013), 0, (float) h, false));
            g.fillPath (in);
        }
        else
        {
            juce::Path in; in.addRoundedRectangle (r, 7.0f);
            g.setColour (kWell); g.fillPath (in);
            g.setColour (juce::Colours::black); g.strokePath (in, juce::PathStrokeType (2.0f));
            g.setColour (juce::Colour (0xff3a3226)); g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
        }
        juce::Path arrow;
        const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 5, ay - 3, ax + 5, ay - 3, ax, ay + 4);
        g.setColour (kGold); g.fillPath (arrow);
    }
    juce::Font getComboBoxFont (juce::ComboBox& b) override { return uiFont ((bool) b.getProperties()["gold"] ? 13.0f : 12.0f); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }
    juce::Font getPopupMenuFont() override { return uiFont (13.0f, false); }
    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (juce::Colour (0xff141216));
        g.setColour (kGold.withAlpha (0.6f)); g.drawRect (0, 0, w, h, 1);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        auto sw = r.removeFromLeft (42.0f).withSizeKeepingCentre (40.0f, 20.0f);
        const bool on = b.getToggleState();
        if (on)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a5a12), sw.getX(), 0, kGold, sw.getRight(), 0, false));
            juce::Path gl; gl.addRoundedRectangle (sw, 10.0f);
            juce::DropShadow (kGold.withAlpha (0.45f), 8, {}).drawForPath (g, gl);
        }
        else g.setColour (kWell);
        g.fillRoundedRectangle (sw, 10.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawRoundedRectangle (sw, 10.0f, 1.4f);
        auto knob = juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ on ? sw.getRight() - 10.0f : sw.getX() + 10.0f, sw.getCentreY() });
        g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xff3a3740) : juce::Colour (0xfffff3c4), knob.getX(), knob.getY(),
                                                 on ? juce::Colour (0xff0b0a0d) : juce::Colour (0xff8a5a12), knob.getRight(), knob.getBottom(), false));
        g.fillEllipse (knob);
        g.setColour (over ? kInk : kGoldDim);
        g.setFont (uiFont (10.0f));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (6.0f), juce::Justification::centredLeft);
    }
};

//==============================================================================
// Shared little pieces

// A knob with its value, name and an optional hint underneath.
class KnobCell : public juce::Component
{
public:
    KnobCell (SuiteProcessor& p, const juce::String& id, const juce::String& title, const juce::String& hint = {})
        : label (title), sub (hint)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setPopupDisplayEnabled (true, true, nullptr);
        addAndMakeVisible (slider);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, slider);
        const int idx = paramIndex (p.def, id.toStdString());
        if (idx >= 0) slider.setDoubleClickReturnValue (true, (double) p.def.params[(size_t) idx].def);
        slider.onValueChange = [this] { repaint(); };
    }
    void resized() override
    {
        const int k = juce::jmin (getWidth() - 10, getHeight() - (sub.isEmpty() ? 30 : 42));
        slider.setBounds ((getWidth() - k) / 2, 0, k, k);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        r.removeFromTop (slider.getBottom());
        g.setColour (kInk); g.setFont (uiFont (11.5f));
        g.drawText (slider.getTextFromValue (slider.getValue()), r.removeFromTop (15), juce::Justification::centred);
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        g.drawText (label, r.removeFromTop (13), juce::Justification::centred);
        if (sub.isNotEmpty())
        {
            g.setColour (kGoldDark); g.setFont (uiFont (8.5f, false));
            g.drawText (sub, r.removeFromTop (12), juce::Justification::centred);
        }
    }
    juce::Slider slider;
private:
    juce::String label, sub;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class BoxCell : public juce::Component
{
public:
    BoxCell (SuiteProcessor& p, const juce::String& id, const juce::String& title) : label (title)
    {
        const int idx = paramIndex (p.def, id.toStdString());
        if (idx >= 0) { int k = 1; for (auto& c : p.def.params[(size_t) idx].choices) box.addItem (juce::String (c), k++); }
        addAndMakeVisible (box);
        att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, id, box);
    }
    void resized() override { box.setBounds (getLocalBounds().withTrimmedTop (15)); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        g.drawText (label, getLocalBounds().removeFromTop (13), juce::Justification::centredLeft);
    }
    juce::ComboBox box;
private:
    juce::String label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// A row of buttons bound to a choice parameter (QUANTIZE, EXPORT).
class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (SuiteProcessor& p, const juce::String& id, juce::StringArray names) : labels (std::move (names))
    {
        if (auto* prm = p.apvts.getParameter (id))
        {
            att = std::make_unique<juce::ParameterAttachment> (*prm, [this] (float v) { sel = juce::roundToInt (v); repaint(); });
            att->sendInitialUpdate();
        }
    }
    void paint (juce::Graphics& g) override
    {
        const int n = labels.size(); if (n == 0) return;
        const float w = (float) getWidth() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            auto r = juce::Rectangle<float> (w * (float) i, 0, w, (float) getHeight()).reduced (2.0f, 1.0f);
            const bool on = i == sel;
            juce::Path pth; pth.addRoundedRectangle (r, 6.0f);
            if (on)
            {
                juce::DropShadow (kGold.withAlpha (0.35f), 8, {}).drawForPath (g, pth);
                juce::ColourGradient hg (juce::Colour (0xffffe7a0), 0, r.getY(), juce::Colour (0xffa16d14), 0, r.getBottom(), false);
                hg.addColour (0.55, juce::Colour (0xffd9a23c));
                g.setGradientFill (hg); g.fillPath (pth);
            }
            else
            {
                g.setGradientFill (juce::ColourGradient (juce::Colour (i == hover ? 0xff36312a : 0xff26231f), 0, r.getY(), juce::Colour (0xff111013), 0, r.getBottom(), false));
                g.fillPath (pth);
                g.setColour (juce::Colour (0xff4a4031)); g.strokePath (pth, juce::PathStrokeType (1.0f));
            }
            g.setColour (on ? juce::Colour (0xff2a1a02) : kInk);
            g.setFont (uiFont (juce::jmin (11.5f, (float) getHeight() * 0.42f)));
            g.drawText (labels[i], r, juce::Justification::centred);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = indexAt (e.x); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int i = indexAt (e.x);
        if (att != nullptr && i >= 0 && e.mouseWasClicked()) att->setValueAsCompleteGesture ((float) i);
    }
private:
    int indexAt (int x) const { const int n = labels.size(); return n == 0 ? -1 : juce::jlimit (0, n - 1, x * n / juce::jmax (1, getWidth())); }
    juce::StringArray labels;
    int sel = 0, hover = -1;
    std::unique_ptr<juce::ParameterAttachment> att;
};

// "<  value  >" box bound to an int / choice parameter. Click the middle for a list.
class Stepper : public juce::Component, public juce::SettableTooltipClient
{
public:
    Stepper (SuiteProcessor& p, const juce::String& id, int minV, int maxV, std::function<juce::String (int)> fmt, bool plusMinus = false)
        : lo (minV), hi (maxV), format (std::move (fmt)), pm (plusMinus)
    {
        if (auto* prm = p.apvts.getParameter (id))
        {
            att = std::make_unique<juce::ParameterAttachment> (*prm, [this] (float v) { value = juce::roundToInt (v); repaint(); });
            att->sendInitialUpdate();
        }
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        if (pm)
        {
            const float bw = r.getHeight();
            for (int side = 0; side < 2; ++side)
            {
                auto b = side == 0 ? r.withWidth (bw) : r.withLeft (r.getRight() - bw);
                juce::Path o; o.addRoundedRectangle (b.reduced (1.0f), 7.0f);
                juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 8, { 0, 4 }).drawForPath (g, o);
                g.setGradientFill (goldGradient (b)); g.fillPath (o);
                juce::Path in; in.addRoundedRectangle (b.reduced (2.8f), 5.5f);
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2620), 0, b.getY(), juce::Colour (0xff111013), 0, b.getBottom(), false));
                g.fillPath (in);
                g.setColour (kInk); g.setFont (uiFont (18.0f));
                g.drawText (side == 0 ? "-" : "+", b, juce::Justification::centred);
            }
            g.setColour (kInk); g.setFont (uiFont (20.0f));
            g.drawText (format (value), r.reduced (bw, 0), juce::Justification::centred);
            return;
        }
        juce::Path in; in.addRoundedRectangle (r, 7.0f);
        g.setColour (kWell); g.fillPath (in);
        g.setColour (juce::Colour (0xff3a3226)); g.strokePath (in, juce::PathStrokeType (1.0f));
        g.setColour (kGold); g.setFont (uiFont (12.0f));
        g.drawText ("<", r.withWidth (22.0f), juce::Justification::centred);
        g.drawText (">", r.withLeft (r.getRight() - 22.0f), juce::Justification::centred);
        g.setColour (kInk); g.setFont (uiFont (13.0f));
        g.drawText (format (value), r.reduced (22.0f, 0), juce::Justification::centred);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (att == nullptr || ! e.mouseWasClicked()) return;
        const int edge = pm ? getHeight() : 24;
        if (e.x < edge) set (value - 1);
        else if (e.x > getWidth() - edge) set (value + 1);
        else if (! pm)
        {
            juce::PopupMenu m;
            for (int v = lo; v <= hi; ++v) m.addItem (v - lo + 1, format (v), true, v == value);
            juce::Component::SafePointer<Stepper> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMaximumNumColumns (4),
                             [safe] (int r) { if (safe != nullptr && r > 0) safe->set (safe->lo + r - 1); });
        }
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (std::abs (w.deltaY) > 0.01f) set (value + (w.deltaY > 0 ? 1 : -1));
    }
private:
    void set (int v) { v = juce::jlimit (lo, hi, v); if (att != nullptr && v != value) att->setValueAsCompleteGesture ((float) v); }
    int lo, hi, value = 0;
    std::function<juce::String (int)> format;
    bool pm;
    std::unique_ptr<juce::ParameterAttachment> att;
};

//==============================================================================
// Info bar: key, tempo, length, notes, to check, undo.
class InfoBar : public juce::Component
{
public:
    explicit InfoBar (SuiteProcessor& p) : proc (p)
    {
        keyBtn.setTooltip ("Detected key. Click to choose a key yourself.");
        keyBtn.onClick = [this] { keyMenu(); };
        addAndMakeVisible (keyBtn);
        lock.setButtonText ("LOCK");
        lock.setTooltip ("Lock to key: notes lean towards the key unless the sample clearly plays something else");
        lockAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "lock", lock);
        addAndMakeVisible (lock);

        tempo.setEditable (false, true, false);
        tempo.setJustificationType (juce::Justification::centred);
        tempo.setFont (uiFont (15.0f));
        tempo.setColour (juce::Label::textColourId, kInk);
        tempo.setTooltip ("The sample's tempo. Double-click to type it.");
        tempo.onTextChange = [this]
        {
            const float v = tempo.getText().getFloatValue();
            if (v >= 40.0f && v <= 240.0f) { setParam (proc, "temposrc", 2.0f); setParam (proc, "bpm", v); }
        };
        addAndMakeVisible (tempo);
        srcBtn.setTooltip ("Where the tempo comes from. Click to change.");
        srcBtn.onClick = [this] { tempoMenu(); };
        addAndMakeVisible (srcBtn);
        half.setTooltip ("Half the tempo");
        dbl.setTooltip ("Double the tempo");
        half.onClick = [this] { scaleTempo (0.5); };
        dbl.onClick = [this] { scaleTempo (2.0); };
        addAndMakeVisible (half); addAndMakeVisible (dbl);
        genreBtn.setTooltip ("Genre found in the sample (? = a best guess). It sets the style of the 808 ideas. Click to choose.");
        genreBtn.onClick = [this] { genreMenu(); };
        addAndMakeVisible (genreBtn);
        undo.setTooltip ("Undo the last note change (Ctrl+Z)");
        undo.onClick = [this] { if (onUndo) onUndo(); };
        addAndMakeVisible (undo);
    }
    std::function<void()> onUndo;

    void update (const ScoutInfo& i, int notes)
    {
        info = i; noteCount = notes;
        keyBtn.setButtonText (i.hasSample ? juce::String (i.keyName) + (i.keyAuto ? "" : " *") : juce::String ("--"));
        if (! tempo.isBeingEdited()) tempo.setText (juce::String (i.bpm, std::abs (i.bpm - std::round (i.bpm)) < 0.01 ? 0 : 1), juce::dontSendNotification);
        srcBtn.setButtonText (juce::String (i.tempoSource));
        genreBtn.setButtonText (! i.hasSample ? juce::String ("--")
                                : i.styleAuto ? juce::String (i.genre) + (i.genreSure ? "" : "?")
                                              : juce::String (i.style) + " *");
        undo.setEnabled (i.canUndo);
        repaint();
    }
    void resized() override
    {
        const int h = getHeight(), y = 5, bh = h - 10;
        keyBtn.setBounds (50, y, 132, bh);
        lock.setBounds (188, y, 84, bh);
        tempo.setBounds (338, y, 52, bh);
        srcBtn.setBounds (392, y + 2, 58, bh - 4);
        half.setBounds (454, y + 2, 32, bh - 4);
        dbl.setBounds (488, y + 2, 32, bh - 4);
        genreBtn.setBounds (906, y, 146, bh);
        undo.setBounds (getWidth() - 82, y, 72, bh);
    }
    void paint (juce::Graphics& g) override
    {
        auto cap = [&] (const juce::String& t, int x, int w)
        { g.setColour (kGoldDim); g.setFont (uiFont (10.0f)); g.drawText (t, x, 0, w, getHeight(), juce::Justification::centredLeft); };
        auto val = [&] (const juce::String& t, int x, int w, juce::Colour c)
        { g.setColour (c); g.setFont (uiFont (15.0f)); g.drawText (t, x, 0, w, getHeight(), juce::Justification::centredLeft); };
        cap ("KEY", 14, 36);
        cap ("TEMPO", 286, 54);
        const int bars = (int) std::ceil (info.lengthBeats / 4.0 - 0.01);
        cap ("LENGTH", 534, 52);
        val (info.hasSample ? juce::String (bars) + (bars == 1 ? " BAR" : " BARS") : juce::String ("--"), 586, 76, kInk);
        cap ("NOTES", 664, 46);
        val (juce::String (noteCount), 710, 40, kInk);
        cap ("TO CHECK", 754, 64);
        val (juce::String (info.toCheck), 818, 30, info.toCheck > 0 ? kCheck : kInk);
        cap ("GENRE", 856, 48);
    }

private:
    void keyMenu()
    {
        static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        const int keySel = juce::roundToInt (getParam (proc, "key"));
        const bool major = juce::roundToInt (getParam (proc, "scale")) == 1;
        juce::PopupMenu m;
        m.addItem (1, "Auto-detect", true, keySel == 0);
        m.addSeparator();
        juce::PopupMenu maj, mnr;
        for (int k = 0; k < 12; ++k)
        {
            maj.addItem (100 + k, juce::String (names[k]) + " major", true, keySel == k + 1 && major);
            mnr.addItem (200 + k, juce::String (names[k]) + " minor", true, keySel == k + 1 && ! major);
        }
        m.addSubMenu ("Major keys", maj);
        m.addSubMenu ("Minor keys", mnr);
        juce::Component::SafePointer<InfoBar> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&keyBtn), [safe] (int r)
        {
            if (safe == nullptr || r <= 0) return;
            auto& p = safe->proc;
            if (r == 1) { setParam (p, "key", 0.0f); return; }
            setParam (p, "key", (float) (r % 100 + 1));
            setParam (p, "scale", r >= 200 ? 0.0f : 1.0f);
        });
    }
    void genreMenu()
    {
        static const char* styles[6] = { "Trap", "Drill", "Memphis", "R&B", "Boom Bap", "Lo-fi" };
        const int sel = juce::roundToInt (getParam (proc, "groove"));
        juce::PopupMenu m;
        m.addItem (1, "Auto: use the genre found (" + juce::String (info.genre) + (info.genreSure ? "" : ", a guess") + ")", true, sel == 0);
        m.addSeparator();
        for (int k = 0; k < 6; ++k) m.addItem (k + 2, styles[k], true, sel == k + 1);
        juce::Component::SafePointer<InfoBar> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&genreBtn), [safe] (int r)
        {
            if (safe != nullptr && r > 0) setParam (safe->proc, "groove", (float) (r - 1));
        });
    }
    void tempoMenu()
    {
        const int mode = juce::roundToInt (getParam (proc, "temposrc"));
        juce::PopupMenu m;
        m.addItem (1, "Auto: from the file name, the loop length or the beat", true, mode == 0);
        m.addItem (2, "Same as the song", true, mode == 1);
        m.addItem (3, "Set by hand (double-click the number to type)", true, mode == 2);
        juce::Component::SafePointer<InfoBar> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&srcBtn), [safe] (int r)
        {
            if (safe == nullptr || r <= 0) return;
            if (r == 3) setParam (safe->proc, "bpm", (float) juce::jlimit (40.0, 240.0, safe->info.bpm));
            setParam (safe->proc, "temposrc", (float) (r - 1));
        });
    }
    void scaleTempo (double f)
    {
        const double v = juce::jlimit (40.0, 240.0, info.bpm * f);
        setParam (proc, "bpm", (float) v);
        setParam (proc, "temposrc", 2.0f);
    }

    SuiteProcessor& proc;
    ScoutInfo info;
    int noteCount = 0;
    juce::TextButton keyBtn, srcBtn, genreBtn, half { "/2" }, dbl { "x2" }, undo { "UNDO" };
    juce::ToggleButton lock;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lockAtt;
    juce::Label tempo;
};

//==============================================================================
// The note roll: piano keys, chord names, waveform and the 808 notes.
class Roll : public juce::Component
{
public:
    Roll (SuiteProcessor& p, ScoutApi* a) : proc (p), api (a) { setWantsKeyboardFocus (true); }
    std::function<void (const juce::String&)> onStatus;

    void refresh (const std::vector<ScoutNote>& n, const std::vector<ScoutChord>& c, const ScoutInfo& i)
    {
        if (drag == Drag::none) notes = n;
        chords = c; info = i;
        int slices = 0; peaks.clear();
        proc.getEngine().getWaveOverview (peaks, slices);
        // view: whole sample (or all notes), in bars
        double end = info.lengthBeats;
        for (auto& x : notes) end = juce::jmax (end, x.start + x.len);
        viewLen = juce::jmax (4.0, std::ceil (end / 4.0 - 0.01) * 4.0);
        // rows: the 808 range (+ octave) and every note, at least an octave and a bit
        const int oct = juce::roundToInt (getParam (proc, "octave"));
        int lo = juce::roundToInt (getParam (proc, "rangelo")) + 12 * oct, hi = juce::jmax (lo, juce::roundToInt (getParam (proc, "rangehi")) + 12 * oct);
        for (auto& x : notes) { lo = juce::jmin (lo, x.pitch); hi = juce::jmax (hi, x.pitch); }
        lo -= 1; hi += 1;
        while (hi - lo + 1 < 16) { --lo; if (hi - lo + 1 < 16) ++hi; }
        if (drag == Drag::none) { rowLo = lo; rowHi = hi; }
        convention = juce::roundToInt (getParam (proc, "notenames"));
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto full = getLocalBounds().toFloat();
        plate (g, full.reduced (1.0f), 16.0f);
        auto grid = gridArea();
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (grid.expanded (3.0f).withLeft (keysArea().getX() - 3.0f).withTop (chordArea().getY() - 3.0f), 6.0f);

        if (! info.hasSample || (info.analysing && notes.empty()))
        {
            auto r = grid.withLeft (keysArea().getX());
            if (info.analysing)
            {
                const int dots = (int) (juce::Time::getMillisecondCounter() / 300) % 4;
                g.setColour (kGold); g.setFont (uiFont (17.0f));
                g.drawText ("ANALYSING" + juce::String::repeatedString (".", dots), r, juce::Justification::centred);
                g.setColour (kGoldDim); g.setFont (uiFont (11.5f, false));
                g.drawText ("finding the key, tempo, genre, chords and bass notes", r.translated (0, 26), juce::Justification::centred);
                return;
            }
            juce::Path dash; dash.addRoundedRectangle (r.reduced (24.0f), 14.0f);
            juce::Path dashed; const float pat[] = { 8.0f, 6.0f };
            juce::PathStrokeType (1.5f).createDashedStroke (dashed, dash, pat, 2);
            g.setColour (kGold.withAlpha (0.45f)); g.fillPath (dashed);
            g.setColour (kInk); g.setFont (uiFont (18.0f));
            g.drawText (juce::String (proc.def.dropHint), r, juce::Justification::centred);
            g.setColour (kGoldDim); g.setFont (uiFont (11.5f, false));
            g.drawText ("808 Scout finds the key, tempo, genre, chords and bass notes, then writes 808 melodies that fit", r.translated (0, 26), juce::Justification::centred);
            return;
        }

        const float rowH = rowHeight();
        // piano keys + lanes
        auto keys = keysArea();
        for (int m = rowLo; m <= rowHi; ++m)
        {
            const int pc = ((m % 12) + 12) % 12;
            const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
            const float y = grid.getBottom() - (float) (m - rowLo + 1) * rowH;
            g.setColour (kGold.withAlpha (black ? 0.015f : 0.04f));
            g.fillRect (grid.getX(), y, grid.getWidth(), rowH - 1.0f);
            auto k = juce::Rectangle<float> (keys.getX(), y, keys.getWidth(), rowH - 1.0f);
            if (black) g.setColour (juce::Colour (0xff0b0a0d));
            else g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3122), k.getX(), 0, juce::Colour (0xff1f1b14), k.getRight(), 0, false));
            g.fillRect (k);
            g.setColour (kGold.withAlpha (0.25f)); g.drawHorizontalLine ((int) (y + rowH - 1.0f), k.getX(), k.getRight());
            g.setColour (black ? kGoldDim : kGold);
            g.setFont (uiFont (juce::jlimit (7.5f, 10.5f, rowH * 0.62f)));
            g.drawText (noteName (m, convention), k.reduced (4.0f, 0), juce::Justification::centredRight);
        }
        // beat / bar lines + bar numbers
        const float ppb = grid.getWidth() / (float) viewLen;
        const int barStep = viewLen > 64 ? 4 : viewLen > 32 ? 2 : 1;
        for (int b = 0; b <= (int) viewLen; ++b)
        {
            const float x = grid.getX() + (float) b * ppb;
            const bool bar = b % 4 == 0;
            g.setColour (kGold.withAlpha (bar ? 0.20f : 0.06f));
            g.drawVerticalLine ((int) x, grid.getY(), grid.getBottom());
            if (bar && (b / 4) % barStep == 0 && b < (int) viewLen)
            {
                g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
                g.drawText (juce::String (b / 4 + 1), juce::Rectangle<float> (x + 3, grid.getBottom() + 2, 40, 14), juce::Justification::centredLeft);
            }
        }
        // waveform: big and dark gold, behind the notes
        if (! peaks.empty() && info.lengthBeats > 0)
        {
            const float wEnd = grid.getX() + (float) (info.lengthBeats / viewLen) * grid.getWidth();
            juce::Path w; const float cy = grid.getCentreY(), hh = grid.getHeight() * 0.46f;
            const int n = (int) peaks.size();
            w.startNewSubPath (grid.getX(), cy);
            for (int i = 0; i < n; ++i) w.lineTo (grid.getX() + (wEnd - grid.getX()) * (float) i / (float) (n - 1), cy - juce::jmin (1.0f, peaks[(size_t) i]) * hh);
            for (int i = n - 1; i >= 0; --i) w.lineTo (grid.getX() + (wEnd - grid.getX()) * (float) i / (float) (n - 1), cy + juce::jmin (1.0f, peaks[(size_t) i]) * hh);
            w.closeSubPath();
            juce::ColourGradient wg (juce::Colour (0xff6f4a10).withAlpha (0.6f), 0, cy - hh, juce::Colour (0xff6f4a10).withAlpha (0.6f), 0, cy + hh, false);
            wg.addColour (0.5, kGold.withAlpha (0.42f));
            g.setGradientFill (wg); g.fillPath (w);
            g.setColour (kGold.withAlpha (0.22f)); g.strokePath (w, juce::PathStrokeType (0.8f));
        }
        // chord names
        auto ca = chordArea();
        for (auto& c : chords)
        {
            const float x = grid.getX() + (float) (c.start / viewLen) * grid.getWidth();
            const float x2 = grid.getX() + (float) (c.end / viewLen) * grid.getWidth();
            g.setColour (kGold); g.fillRect (x, ca.getY() + 2, 2.0f, ca.getHeight() - 2);
            g.setColour (kGold.withAlpha (0.18f)); g.drawVerticalLine ((int) x, grid.getY(), grid.getBottom());
            if (x2 - x > 18)
            {
                g.setColour (kInk); g.setFont (uiFont (12.0f));
                g.drawText (juce::String (c.name), juce::Rectangle<float> (x + 6, ca.getY(), juce::jmax (10.0f, x2 - x - 8), ca.getHeight()), juce::Justification::centredLeft, true);
            }
        }
        // the 808 notes
        for (size_t i = 0; i < notes.size(); ++i)
        {
            const auto& n = notes[i];
            auto nr = noteRect (n);
            if (nr.getRight() < grid.getX() || nr.getX() > grid.getRight()) continue;
            const bool sel = (int) i == selected;
            const float rad = juce::jmin (5.0f, nr.getHeight() * 0.35f);
            juce::Path bar; bar.addRoundedRectangle (nr, rad);
            juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 6, { 0, 3 }).drawForPath (g, bar);
            if (sel) juce::DropShadow (kGold.withAlpha (0.8f), 12, {}).drawForPath (g, bar);
            if (n.check)
            {
                g.setColour (juce::Colour (0xff3a2706).withAlpha (0.85f)); g.fillPath (bar);
                juce::Path dashed; const float pat[] = { 5.0f, 3.0f };
                juce::PathStrokeType (1.6f).createDashedStroke (dashed, bar, pat, 2);
                g.setColour (kCheck); g.fillPath (dashed);
            }
            else
            {
                juce::ColourGradient tg (juce::Colour (0xfffff3c4), 0, nr.getY(), juce::Colour (0xffc8923a), 0, nr.getBottom(), false);
                tg.addColour (0.35, juce::Colour (0xffe5b84f));
                tg.addColour (0.75, juce::Colour (0xff8a5a12));
                g.setGradientFill (tg); g.fillPath (bar);
                g.setColour (juce::Colours::white.withAlpha (0.5f));
                g.fillRoundedRectangle (nr.getX() + 2, nr.getY() + 1.2f, juce::jmax (2.0f, nr.getWidth() - 4), nr.getHeight() * 0.26f, nr.getHeight() * 0.13f);
            }
            if (sel) { g.setColour (juce::Colours::white); g.drawRoundedRectangle (nr, rad, 1.4f); }
            if (n.slide) { g.setColour (juce::Colour (0xff2a1a02)); g.fillEllipse (nr.getX() - 3, nr.getCentreY() - 3, 6, 6); }
            if (nr.getWidth() > 26)
            {
                g.setColour (n.check ? kCheck : juce::Colour (0xff2a1a02)); g.setFont (uiFont (juce::jmin (10.5f, nr.getHeight() * 0.75f)));
                g.drawText (noteName (n.pitch, convention), nr.withTrimmedLeft (6).withTrimmedRight (14), juce::Justification::centredLeft, true);
                if (n.check) g.drawText ("?", nr.withTrimmedRight (5), juce::Justification::centredRight);
            }
        }
        // playhead
        if (info.playBeat >= 0)
        {
            const float x = grid.getX() + (float) (info.playBeat / viewLen) * grid.getWidth();
            juce::ColourGradient beam (kGold.withAlpha (0.0f), x - 8, 0, kGold.withAlpha (0.0f), x + 8, 0, false);
            beam.addColour (0.5, kGold.withAlpha (0.35f));
            g.setGradientFill (beam); g.fillRect (x - 8, grid.getY(), 16.0f, grid.getHeight());
            g.setColour (juce::Colour (0xfffff3c4)); g.fillRect (x - 1, grid.getY(), 2.0f, grid.getHeight());
        }
        g.setColour (kGoldDark); g.setFont (uiFont (9.5f, false));
        g.drawText ("DRAG A NOTE UP/DOWN FOR PITCH   |   DRAG ITS MIDDLE OR EDGES FOR TIMING (ALT = NO SNAP)   |   DOUBLE-CLICK TO ADD   |   DEL OR RIGHT-CLICK TO REMOVE   |   CTRL+Z UNDO",
                    juce::Rectangle<float> (keys.getX(), (float) getHeight() - 20.0f, grid.getRight() - keys.getX(), 14), juce::Justification::centred);
    }

    //--------------------------------------------------------------------------
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (api == nullptr || ! info.hasSample) return;
        const int hit = noteAt (e.position);
        if (e.mods.isPopupMenu())
        {
            if (hit >= 0) { api->beginEdit(); api->removeNote (hit); selected = -1; status ("Note removed"); }
            return;
        }
        selected = hit; drag = Drag::none; editStarted = false;
        if (hit < 0) { repaint(); return; }
        const auto r = noteRect (notes[(size_t) hit]);
        const float edge = juce::jmin (7.0f, r.getWidth() * 0.25f);
        drag = e.position.x < r.getX() + edge ? Drag::left : e.position.x > r.getRight() - edge ? Drag::right : Drag::move;
        orig = notes[(size_t) hit];
        downPos = e.position;
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (api == nullptr || drag == Drag::none || selected < 0 || selected >= (int) notes.size()) return;
        if (! editStarted) { if (e.getDistanceFromDragStart() < 3) return; api->beginEdit(); editStarted = true; }
        auto grid = gridArea();
        const double ppb = grid.getWidth() / viewLen;
        const double db = (e.position.x - downPos.x) / ppb;
        const double step = e.mods.isAltDown() ? 0.0 : kSnap[juce::jlimit (0, 4, juce::roundToInt (getParam (proc, "grid")))];
        auto snap = [step] (double v) { return step > 0 ? std::round (v / step) * step : v; };
        auto n = orig;
        if (drag == Drag::move)
        {
            n.pitch = juce::jlimit (0, 127, orig.pitch + juce::roundToInt ((downPos.y - e.position.y) / rowHeight()));
            if (! e.mods.isShiftDown()) n.start = juce::jmax (0.0, snap (orig.start + db));
        }
        else if (drag == Drag::left)
        {
            const double end = orig.start + orig.len;
            n.start = juce::jlimit (0.0, end - 1.0 / 32.0, snap (orig.start + db));
            n.len = end - n.start;
        }
        else
            n.len = juce::jmax (step > 0 ? step : 1.0 / 32.0, snap (orig.start + orig.len + db) - orig.start);
        n.check = false;
        notes[(size_t) selected] = n;
        api->setNote (selected, n);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { drag = Drag::none; }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int hit = noteAt (e.position);
        if (hit < 0) { setMouseCursor (juce::MouseCursor::NormalCursor); return; }
        const auto r = noteRect (notes[(size_t) hit]);
        const float edge = juce::jmin (7.0f, r.getWidth() * 0.25f);
        const bool onEdge = e.position.x < r.getX() + edge || e.position.x > r.getRight() - edge;
        setMouseCursor (onEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (api == nullptr || ! info.hasSample) return;
        const int hit = noteAt (e.position);
        if (hit >= 0) { api->beginEdit(); api->removeNote (hit); selected = -1; status ("Note removed"); return; }
        auto grid = gridArea();
        if (! grid.contains (e.position)) return;
        const double step = kSnap[juce::jlimit (0, 4, juce::roundToInt (getParam (proc, "grid")))];
        double beat = (e.position.x - grid.getX()) / grid.getWidth() * viewLen;
        if (step > 0 && ! e.mods.isAltDown()) beat = std::floor (beat / step) * step;
        ScoutNote n;
        n.start = beat; n.len = juce::jmax (1.0, step);
        n.pitch = juce::jlimit (0, 127, rowLo + (int) std::floor ((grid.getBottom() - e.position.y) / rowHeight()));
        api->beginEdit();
        selected = api->addNote (n);
        status ("Note added: " + noteName (n.pitch, convention));
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (api == nullptr) return false;
        if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && selected >= 0 && selected < (int) notes.size())
        {
            api->beginEdit(); api->removeNote (selected); selected = -1; status ("Note removed"); return true;
        }
        if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z')) { api->undo(); status ("Undone"); return true; }
        return false;
    }

private:
    enum class Drag { none, move, left, right };
    juce::Rectangle<float> keysArea() const { return { 16.0f, 40.0f, 46.0f, (float) getHeight() - 40.0f - 42.0f }; }
    juce::Rectangle<float> chordArea() const { return { 66.0f, 14.0f, (float) getWidth() - 66.0f - 16.0f, 24.0f }; }
    juce::Rectangle<float> gridArea() const { return { 66.0f, 40.0f, (float) getWidth() - 66.0f - 16.0f, (float) getHeight() - 40.0f - 42.0f }; }
    float rowHeight() const { return gridArea().getHeight() / (float) juce::jmax (1, rowHi - rowLo + 1); }
    juce::Rectangle<float> noteRect (const ScoutNote& n) const
    {
        auto grid = gridArea();
        const float rowH = rowHeight();
        const float x = grid.getX() + (float) (n.start / viewLen) * grid.getWidth();
        const float w = juce::jmax (6.0f, (float) (n.len / viewLen) * grid.getWidth() - 2.0f);
        const float y = grid.getBottom() - (float) (n.pitch - rowLo + 1) * rowH;
        return { x + 1.0f, y + 1.0f, w, juce::jmax (4.0f, rowH - 2.0f) };
    }
    int noteAt (juce::Point<float> p) const
    {
        for (int i = (int) notes.size() - 1; i >= 0; --i)
            if (noteRect (notes[(size_t) i]).expanded (1.5f, 1.0f).contains (p)) return i;
        return -1;
    }
    void status (const juce::String& s) { if (onStatus) onStatus (s); }

    SuiteProcessor& proc;
    ScoutApi* api;
    std::vector<ScoutNote> notes;
    std::vector<ScoutChord> chords;
    std::vector<float> peaks;
    ScoutInfo info;
    double viewLen = 16.0;
    int rowLo = 55, rowHi = 74, convention = 0, selected = -1;
    Drag drag = Drag::none;
    bool editStarted = false;
    ScoutNote orig;
    juce::Point<float> downPos;
};

//==============================================================================
// Writes the 808 MIDI (with the tempo) to a file.
bool writeMidiFile (Engine& eng, double bpm, const juce::File& f)
{
    std::vector<MidiNoteOut> notes;
    if (! eng.getMidiExport (notes) || notes.empty()) return false;
    const int tpq = 960;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / juce::jmax (1.0, bpm))), 0.0);
    for (const auto& n : notes)
    {
        const double on = n.startBeat * tpq, off = (n.startBeat + juce::jmax (0.01, n.lengthBeats)) * tpq;
        seq.addEvent (juce::MidiMessage::noteOn (1, juce::jlimit (0, 127, n.pitch), (juce::uint8) juce::jlimit (1, 127, (int) (n.velocity * 127.0f))), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, juce::jlimit (0, 127, n.pitch)), off);
    }
    seq.updateMatchedPairs();
    juce::MidiFile mf; mf.setTicksPerQuarterNote (tpq); mf.addTrack (seq);
    f.deleteFile();
    juce::FileOutputStream out (f);
    if (! out.openedOk() || ! mf.writeTo (out)) return false;
    out.flush();
    return true;
}

// The big "DRAG MIDI" tile: drag it straight into FL Studio's playlist or piano roll.
class DragTile : public juce::Component
{
public:
    std::function<juce::File()> makeFile;
    std::function<void (const juce::String&)> onStatus;
    int noteCount = 0;

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        juce::Path o; o.addRoundedRectangle (r, 10.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.75f), 12, { 0, 6 }).drawForPath (g, o);
        if (hover) juce::DropShadow (kGold.withAlpha (0.4f), 16, {}).drawForPath (g, o);
        g.setGradientFill (goldGradient (r)); g.fillPath (o);
        auto in = r.reduced (2.5f);
        juce::Path ip; ip.addRoundedRectangle (in, 8.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (hover ? 0xff38322a : 0xff2a2620), 0, in.getY(), juce::Colour (0xff111013), 0, in.getBottom(), false));
        g.fillPath (ip);
        // little MIDI-file icon
        auto icon = juce::Rectangle<float> (in.getX() + 18, in.getCentreY() - 17, 26, 34);
        juce::Path doc; doc.addRoundedRectangle (icon, 3.0f);
        g.setColour (kGold); g.strokePath (doc, juce::PathStrokeType (1.8f));
        for (int i = 0; i < 3; ++i) g.fillRect (icon.getX() + 5, icon.getY() + 8 + i * 7.0f, 16.0f - (float) i * 4.0f, 3.0f);
        g.setColour (kInk); g.setFont (uiFont (18.0f));
        g.drawText ("DRAG MIDI", in.withTrimmedLeft (58).withTrimmedBottom (in.getHeight() * 0.42f), juce::Justification::bottomLeft);
        g.setColour (kGold); g.setFont (uiFont (9.5f));
        g.drawText (noteCount > 0 ? juce::String (noteCount) + " NOTES  -  DRAG ME INTO YOUR DAW" : juce::String ("LOAD A SAMPLE FIRST"),
                    in.withTrimmedLeft (58).withTrimmedTop (in.getHeight() * 0.58f), juce::Justification::topLeft);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { started = false; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (started || e.getDistanceFromDragStart() < 6 || ! makeFile) return;
        started = true;
        const auto f = makeFile();
        if (! f.existsAsFile()) { if (onStatus) onStatus ("Load a sample first"); return; }
        juce::DragAndDropContainer::performExternalDragDropOfFiles (juce::StringArray (f.getFullPathName()), false, this);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! started && e.mouseWasClicked() && onStatus) onStatus ("Click and drag this tile into FL Studio (playlist or piano roll)");
    }
private:
    bool hover = false, started = false;
};

//==============================================================================
// Everything is laid out at 1180x884 and scaled as one piece when the window is resized.
class Content : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit Content (SuiteProcessor& p)
        : proc (p), api (dynamic_cast<ScoutApi*> (&p.getEngine())), info (p), roll (p, api),
          exportSeg (p, "style", { "ROOT NOTES", "BASS LINE" }),
          quantSeg (p, "grid", { "OFF", "1/16", "1/8", "1/4", "BAR" }),
          rangeLo (p, "rangelo", 24, 96, [this] (int v) { return noteName (v, convention()); }),
          rangeHi (p, "rangehi", 24, 96, [this] (int v) { return noteName (v, convention()); }),
          octave (p, "octave", -3, 3, [] (int v) { return v > 0 ? "+" + juce::String (v) : juce::String (v); }, true),
          names (p, "notenames", 0, 2, [] (int v) { return v == 0 ? juce::String ("FL  C5") : v == 1 ? juce::String ("STD  C4") : juce::String ("ABL  C3"); })
    {
        addAndMakeVisible (info);
        addAndMakeVisible (roll);
        info.onUndo = [this] { if (api != nullptr) { api->undo(); showStatus ("Undone"); } };
        roll.onStatus = [this] (const juce::String& s) { showStatus (s); };

        load.getProperties().set ("hot", true);
        load.onClick = [this] { chooseFile(); };
        addAndMakeVisible (load);
        fileName.setFont (uiFont (12.0f, false));
        fileName.setColour (juce::Label::textColourId, kInk);
        fileName.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (fileName);

        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        presets.getProperties().set ("gold", true);
        presets.onChange = [this] { proc.loadPreset (presets.getSelectedId() - 1); };
        addAndMakeVisible (presets);

        reroll.getProperties().set ("hot", true);
        reroll.setTooltip ("A new 808 pattern over the detected notes, in the song's style. Press again for another.");
        original.setTooltip ("Go back to the notes 808 Scout detected");
        reroll.onClick   = [this] { proc.getEngine().triggerAction (0); showStatus ("New 808 pattern"); };
        original.onClick = [this] { proc.getEngine().triggerAction (1); showStatus ("Back to the detected notes"); };
        addAndMakeVisible (reroll); addAndMakeVisible (original);

        auto knob = [this] (const char* id, const char* t, const char* hint = "")
        { knobs.push_back (std::make_unique<KnobCell> (proc, id, t, hint)); addAndMakeVisible (*knobs.back()); };
        // 0..2 detect | 3..9 808 sound | 10..11 mix
        knob ("lowpass", "LOW-PASS", "BASS BAND"); knob ("sens", "SENSITIVITY", "MORE CHANGES"); knob ("minlen", "MIN LENGTH", "IGNORE SHORTER");
        knob ("basslvl", "808 LEVEL"); knob ("decay", "DECAY"); knob ("punch", "PUNCH"); knob ("drive", "DRIVE");
        knob ("glide", "GLIDE"); knob ("sub", "SUB LAYER"); knob ("click", "CLICK");
        knob ("samplelvl", "SAMPLE"); knob ("duck", "DUCK");
        // 12..17: 808 FX page
        knob ("attack808", "ATTACK", "FADE IN"); knob ("tone808", "TONE", "DARK / BRIGHT"); knob ("space808", "SPACE", "REVERB");
        knob ("delay808", "DELAY", "SYNCED ECHO"); knob ("chorus808", "CHORUS", "WIDTH"); knob ("phaser808", "PHASER", "SWIRL");
        delay808Time = std::make_unique<BoxCell> (proc, "delaytime808", "DELAY TIME"); addAndMakeVisible (*delay808Time);
        for (auto* b : { &soundTab, &fxTab })
        {
            b->setClickingTogglesState (true); b->setRadioGroupId (808);
            addAndMakeVisible (b);
        }
        soundTab.setToggleState (true, juce::dontSendNotification);
        soundTab.onClick = [this] { setPage (0); };
        fxTab.onClick = [this] { setPage (1); };
        fxTab.setTooltip ("808 effects: Attack, Tone, Space, Delay, Chorus, Phaser");
        type808 = std::make_unique<BoxCell> (proc, "type", "808 TYPE");     addAndMakeVisible (*type808);
        groove  = std::make_unique<BoxCell> (proc, "groove", "STYLE (IDEAS + REROLL)"); addAndMakeVisible (*groove);
        followKick.setButtonText ("FOLLOW KICK");
        followKick.setTooltip ("Rerolls put 808 hits where the sample's kick drum hits");
        followAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "followkick", followKick);
        limiter.setButtonText ("LIMITER");
        limiter.setTooltip ("Keeps the 808 + sample from clipping");
        limitAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "limit", limiter);
        addAndMakeVisible (followKick); addAndMakeVisible (limiter);

        exportSeg.setTooltip ("ROOT NOTES: one 808 note per chord.  BASS LINE: a note for every bass hit.");
        quantSeg.setTooltip ("Snap the notes to the grid (BAR = one note per bar at most)");
        rangeLo.setTooltip ("Lowest note the 808 may use");
        rangeHi.setTooltip ("Highest note the 808 may use");
        octave.setTooltip ("Move every 808 note up or down an octave");
        names.setTooltip ("How notes are named: FL Studio (middle C = C5), standard (C4) or Ableton (C3)");
        for (auto* c : std::initializer_list<juce::Component*> { &exportSeg, &quantSeg, &rangeLo, &rangeHi, &octave, &names }) addAndMakeVisible (c);

        dragTile.makeFile = [this] { return tempMidi(); };
        dragTile.onStatus = [this] (const juce::String& s) { showStatus (s); };
        addAndMakeVisible (dragTile);
        saveMid.onClick = [this] { saveMidi(); };
        saveMid.setTooltip ("Save the 808 MIDI as a .mid file");
        preview.setClickingTogglesState (true);
        preview.setTooltip ("Hear the 808 under your sample without pressing play in your DAW");
        preview.onClick = [this] { if (api != nullptr) api->setPreview (preview.getToggleState()); };
        addAndMakeVisible (saveMid); addAndMakeVisible (preview);

        for (int i = 0; i < 6; ++i)
        {
            auto* b = ideaBtns.add (new juce::TextButton (juce::String (i + 1)));
            b->setTooltip ("Put this 808 idea in the roll (Undo goes back)");
            b->onClick = [this, i] { if (api != nullptr) { api->useIdea (i); showStatus ("808 idea " + juce::String (i + 1) + " - press PREVIEW or play your song to hear it"); } };
            addAndMakeVisible (b);
        }
        newIdeas.getProperties().set ("hot", true);
        newIdeas.setTooltip ("Write six new 808 melodies for this song");
        newIdeas.onClick = [this] { if (api != nullptr) { api->newIdeas(); showStatus ("Six new 808 ideas - click one to try it"); } };
        addAndMakeVisible (newIdeas);

        status.setJustificationType (juce::Justification::centredLeft);
        status.setFont (uiFont (11.0f, false));
        status.setColour (juce::Label::textColourId, kGold);
        addAndMakeVisible (status);

        setSize (kW, kH);
        startTimerHz (30);
    }
    ~Content() override { if (api != nullptr) api->setPreview (false); }

    void paint (juce::Graphics& g) override
    {
        if (bg.isNull())
        {
            bg = juce::Image (juce::Image::ARGB, kW * 2, kH * 2, true);
            juce::Graphics gi (bg);
            gi.addTransform (juce::AffineTransform::scale (2.0f));
            paintStatic (gi);
        }
        g.drawImage (bg, juce::Rectangle<float> (0, 0, (float) kW, (float) kH));
    }

    void paintStatic (juce::Graphics& g)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff17161a), 0, 0, juce::Colour (0xff0a090c), 0, (float) kH, false));
        g.fillAll();
        for (int y = 0; y < kH; y += 4)
            for (int x = (y / 4) % 2 * 4; x < kW; x += 8)
            {
                g.setColour (juce::Colours::white.withAlpha (0.018f)); g.fillRect (x, y, 4, 2);
                g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRect (x, y + 2, 4, 2);
            }
        g.setColour (kEdge); g.drawHorizontalLine (70, 0, (float) kW);
        g.setColour (kGold.withAlpha (0.08f)); g.drawHorizontalLine (71, 0, (float) kW);

        // SAMPLE label + file well
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        g.drawText ("S A M P L E", 20, 6, 120, 12, juce::Justification::centredLeft);
        g.setColour (kWell); g.fillRoundedRectangle (fileName.getBounds().toFloat().expanded (2.0f, 0), 7.0f);
        g.setColour (juce::Colour (0xff3a3226)); g.drawRoundedRectangle (fileName.getBounds().toFloat().expanded (2.0f, 0), 7.0f, 1.0f);

        // gold logo, centred
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (40.0f), "808 SCOUT", 0.0f, 0.0f);
        juce::Path logo; ga.createPath (logo);
        const auto b0 = logo.getBounds();
        logo.applyTransform (juce::AffineTransform::translation ((float) kW * 0.5f - b0.getCentreX(), 44.0f - b0.getBottom()));
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 8, { 0, 5 }).drawForPath (g, logo);
        g.setColour (juce::Colour (0xff3a2706)); g.fillPath (logo, juce::AffineTransform::translation (0, 2.5f));
        auto lb = logo.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, lb.getY(), juce::Colour (0xffb9852a), 0, lb.getBottom(), false);
        lg.addColour (0.40, juce::Colour (0xfff0c766));
        lg.addColour (0.55, juce::Colour (0xff9a6a18));
        lg.addColour (0.80, juce::Colour (0xffffe39a));
        g.setGradientFill (lg); g.fillPath (logo);
        g.setColour (kGoldDim); g.setFont (uiFont (9.0f));
        g.drawText ("S I G N A T U R E   B A S S   F I N D E R", 0, 50, kW, 12, juce::Justification::centred);

        plate (g, info.getBounds().toFloat(), 10.0f);
        plate (g, ideasArea.toFloat(), 12.0f);
        g.setColour (juce::Colour (0xffc9a659)); g.setFont (uiFont (11.0f));
        g.drawText ("8 0 8   I D E A S", ideasArea.getX() + 16, ideasArea.getY(), 130, ideasArea.getHeight(), juce::Justification::centredLeft);
        for (auto& pr : { detectArea, quantArea, octArea, exportArea, soundArea, mixArea })
            plate (g, pr.toFloat(), 14.0f);
        plateTitle (g, detectArea.toFloat(), "DETECT");
        plateTitle (g, quantArea.toFloat(), "QUANTIZE");
        plateTitle (g, octArea.toFloat(), "OCTAVE");
        plateTitle (g, exportArea.toFloat(), "EXPORT");
        plateTitle (g, soundArea.toFloat(), "808 SOUND");
        plateTitle (g, mixArea.toFloat(), "MIX + REROLL");
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        g.drawText ("EXPORT", detectArea.getX() + 14, exportSeg.getY(), 60, exportSeg.getHeight(), juce::Justification::centredLeft);
        g.drawText ("8 0 8   R A N G E", quantArea.getX() + 14, rangeLo.getY() - 30, 200, 12, juce::Justification::centredLeft);
        g.setColour (kGoldDark); g.setFont (uiFont (9.0f));
        g.drawText ("LOW", rangeLo.getX() + 2, rangeLo.getY() - 15, 60, 12, juce::Justification::centredLeft);
        g.drawText ("HIGH", rangeHi.getX() + 2, rangeHi.getY() - 15, 60, 12, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xffc9a659)); g.setFont (uiFont (10.5f));
        g.drawText ("N O T E   N A M E S", octArea.getX() + 14, names.getY() - 18, 200, 14, juce::Justification::centredLeft);
    }

    void resized() override
    {
        // header
        load.setBounds (18, 22, 86, 38);
        fileName.setBounds (112, 26, 250, 30);
        auto h = juce::Rectangle<int> (0, 22, kW - 18, 38);
        original.setBounds (h.removeFromRight (108)); h.removeFromRight (8);
        reroll.setBounds (h.removeFromRight (112)); h.removeFromRight (10);
        presets.setBounds (h.removeFromRight (170));

        info.setBounds (18, 80, kW - 36, 38);
        roll.setBounds (18, 126, kW - 36, 352);
        status.setBounds (24, kH - 18, 700, 16);

        ideasArea  = { 18, 486, kW - 36, 54 };
        detectArea = { 18, 550, 330, 176 };
        quantArea  = { 358, 550, 290, 176 };
        octArea    = { 658, 550, 200, 176 };
        exportArea = { 868, 550, kW - 18 - 868, 176 };
        soundArea  = { 18, 734, 760, 130 };
        mixArea    = { 788, 734, kW - 18 - 788, 130 };
        bg = {};

        // 808 IDEAS strip
        {
            const int x0 = ideasArea.getX() + 140, nw = 132, right = ideasArea.getRight() - 12;
            newIdeas.setBounds (right - nw, ideasArea.getY() + 8, nw, ideasArea.getHeight() - 16);
            const int avail = newIdeas.getX() - 14 - x0;
            const int bw = (avail - 5 * 6) / 6;
            for (int i = 0; i < ideaBtns.size(); ++i)
                ideaBtns[i]->setBounds (x0 + i * (bw + 6), ideasArea.getY() + 8, bw, ideasArea.getHeight() - 16);
        }

        // DETECT: 3 knobs + EXPORT switch
        for (int i = 0; i < 3; ++i) knobs[(size_t) i]->setBounds (detectArea.getX() + 14 + i * 102, detectArea.getY() + 26, 98, 102);
        exportSeg.setBounds (detectArea.getX() + 70, detectArea.getBottom() - 40, detectArea.getWidth() - 84, 28);
        // QUANTIZE + 808 RANGE
        quantSeg.setBounds (quantArea.getX() + 12, quantArea.getY() + 30, quantArea.getWidth() - 24, 30);
        const int rw = (quantArea.getWidth() - 36) / 2;
        rangeLo.setBounds (quantArea.getX() + 12, quantArea.getBottom() - 48, rw, 32);
        rangeHi.setBounds (quantArea.getX() + 24 + rw, quantArea.getBottom() - 48, rw, 32);
        // OCTAVE + NOTE NAMES
        octave.setBounds (octArea.getX() + 14, octArea.getY() + 32, octArea.getWidth() - 28, 38);
        names.setBounds (octArea.getX() + 14, octArea.getBottom() - 48, octArea.getWidth() - 28, 32);
        // EXPORT: drag tile, save, preview
        dragTile.setBounds (exportArea.getX() + 12, exportArea.getY() + 30, exportArea.getWidth() - 24, 82);
        const int bw = (exportArea.getWidth() - 32) / 2;
        saveMid.setBounds (exportArea.getX() + 12, exportArea.getBottom() - 50, bw, 36);
        preview.setBounds (exportArea.getX() + 20 + bw, exportArea.getBottom() - 50, bw, 36);
        // 808 SOUND: type + 7 knobs (SOUND page) or 6 effects + delay time (FX page)
        soundTab.setBounds (soundArea.getRight() - 160, soundArea.getY() + 5, 74, 22);
        fxTab.setBounds (soundArea.getRight() - 82, soundArea.getY() + 5, 68, 22);
        type808->setBounds (soundArea.getX() + 14, soundArea.getY() + 40, 150, 46);
        for (int i = 0; i < 7; ++i) knobs[(size_t) (3 + i)]->setBounds (soundArea.getX() + 176 + i * 82, soundArea.getY() + 24, 80, 100);
        for (int i = 0; i < 6; ++i) knobs[(size_t) (12 + i)]->setBounds (soundArea.getX() + 14 + i * 90, soundArea.getY() + 24, 86, 104);
        delay808Time->setBounds (soundArea.getX() + 14 + 6 * 90 + 10, soundArea.getY() + 40, 170, 46);
        setPage (page);
        // MIX + REROLL
        knobs[10]->setBounds (mixArea.getX() + 10, mixArea.getY() + 24, 78, 100);
        knobs[11]->setBounds (mixArea.getX() + 86, mixArea.getY() + 24, 78, 100);
        groove->setBounds (mixArea.getX() + 172, mixArea.getY() + 26, mixArea.getWidth() - 186, 44);
        followKick.setBounds (mixArea.getX() + 172, mixArea.getY() + 76, mixArea.getWidth() - 186, 24);
        limiter.setBounds (mixArea.getX() + 172, mixArea.getY() + 100, mixArea.getWidth() - 186, 24);
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        for (auto& f : files)
            for (auto* ext : { ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg" })
                if (f.endsWithIgnoreCase (ext)) return true;
        return false;
    }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        for (auto& path : files)
            if (loadFile (juce::File (path))) return;
        showStatus ("Couldn't read that file");
    }

private:
    int convention() { return juce::roundToInt (getParam (proc, "notenames")); }

    void timerCallback() override
    {
        std::vector<ScoutNote> notes; std::vector<ScoutChord> chords; ScoutInfo inf;
        if (api != nullptr) api->getScout (notes, chords, inf);
        info.update (inf, (int) notes.size());
        roll.refresh (notes, chords, inf);
        dragTile.noteCount = (int) notes.size(); dragTile.repaint();
        rangeLo.repaint(); rangeHi.repaint();
        bpmNow = inf.bpm; keyNow = juce::String (inf.keyName);
        for (int i = 0; i < ideaBtns.size(); ++i)
        {
            auto* b = ideaBtns[i];
            const bool have = i < (int) inf.ideas.size();
            b->setEnabled (have);
            b->setButtonText (juce::String (i + 1) + "  " + (have ? juce::String (inf.ideas[(size_t) i]) : juce::String ("--")));
            b->setToggleState (i == inf.activeIdea, juce::dontSendNotification);
        }
        ideaStyle = inf.hasSample ? juce::String (inf.style) + (inf.styleAuto ? " (genre)" : "") : juce::String();
        if (preview.getToggleState() != inf.previewing) preview.setToggleState (inf.previewing, juce::dontSendNotification);
        const auto fn = proc.getLoadedFileName();
        if (fileName.getText() != fn) fileName.setText (fn.isEmpty() ? juce::String ("No sample loaded") : fn, juce::dontSendNotification);
        if (presets.getSelectedId() != proc.getCurrentProgram() + 1)
            presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
        if (statusTimer > 0 && --statusTimer == 0) status.setText ({}, juce::dontSendNotification);
    }
    void showStatus (const juce::String& s) { status.setText (s, juce::dontSendNotification); statusTimer = 150; }

    // A tempo in the file name ("Dreamy Keys 90bpm.wav", "loop_140_BPM") is used automatically.
    static double bpmFromName (const juce::String& name)
    {
        const auto lower = name.toLowerCase();
        int at = lower.indexOf ("bpm");
        while (at >= 0)
        {
            int e = at; while (e > 0 && (lower[e - 1] == ' ' || lower[e - 1] == '_' || lower[e - 1] == '-')) --e;
            int s = e; while (s > 0 && juce::CharacterFunctions::isDigit (lower[s - 1])) --s;
            if (e > s) { const double v = lower.substring (s, e).getDoubleValue(); if (v >= 40 && v <= 240) return v; }
            at = lower.indexOf (at + 3, "bpm");
        }
        return 0.0;
    }
    bool loadFile (const juce::File& f)
    {
        if (! proc.loadAudioFile (f)) return false;
        const double b = bpmFromName (f.getFileNameWithoutExtension());
        if (api != nullptr) api->setFileBpm (b);
        showStatus ("Loaded " + f.getFileName() + (b > 0 ? "  (tempo " + juce::String (b, 0) + " from the file name)" : juce::String()));
        return true;
    }
    void chooseFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a melody or sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile() && ! loadFile (f)) showStatus ("Couldn't read that file");
                              });
    }
    juce::String midiName() const
    {
        auto base = proc.getLoadedFileName().upToLastOccurrenceOf (".", false, false);
        if (base.isEmpty()) base = "808 Scout";
        return juce::File::createLegalFileName (base + " - 808 (" + keyNow + ", " + juce::String (bpmNow, 0) + " bpm).mid");
    }
    juce::File tempMidi()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("808 Scout");
        dir.createDirectory();
        auto f = dir.getChildFile (midiName());
        if (! writeMidiFile (proc.getEngine(), bpmNow, f)) return {};
        return f;
    }
    void saveMidi()
    {
        std::vector<MidiNoteOut> test;
        if (! proc.getEngine().getMidiExport (test) || test.empty()) { showStatus ("Load a sample first"); return; }
        const auto start = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (midiName());
        chooser = std::make_unique<juce::FileChooser> ("Save the 808 MIDI", start, "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  auto f = fc.getResult();
                                  if (f == juce::File()) return;
                                  if (! f.hasFileExtension ("mid")) f = f.withFileExtension ("mid");
                                  if (writeMidiFile (proc.getEngine(), bpmNow, f)) { showStatus ("Saved " + f.getFileName()); f.revealToUser(); }
                                  else showStatus ("Couldn't write the MIDI file");
                              });
    }

    SuiteProcessor& proc;
    ScoutApi* api;
    InfoBar info;
    Roll roll;
    Segmented exportSeg, quantSeg;
    Stepper rangeLo, rangeHi, octave, names;
    DragTile dragTile;
    juce::TextButton load { "LOAD" }, reroll { "REROLL" }, original { "ORIGINAL" }, saveMid { "SAVE .MID" }, preview { "PREVIEW" };
    juce::Label fileName, status;
    juce::ComboBox presets;
    std::vector<std::unique_ptr<KnobCell>> knobs;
    std::unique_ptr<BoxCell> type808, groove;
    juce::ToggleButton followKick, limiter;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> followAtt, limitAtt;
    int statusTimer = 0;
    double bpmNow = 120;
    juce::String keyNow;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> ideasArea, detectArea, quantArea, octArea, exportArea, soundArea, mixArea;
    juce::TextButton soundTab { "SOUND" }, fxTab { "FX" };
    std::unique_ptr<BoxCell> delay808Time;
    int page = 0;
    void setPage (int pg)
    {
        page = pg;
        type808->setVisible (pg == 0);
        for (int i = 3; i <= 9; ++i) knobs[(size_t) i]->setVisible (pg == 0);
        for (int i = 12; i <= 17; ++i) knobs[(size_t) i]->setVisible (pg == 1);
        delay808Time->setVisible (pg == 1);
        soundTab.setToggleState (pg == 0, juce::dontSendNotification);
        fxTab.setToggleState (pg == 1, juce::dontSendNotification);
    }
    juce::OwnedArray<juce::TextButton> ideaBtns;
    juce::TextButton newIdeas { "NEW IDEAS" };
    juce::String ideaStyle;
    juce::Image bg;
};

//==============================================================================
class ScoutEditor : public juce::AudioProcessorEditor
{
public:
    explicit ScoutEditor (SuiteProcessor& p) : juce::AudioProcessorEditor (&p), content (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        tooltips.setLookAndFeel (&lnf);
        setResizable (true, true);
        setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / (double) kH);
        setSize (kW, kH);
    }
    ~ScoutEditor() override { tooltips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0a090c)); }
    void resized() override
    {
        const float s = (float) getWidth() / (float) kW;
        content.setTransform (juce::AffineTransform::scale (s));
        content.setBounds (0, 0, kW, kH);
    }
private:
    GoldLnF lnf;
    Content content;
    juce::TooltipWindow tooltips { this, 600 };
};
} // namespace

juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor& p) { return new ScoutEditor (p); }

} // namespace suite
