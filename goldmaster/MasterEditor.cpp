// GOLD MASTER - "Black & Gold" editor:
//   header   logo | status | snapshots A B C + COPY | BYPASS | UNITY | presets
//   top      display (SPECTRUM with EQ curve + gain-reduction history | LOUDNESS history | REFERENCE + listening modes)
//            + LOUDNESS column (integrated, short-term, momentary, true peak, RMS, PLR, crest, SAFE / OPTIMAL / CRUSH)
//   bottom   EQ + band comp | CLEAN UP | LIMITER  /  DYNAMICS | COLOUR | STEREO + INPUT
// Plugged in through SuiteProcessor::createEditor() when SUITE_CUSTOM_EDITOR is defined.
#include "juce/SuiteProcessor.h"
#include "MasterApi.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1180, kH = 770;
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
bool readAudio (const juce::File& f, double maxSeconds, std::vector<float>& L, std::vector<float>& R, double& rate)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr || reader->sampleRate < 4000) return false;
    const int len = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * maxSeconds));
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
    for (auto* ext : { ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg" }) if (f.endsWithIgnoreCase (ext)) return true;
    return false;
}
juce::String fmtDb (float v, const char* unit) { return v <= -69.0f ? juce::String ("--") : juce::String (v, 1) + (unit[0] ? juce::String (" ") + unit : juce::String()); }

const juce::Colour kSafe (0xff6f8a9a), kOpt (0xff5fd08a), kCrush (0xffe0604a);

//==============================================================================
// The big display: SPECTRUM (with EQ curve + gain-reduction history), LOUDNESS (history), REFERENCE.
class Display : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    Display (SuiteProcessor& p, MasterApi* a, std::function<void (const juce::String&)> st)
        : proc (p), api (a), status (std::move (st)),
          listen (p, "listen", { "MASTER", "REFERENCE" }), monitor (p, "monitor", { "NORMAL", "MONO", "SMALL SPKRS", "PHONE" })
    {
        const char* tabNames[3] = { "SPECTRUM", "LOUDNESS", "REFERENCE" };
        for (int i = 0; i < 3; ++i)
        {
            auto* b = tabs.add (new juce::TextButton (tabNames[i]));
            b->onClick = [this, i] { setTab (i); };
            addAndMakeVisible (b);
        }
        const char* modeNames[3] = { "FULL", "1/3 OCT", "BARK" };
        for (int i = 0; i < 3; ++i)
        {
            auto* b = modes.add (new juce::TextButton (modeNames[i]));
            b->onClick = [this, i] { specMode = i; refreshButtons(); repaint(); };
            addAndMakeVisible (b);
        }
        load.onClick = [this] { chooseRef(); };
        clearRef.onClick = [this] { if (api) { api->clearReference(); status ("Reference removed"); setParam (proc, "listen", 0.0f); } };
        resetBtn.onClick = [this] { if (api) { api->resetIntegrated(); history.clear(); status ("Loudness reset"); } };
        for (auto* c : std::initializer_list<juce::Component*> { &load, &clearRef, &listen, &monitor, &dim, &match, &resetBtn }) addChildComponent (c);
        dim.setButtonText ("DIM"); match.setButtonText ("MATCH LEVEL");
        dimAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "dim", dim);
        matchAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "matchref", match);
        listen.setTooltip ("Switch between your master and the reference track");
        monitor.setTooltip ("Check your master on other speakers. For listening only - set back to NORMAL before you export");
        match.setTooltip ("Play the reference at the same loudness as your master, so you compare the sound, not the volume");
        setTab (0);
    }

    void setTab (int t)
    {
        tab = t;
        for (auto* m : modes) m->setVisible (tab == 0);
        resetBtn.setVisible (tab == 1);
        for (auto* c : std::initializer_list<juce::Component*> { &load, &clearRef, &listen, &monitor, &dim, &match }) c->setVisible (tab == 2);
        refreshButtons(); repaint();
    }
    void refreshButtons()
    {
        for (int i = 0; i < 3; ++i) { tabs[i]->setToggleState (i == tab, juce::dontSendNotification); tabs[i]->getProperties().set ("hot", i == tab); tabs[i]->repaint(); }
        for (int i = 0; i < 3; ++i) { modes[i]->setToggleState (i == specMode, juce::dontSendNotification); modes[i]->getProperties().set ("hot", i == specMode); modes[i]->repaint(); }
    }

    void resized() override
    {
        for (int i = 0; i < 3; ++i) tabs[i]->setBounds (14 + i * 112, 8, 106, 26);
        for (int i = 0; i < 3; ++i) modes[i]->setBounds (getWidth() - 14 - (3 - i) * 74, 8, 70, 26);
        resetBtn.setBounds (getWidth() - 14 - 120, 8, 120, 26);
        area = getLocalBounds().reduced (14, 0).withTrimmedTop (42).withTrimmedBottom (12);
        // reference tab
        auto r = area.reduced (10, 6);
        refDrop = r.removeFromTop (92);
        load.setBounds (refDrop.getRight() - 150, refDrop.getY() + 14, 70, 30);
        clearRef.setBounds (refDrop.getRight() - 74, refDrop.getY() + 14, 60, 30);
        r.removeFromTop (14);
        listen.setBounds (r.getX(), r.getY() + 18, 260, 32);
        match.setBounds (r.getX() + 276, r.getY() + 22, 150, 24);
        dim.setBounds (r.getX() + 440, r.getY() + 22, 90, 24);
        monitor.setBounds (r.getX(), r.getY() + 92, r.getWidth(), 32);
    }

    void update()
    {
        if (api == nullptr) return;
        api->getMeters (meters);
        if (tab == 0)
        {
            double rate = 48000;
            std::vector<float> db;
            if (api->getSpectrum (db, rate, false))
            {
                specRate = rate;
                if (smooth.size() != db.size()) smooth.assign (db.size(), -120.0f);
                for (size_t k = 0; k < db.size(); ++k) smooth[k] = db[k] > smooth[k] ? smooth[k] + (db[k] - smooth[k]) * 0.6f : smooth[k] - 1.2f;
            }
            refSpec.clear();
            if (meters.hasReference) api->getSpectrum (refSpec, refRate, true);
            if (freqs.empty()) { for (int i = 0; i < 160; ++i) freqs.push_back (20.0 * std::pow (1000.0, i / 159.0)); }
            api->getCurve (freqs, curve);
            api->getHistory (hist);
        }
        if (++histTick >= 6) { histTick = 0; history.push_back (meters.shortTerm); if (history.size() > 400) history.erase (history.begin()); }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        plate (g, r, 14.0f);
        auto a = area.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (a, 10.0f);
        g.setColour (kGold.withAlpha (0.25f)); g.drawRoundedRectangle (a.reduced (0.5f), 10.0f, 1.0f);
        if (tab == 0) paintSpectrum (g, a.reduced (8, 6));
        else if (tab == 1) paintLoudness (g, a.reduced (8, 6));
        else paintReference (g);
    }

    bool isInterestedInFileDrag (const juce::StringArray& f) override { for (auto& x : f) if (isAudioFile (x)) return true; return false; }
    void fileDragEnter (const juce::StringArray&, int, int) override { over = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { over = false; repaint(); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        over = false;
        for (auto& x : f) if (isAudioFile (x)) { loadRef (juce::File (x)); break; }
        repaint();
    }
    bool loadRef (const juce::File& f)
    {
        std::vector<float> L, R; double rate = 44100;
        if (api == nullptr || ! readAudio (f, 300.0, L, R, rate)) { status ("Couldn't read that file"); return false; }
        if (! api->loadReference (std::move (L), std::move (R), rate, f.getFileName().toStdString(), f.getFullPathName().toStdString())) { status ("Couldn't use that file"); return false; }
        status ("Reference: " + f.getFileName() + " - switch LISTEN TO between MASTER and REFERENCE");
        setTab (2);
        return true;
    }

private:
    float xForF (double f, juce::Rectangle<float> a) const { return a.getX() + a.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); }
    float binDb (const std::vector<float>& d, double rate, double f) const
    {
        const double bin = f / rate * 4096.0;
        const int b = juce::jlimit (0, (int) d.size() - 1, (int) bin);
        return d[(size_t) b];
    }
    float bandDb (const std::vector<float>& d, double rate, double f0, double f1) const
    {
        const int b0 = juce::jlimit (0, (int) d.size() - 1, (int) (f0 / rate * 4096.0)), b1 = juce::jlimit (b0, (int) d.size() - 1, (int) (f1 / rate * 4096.0));
        double e = 0; int n = 0;
        for (int b = b0; b <= b1; ++b) { e += std::pow (10.0, d[(size_t) b] / 10.0); ++n; }
        return (float) (10.0 * std::log10 (e + 1e-12));
    }
    // dB with a +4.5 dB/oct tilt so a balanced mix looks flat
    float yForDb (float db, double f, juce::Rectangle<float> a) const
    {
        const float t = db + 4.5f * (float) std::log2 (f / 1000.0);
        return a.getY() + a.getHeight() * juce::jlimit (0.0f, 1.0f, (-t + 6.0f) / 84.0f);
    }

    void paintSpectrum (juce::Graphics& g, juce::Rectangle<float> a)
    {
        auto grArea = a.removeFromBottom (54.0f);
        a.removeFromBottom (6.0f);
        // grid
        g.setFont (uiFont (8.5f));
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            const float x = xForF (f, a);
            g.setColour (juce::Colours::white.withAlpha (0.05f)); g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
            g.setColour (kGoldDark); g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), (int) x + 2, (int) a.getBottom() - 12, 30, 10, juce::Justification::left);
        }
        // output spectrum
        if (! smooth.empty())
        {
            if (specMode == 0)
            {
                juce::Path pth; pth.startNewSubPath (a.getX(), a.getBottom());
                for (int px = 0; px <= (int) a.getWidth(); px += 2)
                {
                    const double f0 = 20.0 * std::pow (1000.0, px / a.getWidth()), f1 = 20.0 * std::pow (1000.0, (px + 2) / a.getWidth());
                    const float d = bandDb (smooth, specRate, f0, f1) - 10.0f * (float) std::log10 (std::max (1.0, (f1 - f0) / specRate * 4096.0));
                    pth.lineTo (a.getX() + (float) px, yForDb (d, f0, a));
                }
                pth.lineTo (a.getRight(), a.getBottom()); pth.closeSubPath();
                g.setGradientFill (juce::ColourGradient (kGold.withAlpha (0.55f), 0, a.getY(), kGold.withAlpha (0.04f), 0, a.getBottom(), false));
                g.fillPath (pth);
                g.setColour (kGold.withAlpha (0.8f)); g.strokePath (pth, juce::PathStrokeType (1.2f));
            }
            else
            {
                std::vector<double> edges;
                if (specMode == 1) { for (int i = 0; i <= 30; ++i) edges.push_back (20.0 * std::pow (2.0, i / 3.0)); }
                else { const double bark[] = { 20, 100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480, 1720, 2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500, 20000 }; edges.assign (std::begin (bark), std::end (bark)); }
                for (size_t i = 0; i + 1 < edges.size(); ++i)
                {
                    const double f0 = edges[i], f1 = std::min (20000.0, edges[i + 1]);
                    const float x0 = xForF (f0, a) + 1.5f, x1 = xForF (f1, a) - 1.5f;
                    const float d = bandDb (smooth, specRate, f0, f1) - 10.0f * (float) std::log10 (std::max (1.0, (f1 - f0) / specRate * 4096.0)) + 3.0f;
                    const float y = yForDb (d, std::sqrt (f0 * f1), a);
                    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff3c4), 0, y, juce::Colour (0xff8a5a12), 0, a.getBottom(), false));
                    g.fillRoundedRectangle (juce::Rectangle<float> (x0, y, std::max (1.0f, x1 - x0), a.getBottom() - y), 2.0f);
                }
            }
        }
        // reference average spectrum
        if (! refSpec.empty())
        {
            juce::Path rp; bool first = true;
            for (int px = 0; px <= (int) a.getWidth(); px += 3)
            {
                const double f0 = 20.0 * std::pow (1000.0, px / a.getWidth()), f1 = 20.0 * std::pow (1000.0, (px + 3) / a.getWidth());
                const float d = bandDb (refSpec, refRate, f0, f1) - 10.0f * (float) std::log10 (std::max (1.0, (f1 - f0) / refRate * 4096.0));
                const float y = yForDb (d, f0, a);
                if (first) { rp.startNewSubPath (a.getX() + (float) px, y); first = false; } else rp.lineTo (a.getX() + (float) px, y);
            }
            g.setColour (juce::Colour (0xff9fd0ff).withAlpha (0.75f)); g.strokePath (rp, juce::PathStrokeType (1.4f));
            g.setFont (uiFont (9.0f)); g.drawText ("REFERENCE", a.withTrimmedLeft (8).withHeight (14), juce::Justification::topLeft);
        }
        // EQ curve (0 dB line in the middle, +/- 12 dB)
        if (curve.size() == freqs.size() && ! curve.empty())
        {
            const float mid = a.getY() + a.getHeight() * 0.45f, scale = a.getHeight() * 0.4f / 12.0f;
            g.setColour (juce::Colours::white.withAlpha (0.08f)); g.drawHorizontalLine ((int) mid, a.getX(), a.getRight());
            juce::Path cp;
            for (size_t i = 0; i < freqs.size(); ++i)
            {
                const float x = xForF (freqs[i], a), y = mid - juce::jlimit (-12.0f, 12.0f, curve[i]) * scale;
                if (i == 0) cp.startNewSubPath (x, y); else cp.lineTo (x, y);
            }
            juce::DropShadow (juce::Colours::black, 4, {}).drawForPath (g, cp);
            g.setColour (juce::Colour (0xfffff6d6)); g.strokePath (cp, juce::PathStrokeType (2.0f));
        }
        // gain reduction history: limiter (gold) and glue (pale), bands as thin lines
        g.setColour (juce::Colour (0xff0e0d10)); g.fillRoundedRectangle (grArea, 6.0f);
        g.setColour (kGoldDim); g.setFont (uiFont (8.5f));
        g.drawText ("GAIN REDUCTION  -  LIMITER / GLUE / LOW / MID / HIGH", grArea.reduced (8, 3), juce::Justification::topLeft);
        if (! hist.empty())
        {
            const float w = grArea.getWidth() / (float) hist.size(), top = grArea.getY() + 14, h = grArea.getHeight() - 16;
            auto draw = [&] (auto get, juce::Colour c, bool fill)
            {
                juce::Path p; p.startNewSubPath (grArea.getX(), top);
                for (size_t i = 0; i < hist.size(); ++i) p.lineTo (grArea.getX() + w * (float) i, top + h * juce::jlimit (0.0f, 1.0f, get (hist[i]) / 8.0f));
                if (fill) { p.lineTo (grArea.getRight(), top); p.closeSubPath(); g.setColour (c.withAlpha (0.45f)); g.fillPath (p); }
                else { g.setColour (c); g.strokePath (p, juce::PathStrokeType (1.0f)); }
            };
            draw ([] (const MasterHistPoint& p) { return p.limit; }, kGold, true);
            draw ([] (const MasterHistPoint& p) { return p.glue; }, juce::Colour (0xfffff3c4), false);
            draw ([] (const MasterHistPoint& p) { return p.low; }, juce::Colour (0xffd08a4a), false);
            draw ([] (const MasterHistPoint& p) { return p.mid; }, juce::Colour (0xffb0b070), false);
            draw ([] (const MasterHistPoint& p) { return p.high; }, juce::Colour (0xff9fd0ff), false);
        }
    }

    void paintLoudness (juce::Graphics& g, juce::Rectangle<float> a)
    {
        auto yFor = [&] (float l) { return a.getY() + a.getHeight() * juce::jlimit (0.0f, 1.0f, (0.0f - l) / 30.0f); };
        // zones
        g.setColour (kCrush.withAlpha (0.10f)); g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a.getX(), yFor (0), a.getRight(), yFor (-7.5f)));
        g.setColour (kOpt.withAlpha (0.10f)); g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a.getX(), yFor (-7.5f), a.getRight(), yFor (-11.5f)));
        g.setColour (kSafe.withAlpha (0.08f)); g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a.getX(), yFor (-11.5f), a.getRight(), a.getBottom()));
        g.setFont (uiFont (9.0f));
        for (int l = -27; l <= -3; l += 3)
        {
            g.setColour (juce::Colours::white.withAlpha (0.05f)); g.drawHorizontalLine ((int) yFor ((float) l), a.getX(), a.getRight());
            g.setColour (kGoldDark); g.drawText (juce::String (l), (int) a.getX() + 4, (int) yFor ((float) l) - 6, 30, 12, juce::Justification::left);
        }
        g.setColour (kCrush); g.drawText ("CRUSH", a.reduced (8, 4).withHeight (14), juce::Justification::topRight);
        g.setColour (kOpt); g.drawText ("OPTIMAL", a.withTop (yFor (-8.0f)).reduced (8, 0).withHeight (14), juce::Justification::topRight);
        g.setColour (kSafe); g.drawText ("SAFE", a.withTop (yFor (-12.0f)).reduced (8, 0).withHeight (14), juce::Justification::topRight);
        if (history.size() > 1)
        {
            juce::Path p;
            const float w = a.getWidth() / 399.0f;
            const float x0 = a.getRight() - w * (float) (history.size() - 1);
            for (size_t i = 0; i < history.size(); ++i)
            {
                const float x = x0 + w * (float) i, y = yFor (std::max (-30.0f, history[i]));
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (kGold); g.strokePath (p, juce::PathStrokeType (2.0f));
        }
        g.setColour (kInk); g.setFont (uiFont (10.0f));
        g.drawText ("SHORT-TERM LOUDNESS (LUFS) OVER TIME", a.reduced (36, 4).withHeight (14), juce::Justification::topLeft);
    }

    void paintReference (juce::Graphics& g)
    {
        auto d = refDrop.toFloat();
        const float dash[] = { 5.0f, 4.0f };
        juce::Path p; p.addRoundedRectangle (d, 9.0f);
        juce::Path dd; juce::PathStrokeType (1.4f).createDashedStroke (dd, p, dash, 2);
        g.setColour (over ? kGold : kGold.withAlpha (0.45f)); g.fillPath (dd);
        g.setColour (kInk); g.setFont (uiFont (14.0f));
        if (meters.hasReference)
        {
            g.drawText (juce::String (meters.refName), d.reduced (16, 12).withHeight (24), juce::Justification::topLeft);
            g.setColour (kGoldDim); g.setFont (uiFont (11.0f));
            g.drawText ("INTEGRATED " + fmtDb (meters.refInteg, "LUFS") + "   |   PEAK " + fmtDb (meters.refPeak, "dB") + "   |   YOUR MASTER " + fmtDb (meters.integ, "LUFS"),
                        d.reduced (16, 12).withTrimmedTop (32).withHeight (18), juce::Justification::topLeft);
            g.drawText ("ITS SPECTRUM SHOWS AS A BLUE LINE ON THE SPECTRUM TAB", d.reduced (16, 12).withTrimmedTop (54).withHeight (16), juce::Justification::topLeft);
        }
        else
        {
            g.drawText ("DROP A REFERENCE SONG HERE", d.reduced (16, 12).withHeight (24), juce::Justification::topLeft);
            g.setColour (kGoldDim); g.setFont (uiFont (11.0f));
            g.drawText ("A FINISHED TRACK YOU WANT YOURS TO SOUND LIKE  (WAV, AIFF, FLAC, MP3)", d.reduced (16, 12).withTrimmedTop (32).withHeight (18), juce::Justification::topLeft);
        }
        auto lab = [&] (juce::Component& c, const char* t) { g.setColour (kGoldDim); g.setFont (uiFont (9.5f)); g.drawText (t, c.getX(), c.getY() - 15, c.getWidth(), 13, juce::Justification::centredLeft); };
        lab (listen, "LISTEN TO"); lab (monitor, "LISTEN ON");
        const bool checking = getParam (proc, "monitor") > 0.5f || getParam (proc, "dim") > 0.5f || getParam (proc, "listen") > 0.5f;
        if (checking)
        {
            g.setColour (kCrush); g.setFont (uiFont (10.5f));
            g.drawText ("LISTENING MODE IS ON - SET BACK TO MASTER / NORMAL / NO DIM BEFORE YOU EXPORT",
                        juce::Rectangle<int> (monitor.getX(), monitor.getBottom() + 10, monitor.getWidth(), 16), juce::Justification::centredLeft);
        }
    }

    void chooseRef()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a reference song", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        juce::Component::SafePointer<Display> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc) { if (safe != nullptr && fc.getResult().existsAsFile()) safe->loadRef (fc.getResult()); });
    }

    SuiteProcessor& proc;
    MasterApi* api;
    std::function<void (const juce::String&)> status;
    juce::OwnedArray<juce::TextButton> tabs, modes;
    juce::TextButton load { "LOAD" }, clearRef { "X" }, resetBtn { "RESET" };
    Segmented listen, monitor;
    juce::ToggleButton dim, match;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> dimAtt, matchAtt;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> area, refDrop;
    int tab = 0, specMode = 0, histTick = 0;
    bool over = false;
    MasterMeters meters;
    std::vector<float> smooth, refSpec, curve, history;
    std::vector<double> freqs;
    std::vector<MasterHistPoint> hist;
    double specRate = 48000, refRate = 48000;
};

//==============================================================================
// Right-hand loudness column with the SAFE / OPTIMAL / CRUSH zone.
class LoudnessPanel : public juce::Component
{
public:
    void set (const MasterMeters& m) { meters = m; repaint(); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        plate (g, r, 14.0f);
        plateTitle (g, r, "LOUDNESS");
        auto in = r.reduced (16, 0).withTrimmedTop (32);
        // big integrated number
        auto big = in.removeFromTop (70);
        g.setColour (kWell); g.fillRoundedRectangle (big, 10.0f);
        const juce::String bigTxt = meters.integ <= -69.0f ? juce::String ("--") : juce::String (meters.integ, 1);
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (40.0f), bigTxt, 0.0f, 0.0f);
        juce::Path tp; ga.createPath (tp);
        auto tb = tp.getBounds();
        tp.applyTransform (juce::AffineTransform::translation (big.getX() + 16 - tb.getX(), big.getCentreY() - tb.getCentreY()));
        tb = tp.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, tb.getY(), juce::Colour (0xffb9852a), 0, tb.getBottom(), false);
        lg.addColour (0.5, juce::Colour (0xfff0c766));
        g.setGradientFill (lg); g.fillPath (tp);
        g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
        g.drawText ("LUFS", juce::Rectangle<float> (tb.getRight() + 8, big.getY() + 22, 60, 14), juce::Justification::left);
        g.drawText ("INTEGRATED", juce::Rectangle<float> (tb.getRight() + 8, big.getY() + 36, 90, 14), juce::Justification::left);
        in.removeFromTop (10);
        // rows
        auto row = [&] (const juce::String& name, const juce::String& val)
        {
            auto rr = in.removeFromTop (20);
            g.setColour (kGoldDim); g.setFont (uiFont (10.0f)); g.drawText (name, rr, juce::Justification::centredLeft);
            g.setColour (kInk); g.setFont (uiFont (12.0f)); g.drawText (val, rr, juce::Justification::centredRight);
        };
        row ("SHORT-TERM", fmtDb (meters.shortTerm, "LUFS"));
        row ("MOMENTARY", fmtDb (meters.momentary, "LUFS"));
        row ("TRUE PEAK", fmtDb (meters.truePeak, "dBTP"));
        row ("RMS", fmtDb (meters.rms, "dB"));
        row ("PLR  /  CREST", meters.integ <= -69.0f ? juce::String ("--") : juce::String (meters.plr, 1) + "  /  " + juce::String (meters.crest, 1));
        row ("INPUT", fmtDb (meters.inInteg, "LUFS"));
        row ("AUTO INPUT GAIN", (meters.autoGainDb >= 0 ? "+" : "") + juce::String (meters.autoGainDb, 1) + " dB");
        in.removeFromTop (12);
        // zone meter
        auto z = in.removeFromTop (34);
        const float w3 = z.getWidth() / 3.0f;
        const juce::Colour cols[3] = { kSafe, kOpt, kCrush };
        const char* names[3] = { "SAFE", "OPTIMAL", "CRUSH" };
        for (int k = 0; k < 3; ++k)
        {
            auto seg = juce::Rectangle<float> (z.getX() + w3 * (float) k, z.getY(), w3, z.getHeight()).reduced (2.0f, 0);
            const bool on = meters.zone == k && meters.shortTerm > -60.0f;
            g.setColour (on ? cols[k] : cols[k].withAlpha (0.15f)); g.fillRoundedRectangle (seg, 6.0f);
            if (on) juce::DropShadow (cols[k].withAlpha (0.6f), 10, {}).drawForRectangle (g, seg.toNearestInt());
            g.setColour (on ? juce::Colour (0xff101010) : cols[k].withAlpha (0.8f)); g.setFont (uiFont (10.5f));
            g.drawText (names[k], seg, juce::Justification::centred);
        }
        // where we are inside the zones (-20 .. -4 LUFS)
        if (meters.shortTerm > -60.0f)
        {
            const float pos = juce::jlimit (0.0f, 1.0f, (meters.shortTerm + 20.0f) / 16.0f);
            const float x = z.getX() + z.getWidth() * pos;
            g.setColour (juce::Colours::white); g.fillRect (x - 1.0f, z.getBottom() + 3, 2.0f, 6.0f);
        }
    }
private:
    MasterMeters meters;
};

//==============================================================================
class Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (SuiteProcessor& p)
        : proc (p), api (dynamic_cast<MasterApi*> (&p.getEngine())),
          display (p, api, [this] (const juce::String& s) { showStatus (s); }),
          warmBand (p, "warmthband", { "LOWS", "FULL", "HIGHS" }), warmModel (p, "warmthmodel", { "DENSE", "RICH", "PURE", "RASP" })
    {
        addAndMakeVisible (display); addAndMakeVisible (loudPanel);
        addAndMakeVisible (warmBand); addAndMakeVisible (warmModel);
        warmBand.setTooltip ("Where the saturation goes: lows (20-337 Hz), the full range, or highs (1.5-20 kHz)");
        warmModel.setTooltip ("Saturation flavour");
        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        presets.getProperties().set ("gold", true);
        presets.onChange = [this] { proc.loadPreset (presets.getSelectedId() - 1); };
        addAndMakeVisible (presets);

        auto knob = [this] (const char* id, const char* t, const char* hint)
        { knobs.push_back (std::make_unique<KnobCell> (proc, id, t, hint)); addAndMakeVisible (*knobs.back()); };
        // 0-6 EQ | 7-9 cleanup | 10-12 limiter | 13-15 dynamics | 16-17 colour | 18-19 stereo/input
        knob ("low", "LOW", "100 Hz"); knob ("mid", "MID", "1.2 kHz"); knob ("high", "HIGH", "9 kHz"); knob ("shine", "SHINE", "AIR");
        knob ("lowcomp", "LOW COMP", ""); knob ("midcomp", "MID COMP", ""); knob ("highcomp", "HIGH COMP", "");
        knob ("tame", "TAME", "HARSH HIGHS"); knob ("clear", "CLEAR", "LOW MUD"); knob ("vintage", "VINTAGE", "CLASSIC COLOUR");
        knob ("loudness", "LOUDNESS", "PUSH"); knob ("ceiling", "CEILING", "MAX PEAK"); knob ("edge", "EDGE", "SMOOTH < > CLIP");
        knob ("glue", "GLUE", "SMOOTH COMP"); knob ("lift", "LIFT", "QUIET PARTS UP"); knob ("bind", "BIND", "COHESION");
        knob ("warmth", "WARMTH", "SATURATION"); knob ("tape", "TAPE", "WARM < > TIGHT");
        knob ("width", "WIDTH", "LOWS STAY CENTRED"); knob ("input", "INPUT", "TRIM");
        auto tgl = [this] (juce::ToggleButton& b, const char* id, const char* text, const char* tip)
        {
            b.setButtonText (text); b.setTooltip (tip); addAndMakeVisible (b);
            atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, b));
        };
        tgl (autoIn, "autoin", "AUTO INPUT", "Sets the level going in automatically, so every control works the same on any song");
        // header switches
        for (auto* b : { &bypass, &unity }) { b->setClickingTogglesState (true); addAndMakeVisible (b); }
        bypass.setTooltip ("Hear your song without GOLD MASTER");
        unity.setTooltip ("Play the master at the same loudness as your song, so you hear the difference and not just 'louder'");
        atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "bypass", bypass));
        atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "unity", unity));
        for (int s = 0; s < 3; ++s)
        {
            auto* b = snapBtns.add (new juce::TextButton (juce::String::charToString ((juce::juce_wchar) ('A' + s))));
            b->onClick = [this, s] { switchSnapshot (s); };
            b->setTooltip ("Snapshot " + juce::String::charToString ((juce::juce_wchar) ('A' + s)) + " - keep different versions of your master and flip between them");
            addAndMakeVisible (b);
        }
        copySnap.onClick = [this] { copyMenu(); };
        copySnap.setTooltip ("Copy the current snapshot into another one");
        addAndMakeVisible (copySnap);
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
        // small gain-reduction / activity bars under some knobs
        auto bar = [&] (juce::Rectangle<int> rr, float db, float maxDb)
        {
            auto f = rr.toFloat();
            g.setColour (kWell); g.fillRoundedRectangle (f, 2.0f);
            g.setColour (kGold); g.fillRoundedRectangle (f.withWidth (f.getWidth() * juce::jlimit (0.0f, 1.0f, db / maxDb)), 2.0f);
        };
        bar (grBar[0], meters.grLow, 8); bar (grBar[1], meters.grMid, 8); bar (grBar[2], meters.grHigh, 8);
        bar (grBar[3], meters.tameDb, 8); bar (grBar[4], meters.clearDb, 8);
        bar (grBar[5], meters.grGlue, 8); bar (grBar[6], meters.liftDb, 8);
        // limiter GR meter
        auto lm = limMeter.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (lm, 4.0f);
        const float h = lm.getHeight() * juce::jlimit (0.0f, 1.0f, meters.grLimit / 12.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff3c4), 0, lm.getY(), kGold, 0, lm.getBottom(), false));
        g.fillRoundedRectangle (lm.withHeight (h), 4.0f);
        g.setColour (kGoldDim); g.setFont (uiFont (8.5f));
        g.drawText ("GR", limMeter.translated (0, -14).withHeight (12), juce::Justification::centred);
        g.drawText (juce::String (meters.grLimit, 1), limMeter.translated (-10, limMeter.getHeight() + 2).withWidth (limMeter.getWidth() + 20).withHeight (12), juce::Justification::centred);
        // auto input readout
        g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
        g.drawText ("AUTO IN " + juce::String (meters.autoGainDb >= 0 ? "+" : "") + juce::String (meters.autoGainDb, 1) + " dB" + (meters.unityDb != 0.0f ? "   |   UNITY " + juce::String (meters.unityDb, 1) + " dB" : juce::String()),
                    autoText, juce::Justification::centredLeft);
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
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (44.0f), "GOLD MASTER", 24.0f, 48.0f);
        juce::Path logo; ga.createPath (logo);
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 8, { 0, 5 }).drawForPath (g, logo);
        g.setColour (juce::Colour (0xff3a2706)); g.fillPath (logo, juce::AffineTransform::translation (0, 2.5f));
        auto lb = logo.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, lb.getY(), juce::Colour (0xffb9852a), 0, lb.getBottom(), false);
        lg.addColour (0.40, juce::Colour (0xfff0c766)); lg.addColour (0.55, juce::Colour (0xff9a6a18)); lg.addColour (0.80, juce::Colour (0xffffe39a));
        g.setGradientFill (lg); g.fillPath (logo);
        g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
        g.drawText ("M A S T E R I N G", (int) lb.getRight() + 16, 30, 160, 14, juce::Justification::centredLeft);
        for (auto& pr : { eqArea, cleanArea, limArea, dynArea, colArea, stArea }) plate (g, pr.toFloat(), 14.0f);
        plateTitle (g, eqArea.toFloat(), "EQ  +  BAND COMPRESSION");
        plateTitle (g, cleanArea.toFloat(), "CLEAN UP");
        plateTitle (g, limArea.toFloat(), "LIMITER");
        plateTitle (g, dynArea.toFloat(), "DYNAMICS");
        plateTitle (g, colArea.toFloat(), "COLOUR");
        plateTitle (g, stArea.toFloat(), "STEREO  +  INPUT");
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        g.drawText ("RANGE", warmBand.getX(), warmBand.getY() - 15, 100, 13, juce::Justification::centredLeft);
        g.drawText ("MODEL", warmModel.getX(), warmModel.getY() - 15, 100, 13, juce::Justification::centredLeft);
        g.drawText ("SNAPSHOTS", snapBtns[0]->getX(), snapBtns[0]->getY() - 13, 120, 12, juce::Justification::centredLeft);
    }

    void resized() override
    {
        presets.setBounds (kW - 18 - 210, 16, 210, 36);
        unity.setBounds (presets.getX() - 10 - 86, 16, 86, 36);
        bypass.setBounds (unity.getX() - 8 - 86, 16, 86, 36);
        for (int s = 0; s < 3; ++s) snapBtns[s]->setBounds (bypass.getX() - 20 - 64 - 3 * 40 + s * 40, 20, 36, 30);
        copySnap.setBounds (bypass.getX() - 20 - 64, 20, 60, 30);
        statusArea = { 360, 20, snapBtns[0]->getX() - 370, 28 };
        display.setBounds (18, 76, 804, 330);
        loudPanel.setBounds (832, 76, kW - 18 - 832, 330);
        eqArea = { 18, 416, 480, 166 };  cleanArea = { 508, 416, 250, 166 };  limArea = { 768, 416, kW - 18 - 768, 166 };
        dynArea = { 18, 592, 250, 166 }; colArea = { 278, 592, 480, 166 };   stArea = { 768, 592, kW - 18 - 768, 166 };
        bg = {};
        const int kw = 66, ky = 30, kh = 118;
        for (int i = 0; i < 7; ++i) knobs[(size_t) i]->setBounds (eqArea.getX() + 9 + i * kw, eqArea.getY() + ky, kw, kh);
        for (int i = 0; i < 3; ++i) grBar[i] = { eqArea.getX() + 9 + (4 + i) * kw + 10, eqArea.getY() + ky + kh + 2, kw - 20, 5 };
        for (int i = 0; i < 3; ++i) knobs[(size_t) (7 + i)]->setBounds (cleanArea.getX() + 8 + i * 78, cleanArea.getY() + ky, 78, kh);
        grBar[3] = { cleanArea.getX() + 8 + 12, cleanArea.getY() + ky + kh + 2, 54, 5 };
        grBar[4] = { cleanArea.getX() + 8 + 78 + 12, cleanArea.getY() + ky + kh + 2, 54, 5 };
        knobs[10]->setBounds (limArea.getX() + 10, limArea.getY() + ky - 4, 120, kh + 8);
        knobs[11]->setBounds (limArea.getX() + 136, limArea.getY() + ky, 96, kh);
        knobs[12]->setBounds (limArea.getX() + 236, limArea.getY() + ky, 110, kh);
        limMeter = { limArea.getRight() - 34, limArea.getY() + 46, 14, 92 };
        for (int i = 0; i < 3; ++i) knobs[(size_t) (13 + i)]->setBounds (dynArea.getX() + 8 + i * 78, dynArea.getY() + ky, 78, kh);
        grBar[5] = { dynArea.getX() + 8 + 12, dynArea.getY() + ky + kh + 2, 54, 5 };
        grBar[6] = { dynArea.getX() + 8 + 78 + 12, dynArea.getY() + ky + kh + 2, 54, 5 };
        knobs[16]->setBounds (colArea.getX() + 8, colArea.getY() + ky, 92, kh);
        warmBand.setBounds (colArea.getX() + 108, colArea.getY() + 52, 220, 30);
        warmModel.setBounds (colArea.getX() + 108, colArea.getY() + 112, 220, 30);
        knobs[17]->setBounds (colArea.getX() + 340, colArea.getY() + ky, 130, kh);
        knobs[18]->setBounds (stArea.getX() + 10, stArea.getY() + ky, 110, kh);
        knobs[19]->setBounds (stArea.getX() + 124, stArea.getY() + ky, 96, kh);
        autoIn.setBounds (stArea.getX() + 232, stArea.getY() + 60, 150, 26);
        autoText = { stArea.getX() + 232, stArea.getY() + 96, stArea.getWidth() - 244, 18 };
    }

private:
    // ---- A/B/C snapshots (all settings except the listening switches)
    static bool isSnapParam (const std::string& id) { return id != "bypass" && id != "unity" && id != "monitor" && id != "dim" && id != "listen" && id != "matchref"; }
    std::string captureSettings()
    {
        std::string s;
        for (auto& prm : proc.def.params) if (isSnapParam (prm.id)) s += prm.id + "=" + juce::String (getParam (proc, prm.id), 5).toStdString() + ";";
        return s;
    }
    void applySettings (const std::string& s)
    {
        juce::StringArray items; items.addTokens (juce::String (s), ";", "");
        for (auto& it : items)
        {
            const auto id = it.upToFirstOccurrenceOf ("=", false, false), v = it.fromFirstOccurrenceOf ("=", false, false);
            if (id.isNotEmpty() && isSnapParam (id.toStdString())) setParam (proc, id, (float) v.getDoubleValue());
        }
    }
    void switchSnapshot (int s)
    {
        if (api == nullptr) return;
        const int cur = api->activeSnapshot();
        api->setSnapshot (cur, captureSettings());
        if (s == cur) { showStatus ("Snapshot " + juce::String::charToString ((juce::juce_wchar) ('A' + s)) + " saved"); return; }
        const auto target = api->getSnapshot (s);
        if (target.empty()) api->setSnapshot (s, captureSettings());   // first visit: start from the current settings
        else applySettings (target);
        api->setActiveSnapshot (s);
        showStatus ("Snapshot " + juce::String::charToString ((juce::juce_wchar) ('A' + s)));
    }
    void copyMenu()
    {
        if (api == nullptr) return;
        const int cur = api->activeSnapshot();
        juce::PopupMenu m;
        for (int s = 0; s < 3; ++s)
            if (s != cur) m.addItem (s + 1, "Copy " + juce::String::charToString ((juce::juce_wchar) ('A' + cur)) + " to " + juce::String::charToString ((juce::juce_wchar) ('A' + s)));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&copySnap), [this, cur] (int r)
        {
            if (r <= 0 || api == nullptr) return;
            api->setSnapshot (r - 1, captureSettings());
            showStatus ("Copied " + juce::String::charToString ((juce::juce_wchar) ('A' + cur)) + " to " + juce::String::charToString ((juce::juce_wchar) ('A' + r - 1)));
        });
    }
    void showStatus (const juce::String& s) { status = s; statusAlpha = 5.0f; repaint (statusArea); }

    void timerCallback() override
    {
        if (api != nullptr)
        {
            api->getMeters (meters);
            loudPanel.set (meters);
            display.update();
            const int act = api->activeSnapshot();
            for (int s = 0; s < 3; ++s) if ((bool) snapBtns[s]->getProperties()["hot"] != (s == act)) { snapBtns[s]->getProperties().set ("hot", s == act); snapBtns[s]->repaint(); }
            // reload the reference from last time
            if (! triedRef)
            {
                triedRef = true;
                const auto path = juce::String (api->referencePath());
                if (! meters.hasReference && path.isNotEmpty() && juce::File (path).existsAsFile()) display.loadRef (juce::File (path));
            }
        }
        repaint (eqArea); repaint (cleanArea); repaint (limArea); repaint (dynArea); repaint (stArea);
        if (statusAlpha > 0) { statusAlpha -= 1.0f / 30.0f; repaint (statusArea); if (statusAlpha <= 0) status.clear(); }
        if (presets.getSelectedId() != proc.getCurrentProgram() + 1)
            presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    }

    SuiteProcessor& proc;
    MasterApi* api;
    Display display;
    LoudnessPanel loudPanel;
    Segmented warmBand, warmModel;
    juce::ComboBox presets;
    juce::TextButton bypass { "BYPASS" }, unity { "UNITY" }, copySnap { "COPY" };
    juce::OwnedArray<juce::TextButton> snapBtns;
    juce::ToggleButton autoIn;
    std::vector<std::unique_ptr<KnobCell>> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> atts;
    juce::Rectangle<int> eqArea, cleanArea, limArea, dynArea, colArea, stArea, statusArea, limMeter, autoText;
    juce::Rectangle<int> grBar[7];
    juce::Image bg;
    juce::String status;
    float statusAlpha = 0;
    MasterMeters meters;
    bool triedRef = false;
};

//==============================================================================
class MasterEditor : public juce::AudioProcessorEditor
{
public:
    explicit MasterEditor (SuiteProcessor& p) : juce::AudioProcessorEditor (&p), content (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        tooltips.setLookAndFeel (&lnf);
        setResizable (true, true);
        setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / (double) kH);
        setSize (kW, kH);
    }
    ~MasterEditor() override { tooltips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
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

juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor& p) { return new MasterEditor (p); }

} // namespace suite
