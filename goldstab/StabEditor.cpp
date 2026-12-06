// GOLD STAB - "Black & Gold" editor:
//   header   logo | status | REROLL | presets
//   row 1    LAYER A (drop a one-shot) | NOW PLAYING chord + A/B blend | LAYER B
//   row 2    CHORD (fixed shape or in key, voicing, inversion, octave) | FEEL | DELAY
//   row 3    ENVELOPE | FILTER | SPACE | OUTPUT
//   bottom   gold keyboard - one key plays the whole chord, chord notes light up
// Plugged in through SuiteProcessor::createEditor() when SUITE_CUSTOM_EDITOR is defined.
#include "juce/SuiteProcessor.h"
#include "StabApi.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1180, kH = 840;
const juce::Colour kGold (0xfff0c766), kGoldDim (0xff9b8a62), kGoldDark (0xff6f6448), kInk (0xfff4ead2),
                   kPanelTop (0xff1c1a1f), kPanelBot (0xff121114), kEdge (0xff2b2620), kWell (0xff0b0a0d),
                   kCheck (0xffffa53a);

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
// Read an audio file into two channels (up to 10 s).
bool readAudio (const juce::File& f, std::vector<float>& L, std::vector<float>& R, double& rate)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr || reader->sampleRate < 1000) return false;
    const int len = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 10.0));
    if (len <= 16) return false;
    juce::AudioBuffer<float> b (2, len);
    reader->read (&b, 0, len, 0, true, true);
    L.assign (b.getReadPointer (0), b.getReadPointer (0) + len);
    R.assign (b.getReadPointer (1), b.getReadPointer (1) + len);
    rate = reader->sampleRate;
    return true;
}

bool isAudioFile (const juce::String& f)
{
    for (auto* ext : { ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg" })
        if (f.endsWithIgnoreCase (ext)) return true;
    return false;
}

//==============================================================================
// One sound layer: built-in sound or a dropped one-shot, with level, tune, fine, start, reverse.
class LayerPanel : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    LayerPanel (SuiteProcessor& p, StabApi* a, int layerIndex, std::function<void (const juce::String&)> status)
        : proc (p), api (a), layer (layerIndex), showStatus (std::move (status)),
          level (p, layerIndex ? "levelb" : "levela", "LEVEL"),
          tune (p, layerIndex ? "tuneb" : "tunea", "TUNE", "SEMITONES"),
          fine (p, layerIndex ? "fineb" : "finea", "FINE", "CENTS"),
          start (p, layerIndex ? "startb" : "starta", "START", "SKIP IN")
    {
        srcId = layerIndex ? "srcb" : "srca";
        for (auto* k : { &level, &tune, &fine, &start }) addAndMakeVisible (*k);
        prev.onClick = [this] { step (-1); };
        next.onClick = [this] { step (1); };
        load.onClick = [this] { choose(); };
        clear.onClick = [this] { if (api) { api->clearLayer (layer); showStatus (juce::String ("Layer ") + (layer ? "B" : "A") + " back to the built-in sound"); } };
        prev.setTooltip ("Previous built-in sound"); next.setTooltip ("Next built-in sound");
        load.setTooltip ("Load your own one-shot (or drag a sample onto this panel)");
        clear.setTooltip ("Remove your sample and use the built-in sound");
        for (auto* b : { &prev, &next, &load, &clear }) addAndMakeVisible (*b);
        reverse.setButtonText ("REVERSE");
        addAndMakeVisible (reverse);
        revAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, layerIndex ? "revb" : "reva", reverse);
    }

    void refresh()
    {
        if (api == nullptr) return;
        StabLayerView v; api->getLayer (layer, v);
        const float st = getParam (proc, layer ? "startb" : "starta");
        const bool rv = getParam (proc, layer ? "revb" : "reva") > 0.5f;
        if (v.name != view.name || v.user != view.user || v.peaks != view.peaks || std::abs (v.root - view.root) > 1e-6
            || std::abs (st - startNow) > 1e-4f || rv != revNow)
        {
            view = v; startNow = st; revNow = rv;
            clear.setEnabled (view.user);
            repaint();
        }
    }

    void resized() override
    {
        const int w = getWidth();
        prev.setBounds (14, 30, 36, 36);
        clear.setBounds (w - 14 - 34, 30, 34, 36);
        load.setBounds (clear.getX() - 6 - 66, 30, 66, 36);
        next.setBounds (load.getX() - 6 - 36, 30, 36, 36);
        nameBox = { 56, 30, next.getX() - 6 - 56, 36 };
        wave = { 14, 74, w - 28, 68 };
        const int kw = 76;
        level.setBounds (8, 148, kw, 98); tune.setBounds (8 + kw, 148, kw, 98);
        fine.setBounds (8 + 2 * kw, 148, kw, 98); start.setBounds (8 + 3 * kw, 148, kw, 98);
        reverse.setBounds (8 + 4 * kw + 4, 178, w - (8 + 4 * kw + 4) - 8, 24);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        plate (g, r, 14.0f);
        plateTitle (g, r, layer ? "LAYER B" : "LAYER A");
        g.setColour (view.user ? kGold : kGoldDark); g.setFont (uiFont (9.5f));
        g.drawText (view.user ? "YOUR SAMPLE" : "BUILT-IN  -  DROP A ONE-SHOT TO REPLACE", r.withTrimmedRight (16).withHeight (30), juce::Justification::centredRight);
        // name window
        auto nb = nameBox.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (nb, 8.0f);
        g.setColour (kGold.withAlpha (0.35f)); g.drawRoundedRectangle (nb.reduced (0.5f), 8.0f, 1.0f);
        g.setColour (kInk); g.setFont (uiFont (14.0f));
        g.drawFittedText (juce::String (view.name).upToLastOccurrenceOf (".", false, false).isEmpty() ? juce::String (view.name)
                                                                                                    : juce::String (view.name).upToLastOccurrenceOf (".", false, false),
                          nameBox.reduced (10, 0), juce::Justification::centred, 1, 0.7f);
        // waveform
        auto wv = wave.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (wv, 8.0f);
        g.setColour (dragOver ? kGold : juce::Colour (0xff3a3226)); g.drawRoundedRectangle (wv, 8.0f, dragOver ? 2.0f : 1.0f);
        if (! view.peaks.empty())
        {
            const int nb2 = (int) view.peaks.size();
            const float bw = (wv.getWidth() - 12.0f) / (float) nb2, mid = wv.getCentreY(), hh = wv.getHeight() * 0.42f;
            juce::ColourGradient wg (juce::Colour (0xfffff3c4), 0, mid - hh, juce::Colour (0xff8a5a12), 0, mid + hh, false);
            wg.addColour (0.5, kGold);
            g.setGradientFill (wg);
            for (int i = 0; i < nb2; ++i)
            {
                const int src = revNow ? nb2 - 1 - i : i;
                const float h = juce::jmax (0.6f, view.peaks[(size_t) src] * hh);
                g.fillRect (wv.getX() + 6.0f + bw * (float) i, mid - h, juce::jmax (1.0f, bw - 0.4f), h * 2.0f);
            }
            if (startNow > 0.001f)
            {
                const float sx = wv.getX() + 6.0f + (wv.getWidth() - 12.0f) * startNow * 0.5f;
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.fillRect (juce::Rectangle<float> (wv.getX() + 6.0f, wv.getY() + 2, sx - wv.getX() - 6.0f, wv.getHeight() - 4));
                g.setColour (kCheck); g.drawLine (sx, wv.getY() + 3, sx, wv.getBottom() - 3, 1.5f);
            }
        }
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        juce::String info;
        if (view.user) info = view.pitchFound ? "ROOT " + noteName ((int) std::lround (view.root), 1) + centsText (view.root) : "NO CLEAR PITCH - PLAYS AS C (USE TUNE)";
        else info = "ROOT C4";
        info << "   |   " << juce::String (view.seconds, 2) << " s" << (revNow ? "   |   REVERSED" : "");
        g.drawText (info, wave.reduced (10, 4), juce::Justification::topLeft);
        if (dragOver)
        {
            g.setColour (kGold); g.setFont (uiFont (13.0f));
            g.drawText ("DROP TO LOAD INTO LAYER " + juce::String (layer ? "B" : "A"), wave, juce::Justification::centred);
        }
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override { for (auto& f : files) if (isAudioFile (f)) return true; return false; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false; repaint();
        for (auto& f : files) if (isAudioFile (f) && loadFile (juce::File (f))) return;
        showStatus ("Couldn't read that file");
    }

    bool loadFile (const juce::File& f)
    {
        std::vector<float> L, R; double rate = 44100;
        if (api == nullptr || ! readAudio (f, L, R, rate)) return false;
        if (! api->loadLayer (layer, std::move (L), std::move (R), rate, f.getFileName().toStdString())) return false;
        refresh();
        showStatus ("Layer " + juce::String (layer ? "B" : "A") + ": " + f.getFileName()
                    + (view.pitchFound ? "  (root " + noteName ((int) std::lround (view.root), 1) + ")" : "  (no clear pitch - set it with TUNE)"));
        return true;
    }

private:
    static juce::String centsText (double root)
    {
        const int c = (int) std::lround ((root - std::round (root)) * 100.0);
        return c == 0 ? juce::String() : "  " + juce::String (c > 0 ? "+" : "") + juce::String (c) + "c";
    }
    void step (int d)
    {
        if (api != nullptr && view.user) { api->clearLayer (layer); }   // arrows go back to the built-in sounds
        const int cur = juce::roundToInt (getParam (proc, srcId));
        setParam (proc, srcId, (float) ((cur + d + kStabBuiltins) % kStabBuiltins));
    }
    void choose()
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a one-shot into layer " + juce::String (layer ? "B" : "A"), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        juce::Component::SafePointer<LayerPanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr) return;
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile() && ! safe->loadFile (f)) safe->showStatus ("Couldn't read that file");
                              });
    }

    SuiteProcessor& proc;
    StabApi* api;
    int layer;
    std::function<void (const juce::String&)> showStatus;
    juce::String srcId;
    KnobCell level, tune, fine, start;
    juce::TextButton prev { "<" }, next { ">" }, load { "LOAD" }, clear { "X" };
    juce::ToggleButton reverse;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> revAtt;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> nameBox, wave;
    StabLayerView view;
    float startNow = -1; bool revNow = false, dragOver = false;
};

//==============================================================================
// Centre: the chord you are playing, big, with the A/B blend knob.
class ChordView : public juce::Component
{
public:
    explicit ChordView (SuiteProcessor& p) : blend (p, "blend", "BLEND", "A  <->  B") { addAndMakeVisible (blend); }
    void set (const StabChord& c, bool live)
    {
        if (c.name != chord.name || c.notes != chord.notes || live != playing) { chord = c; playing = live; repaint(); }
    }
    void resized() override { blend.setBounds (getWidth() / 2 - 52, 146, 104, 100); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        plate (g, r, 14.0f);
        plateTitle (g, r, playing ? "NOW PLAYING" : "CHORD  (PLAY A KEY)");
        auto d = juce::Rectangle<float> (14, 30, r.getWidth() - 28, 108);
        juce::Path w; w.addRoundedRectangle (d, 12.0f);
        g.setColour (kWell); g.fillPath (w);
        g.setColour (kGold.withAlpha (playing ? 0.55f : 0.25f)); g.drawRoundedRectangle (d.reduced (1.0f), 11.0f, 1.0f);
        juce::ColourGradient glow (kGold.withAlpha (playing ? 0.14f : 0.05f), d.getCentreX(), d.getCentreY(), kGold.withAlpha (0.0f), d.getX(), d.getY(), true);
        g.setGradientFill (glow); g.fillRoundedRectangle (d.reduced (2.0f), 11.0f);
        const juce::String nm = chord.name.empty() ? juce::String ("--") : juce::String (chord.name);
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (54.0f), nm, 0.0f, 0.0f);
        juce::Path txt; ga.createPath (txt);
        auto tb = txt.getBounds();
        const float sc = juce::jmin (1.0f, (d.getWidth() - 30.0f) / juce::jmax (1.0f, tb.getWidth()));
        txt.applyTransform (juce::AffineTransform::translation (-tb.getCentreX(), -tb.getCentreY()).scaled (sc).translated (d.getCentreX(), d.getY() + 46.0f));
        tb = txt.getBounds();
        juce::DropShadow (juce::Colours::black, 6, { 0, 3 }).drawForPath (g, txt);
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, tb.getY(), juce::Colour (0xffb9852a), 0, tb.getBottom(), false);
        lg.addColour (0.45, juce::Colour (0xfff0c766)); lg.addColour (0.6, juce::Colour (0xff9a6a18));
        g.setGradientFill (lg); g.fillPath (txt);
        juce::String notes;
        for (int n : chord.notes) notes << noteName (n, 1) << "  ";
        g.setColour (kGoldDim); g.setFont (uiFont (12.0f));
        g.drawFittedText (notes.trim(), d.withTrimmedTop (82).reduced (8, 0).toNearestInt(), juce::Justification::centred, 1, 0.6f);
        // big A / B either side of the blend knob
        g.setFont (logoFont (34.0f));
        g.setColour (kGold.withAlpha (0.8f));
        g.drawText ("A", juce::Rectangle<int> (24, 160, 60, 50), juce::Justification::centred);
        g.drawText ("B", juce::Rectangle<int> ((int) r.getWidth() - 84, 160, 60, 50), juce::Justification::centred);
    }
private:
    KnobCell blend;
    StabChord chord;
    bool playing = false;
};

//==============================================================================
// Gold keyboard (C2..C7). Click to play chords; the notes the chord sounds light up.
class Keys : public juce::Component
{
public:
    explicit Keys (StabApi* a) : api (a) {}
    static constexpr int lo = 36, hi = 96;
    void setSounding (const std::array<bool, 128>& s) { if (s != sounding) { sounding = s; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const float ww = r.getWidth() / (float) countWhites();
        int wi = 0;
        for (int m = lo; m <= hi; ++m)
        {
            if (isBlack (m)) continue;
            auto k = juce::Rectangle<float> (r.getX() + ww * (float) wi, r.getY(), ww, r.getHeight()).reduced (1.0f, 0);
            const bool down = held.contains (m), snd = sounding[(size_t) m];
            juce::ColourGradient kg (down ? juce::Colour (0xffffe39a) : snd ? juce::Colour (0xff8a6a2a) : juce::Colour (0xff2c2720), 0, k.getY(),
                                     down ? juce::Colour (0xffb9852a) : snd ? juce::Colour (0xff4a3510) : juce::Colour (0xff15130f), 0, k.getBottom(), false);
            g.setGradientFill (kg); g.fillRoundedRectangle (k, 4.0f);
            g.setColour (kGold.withAlpha (down || snd ? 0.9f : 0.35f)); g.drawRoundedRectangle (k, 4.0f, 1.0f);
            if (snd) { g.setColour (juce::Colour (0xfffff3c4)); g.fillEllipse (k.getCentreX() - 4, k.getBottom() - 34, 8, 8); }
            if (m % 12 == 0)
            {
                g.setColour (down ? juce::Colour (0xff2a1a02) : kGoldDim); g.setFont (uiFont (9.5f));
                g.drawText ("C" + juce::String (m / 12 - 1), k.removeFromBottom (18.0f), juce::Justification::centred);
            }
            ++wi;
        }
        wi = 0;
        for (int m = lo; m <= hi; ++m)
        {
            if (! isBlack (m)) { ++wi; continue; }
            auto k = blackRect (wi, ww, r);
            const bool down = held.contains (m), snd = sounding[(size_t) m];
            juce::ColourGradient kg (down ? juce::Colour (0xfff0c766) : snd ? juce::Colour (0xff7a5a1a) : juce::Colour (0xff0b0a0d), 0, k.getY(),
                                     down ? juce::Colour (0xff8a5a12) : snd ? juce::Colour (0xff3a2808) : juce::Colour (0xff000000), 0, k.getBottom(), false);
            g.setGradientFill (kg); g.fillRoundedRectangle (k, 3.0f);
            g.setColour (kGold.withAlpha (0.55f)); g.drawRoundedRectangle (k, 3.0f, 1.0f);
            if (snd) { g.setColour (juce::Colour (0xfffff3c4)); g.fillEllipse (k.getCentreX() - 3.5f, k.getBottom() - 16, 7, 7); }
        }
    }
    void mouseDown (const juce::MouseEvent& e) override { press (noteAt (e.position), e.position.y / juce::jmax (1.0f, (float) getHeight())); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int n = noteAt (e.position);
        if (n != dragNote) { releaseAll(); press (n, e.position.y / juce::jmax (1.0f, (float) getHeight())); }
    }
    void mouseUp (const juce::MouseEvent&) override { releaseAll(); }

private:
    static bool isBlack (int m) { const int pc = m % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
    static int countWhites() { int c = 0; for (int m = lo; m <= hi; ++m) if (! isBlack (m)) ++c; return c; }
    static juce::Rectangle<float> blackRect (int whitesBefore, float ww, juce::Rectangle<float> r)
    { return { r.getX() + ww * (float) whitesBefore - ww * 0.32f, r.getY(), ww * 0.64f, r.getHeight() * 0.6f }; }
    int noteAt (juce::Point<float> p) const
    {
        auto r = getLocalBounds().toFloat();
        const float ww = r.getWidth() / (float) countWhites();
        int wi = 0;
        for (int m = lo; m <= hi; ++m) { if (! isBlack (m)) { ++wi; continue; } if (blackRect (wi, ww, r).contains (p)) return m; }
        wi = 0;
        for (int m = lo; m <= hi; ++m)
        {
            if (isBlack (m)) continue;
            if (p.x >= r.getX() + ww * (float) wi && p.x < r.getX() + ww * (float) (wi + 1)) return m;
            ++wi;
        }
        return -1;
    }
    void press (int n, float yFrac)
    {
        if (n < 0 || api == nullptr) return;
        api->previewNote (n, true, juce::jlimit (0.35f, 1.0f, 0.35f + yFrac * 0.75f));
        held.addIfNotAlreadyThere (n); dragNote = n; repaint();
    }
    void releaseAll()
    {
        if (api != nullptr) for (int n : held) api->previewNote (n, false, 0.0f);
        held.clear(); dragNote = -1; repaint();
    }
    StabApi* api;
    juce::Array<int> held;
    int dragNote = -1;
    std::array<bool, 128> sounding {};
};

//==============================================================================
class Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (SuiteProcessor& p)
        : proc (p), api (dynamic_cast<StabApi*> (&p.getEngine())),
          layerA (p, api, 0, [this] (const juce::String& s) { showStatus (s); }),
          layerB (p, api, 1, [this] (const juce::String& s) { showStatus (s); }),
          chordView (p), keys (api),
          mode (p, "mode", { "FIXED SHAPE", "IN KEY" }),
          voicing (p, "voicing", { "CLOSE", "OPEN", "DROP 2", "SPREAD", "BASS+" }),
          inversion (p, "inversion", 0, 3, [] (int v) { return v == 0 ? juce::String ("ROOT") : juce::String (v) + (v == 1 ? "st" : v == 2 ? "nd" : "rd"); }),
          octave (p, "octave", -2, 2, [] (int v) { return v > 0 ? "+" + juce::String (v) : juce::String (v); })
    {
        addAndMakeVisible (layerA); addAndMakeVisible (layerB); addAndMakeVisible (chordView); addAndMakeVisible (keys);
        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        presets.getProperties().set ("gold", true);
        presets.onChange = [this] { proc.loadPreset (presets.getSelectedId() - 1); };
        addAndMakeVisible (presets);
        reroll.getProperties().set ("hot", true);
        reroll.setTooltip ("New random stab: two sounds, a chord and a voicing (your own samples stay)");
        reroll.onClick = [this] { doReroll(); };
        addAndMakeVisible (reroll);

        mode.setTooltip ("FIXED SHAPE: every key plays the same chord shape (classic stab).  IN KEY: chords follow the key and scale you set");
        voicing.setTooltip ("How the chord notes are spread out");
        inversion.setTooltip ("Move the lowest notes up an octave");
        octave.setTooltip ("Move the whole chord up or down an octave");
        for (auto* c : std::initializer_list<juce::Component*> { &mode, &voicing, &inversion, &octave }) addAndMakeVisible (*c);
        chordBox = std::make_unique<BoxCell> (proc, "chord", "CHORD");
        keyBox = std::make_unique<BoxCell> (proc, "key", "KEY");
        scaleBox = std::make_unique<BoxCell> (proc, "scale", "SCALE");
        sizeBox = std::make_unique<BoxCell> (proc, "size", "CHORD SIZE");
        delayTime = std::make_unique<BoxCell> (proc, "delaytime", "TIME (SYNCED)");
        for (auto* b : { chordBox.get(), keyBox.get(), scaleBox.get(), sizeBox.get(), delayTime.get() }) addAndMakeVisible (*b);

        auto knob = [this] (const char* id, const char* t, const char* hint = "")
        { knobs.push_back (std::make_unique<KnobCell> (proc, id, t, hint)); addAndMakeVisible (*knobs.back()); };
        // 0-3 feel | 4-5 delay | 6-10 envelope | 11-14 filter | 15-17 space | 18 volume
        knob ("strum", "STRUM", "ROLL THE NOTES"); knob ("humanize", "HUMANIZE", "LOOSE FEEL"); knob ("width", "WIDTH", "STEREO"); knob ("velocity", "VELOCITY", "TOUCH");
        knob ("delay", "MIX"); knob ("delayfb", "FEEDBACK");
        knob ("attack", "ATTACK"); knob ("decay", "DECAY"); knob ("sustain", "SUSTAIN"); knob ("release", "RELEASE"); knob ("punch", "PUNCH", "TRANSIENT");
        knob ("cutoff", "CUTOFF"); knob ("reso", "RESONANCE"); knob ("snap", "SNAP", "FILTER HIT"); knob ("drive", "DRIVE", "SATURATION");
        knob ("amb", "AMBIENCE", "REVERB"); knob ("ambsize", "SIZE", "ROOM"); knob ("vintage", "VINTAGE", "90s SAMPLER");
        knob ("volume", "VOLUME");
        auto toggle = [this] (juce::ToggleButton& b, const char* id, const char* text)
        {
            b.setButtonText (text); addAndMakeVisible (b);
            toggles.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, b));
        };
        toggle (delayOn, "delayon", "ON"); toggle (choke, "choke", "CHOKE");
        choke.setTooltip ("A new stab cuts off the one before (classic garage / house stab feel)");
        setSize (kW, kH);
        startTimerHz (30);
    }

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
        auto m = meterArea.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (m, 4.0f);
        const float h = m.getHeight() * juce::jlimit (0.0f, 1.0f, meter);
        g.setGradientFill (juce::ColourGradient (kGold, 0, m.getBottom(), juce::Colour (0xfffff3c4), 0, m.getY(), false));
        g.fillRoundedRectangle (m.withTop (m.getBottom() - h), 4.0f);
        if (status.isNotEmpty())
        {
            g.setColour (kGold.withAlpha (juce::jlimit (0.0f, 1.0f, statusAlpha))); g.setFont (uiFont (11.0f));
            g.drawText (status, statusArea, juce::Justification::centred);
        }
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
        g.setColour (kEdge); g.drawHorizontalLine (66, 0, (float) kW);
        g.setColour (kGold.withAlpha (0.08f)); g.drawHorizontalLine (67, 0, (float) kW);
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (44.0f), "GOLD STAB", 24.0f, 48.0f);
        juce::Path logo; ga.createPath (logo);
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 8, { 0, 5 }).drawForPath (g, logo);
        g.setColour (juce::Colour (0xff3a2706)); g.fillPath (logo, juce::AffineTransform::translation (0, 2.5f));
        auto lb = logo.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, lb.getY(), juce::Colour (0xffb9852a), 0, lb.getBottom(), false);
        lg.addColour (0.40, juce::Colour (0xfff0c766)); lg.addColour (0.55, juce::Colour (0xff9a6a18)); lg.addColour (0.80, juce::Colour (0xffffe39a));
        g.setGradientFill (lg); g.fillPath (logo);
        g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
        g.drawText ("C H O R D   S T A B   S A M P L E R", (int) lb.getRight() + 18, 30, 300, 14, juce::Justification::centredLeft);

        for (auto& pr : { chordArea, feelArea, delayArea, envArea, filterArea, spaceArea, outArea, keysArea }) plate (g, pr.toFloat(), 14.0f);
        plateTitle (g, chordArea.toFloat(), "CHORD");
        plateTitle (g, feelArea.toFloat(), "FEEL");
        plateTitle (g, delayArea.toFloat(), "DELAY");
        plateTitle (g, envArea.toFloat(), "ENVELOPE");
        plateTitle (g, filterArea.toFloat(), "FILTER");
        plateTitle (g, spaceArea.toFloat(), "SPACE");
        plateTitle (g, outArea.toFloat(), "OUTPUT");
        plateTitle (g, keysArea.toFloat(), "PLAY  -  ONE KEY = ONE CHORD  (LOWER ON A KEY = LOUDER)");
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        auto lab = [&] (juce::Component& c, const char* t) { g.drawText (t, c.getX(), c.getY() - 15, c.getWidth(), 13, juce::Justification::centredLeft); };
        lab (mode, "MODE"); lab (voicing, "VOICING"); lab (inversion, "INVERSION"); lab (octave, "OCTAVE");
    }

    void resized() override
    {
        presets.setBounds (kW - 18 - 230, 16, 230, 36);
        reroll.setBounds (presets.getX() - 10 - 120, 16, 120, 36);
        statusArea = { 420, 20, reroll.getX() - 430, 28 };
        layerA.setBounds (18, 76, 400, 250);
        chordView.setBounds (428, 76, 324, 250);
        layerB.setBounds (762, 76, 400, 250);

        chordArea = { 18, 336, 560, 150 };
        feelArea  = { 588, 336, 290, 150 };
        delayArea = { 888, 336, kW - 18 - 888, 150 };
        envArea    = { 18, 496, 420, 150 };
        filterArea = { 448, 496, 340, 150 };
        spaceArea  = { 798, 496, 230, 150 };
        outArea    = { 1038, 496, kW - 18 - 1038, 150 };
        keysArea   = { 18, 656, kW - 36, kH - 656 - 14 };
        bg = {};

        const int cx = chordArea.getX(), cy = chordArea.getY();
        mode.setBounds (cx + 14, cy + 44, 200, 30);
        chordBox->setBounds (cx + 228, cy + 28, 318, 46);
        keyBox->setBounds (cx + 228, cy + 28, 78, 46);
        scaleBox->setBounds (cx + 314, cy + 28, 130, 46);
        sizeBox->setBounds (cx + 452, cy + 28, 94, 46);
        voicing.setBounds (cx + 14, cy + 106, 330, 30);
        inversion.setBounds (cx + 356, cy + 106, 92, 30);
        octave.setBounds (cx + 458, cy + 106, 88, 30);

        choke.setBounds (feelArea.getRight() - 100, feelArea.getY() + 6, 94, 22);
        for (int i = 0; i < 4; ++i) knobs[(size_t) i]->setBounds (feelArea.getX() + 6 + i * 70, feelArea.getY() + 32, 70, 110);
        delayOn.setBounds (delayArea.getRight() - 70, delayArea.getY() + 6, 64, 22);
        knobs[4]->setBounds (delayArea.getX() + 6, delayArea.getY() + 32, 80, 106);
        knobs[5]->setBounds (delayArea.getX() + 86, delayArea.getY() + 32, 80, 106);
        delayTime->setBounds (delayArea.getX() + 172, delayArea.getY() + 56, delayArea.getWidth() - 184, 44);
        for (int i = 0; i < 5; ++i) knobs[(size_t) (6 + i)]->setBounds (envArea.getX() + 8 + i * 81, envArea.getY() + 32, 81, 110);
        for (int i = 0; i < 4; ++i) knobs[(size_t) (11 + i)]->setBounds (filterArea.getX() + 8 + i * 81, filterArea.getY() + 32, 81, 110);
        for (int i = 0; i < 3; ++i) knobs[(size_t) (15 + i)]->setBounds (spaceArea.getX() + 6 + i * 73, spaceArea.getY() + 32, 73, 110);
        knobs[18]->setBounds (outArea.getX() + 4, outArea.getY() + 32, 84, 106);
        meterArea = { outArea.getRight() - 26, outArea.getY() + 34, 10, 100 };
        keys.setBounds (keysArea.reduced (14, 0).withTrimmedTop (30).withTrimmedBottom (12));
        updateModeVisibility();
    }

private:
    void updateModeVisibility()
    {
        const bool inKey = getParam (proc, "mode") > 0.5f;
        chordBox->setVisible (! inKey);
        keyBox->setVisible (inKey); scaleBox->setVisible (inKey); sizeBox->setVisible (inKey);
        inKeyNow = inKey;
    }
    void showStatus (const juce::String& s) { status = s; statusAlpha = 4.0f; repaint (statusArea); }
    void doReroll()
    {
        auto& rnd = juce::Random::getSystemRandom();
        const int a = rnd.nextInt (kStabBuiltins);
        int b = rnd.nextInt (kStabBuiltins - 1); if (b >= a) ++b;
        static const int goodChords[] = { 0, 0, 1, 1, 2, 3, 6, 7, 8, 9, 11, 12, 14 };   // garage/house favourites weighted
        setParam (proc, "srca", (float) a);
        setParam (proc, "srcb", (float) b);
        if (getParam (proc, "mode") < 0.5f) setParam (proc, "chord", (float) goodChords[rnd.nextInt ((int) (sizeof (goodChords) / sizeof (int)))]);
        else setParam (proc, "size", (float) (1 + rnd.nextInt (2)));
        setParam (proc, "voicing", (float) rnd.nextInt (5));
        setParam (proc, "inversion", (float) (rnd.nextInt (4) == 0 ? 1 : 0));
        setParam (proc, "blend", 0.3f + 0.4f * rnd.nextFloat());
        showStatus ("Rerolled: " + juce::String (stabBuiltinName (a)) + " + " + juce::String (stabBuiltinName (b)));
        if (api != nullptr) { const int k = api->lastTrigger() >= 0 ? api->lastTrigger() : 57; api->previewNote (k, true, 0.85f); auditionKey = k; auditionFrames = 9; }
    }

    void timerCallback() override
    {
        layerA.refresh(); layerB.refresh();
        if (api != nullptr)
        {
            const int k = api->lastTrigger();
            std::array<bool, 128> snd {}; api->getSounding (snd);
            bool any = false; for (bool x : snd) any = any || x;
            chordView.set (api->chordFor (k >= 0 ? k : 57), any);
            keys.setSounding (snd);
            const float m = api->outputLevel();
            if (std::abs (m - meter) > 0.005f) { meter = m; repaint (meterArea.expanded (2)); }
        }
        if (auditionFrames > 0 && --auditionFrames == 0 && api != nullptr) api->previewNote (auditionKey, false, 0.0f);
        if ((getParam (proc, "mode") > 0.5f) != inKeyNow) updateModeVisibility();
        if (statusAlpha > 0) { statusAlpha -= 1.0f / 30.0f; repaint (statusArea); if (statusAlpha <= 0) status.clear(); }
        if (presets.getSelectedId() != proc.getCurrentProgram() + 1)
            presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    }

    SuiteProcessor& proc;
    StabApi* api;
    LayerPanel layerA, layerB;
    ChordView chordView;
    Keys keys;
    Segmented mode, voicing;
    Stepper inversion, octave;
    juce::ComboBox presets;
    juce::TextButton reroll { "REROLL" };
    std::unique_ptr<BoxCell> chordBox, keyBox, scaleBox, sizeBox, delayTime;
    std::vector<std::unique_ptr<KnobCell>> knobs;
    juce::ToggleButton delayOn, choke;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> toggles;
    juce::Rectangle<int> chordArea, feelArea, delayArea, envArea, filterArea, spaceArea, outArea, keysArea, meterArea, statusArea;
    juce::Image bg;
    juce::String status;
    float statusAlpha = 0, meter = 0;
    bool inKeyNow = false;
    int auditionKey = -1, auditionFrames = 0;
};

//==============================================================================
class StabEditor : public juce::AudioProcessorEditor
{
public:
    explicit StabEditor (SuiteProcessor& p) : juce::AudioProcessorEditor (&p), content (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        tooltips.setLookAndFeel (&lnf);
        setResizable (true, true);
        setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / (double) kH);
        setSize (kW, kH);
    }
    ~StabEditor() override { tooltips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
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

juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor& p) { return new StabEditor (p); }

} // namespace suite
