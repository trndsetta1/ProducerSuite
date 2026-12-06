// AURUM - "Black & Gold" editor: sound picker (6 categories x 8 sounds), four big shaping
// knobs (Attack, Release, Tone, Space), Delay / Chorus / Phaser, output, and a playable keyboard.
// Plugged in through SuiteProcessor::createEditor() when SUITE_CUSTOM_EDITOR is defined.
#include "juce/SuiteProcessor.h"
#include "AurumApi.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1040, kH = 712;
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
// The sound picker: category tabs on the left, the sound's name big in the middle with
// arrows, and the category's eight sounds as buttons underneath.
class SoundPicker : public juce::Component
{
public:
    explicit SoundPicker (SuiteProcessor& p) : proc (p)
    {
        for (int c = 0; c < kAurumCategories; ++c)
        {
            auto* b = cats.add (new juce::TextButton (aurumCategoryName (c)));
            b->onClick = [this, c] { viewCat = c; selectSound (c * kAurumPerCategory + (current % kAurumPerCategory)); };
            addAndMakeVisible (b);
        }
        for (int i = 0; i < kAurumPerCategory; ++i)
        {
            auto* b = items.add (new juce::TextButton());
            b->onClick = [this, i] { selectSound (viewCat * kAurumPerCategory + i); };
            addAndMakeVisible (b);
        }
        prev.onClick = [this] { selectSound ((current + 47) % 48); };
        next.onClick = [this] { selectSound ((current + 1) % 48); };
        rnd.onClick = [this] { selectSound ((int) (juce::Random::getSystemRandom().nextInt (48))); };
        prev.setTooltip ("Previous sound"); next.setTooltip ("Next sound"); rnd.setTooltip ("Surprise me: a random sound");
        addAndMakeVisible (prev); addAndMakeVisible (next); addAndMakeVisible (rnd);
        if (auto* prm = proc.apvts.getParameter ("sound"))
        {
            att = std::make_unique<juce::ParameterAttachment> (*prm, [this] (float v) { current = juce::jlimit (0, 47, juce::roundToInt (v)); viewCat = current / kAurumPerCategory; refresh(); });
            att->sendInitialUpdate();
        }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        auto left = r.removeFromLeft (150).reduced (14, 16);
        const int ch = (left.getHeight() - 5 * 6) / 6;
        for (int c = 0; c < cats.size(); ++c) cats[c]->setBounds (left.getX(), left.getY() + c * (ch + 6), left.getWidth(), ch);
        r.reduce (12, 14);
        auto top = r.removeFromTop (110);
        prev.setBounds (top.getX(), top.getCentreY() - 24, 48, 48);
        next.setBounds (top.getRight() - 48, top.getCentreY() - 24, 48, 48);
        rnd.setBounds (top.getRight() - 48 - 8 - 70, top.getY() + 4, 70, 26);
        display = top.withTrimmedLeft (60).withTrimmedRight (60);
        r.removeFromTop (8);
        const int cols = 4, rows = 2, gap = 8;
        const int bw = (r.getWidth() - (cols - 1) * gap) / cols, bh = (r.getHeight() - (rows - 1) * gap) / rows;
        for (int i = 0; i < items.size(); ++i)
            items[i]->setBounds (r.getX() + (i % cols) * (bw + gap), r.getY() + (i / cols) * (bh + gap), bw, bh);
    }
    void paint (juce::Graphics& g) override
    {
        plate (g, getLocalBounds().toFloat().reduced (1.0f), 16.0f);
        // the display window
        auto d = display.toFloat();
        juce::Path w; w.addRoundedRectangle (d, 12.0f);
        g.setColour (kWell); g.fillPath (w);
        g.setColour (juce::Colours::black); g.strokePath (w, juce::PathStrokeType (2.0f));
        g.setColour (kGold.withAlpha (0.35f)); g.drawRoundedRectangle (d.reduced (1.5f), 11.0f, 1.0f);
        juce::ColourGradient glow (kGold.withAlpha (0.10f), d.getCentreX(), d.getCentreY(), kGold.withAlpha (0.0f), d.getX(), d.getY(), true);
        g.setGradientFill (glow); g.fillRoundedRectangle (d.reduced (2.0f), 11.0f);
        g.setColour (kGoldDim); g.setFont (uiFont (11.0f));
        juce::String cat = aurumCategoryName (current / kAurumPerCategory), spaced;
        for (int i = 0; i < cat.length(); ++i) spaced << juce::String::charToString (cat[i]) << " ";
        g.drawText (spaced.trimEnd() + "   |   " + juce::String (current + 1) + " / 48", d.withHeight (30.0f).translated (0, 10), juce::Justification::centred);
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (40.0f), name (current).toUpperCase(), 0.0f, 0.0f);
        juce::Path txt; ga.createPath (txt);
        auto tb = txt.getBounds();
        const float sc = juce::jmin (1.0f, (d.getWidth() - 30.0f) / juce::jmax (1.0f, tb.getWidth()));
        txt.applyTransform (juce::AffineTransform::translation (-tb.getCentreX(), -tb.getCentreY()).scaled (sc).translated (d.getCentreX(), d.getCentreY() + 12.0f));
        tb = txt.getBounds();
        juce::DropShadow (juce::Colours::black, 6, { 0, 3 }).drawForPath (g, txt);
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, tb.getY(), juce::Colour (0xffb9852a), 0, tb.getBottom(), false);
        lg.addColour (0.45, juce::Colour (0xfff0c766)); lg.addColour (0.6, juce::Colour (0xff9a6a18));
        g.setGradientFill (lg); g.fillPath (txt);
    }

private:
    juce::String name (int i) const
    {
        const int idx = paramIndex (proc.def, "sound");
        if (idx < 0) return {};
        const auto& ch = proc.def.params[(size_t) idx].choices;
        return i >= 0 && i < (int) ch.size() ? juce::String (ch[(size_t) i]) : juce::String();
    }
    void selectSound (int i)
    {
        i = juce::jlimit (0, 47, i);
        if (att != nullptr) att->setValueAsCompleteGesture ((float) i);
        current = i; viewCat = i / kAurumPerCategory; refresh();
    }
    void refresh()
    {
        for (int c = 0; c < cats.size(); ++c) cats[c]->setToggleState (c == viewCat, juce::dontSendNotification);
        for (int i = 0; i < items.size(); ++i)
        {
            const int s = viewCat * kAurumPerCategory + i;
            items[i]->setButtonText (name (s));
            items[i]->setToggleState (s == current, juce::dontSendNotification);
        }
        repaint();
    }

    SuiteProcessor& proc;
    juce::OwnedArray<juce::TextButton> cats, items;
    juce::TextButton prev { "<" }, next { ">" }, rnd { "RANDOM" };
    std::unique_ptr<juce::ParameterAttachment> att;
    juce::Rectangle<int> display;
    int current = 0, viewCat = 0;
};

//==============================================================================
// A playable gold-and-black keyboard (C2..B5) - click or drag to hear the sound.
class Keys : public juce::Component
{
public:
    explicit Keys (AurumApi* a) : api (a) {}
    static constexpr int lo = 36, hi = 83;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const int whites = countWhites();
        const float ww = r.getWidth() / (float) whites;
        int wi = 0;
        for (int m = lo; m <= hi; ++m)
        {
            if (isBlack (m)) continue;
            auto k = juce::Rectangle<float> (r.getX() + ww * (float) wi, r.getY(), ww, r.getHeight()).reduced (1.0f, 0);
            const bool down = held.contains (m);
            juce::ColourGradient kg (down ? juce::Colour (0xffffe39a) : juce::Colour (0xff2c2720), 0, k.getY(),
                                     down ? juce::Colour (0xffb9852a) : juce::Colour (0xff15130f), 0, k.getBottom(), false);
            g.setGradientFill (kg); g.fillRoundedRectangle (k, 4.0f);
            g.setColour (kGold.withAlpha (down ? 0.9f : 0.35f)); g.drawRoundedRectangle (k, 4.0f, 1.0f);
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
            const bool down = held.contains (m);
            juce::ColourGradient kg (down ? juce::Colour (0xfff0c766) : juce::Colour (0xff0b0a0d), 0, k.getY(),
                                     down ? juce::Colour (0xff8a5a12) : juce::Colour (0xff000000), 0, k.getBottom(), false);
            g.setGradientFill (kg); g.fillRoundedRectangle (k, 3.0f);
            g.setColour (kGold.withAlpha (0.55f)); g.drawRoundedRectangle (k, 3.0f, 1.0f);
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
        for (int m = lo; m <= hi; ++m)
        {
            if (! isBlack (m)) { ++wi; continue; }
            if (blackRect (wi, ww, r).contains (p)) return m;
        }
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
        api->previewNote (n, true, juce::jlimit (0.35f, 1.0f, 0.35f + yFrac * 0.75f));   // lower on the key = louder
        held.addIfNotAlreadyThere (n); dragNote = n; repaint();
    }
    void releaseAll()
    {
        if (api != nullptr) for (int n : held) api->previewNote (n, false, 0.0f);
        held.clear(); dragNote = -1; repaint();
    }
    AurumApi* api;
    juce::Array<int> held;
    int dragNote = -1;
};

//==============================================================================
class Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (SuiteProcessor& p)
        : proc (p), api (dynamic_cast<AurumApi*> (&p.getEngine())), picker (p), keys (api),
          octave (p, "octave", -2, 2, [] (int v) { return v > 0 ? "+" + juce::String (v) : juce::String (v); }, true)
    {
        addAndMakeVisible (picker);
        addAndMakeVisible (keys);
        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        presets.getProperties().set ("gold", true);
        presets.onChange = [this] { proc.loadPreset (presets.getSelectedId() - 1); };
        addAndMakeVisible (presets);

        auto knob = [this] (const char* id, const char* t, const char* hint = "")
        { knobs.push_back (std::make_unique<KnobCell> (proc, id, t, hint)); addAndMakeVisible (*knobs.back()); };
        // 0..3 big four | 4 delay mix 5 feedback | 6 chorus | 7 phaser | 8 velocity 9 volume
        knob ("attack", "ATTACK", "FADE IN"); knob ("release", "RELEASE", "TAIL"); knob ("tone", "TONE", "DARK / BRIGHT"); knob ("space", "SPACE", "ROOM SIZE");
        knob ("delay", "MIX"); knob ("delayfb", "FEEDBACK");
        knob ("chorus", "AMOUNT"); knob ("phaser", "AMOUNT");
        knob ("velocity", "VELOCITY"); knob ("volume", "VOLUME");
        delayTime = std::make_unique<BoxCell> (proc, "delaytime", "TIME (SYNCED)");
        addAndMakeVisible (*delayTime);
        auto toggle = [this] (juce::ToggleButton& b, const char* id, const char* text)
        {
            b.setButtonText (text); addAndMakeVisible (b);
            toggles.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, b));
        };
        toggle (delayOn, "delayon", "ON"); toggle (chorusOn, "choruson", "ON"); toggle (phaserOn, "phaseron", "ON");
        octave.setTooltip ("Move the whole keyboard up or down an octave");
        addAndMakeVisible (octave);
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
        // output meter
        auto m = meterArea.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (m, 4.0f);
        const float h = m.getHeight() * juce::jlimit (0.0f, 1.0f, meter);
        juce::ColourGradient mg (kGold, 0, m.getBottom(), juce::Colour (0xfffff3c4), 0, m.getY(), false);
        g.setGradientFill (mg); g.fillRoundedRectangle (m.withTop (m.getBottom() - h), 4.0f);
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

        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (44.0f), "AURUM", 24.0f, 48.0f);
        juce::Path logo; ga.createPath (logo);
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 8, { 0, 5 }).drawForPath (g, logo);
        g.setColour (juce::Colour (0xff3a2706)); g.fillPath (logo, juce::AffineTransform::translation (0, 2.5f));
        auto lb = logo.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, lb.getY(), juce::Colour (0xffb9852a), 0, lb.getBottom(), false);
        lg.addColour (0.40, juce::Colour (0xfff0c766)); lg.addColour (0.55, juce::Colour (0xff9a6a18)); lg.addColour (0.80, juce::Colour (0xffffe39a));
        g.setGradientFill (lg); g.fillPath (logo);
        g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
        g.drawText ("4 8   G O L D E N   S O U N D S", (int) lb.getRight() + 18, 30, 300, 14, juce::Justification::centredLeft);

        for (auto& pr : { outArea, knobArea, delayArea, chorusArea, phaserArea, keysArea }) plate (g, pr.toFloat(), 14.0f);
        plateTitle (g, outArea.toFloat(), "OUTPUT");
        plateTitle (g, knobArea.toFloat(), "SHAPE");
        plateTitle (g, delayArea.toFloat(), "DELAY");
        plateTitle (g, chorusArea.toFloat(), "CHORUS");
        plateTitle (g, phaserArea.toFloat(), "PHASER");
        plateTitle (g, keysArea.toFloat(), "PLAY  -  CLICK THE KEYS (LOWER ON A KEY = LOUDER)");
        g.setColour (juce::Colour (0xffc9a659)); g.setFont (uiFont (10.0f));
        g.drawText ("O C T A V E", octave.getX(), octave.getY() - 16, octave.getWidth(), 12, juce::Justification::centred);
    }

    void resized() override
    {
        presets.setBounds (kW - 18 - 230, 16, 230, 36);
        picker.setBounds (18, 76, 790, 262);
        outArea = { 818, 76, kW - 18 - 818, 262 };
        octave.setBounds (outArea.getX() + 16, outArea.getY() + 50, outArea.getWidth() - 32, 36);
        knobs[8]->setBounds (outArea.getX() + 8, outArea.getY() + 110, 88, 104);
        knobs[9]->setBounds (outArea.getX() + 100, outArea.getY() + 110, 88, 104);
        meterArea = { outArea.getRight() - 22, outArea.getY() + 110, 10, 130 };

        knobArea   = { 18, 346, 470, 170 };
        delayArea  = { 498, 346, 270, 170 };
        chorusArea = { 778, 346, 117, 170 };
        phaserArea = { 905, 346, kW - 18 - 905, 170 };
        keysArea   = { 18, 524, kW - 36, kH - 524 - 14 };
        bg = {};
        for (int i = 0; i < 4; ++i) knobs[(size_t) i]->setBounds (knobArea.getX() + 14 + i * 112, knobArea.getY() + 26, 108, 136);
        delayOn.setBounds (delayArea.getRight() - 70, delayArea.getY() + 6, 64, 22);
        knobs[4]->setBounds (delayArea.getX() + 8, delayArea.getY() + 30, 84, 104);
        knobs[5]->setBounds (delayArea.getX() + 92, delayArea.getY() + 30, 84, 104);
        delayTime->setBounds (delayArea.getX() + 180, delayArea.getY() + 50, delayArea.getWidth() - 192, 44);
        chorusOn.setBounds (chorusArea.getX() + 14, chorusArea.getY() + 30, 90, 22);
        knobs[6]->setBounds (chorusArea.getX() + 14, chorusArea.getY() + 56, 90, 104);
        phaserOn.setBounds (phaserArea.getX() + 14, phaserArea.getY() + 30, 90, 22);
        knobs[7]->setBounds (phaserArea.getX() + 14, phaserArea.getY() + 56, 90, 104);
        keys.setBounds (keysArea.reduced (14, 0).withTrimmedTop (30).withTrimmedBottom (12));
    }

private:
    void timerCallback() override
    {
        const float m = api != nullptr ? api->outputLevel() : 0.0f;
        if (std::abs (m - meter) > 0.005f) { meter = m; repaint (meterArea.expanded (2)); }
        if (presets.getSelectedId() != proc.getCurrentProgram() + 1)
            presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    }

    SuiteProcessor& proc;
    AurumApi* api;
    SoundPicker picker;
    Keys keys;
    Stepper octave;
    juce::ComboBox presets;
    std::vector<std::unique_ptr<KnobCell>> knobs;
    std::unique_ptr<BoxCell> delayTime;
    juce::ToggleButton delayOn, chorusOn, phaserOn;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> toggles;
    juce::Rectangle<int> outArea, knobArea, delayArea, chorusArea, phaserArea, keysArea, meterArea;
    juce::Image bg;
    float meter = 0;
};

//==============================================================================
class AurumEditor : public juce::AudioProcessorEditor
{
public:
    explicit AurumEditor (SuiteProcessor& p) : juce::AudioProcessorEditor (&p), content (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        tooltips.setLookAndFeel (&lnf);
        setResizable (true, true);
        setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / (double) kH);
        setSize (kW, kH);
    }
    ~AurumEditor() override { tooltips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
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

juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor& p) { return new AurumEditor (p); }

} // namespace suite
