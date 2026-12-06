// GOLD GROOVE - "Black & Gold" editor:
//   header     logo | status | presets
//   generator  genre (< name >) | source | bars | complexity, energy | fills | LEARN GROOVE drop | GENERATE + loop history
//   pattern    lane strip (select / M / S / NEW) | 16-step grid per bar page (velocity, rolls, timing)
//   bottom     LANE (sample, level, pitch, decay, pan, nudge) | SWING ENGINE | MASTER | EXPORT (play, drag loop / stems / MIDI)
// Plugged in through SuiteProcessor::createEditor() when SUITE_CUSTOM_EDITOR is defined.
#include "juce/SuiteProcessor.h"
#include "GrooveApi.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1180, kH = 746;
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
constexpr int kGenreCount = 13;
constexpr float kGenreSwingPct[kGenreCount] = { 54, 56, 52, 60, 56, 55, 55, 58, 50, 58, 56, 57, 64 };
constexpr int kGenreKit[kGenreCount] = { 0, 2, 3, 1, 1, 3, 2, 1, 4, 5, 2, 5, 0 };
const char* kGenreBlurb[kGenreCount] = { "4/4  |  120-128 BPM", "4/4, LAID BACK  |  118-124 BPM", "4/4, ROLLING  |  124-130 BPM", "2-STEP SHUFFLE  |  130-136 BPM",
                               "4/4 + OPEN HATS  |  128-134 BPM", "4/4 BOUNCE  |  135-142 BPM", "TRIBAL PERCS  |  118-124 BPM", "BROKEN BEATS  |  130-136 BPM" ,
                               "HALF-TIME, HAT ROLLS  |  130-160 BPM", "BOOM BAP  |  85-95 BPM", "SMOOTH POCKET  |  65-100 BPM", "VINTAGE BREAKS  |  80-100 BPM", "SHUFFLE & CHOPS  |  70-140 BPM" };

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
double bpmFromName (const juce::String& name)
{
    const auto lower = name.toLowerCase();
    int at = lower.indexOf ("bpm");
    while (at >= 0)
    {
        int e = at; while (e > 0 && (lower[e - 1] == ' ' || lower[e - 1] == '_' || lower[e - 1] == '-')) --e;
        int s = e; while (s > 0 && juce::CharacterFunctions::isDigit (lower[s - 1])) --s;
        if (e > s) { const double v = lower.substring (s, e).getDoubleValue(); if (v >= 60 && v <= 200) return v; }
        at = lower.indexOf (at + 3, "bpm");
    }
    return 0.0;
}
bool writeWav (const juce::File& f, const std::vector<float>& L, const std::vector<float>& R, double rate)
{
    f.deleteFile();
    std::unique_ptr<juce::FileOutputStream> out (f.createOutputStream());
    if (out == nullptr) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.get(), rate, 2, 24, {}, 0));
    if (w == nullptr) return false;
    out.release();
    juce::AudioBuffer<float> b (2, (int) L.size());
    b.copyFrom (0, 0, L.data(), (int) L.size()); b.copyFrom (1, 0, R.data(), (int) R.size());
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}
bool writeMidi (Engine& eng, double bpm, const juce::File& f)
{
    std::vector<MidiNoteOut> notes;
    if (! eng.getMidiExport (notes) || notes.empty()) return false;
    const int tpq = 960;
    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / juce::jmax (1.0, bpm))), 0.0);
    for (const auto& n : notes)
    {
        seq.addEvent (juce::MidiMessage::noteOn (10, n.pitch, (juce::uint8) juce::jlimit (1, 127, (int) (n.velocity * 127.0f))), n.startBeat * tpq);
        seq.addEvent (juce::MidiMessage::noteOff (10, n.pitch), (n.startBeat + n.lengthBeats) * tpq);
    }
    seq.updateMatchedPairs();
    juce::MidiFile mf; mf.setTicksPerQuarterNote (tpq); mf.addTrack (seq);
    f.deleteFile();
    juce::FileOutputStream out (f);
    if (! out.openedOk() || ! mf.writeTo (out)) return false;
    out.flush();
    return true;
}

//==============================================================================
// A gold tile you drag into the DAW (loop WAV, stems, MIDI).
class DragTile : public juce::Component
{
public:
    DragTile (juce::String t, juce::String s) : title (std::move (t)), sub (std::move (s)) {}
    std::function<juce::StringArray()> makeFiles;
    std::function<void (const juce::String&)> onStatus;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        juce::Path o; o.addRoundedRectangle (r, 8.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 8, { 0, 4 }).drawForPath (g, o);
        if (hover) juce::DropShadow (kGold.withAlpha (0.4f), 12, {}).drawForPath (g, o);
        g.setGradientFill (goldGradient (r)); g.fillPath (o);
        auto in = r.reduced (2.2f);
        juce::Path ip; ip.addRoundedRectangle (in, 6.5f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (hover ? 0xff38322a : 0xff2a2620), 0, in.getY(), juce::Colour (0xff111013), 0, in.getBottom(), false));
        g.fillPath (ip);
        // little arrow icon
        juce::Path ar;
        const float cx = in.getX() + 16, cy = in.getCentreY();
        ar.addTriangle (cx - 6, cy - 1, cx + 6, cy - 1, cx, cy + 7);
        g.setColour (kGold); g.fillPath (ar); g.fillRect (cx - 2, cy - 9, 4.0f, 9.0f);
        g.setColour (kInk); g.setFont (uiFont (12.5f));
        g.drawText (title, in.withTrimmedLeft (32).withTrimmedBottom (in.getHeight() * 0.45f), juce::Justification::bottomLeft);
        g.setColour (kGoldDim); g.setFont (uiFont (8.5f));
        g.drawText (sub, in.withTrimmedLeft (32).withTrimmedTop (in.getHeight() * 0.58f), juce::Justification::topLeft);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { started = false; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (started || e.getDistanceFromDragStart() < 6 || ! makeFiles) return;
        started = true;
        const auto files = makeFiles();
        if (files.isEmpty()) { if (onStatus) onStatus ("Nothing to export yet"); return; }
        juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! started && e.mouseWasClicked() && onStatus) onStatus ("Click and drag this tile into FL Studio (playlist or channel rack)");
    }
private:
    juce::String title, sub;
    bool hover = false, started = false;
};

//==============================================================================
// The step grid: 8 lanes x 16 steps (one bar at a time).
class StepGrid : public juce::Component
{
public:
    explicit StepGrid (GrooveApi* a) : api (a) {}
    std::function<void (int)> onLaneTouched;
    int page = 0;

    void update (const GroovePattern& p, const GrooveInfo& in)
    {
        bool changed = p.steps != pat.steps;
        for (int l = 0; l < kGrooveLanes && ! changed; ++l)
            for (int s = 0; s < p.steps; ++s)
            {
                const auto& a = p.lane[(size_t) l][(size_t) s]; const auto& b = pat.lane[(size_t) l][(size_t) s];
                if (a.vel != b.vel || a.ratchet != b.ratchet || a.offset != b.offset) { changed = true; break; }
            }
        const int ps = in.playStep < 0 ? -1 : (int) in.playStep;
        if (changed || ps != playStep || selLane != shownSel) { pat = p; playStep = ps; shownSel = selLane; repaint(); }
    }
    int selLane = 0;

    void paint (juce::Graphics& g) override
    {
        const float cw = (float) getWidth() / 16.0f, rh = (float) getHeight() / (float) kGrooveLanes;
        for (int l = 0; l < kGrooveLanes; ++l)
        {
            if (l == selLane) { g.setColour (kGold.withAlpha (0.06f)); g.fillRect (0.0f, rh * (float) l, (float) getWidth(), rh); }
            for (int c = 0; c < 16; ++c)
            {
                const int s = page * 16 + c;
                auto r = juce::Rectangle<float> (cw * (float) c, rh * (float) l, cw, rh).reduced (2.5f, 3.0f);
                const bool beat = (c / 4) % 2 == 0;
                const bool inRange = s < pat.steps;
                g.setColour (! inRange ? juce::Colour (0xff09080a) : beat ? juce::Colour (0xff1d1a1e) : juce::Colour (0xff141216));
                g.fillRoundedRectangle (r, 4.0f);
                g.setColour (juce::Colour (0xff2e2820)); g.drawRoundedRectangle (r, 4.0f, 1.0f);
                if (! inRange) continue;
                const auto& st = pat.lane[(size_t) l][(size_t) s];
                if (st.vel > 0)
                {
                    const float v = st.vel / 127.0f;
                    auto fill = r.reduced (1.5f);
                    const float sh = (float) st.offset / 100.0f * cw * 0.5f;
                    fill = fill.translated (sh, 0);
                    auto lit = fill.withTop (fill.getBottom() - fill.getHeight() * (0.25f + 0.75f * v));
                    juce::ColourGradient cg (juce::Colour (0xfffff3c4), 0, lit.getY(), juce::Colour (0xffa8731c), 0, lit.getBottom(), false);
                    cg.addColour (0.5, kGold);
                    g.setGradientFill (cg); g.fillRoundedRectangle (lit, 3.0f);
                    g.setColour (kGold.withAlpha (0.35f)); g.drawRoundedRectangle (fill, 3.0f, 1.0f);
                    if (st.ratchet > 1)
                    {
                        g.setColour (juce::Colour (0xff1a1206));
                        for (int k = 1; k < st.ratchet; ++k) { const float x = fill.getX() + fill.getWidth() * (float) k / (float) st.ratchet; g.drawLine (x, lit.getY() + 2, x, lit.getBottom() - 2, 2.0f); }
                    }
                }
                if (s == playStep) { g.setColour (juce::Colours::white.withAlpha (0.16f)); g.fillRoundedRectangle (r, 4.0f); }
            }
        }
        // bar line at the beats
        g.setColour (kGold.withAlpha (0.18f));
        for (int b = 1; b < 4; ++b) g.drawVerticalLine ((int) (cw * (float) b * 4.0f), 0.0f, (float) getHeight());
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (api == nullptr) return;
        const int l = laneAt (e.y), s = stepAt (e.x);
        if (l < 0 || s < 0 || s >= pat.steps) { mode = None; return; }
        selLane = l; if (onLaneTouched) onLaneTouched (l);
        api->beginEdit();
        auto st = pat.lane[(size_t) l][(size_t) s];
        downLane = l; downStep = s; downVel = st.vel; dragged = false;
        if (e.mods.isPopupMenu())
        {
            if (st.vel == 0) st.vel = 100;
            st.ratchet = (uint8_t) (st.ratchet >= 4 ? 1 : st.ratchet + 1);
            set (l, s, st); mode = None; return;
        }
        if (st.vel == 0) { st.vel = defaultVel (l, s); st.ratchet = 1; st.offset = 0; set (l, s, st); mode = Paint; }
        else mode = Adjust;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == None || api == nullptr) return;
        if (e.getDistanceFromDragStart() > 3) dragged = true;
        if (mode == Paint)
        {
            const int s = stepAt (e.x);
            if (s >= 0 && s < pat.steps && pat.lane[(size_t) downLane][(size_t) s].vel == 0)
            { GrooveStep st; st.vel = defaultVel (downLane, s); set (downLane, s, st); }
        }
        else if (mode == Adjust)
        {
            auto st = pat.lane[(size_t) downLane][(size_t) downStep];
            st.vel = (uint8_t) juce::jlimit (1, 127, downVel - e.getDistanceFromDragStartY());
            set (downLane, downStep, st);
        }
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (mode == Adjust && ! dragged) { GrooveStep st; set (downLane, downStep, st); }   // click = off
        mode = None;
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        // wheel over a step: nudge its timing
        const int l = laneAt (e.y), s = stepAt (e.x);
        if (api == nullptr || l < 0 || s < 0 || s >= pat.steps) return;
        auto st = pat.lane[(size_t) l][(size_t) s];
        if (st.vel == 0) return;
        api->beginEdit();
        st.offset = (int8_t) juce::jlimit (-45, 45, (int) st.offset + (w.deltaY > 0 ? 3 : -3));
        set (l, s, st);
    }

private:
    enum Mode { None, Paint, Adjust };
    int laneAt (int y) const { const int l = y * kGrooveLanes / juce::jmax (1, getHeight()); return l >= 0 && l < kGrooveLanes ? l : -1; }
    int stepAt (int x) const { const int c = x * 16 / juce::jmax (1, getWidth()); return c >= 0 && c < 16 ? page * 16 + c : -1; }
    static uint8_t defaultVel (int lane, int s) { return (uint8_t) (lane == 3 || lane == 5 ? ((s & 3) == 2 ? 105 : 80) : 110); }
    void set (int l, int s, const GrooveStep& st) { api->setStep (l, s, st); pat.lane[(size_t) l][(size_t) s] = st; repaint(); }

    GrooveApi* api;
    GroovePattern pat;
    int playStep = -1, shownSel = -1;
    Mode mode = None;
    int downLane = 0, downStep = 0, downVel = 0;
    bool dragged = false;
};

//==============================================================================
// Lane names down the side: click to select (and hear it), M / S, dice = new pattern for this lane.
class LaneStrip : public juce::Component
{
public:
    LaneStrip (SuiteProcessor& p, GrooveApi* a) : api (a)
    {
        for (int l = 0; l < kGrooveLanes; ++l)
        {
            auto* m = mutes.add (new juce::TextButton ("M"));
            auto* s = solos.add (new juce::TextButton ("S"));
            auto* d = dice.add (new juce::TextButton ("NEW"));
            m->setClickingTogglesState (true); s->setClickingTogglesState (true);
            m->setTooltip ("Mute"); s->setTooltip ("Solo"); d->setTooltip ("New pattern for this lane only");
            d->onClick = [this, l] { if (onDice) onDice (l); };
            for (auto* b : { m, s, d }) addAndMakeVisible (b);
            atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "mute" + juce::String (l), *m));
            atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "solo" + juce::String (l), *s));
        }
    }
    std::function<void (int)> onSelect, onDice;
    int selLane = 0;
    void setLights (const std::array<float, kGrooveLanes>& lv)
    {
        bool ch = false;
        for (int l = 0; l < kGrooveLanes; ++l) if (std::abs (lv[(size_t) l] - lights[(size_t) l]) > 0.03f) ch = true;
        if (ch) { lights = lv; repaint(); }
    }
    void resized() override
    {
        const float rh = (float) getHeight() / (float) kGrooveLanes;
        for (int l = 0; l < kGrooveLanes; ++l)
        {
            const int y = (int) (rh * (float) l), h = (int) rh;
            dice[l]->setBounds (getWidth() - 50, y + 4, 46, h - 8);
            solos[l]->setBounds (getWidth() - 50 - 32, y + 4, 30, h - 8);
            mutes[l]->setBounds (getWidth() - 50 - 64, y + 4, 30, h - 8);
        }
    }
    void paint (juce::Graphics& g) override
    {
        const float rh = (float) getHeight() / (float) kGrooveLanes;
        for (int l = 0; l < kGrooveLanes; ++l)
        {
            auto r = juce::Rectangle<float> (0, rh * (float) l, (float) getWidth() - 118, rh).reduced (2.0f, 3.0f);
            const bool sel = l == selLane;
            g.setColour (sel ? juce::Colour (0xff2a2418) : juce::Colour (0xff151316)); g.fillRoundedRectangle (r, 5.0f);
            g.setColour (sel ? kGold : juce::Colour (0xff3a3226)); g.drawRoundedRectangle (r, 5.0f, sel ? 1.5f : 1.0f);
            // light
            const float lv = juce::jlimit (0.0f, 1.0f, lights[(size_t) l]);
            auto dot = juce::Rectangle<float> (10, 10).withCentre ({ r.getX() + 13, r.getCentreY() });
            g.setColour (juce::Colour (0xff0b0a0d)); g.fillEllipse (dot);
            if (lv > 0.02f) { g.setColour (kGold.withAlpha (lv)); g.fillEllipse (dot.reduced (1.0f)); }
            g.setColour (sel ? kInk : kGoldDim); g.setFont (uiFont (11.5f));
            g.drawText (grooveLaneName (l), r.withTrimmedLeft (26), juce::Justification::centredLeft);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int l = (int) ((float) e.y / ((float) getHeight() / (float) kGrooveLanes));
        if (l < 0 || l >= kGrooveLanes || e.x > getWidth() - 118) return;
        selLane = l; repaint();
        if (api) api->auditionLane (l, 0.9f);
        if (onSelect) onSelect (l);
    }
private:
    GrooveApi* api;
    juce::OwnedArray<juce::TextButton> mutes, solos, dice;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> atts;
    std::array<float, kGrooveLanes> lights {};
};

//==============================================================================
// Selected lane: its sound (drop your own sample) and level / pitch / decay / pan / nudge.
class LanePanel : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    LanePanel (SuiteProcessor& p, GrooveApi* a, std::function<void (const juce::String&)> st) : proc (p), api (a), status (std::move (st))
    {
        load.onClick = [this] { choose(); };
        clear.onClick = [this] { if (api) { api->clearLaneSample (lane); status (juce::String (grooveLaneName (lane)) + " back to the kit sound"); } };
        load.setTooltip ("Load your own sample for this lane (or drag one onto this panel)");
        clear.setTooltip ("Back to the kit sound");
        addAndMakeVisible (load); addAndMakeVisible (clear);
        setLane (0);
    }
    void setLane (int l)
    {
        lane = l;
        knobs.clear();
        const juce::String n (l);
        auto add = [&] (const juce::String& id, const char* t, const char* h)
        { knobs.push_back (std::make_unique<KnobCell> (proc, id + n, t, h)); addAndMakeVisible (*knobs.back()); };
        add ("lvl", "LEVEL", ""); add ("pitch", "PITCH", "SEMITONES"); add ("decay", "DECAY", "LENGTH"); add ("pan", "PAN", "L / R"); add ("nudge", "NUDGE", "EARLY / LATE");
        resized(); refresh(); repaint();
    }
    void refresh()
    {
        if (api == nullptr) return;
        GrooveLaneView v; api->getLane (lane, v);
        if (v.name != view.name || v.user != view.user || v.peaks != view.peaks) { view = v; clear.setEnabled (view.user); repaint(); }
    }
    void resized() override
    {
        const int w = getWidth();
        clear.setBounds (w - 14 - 30, 30, 30, 50);
        load.setBounds (clear.getX() - 6 - 58, 30, 58, 50);
        wave = { 14, 30, load.getX() - 8 - 14, 50 };
        for (size_t i = 0; i < knobs.size(); ++i) knobs[i]->setBounds (8 + (int) i * 84, 88, 84, 110);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        plate (g, r, 14.0f);
        plateTitle (g, r, juce::String ("LANE: ") + grooveLaneName (lane));
        g.setColour (view.user ? kGold : kGoldDark); g.setFont (uiFont (9.5f));
        g.drawText (view.user ? "YOUR SAMPLE" : "KIT SOUND  -  DROP A SAMPLE TO REPLACE", r.withTrimmedRight (16).withHeight (30), juce::Justification::centredRight);
        auto wv = wave.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (wv, 8.0f);
        g.setColour (dragOver ? kGold : juce::Colour (0xff3a3226)); g.drawRoundedRectangle (wv, 8.0f, dragOver ? 2.0f : 1.0f);
        if (! view.peaks.empty())
        {
            const int nb = (int) view.peaks.size();
            const float bw = (wv.getWidth() - 12.0f) / (float) nb, mid = wv.getCentreY() + 6, hh = wv.getHeight() * 0.3f;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff3c4), 0, mid - hh, juce::Colour (0xff8a5a12), 0, mid + hh, false));
            for (int i = 0; i < nb; ++i) { const float h = juce::jmax (0.5f, view.peaks[(size_t) i] * hh); g.fillRect (wv.getX() + 6 + bw * (float) i, mid - h, juce::jmax (1.0f, bw - 0.3f), h * 2); }
        }
        g.setColour (kInk); g.setFont (uiFont (11.0f));
        g.drawText (juce::String (view.name).upToLastOccurrenceOf (".", false, false).isEmpty() ? juce::String (view.name) : juce::String (view.name).upToLastOccurrenceOf (".", false, false),
                    wave.reduced (10, 3), juce::Justification::topLeft);
        if (dragOver) { g.setColour (kGold); g.setFont (uiFont (12.0f)); g.drawText ("DROP TO USE FOR " + juce::String (grooveLaneName (lane)), wave, juce::Justification::centred); }
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { for (auto& x : f) if (isAudioFile (x)) return true; return false; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        dragOver = false; repaint();
        for (auto& x : f) if (isAudioFile (x) && loadFile (juce::File (x))) return;
        status ("Couldn't read that file");
    }
    int lane = 0;
private:
    bool loadFile (const juce::File& f)
    {
        std::vector<float> L, R; double rate = 44100;
        if (api == nullptr || ! readAudio (f, 6.0, L, R, rate)) return false;
        if (! api->loadLaneSample (lane, std::move (L), std::move (R), rate, f.getFileName().toStdString())) return false;
        refresh();
        status (juce::String (grooveLaneName (lane)) + ": " + f.getFileName());
        return true;
    }
    void choose()
    {
        chooser = std::make_unique<juce::FileChooser> ("Sample for " + juce::String (grooveLaneName (lane)), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        juce::Component::SafePointer<LanePanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr) return;
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile() && ! safe->loadFile (f)) safe->status ("Couldn't read that file");
                              });
    }
    SuiteProcessor& proc;
    GrooveApi* api;
    std::function<void (const juce::String&)> status;
    std::vector<std::unique_ptr<KnobCell>> knobs;
    juce::TextButton load { "LOAD" }, clear { "X" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> wave;
    GrooveLaneView view;
    bool dragOver = false;
};

//==============================================================================
// LEARN GROOVE drop zone.
class LearnTile : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    std::function<void (const juce::File&)> onFile;
    std::function<void()> onClick;
    juce::String line1 = "LEARN GROOVE", line2 = "DROP A DRUM LOOP HERE";
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (kWell); g.fillRoundedRectangle (r, 9.0f);
        const float dash[] = { 5.0f, 4.0f };
        juce::Path p; p.addRoundedRectangle (r.reduced (1.0f), 9.0f);
        juce::Path d; juce::PathStrokeType (1.4f).createDashedStroke (d, p, dash, 2);
        g.setColour (over ? kGold : kGold.withAlpha (0.45f)); g.fillPath (d);
        g.setColour (kInk); g.setFont (uiFont (12.5f));
        g.drawText (line1, r.withTrimmedBottom (r.getHeight() * 0.5f), juce::Justification::centredBottom);
        g.setColour (kGoldDim); g.setFont (uiFont (9.0f));
        g.drawFittedText (line2, r.withTrimmedTop (r.getHeight() * 0.55f).reduced (6, 0).toNearestInt(), juce::Justification::centredTop, 2, 0.7f);
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { for (auto& x : f) if (isAudioFile (x)) return true; return false; }
    void fileDragEnter (const juce::StringArray&, int, int) override { over = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { over = false; repaint(); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        over = false; repaint();
        for (auto& x : f) if (isAudioFile (x)) { if (onFile) onFile (juce::File (x)); return; }
    }
    void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onClick) onClick(); }
private:
    bool over = false;
};

//==============================================================================
class Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (SuiteProcessor& p)
        : proc (p), api (dynamic_cast<GrooveApi*> (&p.getEngine())),
          grid (api), lanes (p, api), lanePanel (p, api, [this] (const juce::String& s) { showStatus (s); }),
          source (p, "source", { "GENRE", "LEARNED" }), bars (p, "bars", { "1 BAR", "2", "4" }),
          swingGrid (p, "swinggrid", { "1/16", "1/8" }),
          loopTile ("DRAG LOOP", "WAV, SEAMLESS"), stemTile ("DRAG STEMS", "ONE WAV PER LANE"), midiTile ("DRAG MIDI", "DRUM NOTES")
    {
        addAndMakeVisible (grid); addAndMakeVisible (lanes); addAndMakeVisible (lanePanel);
        grid.onLaneTouched = [this] (int l) { selectLane (l, false); };
        lanes.onSelect = [this] (int l) { selectLane (l, true); };
        lanes.onDice = [this] (int l) { pushGen(); if (api) api->regenerateLane (l); showStatus (juce::String ("New ") + grooveLaneName (l) + " pattern"); };

        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        presets.getProperties().set ("gold", true);
        presets.onChange = [this] { proc.loadPreset (presets.getSelectedId() - 1); genAfterFrames = 3; };
        addAndMakeVisible (presets);

        prevGenre.onClick = [this] { stepGenre (-1); };
        nextGenre.onClick = [this] { stepGenre (1); };
        prevGenre.setTooltip ("Previous genre"); nextGenre.setTooltip ("Next genre");
        generate.getProperties().set ("hot", true);
        generate.setTooltip ("A brand-new loop (endless - keep pressing)");
        generate.onClick = [this] { doGenerate(); };
        histPrev.onClick = [this] { if (api) api->historyStep (-1); };
        histNext.onClick = [this] { if (api) api->historyStep (1); };
        histPrev.setTooltip ("Back to the loop before"); histNext.setTooltip ("Forward");
        undo.onClick = [this] { if (api) api->undo(); };
        undo.setTooltip ("Undo the last change to the grid");
        play.setClickingTogglesState (true);
        play.setTooltip ("Play the loop here without pressing play in FL (uses the song tempo)");
        play.onClick = [this] { if (api) api->setPreview (play.getToggleState()); };
        follow.setButtonText ("FOLLOW"); follow.setToggleState (true, juce::dontSendNotification);
        follow.setTooltip ("Grid page follows the playhead");
        for (int b = 0; b < 4; ++b)
        {
            auto* t = pageBtns.add (new juce::TextButton ("BAR " + juce::String (b + 1)));
            t->onClick = [this, b] { grid.page = b; follow.setToggleState (false, juce::dontSendNotification); refreshPageButtons(); grid.repaint(); };
            addAndMakeVisible (t);
        }
        for (auto* c : std::initializer_list<juce::Component*> { &prevGenre, &nextGenre, &generate, &histPrev, &histNext, &undo, &play, &follow, &source, &bars, &swingGrid })
            addAndMakeVisible (*c);
        source.setTooltip ("GENRE: loops from the genre.  LEARNED: loops built on the groove you dropped in");
        bars.setTooltip ("Loop length");
        swingGrid.setTooltip ("Swing the 16ths (garage shuffle) or the 8ths");

        learn.onFile = [this] (const juce::File& f) { learnFrom (f); };
        learn.onClick = [this] { chooseLoop(); };
        addAndMakeVisible (learn);

        auto knob = [this] (const char* id, const char* t, const char* hint)
        { knobs.push_back (std::make_unique<KnobCell> (proc, id, t, hint)); addAndMakeVisible (*knobs.back()); };
        // 0 complexity 1 energy | 2 swing 3 humanize | 4 room 5 glue 6 volume
        knob ("complexity", "COMPLEXITY", "VARIATION"); knob ("energy", "ENERGY", "DENSITY");
        knob ("swing", "SWING", "SHUFFLE"); knob ("humanize", "HUMANIZE", "LOOSE");
        knob ("room", "ROOM", "SPACE"); knob ("glue", "GLUE", "BUS COMP"); knob ("volume", "VOLUME", "");
        fills.setButtonText ("FILLS"); addAndMakeVisible (fills);
        fillsAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "fills", fills);
        grooveBox = std::make_unique<BoxCell> (proc, "groove", "GROOVE PRESET");
        kitBox = std::make_unique<BoxCell> (proc, "kit", "KIT");
        addAndMakeVisible (*grooveBox); addAndMakeVisible (*kitBox);

        loopTile.makeFiles = [this] { return exportFiles (false); };
        stemTile.makeFiles = [this] { return exportFiles (true); };
        midiTile.makeFiles = [this]
        {
            juce::StringArray out;
            auto f = exportDir().getChildFile (baseName() + ".mid");
            if (writeMidi (proc.getEngine(), bpmNow, f)) out.add (f.getFullPathName());
            return out;
        };
        for (auto* t : { &loopTile, &stemTile, &midiTile }) { t->onStatus = [this] (const juce::String& s) { showStatus (s); }; addAndMakeVisible (*t); }
        setSize (kW, kH);
        startTimerHz (30);
    }
    ~Content() override { if (api) api->setPreview (false); }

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
        // genre display
        auto d = genreArea.toFloat();
        const int gi = juce::jlimit (0, kGenreCount - 1, juce::roundToInt (getParam (proc, "genre")));
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (30.0f), genreName (gi).toUpperCase(), 0.0f, 0.0f);
        juce::Path txt; ga.createPath (txt);
        auto tb = txt.getBounds();
        const float sc = juce::jmin (1.0f, (d.getWidth() - 20.0f) / juce::jmax (1.0f, tb.getWidth()));
        txt.applyTransform (juce::AffineTransform::translation (-tb.getCentreX(), -tb.getCentreY()).scaled (sc).translated (d.getCentreX(), d.getY() + 30.0f));
        tb = txt.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, tb.getY(), juce::Colour (0xffb9852a), 0, tb.getBottom(), false);
        lg.addColour (0.45, juce::Colour (0xfff0c766)); lg.addColour (0.6, juce::Colour (0xff9a6a18));
        g.setGradientFill (lg); g.fillPath (txt);
        g.setColour (kGoldDim); g.setFont (uiFont (9.0f));
        g.drawText (kGenreBlurb[gi], d.withTrimmedTop (50).withHeight (14), juce::Justification::centred);
        // loop counter
        g.setColour (kInk); g.setFont (uiFont (11.0f));
        g.drawText (loopText, histArea, juce::Justification::centred);
        // meter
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
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (44.0f), "GOLD GROOVE", 24.0f, 48.0f);
        juce::Path logo; ga.createPath (logo);
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 8, { 0, 5 }).drawForPath (g, logo);
        g.setColour (juce::Colour (0xff3a2706)); g.fillPath (logo, juce::AffineTransform::translation (0, 2.5f));
        auto lb = logo.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, lb.getY(), juce::Colour (0xffb9852a), 0, lb.getBottom(), false);
        lg.addColour (0.40, juce::Colour (0xfff0c766)); lg.addColour (0.55, juce::Colour (0xff9a6a18)); lg.addColour (0.80, juce::Colour (0xffffe39a));
        g.setGradientFill (lg); g.fillPath (logo);
        g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
        g.drawText ("H O U S E   &   G A R A G E   D R U M S", (int) lb.getRight() + 18, 30, 300, 14, juce::Justification::centredLeft);

        for (auto& pr : { genArea, gridArea, swingArea, masterArea, exportArea }) plate (g, pr.toFloat(), 14.0f);
        plateTitle (g, genArea.toFloat(), "GENERATOR");
        plateTitle (g, gridArea.toFloat(), "PATTERN  -  CLICK TO ADD / REMOVE, DRAG UP / DOWN = VELOCITY, RIGHT-CLICK = ROLL, WHEEL = TIMING");
        plateTitle (g, swingArea.toFloat(), "SWING ENGINE");
        plateTitle (g, masterArea.toFloat(), "MASTER");
        plateTitle (g, exportArea.toFloat(), "EXPORT");
        // genre window
        auto d = genreArea.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (d, 10.0f);
        g.setColour (kGold.withAlpha (0.35f)); g.drawRoundedRectangle (d.reduced (0.5f), 10.0f, 1.0f);
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        auto lab = [&] (juce::Component& c, const char* t) { g.drawText (t, c.getX(), c.getY() - 15, c.getWidth(), 13, juce::Justification::centredLeft); };
        lab (source, "SOURCE"); lab (bars, "BARS"); lab (swingGrid, "SWING ON");
    }

    void resized() override
    {
        presets.setBounds (kW - 18 - 230, 16, 230, 36);
        statusArea = { 470, 20, presets.getX() - 480, 28 };
        genArea = { 18, 76, kW - 36, 118 };
        gridArea = { 18, 202, kW - 36, 318 };
        lanePanel.setBounds (18, 528, 450, 204);
        swingArea = { 478, 528, 300, 204 };
        masterArea = { 788, 528, 214, 204 };
        exportArea = { 1012, 528, kW - 18 - 1012, 204 };
        bg = {};

        const int gx = genArea.getX(), gy = genArea.getY();
        genreArea = { gx + 50, gy + 28, 220, 72 };
        prevGenre.setBounds (gx + 12, gy + 46, 34, 36);
        nextGenre.setBounds (genreArea.getRight() + 4, gy + 46, 34, 36);
        source.setBounds (gx + 326, gy + 52, 170, 30);
        bars.setBounds (gx + 508, gy + 52, 120, 30);
        knobs[0]->setBounds (gx + 636, gy + 24, 80, 92);
        knobs[1]->setBounds (gx + 716, gy + 24, 80, 92);
        fills.setBounds (gx + 800, gy + 54, 84, 24);
        learn.setBounds (gx + 888, gy + 26, 120, 84);
        generate.setBounds (gx + 1016, gy + 24, genArea.getRight() - (gx + 1016) - 12, 52);
        histPrev.setBounds (generate.getX(), gy + 82, 30, 28);
        histNext.setBounds (generate.getRight() - 30, gy + 82, 30, 28);
        histArea = { histPrev.getRight(), gy + 82, histNext.getX() - histPrev.getRight(), 28 };

        const int rx = gridArea.getX(), ry = gridArea.getY();
        for (int b = 0; b < 4; ++b) pageBtns[b]->setBounds (rx + 270 + b * 74, ry + 30, 70, 26);
        follow.setBounds (rx + 270 + 4 * 74 + 8, ry + 31, 100, 24);
        undo.setBounds (gridArea.getRight() - 14 - 80, ry + 30, 80, 26);
        lanes.setBounds (rx + 10, ry + 62, 252, gridArea.getBottom() - 10 - (ry + 62));
        grid.setBounds (rx + 268, ry + 62, gridArea.getRight() - 12 - (rx + 268), lanes.getHeight());

        const int sx = swingArea.getX(), sy = swingArea.getY();
        knobs[2]->setBounds (sx + 8, sy + 30, 90, 108);
        knobs[3]->setBounds (sx + 98, sy + 30, 90, 108);
        swingGrid.setBounds (sx + 196, sy + 50, 94, 28);
        grooveBox->setBounds (sx + 14, sy + 146, swingArea.getWidth() - 28, 46);

        const int mx = masterArea.getX(), my = masterArea.getY();
        kitBox->setBounds (mx + 14, my + 28, masterArea.getWidth() - 28, 46);
        knobs[4]->setBounds (mx + 4, my + 84, 66, 108);
        knobs[5]->setBounds (mx + 70, my + 84, 66, 108);
        knobs[6]->setBounds (mx + 136, my + 84, 66, 108);
        meterArea = { masterArea.getRight() - 14, my + 90, 6, 90 };

        const int ex = exportArea.getX() + 10, ey = exportArea.getY(), ew = exportArea.getWidth() - 20;
        play.setBounds (ex, ey + 30, ew, 34);
        loopTile.setBounds (ex, ey + 70, ew, 40);
        stemTile.setBounds (ex, ey + 112, ew, 40);
        midiTile.setBounds (ex, ey + 154, ew, 40);
        refreshPageButtons();
    }

private:
    static juce::String kitName (int k)
    {
        static const char* n[6] = { "Gold 909", "Garage Shine", "Deep Warm", "Raw Club", "Trap 808", "Dusty" };
        return n[juce::jlimit (0, 5, k)];
    }
    static juce::String genreName (int i)
    {
        static const char* n[kGenreCount] = { "House", "Deep House", "Tech House", "UK Garage", "Speed Garage", "Bassline", "Afro House", "UKG Breaks",
                                             "Trap", "Hip Hop", "R&B", "Soul", "Gospel" };
        return n[juce::jlimit (0, kGenreCount - 1, i)];
    }
    void pushGen()
    {
        if (api == nullptr) return;
        const int b = juce::roundToInt (getParam (proc, "bars"));
        api->setGenParams (juce::roundToInt (getParam (proc, "genre")), getParam (proc, "source") > 0.5f, b == 0 ? 1 : b == 1 ? 2 : 4,
                           getParam (proc, "complexity"), getParam (proc, "energy"), getParam (proc, "fills") > 0.5f);
    }
    void doGenerate()
    {
        if (api == nullptr) return;
        pushGen(); api->generate();
        showStatus ("New " + genreName (juce::roundToInt (getParam (proc, "genre"))) + " loop");
    }
    void stepGenre (int d)
    {
        const int g = (juce::roundToInt (getParam (proc, "genre")) + d + kGenreCount) % kGenreCount;
        setParam (proc, "genre", (float) g);
        setParam (proc, "swing", kGenreSwingPct[g]);
        setParam (proc, "kit", (float) kGenreKit[g]);
        setParam (proc, "source", 0.0f);
        pushGen();
        if (api) api->generate();
        repaint (genreArea);
        showStatus (genreName (g) + "  -  swing " + juce::String ((int) kGenreSwingPct[g]) + "%, kit: " + kitName (kGenreKit[g]));
    }
    void selectLane (int l, bool fromStrip)
    {
        lanes.selLane = l; lanes.repaint();
        grid.selLane = l; grid.repaint();
        if (lanePanel.lane != l) lanePanel.setLane (l);
        (void) fromStrip;
    }
    void refreshPageButtons()
    {
        for (int b = 0; b < 4; ++b)
        {
            pageBtns[b]->setVisible (b < pageCount);
            pageBtns[b]->setToggleState (b == grid.page, juce::dontSendNotification);
        }
    }
    void learnFrom (const juce::File& f)
    {
        std::vector<float> L, R; double rate = 44100;
        if (api == nullptr || ! readAudio (f, 40.0, L, R, rate)) { showStatus ("Couldn't read that file"); return; }
        const auto res = api->learnGroove (std::move (L), std::move (R), rate, bpmFromName (f.getFileNameWithoutExtension()), f.getFileName().toStdString());
        if (! res.ok) { showStatus ("Couldn't find a groove in that file - try a drum loop"); return; }
        setParam (proc, "swing", (float) juce::jlimit (50.0, 75.0, res.swing * 100.0));
        setParam (proc, "bars", res.bars >= 4 ? 2.0f : res.bars >= 2 ? 1.0f : 0.0f);
        setParam (proc, "source", 1.0f);
        setParam (proc, "groove", 0.0f);
        learn.line1 = "LEARNED";
        learn.line2 = juce::String (res.bpm, 0) + " BPM  |  SWING " + juce::String ((int) std::lround (res.swing * 100)) + "%";
        learn.repaint();
        showStatus ("Learned " + f.getFileName() + ": " + juce::String (res.hits) + " hits, " + juce::String (res.bars) + (res.bars == 1 ? " bar" : " bars")
                    + ". GENERATE now makes new loops on this groove");
    }
    void chooseLoop()
    {
        chooser = std::make_unique<juce::FileChooser> ("Drop in a drum loop to learn its groove", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        juce::Component::SafePointer<Content> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc) { if (safe != nullptr && fc.getResult().existsAsFile()) safe->learnFrom (fc.getResult()); });
    }
    juce::File exportDir()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Gold Groove");
        dir.createDirectory();
        return dir;
    }
    juce::String baseName()
    {
        return juce::File::createLegalFileName ("Gold Groove " + genreName (juce::roundToInt (getParam (proc, "genre"))) + " " + juce::String (bpmNow, 0) + "bpm #" + juce::String ((int) (seedNow % 100000)));
    }
    juce::StringArray exportFiles (bool stems)
    {
        juce::StringArray out;
        if (api == nullptr) return out;
        const double rate = proc.getSampleRate() > 8000 ? proc.getSampleRate() : 44100.0;
        if (! stems)
        {
            std::vector<float> L, R;
            auto f = exportDir().getChildFile (baseName() + ".wav");
            if (api->renderLoop (-1, bpmNow, rate, L, R) && writeWav (f, L, R, rate)) out.add (f.getFullPathName());
            return out;
        }
        GroovePattern p; GrooveInfo in; api->getPattern (p, in);
        auto dir = exportDir().getChildFile (baseName() + " stems");
        dir.createDirectory();
        for (int l = 0; l < kGrooveLanes; ++l)
        {
            bool any = false; for (int s = 0; s < p.steps; ++s) any = any || p.lane[(size_t) l][(size_t) s].vel > 0;
            if (! any) continue;
            std::vector<float> L, R;
            auto f = dir.getChildFile (juce::String (l + 1) + " " + juce::String (grooveLaneName (l)) + ".wav");
            if (api->renderLoop (l, bpmNow, rate, L, R) && writeWav (f, L, R, rate)) out.add (f.getFullPathName());
        }
        return out;
    }
    void showStatus (const juce::String& s) { status = s; statusAlpha = 5.0f; repaint (statusArea); }

    void timerCallback() override
    {
        if (api != nullptr)
        {
            GroovePattern p; GrooveInfo in;
            api->getPattern (p, in);
            bpmNow = in.hostBpm; seedNow = in.seed;
            pageCount = juce::jmax (1, p.steps / 16);
            if (grid.page >= pageCount) grid.page = pageCount - 1;
            if (follow.getToggleState() && in.playStep >= 0) grid.page = juce::jlimit (0, pageCount - 1, (int) in.playStep / 16);
            grid.update (p, in);
            lanes.setLights (in.laneLevel);
            refreshPageButtons();
            undo.setEnabled (in.canUndo);
            histPrev.setEnabled (in.historyPos > 0); histNext.setEnabled (in.historyPos + 1 < in.historySize);
            const juce::String lt = in.historySize > 0 ? "LOOP " + juce::String (in.historyPos + 1) + " / " + juce::String (in.historySize) : juce::String();
            if (lt != loopText) { loopText = lt; repaint (histArea); }
            if (play.getToggleState() != in.previewing) play.setToggleState (in.previewing, juce::dontSendNotification);
            play.setButtonText (in.previewing ? "STOP" : "PLAY");
            if (in.hasLearned && learn.line1 != "LEARNED")
            {
                learn.line1 = "LEARNED";
                learn.line2 = juce::String (in.learnedBpm, 0) + " BPM  |  SWING " + juce::String ((int) std::lround (in.learnedSwing * 100)) + "%";
                learn.repaint();
            }
            lanePanel.refresh();
            float m = 0; for (float x : in.laneLevel) m = juce::jmax (m, x);
            if (std::abs (m - meter) > 0.01f) { meter = m; repaint (meterArea.expanded (2)); }
        }
        // bars param changed by the user -> resize the loop
        const int b = juce::roundToInt (getParam (proc, "bars"));
        if (b != barsNow) { if (barsNow >= 0 && api) api->setBars (b == 0 ? 1 : b == 1 ? 2 : 4); barsNow = b; }
        const int g = juce::roundToInt (getParam (proc, "genre"));
        if (g != genreNow) { genreNow = g; repaint (genreArea); }
        if (genAfterFrames > 0 && --genAfterFrames == 0) doGenerate();
        if (statusAlpha > 0) { statusAlpha -= 1.0f / 30.0f; repaint (statusArea); if (statusAlpha <= 0) status.clear(); }
        if (presets.getSelectedId() != proc.getCurrentProgram() + 1)
            presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    }

    SuiteProcessor& proc;
    GrooveApi* api;
    StepGrid grid;
    LaneStrip lanes;
    LanePanel lanePanel;
    Segmented source, bars, swingGrid;
    LearnTile learn;
    DragTile loopTile, stemTile, midiTile;
    juce::ComboBox presets;
    juce::TextButton prevGenre { "<" }, nextGenre { ">" }, generate { "GENERATE" }, histPrev { "<" }, histNext { ">" }, undo { "UNDO" }, play { "PLAY" };
    juce::ToggleButton follow, fills;
    juce::OwnedArray<juce::TextButton> pageBtns;
    std::vector<std::unique_ptr<KnobCell>> knobs;
    std::unique_ptr<BoxCell> grooveBox, kitBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> fillsAtt;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> genArea, gridArea, swingArea, masterArea, exportArea, genreArea, histArea, meterArea, statusArea;
    juce::Image bg;
    juce::String status, loopText;
    float statusAlpha = 0, meter = 0;
    double bpmNow = 120;
    uint32_t seedNow = 0;
    int pageCount = 2, barsNow = -1, genreNow = -1, genAfterFrames = 0;
};

//==============================================================================
class GrooveEditor : public juce::AudioProcessorEditor
{
public:
    explicit GrooveEditor (SuiteProcessor& p) : juce::AudioProcessorEditor (&p), content (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        tooltips.setLookAndFeel (&lnf);
        setResizable (true, true);
        setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / (double) kH);
        setSize (kW, kH);
    }
    ~GrooveEditor() override { tooltips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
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

juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor& p) { return new GrooveEditor (p); }

} // namespace suite
