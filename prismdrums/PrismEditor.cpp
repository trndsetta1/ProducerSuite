// PRISM DRUMS - colourful editor:
//   header   logo | ONE SHOT / DRUM LOOP | kit | status | presets
//   left     PADS (4 x 3, play / drop samples / right-click menu)  |  PAD (sample, level, pitch, decay, pan, nudge, mute, solo)
//   right    LOOP (genre, bars, complexity, energy, swing, humanize, GENERATE, history, fills, groove, 12-lane step grid)
//            SOUND MODE (Modern / Vintage / Texture, 7 knobs each)  |  OUTPUT (glue, volume, play, drag loop / stems / MIDI)
// Plugged in through SuiteProcessor::createEditor() when SUITE_CUSTOM_EDITOR is defined.
#include "juce/SuiteProcessor.h"
#include "PrismApi.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1240, kH = 800;
const juce::Colour kInk (0xfff4f0ff), kDim (0xffa99ccf), kDark (0xff6f639a), kWell (0xff0b0820),
                   kPanelTop (0xff1d1546), kPanelBot (0xff110c2b),
                   kCyan (0xff2ee6ff), kPink (0xffff3d9a), kYellow (0xffffd23f), kLime (0xff9dff3a), kOrange (0xffff8a1f), kViolet (0xff9b5cff);

juce::Colour padColour (int i)
{
    static const juce::uint32 c[kPads] = { 0xffff2e88, 0xffff7a1a, 0xffffd319, 0xff9dff2e, 0xff2effa0, 0xff1ae8ff,
                                           0xff2e9bff, 0xff6b5bff, 0xffa34dff, 0xffe040fb, 0xffff5a5a, 0xff6effd8 };
    return juce::Colour (c[juce::jlimit (0, kPads - 1, i)]);
}
juce::Colour modeColour (int m) { return m == 0 ? kCyan : m == 1 ? kOrange : juce::Colour (0xffe040fb); }

juce::Font uiFont (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font logoFont (float h) { return juce::Font (juce::FontOptions ("Impact", h, juce::Font::plain)); }

juce::ColourGradient rainbow (juce::Rectangle<float> r)
{
    juce::ColourGradient cg (kPink, r.getX(), r.getY(), kCyan, r.getRight(), r.getY(), false);
    cg.addColour (0.25, kOrange); cg.addColour (0.5, kYellow); cg.addColour (0.75, kLime);
    return cg;
}
juce::Colour getCol (juce::Component& c, juce::Colour def)
{
    const auto v = c.getProperties()["col"];
    return v.isVoid() ? def : juce::Colour ((juce::uint32) (juce::int64) v);
}
void setCol (juce::Component& c, juce::Colour col) { c.getProperties().set ("col", (juce::int64) col.getARGB()); }

void plate (juce::Graphics& g, juce::Rectangle<float> r, float rad, juce::Colour edge = kViolet)
{
    juce::Path p; p.addRoundedRectangle (r, rad);
    juce::DropShadow (juce::Colours::black.withAlpha (0.6f), 20, { 0, 10 }).drawForPath (g, p);
    g.setGradientFill (juce::ColourGradient (kPanelTop, 0, r.getY(), kPanelBot, 0, r.getBottom(), false));
    g.fillPath (p);
    juce::ColourGradient eg (edge.withAlpha (0.55f), r.getX(), r.getY(), edge.withAlpha (0.12f), r.getRight(), r.getBottom(), false);
    g.setGradientFill (eg); g.strokePath (p, juce::PathStrokeType (1.3f));
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + rad, r.getRight() - rad);
}
void plateTitle (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, juce::Colour c = kCyan)
{
    g.setColour (c); g.fillRoundedRectangle (r.getX() + 14, r.getY() + 12, 4, 10, 2);
    g.setColour (kInk.withAlpha (0.9f));
    g.setFont (uiFont (10.5f));
    juce::String spaced; for (int i = 0; i < t.length(); ++i) spaced << juce::String::charToString (t[i]) << " ";
    g.drawText (spaced.trimEnd(), (int) r.getX() + 24, (int) r.getY() + 9, (int) r.getWidth() - 40, 16, juce::Justification::centredLeft);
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

class PrismLnF : public juce::LookAndFeel_V4
{
public:
    PrismLnF()
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff150f33));
        setColour (juce::PopupMenu::textColourId, kInk);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, kPink);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::ComboBox::textColourId, kInk);
        setColour (juce::Label::textColourId, kInk);
        setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xff150f33));
        setColour (juce::BubbleComponent::outlineColourId, kCyan);
        setColour (juce::TooltipWindow::textColourId, kInk);
        setColour (juce::TextEditor::backgroundColourId, kWell);
        setColour (juce::TextEditor::textColourId, kInk);
        setColour (juce::TextEditor::highlightColourId, kPink.withAlpha (0.4f));
        setColour (juce::TextEditor::outlineColourId, kCyan);
        setColour (juce::TextEditor::focusedOutlineColourId, kCyan);
        setColour (juce::CaretComponent::caretColourId, kCyan);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float a0, float a1, juce::Slider& s) override
    {
        const auto col = getCol (s, kCyan);
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto c = r.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const bool hot = s.isMouseOverOrDragging();
        const bool bip = s.getMinimum() < 0 && s.getMaximum() > 0;
        const float from = bip ? a0 + (a1 - a0) * (float) ((0 - s.getMinimum()) / (s.getMaximum() - s.getMinimum())) : a0;

        juce::Path track; track.addCentredArc (c.x, c.y, R - 2, R - 2, 0, a0, a1, true);
        g.setColour (juce::Colours::white.withAlpha (0.08f)); g.strokePath (track, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (std::abs (ang - from) > 0.01f)
        {
            juce::Path val; val.addCentredArc (c.x, c.y, R - 2, R - 2, 0, juce::jmin (from, ang), juce::jmax (from, ang), true);
            g.setColour (col.withAlpha (hot ? 0.45f : 0.28f)); g.strokePath (val, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (col); g.strokePath (val, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const float bodyR = R - 7.5f;
        juce::Path body; body.addEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2);
        juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 8, { 0, 4 }).drawForPath (g, body);
        juce::ColourGradient bg (juce::Colour (0xff2c2360), c.x, c.y - bodyR, juce::Colour (0xff0e0a24), c.x, c.y + bodyR, false);
        g.setGradientFill (bg); g.fillPath (body);
        g.setColour (col.withAlpha (hot ? 0.8f : 0.45f)); g.drawEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2, 1.4f);
        const juce::Point<float> d (std::sin (ang), -std::cos (ang));
        auto p0 = c + d * (bodyR * 0.25f), p1 = c + d * (bodyR * 0.9f);
        g.setColour (col.withAlpha (0.5f)); g.drawLine ({ p0, p1 }, 5.0f);
        g.setColour (juce::Colours::white); g.drawLine ({ p0, p1 }, 2.2f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.5f, 2.0f);
        if (down) r.translate (0, 1.0f);
        const auto col = getCol (b, kCyan);
        const bool hot = (bool) b.getProperties()["hot"] || b.getToggleState();
        const float rad = juce::jmin (9.0f, r.getHeight() * 0.35f);
        juce::Path p; p.addRoundedRectangle (r, rad);
        if (hot)
        {
            if (! down) juce::DropShadow (col.withAlpha (0.55f), 12, {}).drawForPath (g, p);
            const auto col2 = b.getProperties().contains ("col2") ? juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["col2"]) : col.withRotatedHue (-0.08f);
            juce::ColourGradient hg (col.brighter (over ? 0.25f : 0.1f), r.getX(), r.getY(), col2, r.getRight(), r.getBottom(), false);
            g.setGradientFill (hg); g.fillPath (p);
            g.setColour (juce::Colours::white.withAlpha (0.35f)); g.drawHorizontalLine ((int) r.getY() + 2, r.getX() + rad, r.getRight() - rad);
        }
        else
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (over ? 0xff32296a : 0xff241c52), 0, r.getY(), juce::Colour (0xff140f33), 0, r.getBottom(), false));
            g.fillPath (p);
            g.setColour (col.withAlpha (over ? 0.85f : 0.45f)); g.strokePath (p, juce::PathStrokeType (1.2f));
        }
        if (! b.isEnabled()) { g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillPath (p); }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        const bool hot = (bool) b.getProperties()["hot"] || b.getToggleState();
        g.setColour (hot ? juce::Colour (0xff12062a) : kInk);
        const float fh = juce::jmin (13.0f, (float) b.getHeight() * 0.44f);
        g.setFont (uiFont (fh));
        auto r = b.getLocalBounds();
        if (down) r.translate (0, 1);
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.0f);
        const auto col = getCol (box, kCyan);
        juce::Path in; in.addRoundedRectangle (r, 8.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff241c52), 0, 0, juce::Colour (0xff120d2e), 0, (float) h, false));
        g.fillPath (in);
        g.setColour (col.withAlpha (box.isMouseOver() ? 0.95f : 0.6f)); g.strokePath (in, juce::PathStrokeType (1.3f));
        juce::Path arrow;
        const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 5, ay - 3, ax + 5, ay - 3, ax, ay + 4);
        g.setColour (col); g.fillPath (arrow);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return uiFont (12.5f); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }
    juce::Font getPopupMenuFont() override { return uiFont (13.0f, false); }
    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (juce::Colour (0xff150f33));
        g.setColour (kCyan.withAlpha (0.6f)); g.drawRect (0, 0, w, h, 1);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        const auto col = getCol (b, kLime);
        auto r = b.getLocalBounds().toFloat();
        auto sw = r.removeFromLeft (42.0f).withSizeKeepingCentre (40.0f, 20.0f);
        const bool on = b.getToggleState();
        juce::Path pill; pill.addRoundedRectangle (sw, 10.0f);
        if (on)
        {
            juce::DropShadow (col.withAlpha (0.5f), 10, {}).drawForPath (g, pill);
            g.setGradientFill (juce::ColourGradient (col.darker (0.3f), sw.getX(), 0, col, sw.getRight(), 0, false));
        }
        else g.setColour (kWell);
        g.fillPath (pill);
        g.setColour (on ? col : col.withAlpha (0.4f)); g.strokePath (pill, juce::PathStrokeType (1.2f));
        auto knob = juce::Rectangle<float> (16.0f, 16.0f).withCentre ({ on ? sw.getRight() - 10.0f : sw.getX() + 10.0f, sw.getCentreY() });
        g.setColour (on ? juce::Colours::white : kDim); g.fillEllipse (knob);
        g.setColour (over ? kInk : kDim);
        g.setFont (uiFont (10.5f));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (6.0f), juce::Justification::centredLeft);
    }
};

//==============================================================================
// A knob with its value, name and an optional hint underneath.
class KnobCell : public juce::Component
{
public:
    KnobCell (SuiteProcessor& p, const juce::String& id, const juce::String& title, const juce::String& hint, juce::Colour c)
        : label (title), sub (hint), col (c)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider.setPopupDisplayEnabled (true, true, nullptr);
        setCol (slider, c);
        addAndMakeVisible (slider);
        att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, slider);
        const int idx = paramIndex (p.def, id.toStdString());
        if (idx >= 0) slider.setDoubleClickReturnValue (true, (double) p.def.params[(size_t) idx].def);
        slider.onValueChange = [this] { repaint(); };
    }
    std::function<juce::String (double)> format;
    void resized() override
    {
        const int k = juce::jmin (getWidth() - 8, getHeight() - (sub.isEmpty() ? 30 : 42));
        slider.setBounds ((getWidth() - k) / 2, 0, k, k);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        r.removeFromTop (slider.getBottom());
        g.setColour (kInk); g.setFont (uiFont (11.5f));
        g.drawText (format ? format (slider.getValue()) : slider.getTextFromValue (slider.getValue()), r.removeFromTop (15), juce::Justification::centred);
        g.setColour (col); g.setFont (uiFont (9.5f));
        g.drawText (label, r.removeFromTop (13), juce::Justification::centred);
        if (sub.isNotEmpty())
        {
            g.setColour (kDark); g.setFont (uiFont (8.5f, false));
            g.drawText (sub, r.removeFromTop (12), juce::Justification::centred);
        }
    }
    juce::Slider slider;
private:
    juce::String label, sub;
    juce::Colour col;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// A combo bound to a choice parameter.
class ChoiceBox : public juce::ComboBox
{
public:
    ChoiceBox (SuiteProcessor& p, const juce::String& id, juce::Colour c)
    {
        const int idx = paramIndex (p.def, id.toStdString());
        if (idx >= 0) { int k = 1; for (auto& ch : p.def.params[(size_t) idx].choices) addItem (juce::String (ch), k++); }
        setCol (*this, c);
        att = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, id, *this);
    }
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

// A row of buttons bound to a choice parameter, one colour per option.
class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (SuiteProcessor& p, const juce::String& id, juce::StringArray names, std::vector<juce::Colour> cols)
        : labels (std::move (names)), colours (std::move (cols))
    {
        if (auto* prm = p.apvts.getParameter (id))
        {
            att = std::make_unique<juce::ParameterAttachment> (*prm, [this] (float v) { sel = juce::roundToInt (v); repaint(); if (onChange) onChange (sel); });
            att->sendInitialUpdate();
        }
    }
    std::function<void (int)> onChange;
    int selected() const { return sel; }
    void paint (juce::Graphics& g) override
    {
        const int n = labels.size(); if (n == 0) return;
        const float w = (float) getWidth() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            auto r = juce::Rectangle<float> (w * (float) i, 0, w, (float) getHeight()).reduced (2.0f, 1.0f);
            const bool on = i == sel;
            const auto col = colours.empty() ? kCyan : colours[(size_t) i % colours.size()];
            juce::Path pth; pth.addRoundedRectangle (r, 7.0f);
            if (on)
            {
                juce::DropShadow (col.withAlpha (0.55f), 12, {}).drawForPath (g, pth);
                g.setGradientFill (juce::ColourGradient (col.brighter (0.15f), r.getX(), r.getY(), col.withRotatedHue (-0.07f), r.getRight(), r.getBottom(), false));
                g.fillPath (pth);
            }
            else
            {
                g.setGradientFill (juce::ColourGradient (juce::Colour (i == hover ? 0xff32296a : 0xff221a4e), 0, r.getY(), juce::Colour (0xff130e30), 0, r.getBottom(), false));
                g.fillPath (pth);
                g.setColour (col.withAlpha (i == hover ? 0.8f : 0.35f)); g.strokePath (pth, juce::PathStrokeType (1.1f));
            }
            g.setColour (on ? juce::Colour (0xff12062a) : kInk);
            g.setFont (uiFont (juce::jmin (12.5f, (float) getHeight() * 0.42f)));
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
    std::vector<juce::Colour> colours;
    int sel = 0, hover = -1;
    std::unique_ptr<juce::ParameterAttachment> att;
};

//==============================================================================
constexpr int kGenreCount = 10;
const char* kGenreNames[kGenreCount] = { "Trap", "Drill", "Rage", "Hip Hop", "Boom Bap", "R&B", "Afrobeats", "Pop", "Gospel", "Jersey Club" };
constexpr float kGenreSwingPct[kGenreCount] = { 50, 50, 50, 54, 58, 56, 55, 52, 62, 50 };
constexpr int kGenreKit[kGenreCount] = { 0, 1, 5, 0, 3, 2, 4, 2, 0, 5 };
const char* kGenreBlurb[kGenreCount] = { "HALF-TIME, HAT ROLLS  |  130-160 BPM", "SLIDING 808s, LATE SNARES  |  140-145 BPM", "HARD 808s, DISTORTED  |  145-160 BPM",
                                         "MODERN KNOCK  |  85-100 BPM", "SWUNG & DUSTY  |  85-95 BPM", "SMOOTH POCKET  |  65-100 BPM",
                                         "PERCS & SHAKERS  |  100-115 BPM", "BRIGHT & CLEAN  |  100-124 BPM", "SHUFFLE & CHOPS  |  70-140 BPM", "BOUNCE KICKS  |  130-145 BPM" };
const char* kKitNames[6] = { "Neon Trap", "Ice Drill", "Candy Pop", "Dusty Soul", "Afro Sun", "Club Laser" };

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
// A tile you drag into the DAW (loop WAV, stems, MIDI).
class DragTile : public juce::Component
{
public:
    DragTile (juce::String t, juce::String s, juce::Colour c) : title (std::move (t)), sub (std::move (s)), col (c) {}
    std::function<juce::StringArray()> makeFiles;
    std::function<void (const juce::String&)> onStatus;
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        juce::Path o; o.addRoundedRectangle (r, 8.0f);
        if (hover) juce::DropShadow (col.withAlpha (0.55f), 12, {}).drawForPath (g, o);
        g.setGradientFill (juce::ColourGradient (juce::Colour (hover ? 0xff32296a : 0xff241c52), 0, r.getY(), juce::Colour (0xff130e30), 0, r.getBottom(), false));
        g.fillPath (o);
        g.setColour (col.withAlpha (hover ? 1.0f : 0.6f)); g.strokePath (o, juce::PathStrokeType (1.4f));
        juce::Path ar;
        const float cx = r.getCentreX(), cy = r.getY() + 15;
        ar.addTriangle (cx - 6, cy, cx + 6, cy, cx, cy + 7);
        g.setColour (col); g.fillPath (ar); g.fillRect (cx - 2, cy - 8, 4.0f, 8.0f);
        g.setColour (kInk); g.setFont (uiFont (11.0f));
        g.drawText (title, r.withTrimmedTop (24).withHeight (14), juce::Justification::centred);
        g.setColour (kDim); g.setFont (uiFont (8.0f));
        g.drawText (sub, r.withTrimmedTop (38).withHeight (12), juce::Justification::centred);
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
    juce::Colour col;
    bool hover = false, started = false;
};

juce::String flNote (int midi) // FL Studio names: 60 = C5
{
    static const char* nn[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (nn[midi % 12]) + juce::String (midi / 12);
}

//==============================================================================
// The 12 pads: click to play (higher on the pad = louder), drop a sample on a pad, right-click for more.
class PadGrid : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    PadGrid (SuiteProcessor& p, PrismApi* a) : proc (p), api (a) {}
    std::function<void (int)> onSelect;
    std::function<void (int, const juce::File&)> onFile;
    std::function<void (int)> onLoad, onClear;
    int sel = 0;
    void setLights (const std::array<float, kPads>& lv)
    {
        bool ch = false;
        for (int l = 0; l < kPads; ++l)
        {
            const bool m = getParam (proc, "mute" + juce::String (l)) > 0.5f;
            if (std::abs (lv[(size_t) l] - lights[(size_t) l]) > 0.03f || m != muted[(size_t) l]) ch = true;
            muted[(size_t) l] = m;
        }
        if (ch) { lights = lv; repaint(); }
    }
    void setNames (const std::array<juce::String, kPads>& n) { if (n != names) { names = n; repaint(); } }
    juce::Rectangle<float> padRect (int i) const
    {
        const float w = (float) getWidth() / 4.0f, h = (float) getHeight() / 3.0f;
        return juce::Rectangle<float> (w * (float) (i % 4), h * (float) (i / 4), w, h).reduced (6.0f);
    }
    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < kPads; ++i)
        {
            auto r = padRect (i);
            const auto col = padColour (i);
            const float lv = juce::jlimit (0.0f, 1.0f, lights[(size_t) i]);
            const bool down = i == pressed, m = muted[(size_t) i];
            if (down) r = r.reduced (2.0f);
            juce::Path p; p.addRoundedRectangle (r, 12.0f);
            juce::DropShadow ((lv > 0.05f ? col.withAlpha (0.35f + 0.5f * lv) : juce::Colours::black.withAlpha (0.6f)), lv > 0.05f ? 22 : 10, { 0, lv > 0.05f ? 0 : 5 }).drawForPath (g, p);
            const float b = m ? 0.15f : 0.38f + 0.62f * lv;
            juce::ColourGradient cg (col.withMultipliedBrightness (0.55f + 0.6f * b).withMultipliedSaturation (m ? 0.2f : 1.0f), r.getX(), r.getY(),
                                     col.withMultipliedBrightness (0.18f + 0.35f * b).withMultipliedSaturation (m ? 0.2f : 1.0f), r.getRight(), r.getBottom(), false);
            g.setGradientFill (cg); g.fillPath (p);
            // glassy top
            juce::Path gl; gl.addRoundedRectangle (r.reduced (3.0f).withHeight (r.getHeight() * 0.42f), 10.0f);
            g.setColour (juce::Colours::white.withAlpha (0.08f + 0.1f * lv)); g.fillPath (gl);
            g.setColour (i == sel ? juce::Colours::white : col.brighter (0.4f).withAlpha (0.7f));
            g.strokePath (p, juce::PathStrokeType (i == sel ? 2.6f : 1.2f));
            if (i == hoverDrop) { g.setColour (juce::Colours::white); g.strokePath (p, juce::PathStrokeType (3.0f)); }
            g.setColour (juce::Colours::white); g.setFont (uiFont (15.0f));
            g.drawText (padName (i), r.reduced (10, 8), juce::Justification::topLeft);
            g.setColour (juce::Colours::white.withAlpha (0.65f)); g.setFont (uiFont (9.5f));
            g.drawText (flNote (36 + i), r.reduced (10, 8), juce::Justification::topRight);
            g.setColour (juce::Colours::white.withAlpha (0.8f)); g.setFont (uiFont (9.0f, false));
            g.drawFittedText (m ? juce::String ("MUTED") : names[(size_t) i], r.reduced (10, 8).toNearestInt(), juce::Justification::bottomLeft, 2, 0.8f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = padAt (e.position);
        if (i < 0) return;
        sel = i; if (onSelect) onSelect (i);
        if (e.mods.isPopupMenu()) { menu (i); return; }
        auto r = padRect (i);
        const float vel = juce::jlimit (0.25f, 1.0f, 1.05f - 0.75f * (e.position.y - r.getY()) / juce::jmax (1.0f, r.getHeight()));
        if (api) api->hitPad (i, vel);
        pressed = i; repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { pressed = -1; repaint(); }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { for (auto& x : f) if (isAudioFile (x)) return true; return false; }
    void fileDragMove (const juce::StringArray&, int x, int y) override { const int i = padAt ({ (float) x, (float) y }); if (i != hoverDrop) { hoverDrop = i; repaint(); } }
    void fileDragExit (const juce::StringArray&) override { hoverDrop = -1; repaint(); }
    void filesDropped (const juce::StringArray& f, int x, int y) override
    {
        hoverDrop = -1; repaint();
        const int i = padAt ({ (float) x, (float) y });
        if (i < 0) return;
        for (auto& s : f) if (isAudioFile (s)) { sel = i; if (onSelect) onSelect (i); if (onFile) onFile (i, juce::File (s)); return; }
    }
private:
    int padAt (juce::Point<float> p) const { for (int i = 0; i < kPads; ++i) if (padRect (i).contains (p)) return i; return -1; }
    void menu (int i)
    {
        juce::PopupMenu m;
        const bool mu = getParam (proc, "mute" + juce::String (i)) > 0.5f, so = getParam (proc, "solo" + juce::String (i)) > 0.5f;
        m.addSectionHeader (padName (i));
        m.addItem (1, "Load sample...");
        m.addItem (2, "Back to the kit sound");
        m.addSeparator();
        m.addItem (3, "Mute", true, mu);
        m.addItem (4, "Solo", true, so);
        juce::Component::SafePointer<PadGrid> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, i, mu, so] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1 && safe->onLoad) safe->onLoad (i);
            if (r == 2 && safe->onClear) safe->onClear (i);
            if (r == 3) setParam (safe->proc, "mute" + juce::String (i), mu ? 0.0f : 1.0f);
            if (r == 4) setParam (safe->proc, "solo" + juce::String (i), so ? 0.0f : 1.0f);
        });
    }
    SuiteProcessor& proc;
    PrismApi* api;
    std::array<float, kPads> lights {};
    std::array<bool, kPads> muted {};
    std::array<juce::String, kPads> names;
    int pressed = -1, hoverDrop = -1;
};

//==============================================================================
// The selected pad: its sound (drop your own sample) and level / pitch / decay / pan / nudge / mute / solo.
class PadPanel : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    PadPanel (SuiteProcessor& p, PrismApi* a, std::function<void (const juce::String&)> st) : proc (p), api (a), status (std::move (st))
    {
        load.onClick = [this] { choose (pad); };
        clear.onClick = [this] { clearPad (pad); };
        load.setTooltip ("Load your own sample for this pad (or drag one onto a pad or this panel)");
        clear.setTooltip ("Back to the kit sound");
        mute.setClickingTogglesState (true); solo.setClickingTogglesState (true);
        mute.setTooltip ("Mute this pad"); solo.setTooltip ("Solo this pad");
        for (auto* b : { &load, &clear, &mute, &solo }) addAndMakeVisible (b);
        setPad (0);
    }
    void setPad (int l)
    {
        pad = l;
        const auto col = padColour (l);
        for (auto* b : { &load, &clear, &mute, &solo }) setCol (*b, col);
        knobs.clear();
        const juce::String n (l);
        auto add = [&] (const juce::String& id, const char* t, const char* h)
        { knobs.push_back (std::make_unique<KnobCell> (proc, id + n, t, h, col)); addAndMakeVisible (*knobs.back()); };
        add ("lvl", "LEVEL", ""); add ("pitch", "PITCH", "SEMITONES"); add ("decay", "DECAY", "LENGTH"); add ("pan", "PAN", "L / R"); add ("nudge", "NUDGE", "EARLY / LATE");
        muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "mute" + n, mute);
        soloAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "solo" + n, solo);
        resized(); refresh(); repaint();
    }
    void refresh()
    {
        if (api == nullptr) return;
        PrismPadView v; api->getPad (pad, v);
        if (v.name != view.name || v.user != view.user || v.peaks != view.peaks) { view = v; clear.setEnabled (view.user); repaint(); }
    }
    void resized() override
    {
        const int w = getWidth();
        clear.setBounds (w - 14 - 34, 32, 34, 28);
        load.setBounds (clear.getX() - 6 - 64, 32, 64, 28);
        solo.setBounds (w - 14 - 34, 64, 34, 28);
        mute.setBounds (solo.getX() - 6 - 64, 64, 64, 28);
        wave = { 14, 32, load.getX() - 10 - 14, 60 };
        const int kw = (w - 16) / 5;
        for (size_t i = 0; i < knobs.size(); ++i) knobs[i]->setBounds (8 + (int) i * kw, 104, kw, 108);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto col = padColour (pad);
        plate (g, r, 14.0f, col);
        plateTitle (g, r, juce::String ("PAD: ") + padName (pad) + "   (" + flNote (36 + pad) + ")", col);
        g.setColour (view.user ? col : kDark); g.setFont (uiFont (9.5f));
        g.drawText (view.user ? "YOUR SAMPLE" : "KIT SOUND - DROP A SAMPLE TO REPLACE", r.withTrimmedRight (16).withHeight (32), juce::Justification::centredRight);
        auto wv = wave.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (wv, 8.0f);
        g.setColour (dragOver ? juce::Colours::white : col.withAlpha (0.4f)); g.drawRoundedRectangle (wv, 8.0f, dragOver ? 2.0f : 1.0f);
        if (! view.peaks.empty())
        {
            const int nb = (int) view.peaks.size();
            const float bw = (wv.getWidth() - 12.0f) / (float) nb, mid = wv.getCentreY() + 6, hh = wv.getHeight() * 0.32f;
            g.setGradientFill (juce::ColourGradient (col.brighter (0.5f), 0, mid - hh, col.darker (0.4f), 0, mid + hh, false));
            for (int i = 0; i < nb; ++i) { const float h = juce::jmax (0.5f, view.peaks[(size_t) i] * hh); g.fillRect (wv.getX() + 6 + bw * (float) i, mid - h, juce::jmax (1.0f, bw - 0.3f), h * 2); }
        }
        g.setColour (kInk); g.setFont (uiFont (11.0f));
        const juce::String nm (view.name);
        g.drawText (nm.containsChar ('.') ? nm.upToLastOccurrenceOf (".", false, false) : nm, wave.reduced (10, 4), juce::Justification::topLeft);
        if (dragOver) { g.setColour (juce::Colours::white); g.setFont (uiFont (12.0f)); g.drawText ("DROP TO USE FOR " + juce::String (padName (pad)), wave, juce::Justification::centred); }
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { for (auto& x : f) if (isAudioFile (x)) return true; return false; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& f, int, int) override
    {
        dragOver = false; repaint();
        for (auto& x : f) if (isAudioFile (x) && loadFile (pad, juce::File (x))) return;
        status ("Couldn't read that file");
    }
    bool loadFile (int l, const juce::File& f)
    {
        std::vector<float> L, R; double rate = 44100;
        if (api == nullptr || ! readAudio (f, 6.0, L, R, rate)) return false;
        if (! api->loadPadSample (l, std::move (L), std::move (R), rate, f.getFileName().toStdString())) return false;
        refresh();
        status (juce::String (padName (l)) + ": " + f.getFileName());
        return true;
    }
    void clearPad (int l) { if (api) { api->clearPadSample (l); refresh(); status (juce::String (padName (l)) + " back to the kit sound"); } }
    void choose (int l)
    {
        chooser = std::make_unique<juce::FileChooser> ("Sample for " + juce::String (padName (l)), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        juce::Component::SafePointer<PadPanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe, l] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr) return;
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile() && ! safe->loadFile (l, f)) safe->status ("Couldn't read that file");
                              });
    }
    int pad = 0;
private:
    SuiteProcessor& proc;
    PrismApi* api;
    std::function<void (const juce::String&)> status;
    std::vector<std::unique_ptr<KnobCell>> knobs;
    juce::TextButton load { "LOAD" }, clear { "X" }, mute { "MUTE" }, solo { "S" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt, soloAtt;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> wave;
    PrismPadView view;
    bool dragOver = false;
};

//==============================================================================
// The step grid: 12 lanes x 16 steps (one bar at a time).
class StepGrid : public juce::Component
{
public:
    explicit StepGrid (PrismApi* a) : api (a) {}
    std::function<void (int)> onLaneTouched;
    int page = 0;
    bool dim = false;

    void update (const PrismPattern& p, const PrismInfo& in)
    {
        bool changed = p.steps != pat.steps;
        for (int l = 0; l < kPads && ! changed; ++l)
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
        const float cw = (float) getWidth() / 16.0f, rh = (float) getHeight() / (float) kPads;
        for (int l = 0; l < kPads; ++l)
        {
            const auto col = padColour (l);
            if (l == selLane) { g.setColour (col.withAlpha (0.08f)); g.fillRect (0.0f, rh * (float) l, (float) getWidth(), rh); }
            for (int c = 0; c < 16; ++c)
            {
                const int s = page * 16 + c;
                auto r = juce::Rectangle<float> (cw * (float) c, rh * (float) l, cw, rh).reduced (2.0f, 2.0f);
                const bool beat = (c / 4) % 2 == 0;
                const bool inRange = s < pat.steps;
                g.setColour (! inRange ? juce::Colour (0xff09071a) : beat ? juce::Colour (0xff1f184a) : juce::Colour (0xff17123a));
                g.fillRoundedRectangle (r, 4.0f);
                if (! inRange) continue;
                const auto& st = pat.lane[(size_t) l][(size_t) s];
                if (st.vel > 0)
                {
                    const float v = st.vel / 127.0f;
                    auto fill = r.reduced (1.0f);
                    const float sh = (float) st.offset / 100.0f * cw * 0.5f;
                    fill = fill.translated (sh, 0);
                    auto lit = fill.withTop (fill.getBottom() - fill.getHeight() * (0.3f + 0.7f * v));
                    g.setGradientFill (juce::ColourGradient (col.brighter (0.35f), 0, lit.getY(), col.darker (0.25f), 0, lit.getBottom(), false));
                    g.fillRoundedRectangle (lit, 3.0f);
                    g.setColour (col.withAlpha (0.5f)); g.drawRoundedRectangle (fill, 3.0f, 1.0f);
                    if (st.ratchet > 1)
                    {
                        g.setColour (juce::Colour (0xff0b0820));
                        for (int k = 1; k < st.ratchet; ++k) { const float x = fill.getX() + fill.getWidth() * (float) k / (float) st.ratchet; g.drawLine (x, lit.getY() + 1, x, lit.getBottom() - 1, 2.0f); }
                    }
                }
                if (s == playStep) { g.setColour (juce::Colours::white.withAlpha (0.2f)); g.fillRoundedRectangle (r, 4.0f); }
            }
        }
        g.setColour (kCyan.withAlpha (0.2f));
        for (int b = 1; b < 4; ++b) g.drawVerticalLine ((int) (cw * (float) b * 4.0f), 0.0f, (float) getHeight());
        if (dim) { g.setColour (juce::Colour (0xff0b0820).withAlpha (0.35f)); g.fillRect (getLocalBounds()); }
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
            { PrismStep st; st.vel = defaultVel (downLane, s); set (downLane, s, st); }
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
        if (mode == Adjust && ! dragged) { PrismStep st; set (downLane, downStep, st); }   // click = off
        mode = None;
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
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
    int laneAt (int y) const { const int l = y * kPads / juce::jmax (1, getHeight()); return l >= 0 && l < kPads ? l : -1; }
    int stepAt (int x) const { const int c = x * 16 / juce::jmax (1, getWidth()); return c >= 0 && c < 16 ? page * 16 + c : -1; }
    static uint8_t defaultVel (int lane, int s) { return (uint8_t) (lane == 4 || lane == 10 ? ((s & 3) == 2 ? 105 : 80) : 110); }
    void set (int l, int s, const PrismStep& st) { api->setStep (l, s, st); pat.lane[(size_t) l][(size_t) s] = st; repaint(); }

    PrismApi* api;
    PrismPattern pat;
    int playStep = -1, shownSel = -1;
    Mode mode = None;
    int downLane = 0, downStep = 0, downVel = 0;
    bool dragged = false;
};

//==============================================================================
// Lane names down the side of the grid: click to select (and hear it), M / S, NEW = new pattern for this lane.
class LaneStrip : public juce::Component
{
public:
    LaneStrip (SuiteProcessor& p, PrismApi* a) : api (a)
    {
        for (int l = 0; l < kPads; ++l)
        {
            auto* m = mutes.add (new juce::TextButton ("M"));
            auto* s = solos.add (new juce::TextButton ("S"));
            auto* d = dice.add (new juce::TextButton ("NEW"));
            m->setClickingTogglesState (true); s->setClickingTogglesState (true);
            m->setTooltip ("Mute"); s->setTooltip ("Solo"); d->setTooltip ("New pattern for this pad only");
            d->onClick = [this, l] { if (onDice) onDice (l); };
            setCol (*m, kPink); setCol (*s, kYellow); setCol (*d, padColour (l));
            for (auto* b : { m, s, d }) addAndMakeVisible (b);
            atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "mute" + juce::String (l), *m));
            atts.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "solo" + juce::String (l), *s));
        }
    }
    std::function<void (int)> onSelect, onDice;
    int selLane = 0;
    void setLights (const std::array<float, kPads>& lv)
    {
        bool ch = false;
        for (int l = 0; l < kPads; ++l) if (std::abs (lv[(size_t) l] - lights[(size_t) l]) > 0.03f) ch = true;
        if (ch) { lights = lv; repaint(); }
    }
    void resized() override
    {
        const float rh = (float) getHeight() / (float) kPads;
        for (int l = 0; l < kPads; ++l)
        {
            const int y = (int) (rh * (float) l), h = (int) rh;
            dice[l]->setBounds (getWidth() - 44, y + 1, 42, h - 2);
            solos[l]->setBounds (getWidth() - 44 - 26, y + 1, 25, h - 2);
            mutes[l]->setBounds (getWidth() - 44 - 52, y + 1, 25, h - 2);
        }
    }
    void paint (juce::Graphics& g) override
    {
        const float rh = (float) getHeight() / (float) kPads;
        for (int l = 0; l < kPads; ++l)
        {
            auto r = juce::Rectangle<float> (0, rh * (float) l, (float) getWidth() - 100, rh).reduced (1.0f, 2.0f);
            const bool sel = l == selLane;
            const auto col = padColour (l);
            g.setColour (sel ? col.withAlpha (0.22f) : juce::Colour (0xff17123a)); g.fillRoundedRectangle (r, 5.0f);
            if (sel) { g.setColour (col); g.drawRoundedRectangle (r, 5.0f, 1.3f); }
            const float lv = juce::jlimit (0.0f, 1.0f, lights[(size_t) l]);
            auto dot = juce::Rectangle<float> (9, 9).withCentre ({ r.getX() + 11, r.getCentreY() });
            g.setColour (col.withAlpha (0.3f + 0.7f * lv)); g.fillEllipse (dot);
            g.setColour (sel ? kInk : kDim); g.setFont (uiFont (10.5f));
            g.drawText (padName (l), r.withTrimmedLeft (22), juce::Justification::centredLeft);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int l = (int) ((float) e.y / ((float) getHeight() / (float) kPads));
        if (l < 0 || l >= kPads || e.x > getWidth() - 100) return;
        selLane = l; repaint();
        if (api) api->hitPad (l, 0.9f);
        if (onSelect) onSelect (l);
    }
private:
    PrismApi* api;
    juce::OwnedArray<juce::TextButton> mutes, solos, dice;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> atts;
    std::array<float, kPads> lights {};
};

//==============================================================================
class Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (SuiteProcessor& p)
        : proc (p), api (dynamic_cast<PrismApi*> (&p.getEngine())),
          pads (p, api), padPanel (p, api, [this] (const juce::String& s) { showStatus (s); }),
          grid (api), lanes (p, api),
          playMode (p, "playmode", { "ONE SHOT", "DRUM LOOP" }, { kPink, kCyan }),
          bars (p, "bars", { "1", "2", "4" }, { kYellow }),
          swingGrid (p, "swinggrid", { "SW 1/16", "SW 1/8" }, { kLime }),
          modeTabs (p, "mode", { "MODERN", "VINTAGE", "TEXTURE" }, { modeColour (0), modeColour (1), modeColour (2) }),
          kit (p, "kit", kYellow), groove (p, "groove", kLime),
          loopTile ("LOOP", "WAV", kCyan), stemTile ("STEMS", "PER PAD", kLime), midiTile ("MIDI", "PAD NOTES", kPink)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &pads, &padPanel, &grid, &lanes, &playMode, &bars, &swingGrid, &modeTabs, &kit, &groove })
            addAndMakeVisible (*c);
        playMode.setTooltip ("ONE SHOT: play the pads from MIDI / your piano roll.  DRUM LOOP: the loop below plays in time with your song");
        bars.setTooltip ("Loop length in bars");
        swingGrid.setTooltip ("Swing the 16ths or the 8ths");
        groove.setTooltip ("Groove preset (timing and accent feel)");
        kit.setTooltip ("Built-in kit (your own samples on pads stay)");
        modeTabs.setTooltip ("Sound mode - each has its own processing on the whole kit");
        modeTabs.onChange = [this] (int) { modeDirty = true; };
        playMode.onChange = [this] (int) { repaint(); };

        pads.onSelect = [this] (int l) { selectPad (l); };
        pads.onFile = [this] (int l, const juce::File& f) { if (! padPanel.loadFile (l, f)) showStatus ("Couldn't read that file"); };
        pads.onLoad = [this] (int l) { padPanel.choose (l); };
        pads.onClear = [this] (int l) { padPanel.clearPad (l); };
        grid.onLaneTouched = [this] (int l) { selectPad (l); };
        lanes.onSelect = [this] (int l) { selectPad (l); };
        lanes.onDice = [this] (int l) { pushGen(); if (api) api->regenerateLane (l); showStatus (juce::String ("New ") + padName (l) + " pattern"); };

        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        setCol (presets, kPink);
        presets.onChange = [this] { proc.loadPreset (presets.getSelectedId() - 1); genAfterFrames = 3; modeDirty = true; };
        addAndMakeVisible (presets);

        prevGenre.onClick = [this] { stepGenre (-1); };
        nextGenre.onClick = [this] { stepGenre (1); };
        prevGenre.setTooltip ("Previous genre"); nextGenre.setTooltip ("Next genre");
        generate.getProperties().set ("hot", true);
        setCol (generate, kPink); generate.getProperties().set ("col2", (juce::int64) kOrange.getARGB());
        generate.setTooltip ("A brand-new loop (endless - keep pressing)");
        generate.onClick = [this] { doGenerate(); };
        histPrev.onClick = [this] { if (api) api->historyStep (-1); };
        histNext.onClick = [this] { if (api) api->historyStep (1); };
        histPrev.setTooltip ("Back to the loop before"); histNext.setTooltip ("Forward");
        undo.onClick = [this] { if (api) api->undo(); };
        undo.setTooltip ("Undo the last change to the grid");
        setCol (undo, kViolet);
        play.setClickingTogglesState (true);
        setCol (play, kLime);
        play.setTooltip ("Play the loop here without pressing play in FL (uses the song tempo)");
        play.onClick = [this] { if (api) api->setPreview (play.getToggleState()); };
        follow.setButtonText ("FOLLOW"); follow.setToggleState (true, juce::dontSendNotification);
        setCol (follow, kCyan);
        follow.setTooltip ("Grid page follows the playhead");
        for (int b = 0; b < 4; ++b)
        {
            auto* t = pageBtns.add (new juce::TextButton ("BAR " + juce::String (b + 1)));
            setCol (*t, kYellow);
            t->onClick = [this, b] { grid.page = b; follow.setToggleState (false, juce::dontSendNotification); refreshPageButtons(); grid.repaint(); };
            addAndMakeVisible (t);
        }
        for (auto* c : std::initializer_list<juce::Component*> { &prevGenre, &nextGenre, &generate, &histPrev, &histNext, &undo, &play, &follow })
            addAndMakeVisible (*c);

        auto knob = [this] (const char* id, const char* t, const char* hint, juce::Colour c)
        { knobs.push_back (std::make_unique<KnobCell> (proc, id, t, hint, c)); addAndMakeVisible (*knobs.back()); };
        // 0 complexity 1 energy 2 swing 3 humanize | 4 glue 5 volume
        knob ("complexity", "COMPLEXITY", "", kYellow); knob ("energy", "ENERGY", "", kOrange);
        knob ("swing", "SWING", "", kLime); knob ("humanize", "HUMANIZE", "", kCyan);
        knob ("glue", "GLUE", "BUS COMP", kViolet); knob ("volume", "VOLUME", "", kPink);
        fills.setButtonText ("FILLS"); setCol (fills, kOrange); addAndMakeVisible (fills);
        fillsAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "fills", fills);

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
        buildModeKnobs();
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
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (28.0f), juce::String (kGenreNames[gi]).toUpperCase(), 0.0f, 0.0f);
        juce::Path txt; ga.createPath (txt);
        auto tb = txt.getBounds();
        const float sc = juce::jmin (1.0f, (d.getWidth() - 16.0f) / juce::jmax (1.0f, tb.getWidth()));
        txt.applyTransform (juce::AffineTransform::translation (-tb.getCentreX(), -tb.getCentreY()).scaled (sc).translated (d.getCentreX(), d.getY() + 26.0f));
        g.setGradientFill (rainbow (txt.getBounds())); g.fillPath (txt);
        g.setColour (kDim); g.setFont (uiFont (8.5f));
        g.drawText (kGenreBlurb[gi], d.withTrimmedTop (44).withHeight (14), juce::Justification::centred);
        // loop counter
        g.setColour (kInk); g.setFont (uiFont (10.5f));
        g.drawText (loopText, histArea, juce::Justification::centred);
        // loop-mode hint
        const bool loopMode = getParam (proc, "playmode") > 0.5f;
        g.setColour (loopMode ? kCyan : kPink); g.setFont (uiFont (9.5f));
        g.drawText (loopMode ? "LOOP PLAYS IN TIME WITH YOUR SONG" : "ONE SHOT: LOOP ONLY PLAYS WITH PLAY BELOW", loopArea.withTrimmedRight (16).withHeight (34).toFloat(), juce::Justification::centredRight);
        // meter
        auto m = meterArea.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (m, 3.0f);
        const float h = m.getHeight() * juce::jlimit (0.0f, 1.0f, meter);
        juce::ColourGradient mg (kLime, 0, m.getBottom(), kPink, 0, m.getY(), false); mg.addColour (0.7, kYellow);
        g.setGradientFill (mg);
        g.fillRoundedRectangle (m.withTop (m.getBottom() - h), 3.0f);
        // sound mode blurb
        const int mode = juce::jlimit (0, 2, juce::roundToInt (getParam (proc, "mode")));
        static const char* blurb[3] = { "MODERN  -  clean, loud and punchy. Boost the lows, sharpen the hits, add air or crunch.",
                                        "VINTAGE  -  warm and dusty. Drive, tape wobble, 12-bit sampler grit and record warmth.",
                                        "TEXTURE  -  character and space. Resample, wow & flutter, dotted echoes and an 80s gated room." };
        g.setColour (modeColour (mode).withAlpha (0.9f)); g.setFont (uiFont (10.0f, false));
        g.drawFittedText (blurb[mode], modeArea.getX() + 18, modeArea.getBottom() - 46, modeArea.getWidth() - 36, 32, juce::Justification::centredLeft, 2);
        if (status.isNotEmpty())
        {
            g.setColour (kYellow.withAlpha (juce::jlimit (0.0f, 1.0f, statusAlpha))); g.setFont (uiFont (10.5f));
            g.drawText (status, statusArea, juce::Justification::centred);
        }
    }

    void paintStatic (juce::Graphics& g)
    {
        juce::ColourGradient bgc (juce::Colour (0xff1c1046), 0, 0, juce::Colour (0xff060515), 0, (float) kH, false);
        bgc.addColour (0.5, juce::Colour (0xff0f0a2c));
        g.setGradientFill (bgc); g.fillAll();
        // soft prism beams
        const juce::Colour beams[5] = { kPink, kOrange, kYellow, kCyan, kViolet };
        for (int i = 0; i < 5; ++i)
        {
            juce::Path b;
            const float x = 300.0f + (float) i * 190.0f;
            b.startNewSubPath (x, 0); b.lineTo (x + 120, 0); b.lineTo (x - 260, (float) kH); b.lineTo (x - 380, (float) kH); b.closeSubPath();
            g.setColour (beams[i].withAlpha (0.035f)); g.fillPath (b);
        }
        for (int i = 0; i < 160; ++i)   // a few stars
        {
            const float sx = (float) ((i * 7919) % kW), sy = (float) ((i * 104729) % kH);
            g.setColour (juce::Colours::white.withAlpha (0.04f + 0.06f * (float) ((i * 31) % 7) / 7.0f)); g.fillEllipse (sx, sy, 1.6f, 1.6f);
        }
        g.setGradientFill (rainbow ({ 0, 0, (float) kW, 2 }));
        g.fillRect (0.0f, 66.0f, (float) kW, 1.5f);
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (42.0f), "PRISM DRUMS", 24.0f, 47.0f);
        juce::Path logo; ga.createPath (logo);
        auto lb = logo.getBounds();
        juce::DropShadow (kPink.withAlpha (0.55f), 16, { 0, 0 }).drawForPath (g, logo);
        g.setColour (juce::Colour (0xff12062a)); g.fillPath (logo, juce::AffineTransform::translation (0, 2.5f));
        g.setGradientFill (rainbow (lb)); g.fillPath (logo);
        g.setColour (kDim); g.setFont (uiFont (9.0f));
        g.drawText ("1 2   P A D S   |   L O O P S   |   S O U N D   M O D E S", (int) lb.getX() + 2, 50, 400, 14, juce::Justification::centredLeft);
        g.setColour (kDim); g.setFont (uiFont (9.5f));
        g.drawText ("KIT", kit.getX() - 30, kit.getY(), 26, kit.getHeight(), juce::Justification::centredRight);

        plate (g, padsArea.toFloat(), 14.0f, kPink);
        plateTitle (g, padsArea.toFloat(), "PADS  -  CLICK TO PLAY, DROP A SAMPLE, RIGHT-CLICK FOR MORE", kPink);
        plate (g, loopArea.toFloat(), 14.0f, kCyan);
        plateTitle (g, loopArea.toFloat(), "DRUM LOOP", kCyan);
        plate (g, modeArea.toFloat(), 14.0f, kViolet);
        plateTitle (g, modeArea.toFloat(), "SOUND MODE", kViolet);
        plate (g, outArea.toFloat(), 14.0f, kLime);
        plateTitle (g, outArea.toFloat(), "OUTPUT", kLime);
        // genre window
        auto d = genreArea.toFloat();
        g.setColour (kWell); g.fillRoundedRectangle (d, 10.0f);
        g.setColour (kCyan.withAlpha (0.35f)); g.drawRoundedRectangle (d.reduced (0.5f), 10.0f, 1.0f);
        g.setColour (kDim); g.setFont (uiFont (9.0f));
        g.drawText ("BARS", bars.getX(), bars.getY() - 15, bars.getWidth(), 13, juce::Justification::centredLeft);
        g.setColour (kDark); g.setFont (uiFont (8.5f, false));
        g.drawText ("GRID: CLICK = ADD / REMOVE,  DRAG = VELOCITY,  RIGHT-CLICK = ROLL,  WHEEL = TIMING", grid.getX(), grid.getBottom() + 2, grid.getWidth(), 12, juce::Justification::centredRight);
    }

    void resized() override
    {
        playMode.setBounds (440, 14, 290, 38);
        kit.setBounds (780, 18, 160, 30);
        presets.setBounds (952, 18, kW - 18 - 952, 30);
        statusArea = { 440, 52, 500, 14 };
        padsArea = { 18, 76, 460, 424 };
        padPanel.setBounds (18, 508, 460, kH - 18 - 508);
        loopArea = { 488, 76, kW - 18 - 488, 452 };
        modeArea = { 488, 536, 512, kH - 18 - 536 };
        outArea = { 1008, 536, kW - 18 - 1008, kH - 18 - 536 };
        bg = {};

        pads.setBounds (padsArea.getX() + 8, padsArea.getY() + 32, padsArea.getWidth() - 16, padsArea.getHeight() - 40);

        const int x0 = loopArea.getX(), y0 = loopArea.getY();
        prevGenre.setBounds (x0 + 12, y0 + 44, 30, 36);
        genreArea = { x0 + 46, y0 + 32, 172, 62 };
        nextGenre.setBounds (genreArea.getRight() + 4, y0 + 44, 30, 36);
        bars.setBounds (x0 + 262, y0 + 52, 104, 28);
        for (int i = 0; i < 4; ++i) knobs[(size_t) i]->setBounds (x0 + 372 + i * 62, y0 + 30, 62, 80);
        generate.setBounds (x0 + 624, y0 + 32, loopArea.getWidth() - 624 - 12, 42);
        histPrev.setBounds (generate.getX(), y0 + 78, 24, 24);
        histNext.setBounds (generate.getRight() - 24, y0 + 78, 24, 24);
        histArea = { histPrev.getRight(), y0 + 78, histNext.getX() - histPrev.getRight(), 24 };
        const int r2 = y0 + 110;
        fills.setBounds (x0 + 12, r2, 76, 26);
        swingGrid.setBounds (x0 + 92, r2, 132, 26);
        groove.setBounds (x0 + 230, r2, 140, 26);
        for (int b = 0; b < 4; ++b) pageBtns[b]->setBounds (x0 + 376 + b * 54, r2, 52, 26);
        follow.setBounds (x0 + 596, r2, 80, 26);
        undo.setBounds (loopArea.getRight() - 12 - 50, r2, 50, 26);
        lanes.setBounds (x0 + 10, y0 + 144, 196, 290);
        grid.setBounds (x0 + 212, y0 + 144, loopArea.getRight() - 12 - (x0 + 212), 290);

        modeTabs.setBounds (modeArea.getX() + 176, modeArea.getY() + 8, modeArea.getWidth() - 176 - 12, 28);
        layoutModeKnobs();

        const int ox = outArea.getX(), oy = outArea.getY(), ow = outArea.getWidth();
        knobs[4]->setBounds (ox + 6, oy + 30, 90, 104);
        knobs[5]->setBounds (ox + 96, oy + 30, 90, 104);
        meterArea = { outArea.getRight() - 18, oy + 38, 6, 86 };
        play.setBounds (ox + 10, oy + 140, ow - 20, 30);
        const int tw = (ow - 20) / 3;
        loopTile.setBounds (ox + 10, oy + 176, tw, 56);
        stemTile.setBounds (ox + 10 + tw, oy + 176, tw, 56);
        midiTile.setBounds (ox + 10 + tw * 2, oy + 176, tw, 56);
        refreshPageButtons();
    }

private:
    void buildModeKnobs()
    {
        const int mode = juce::jlimit (0, 2, juce::roundToInt (getParam (proc, "mode")));
        shownMode = mode;
        modeKnobs.clear();
        struct K { const char* id; const char* t; const char* h; };
        static const K defs[3][7] = {
            { { "m_boost", "BOOST", "LOUD + LOWS" }, { "m_punch", "PUNCH", "ATTACK" }, { "m_eq", "ANALOG EQ", "DARK / BRIGHT" }, { "m_grit", "GRIT", "CRUNCH" },
              { "m_shine", "SHINE", "AIR" }, { "m_tighten", "TIGHTEN", "SHORT TAILS" }, { "m_noise", "NOISE", "HISS" } },
            { { "v_drive", "DRIVE", "SATURATION" }, { "v_punch", "PUNCH", "ATTACK" }, { "v_tape", "TAPE", "WARM + WOBBLE" }, { "v_sampler", "SAMPLER", "12-BIT GRIT" },
              { "v_record", "RECORD", "VINYL" }, { "v_tighten", "TIGHTEN", "SHORT TAILS" }, { "v_noise", "NOISE", "HISS" } },
            { { "t_resample", "RESAMPLE", "LO-FI + OCTAVE" }, { "t_instab", "INSTABILITY", "WOW / FLUTTER" }, { "t_delay", "DELAY", "DOTTED 1/8" }, { "t_gated", "GATED VERB", "80s ROOM" },
              { "t_drive", "DRIVE", "SATURATION" }, { "t_shine", "SHINE", "AIR" }, { "t_noise", "NOISE", "HISS" } } };
        for (int i = 0; i < 7; ++i)
        {
            const auto& k = defs[mode][i];
            const auto col = modeColour (mode).withRotatedHue ((float) (i - 3) * 0.025f);
            modeKnobs.push_back (std::make_unique<KnobCell> (proc, k.id, k.t, k.h, col));
            if (juce::String (k.id) == "m_eq")
                modeKnobs.back()->format = [] (double v) { return std::abs (v) < 0.02 ? juce::String ("FLAT") : (v > 0 ? "BRIGHT " : "DARK ") + juce::String (juce::roundToInt (std::abs (v) * 100)); };
            else
                modeKnobs.back()->format = [] (double v) { return juce::String (juce::roundToInt (v * 100)) + "%"; };
            addAndMakeVisible (*modeKnobs.back());
        }
        layoutModeKnobs();
        repaint (modeArea);
    }
    void layoutModeKnobs()
    {
        if (modeKnobs.empty() || modeArea.isEmpty()) return;
        const int kw = (modeArea.getWidth() - 16) / 7;
        for (size_t i = 0; i < modeKnobs.size(); ++i) modeKnobs[i]->setBounds (modeArea.getX() + 8 + (int) i * kw, modeArea.getY() + 44, kw, 112);
    }
    void pushGen()
    {
        if (api == nullptr) return;
        const int b = juce::roundToInt (getParam (proc, "bars"));
        api->setGenParams (juce::roundToInt (getParam (proc, "genre")), b == 0 ? 1 : b == 1 ? 2 : 4,
                           getParam (proc, "complexity"), getParam (proc, "energy"), getParam (proc, "fills") > 0.5f);
    }
    void doGenerate()
    {
        if (api == nullptr) return;
        pushGen(); api->generate();
        showStatus ("New " + juce::String (kGenreNames[juce::jlimit (0, kGenreCount - 1, juce::roundToInt (getParam (proc, "genre")))]) + " loop");
    }
    void stepGenre (int d)
    {
        const int g = (juce::roundToInt (getParam (proc, "genre")) + d + kGenreCount) % kGenreCount;
        setParam (proc, "genre", (float) g);
        setParam (proc, "swing", kGenreSwingPct[g]);
        setParam (proc, "kit", (float) kGenreKit[g]);
        pushGen();
        if (api) api->generate();
        repaint (genreArea);
        showStatus (juce::String (kGenreNames[g]) + "  -  swing " + juce::String ((int) kGenreSwingPct[g]) + "%, kit: " + kKitNames[kGenreKit[g]]);
    }
    void selectPad (int l)
    {
        pads.sel = l; pads.repaint();
        lanes.selLane = l; lanes.repaint();
        grid.selLane = l; grid.repaint();
        if (padPanel.pad != l) padPanel.setPad (l);
    }
    void refreshPageButtons()
    {
        for (int b = 0; b < 4; ++b)
        {
            pageBtns[b]->setVisible (b < pageCount);
            pageBtns[b]->setToggleState (b == grid.page, juce::dontSendNotification);
        }
    }
    juce::File exportDir()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Prism Drums");
        dir.createDirectory();
        return dir;
    }
    juce::String baseName()
    {
        return juce::File::createLegalFileName ("Prism Drums " + juce::String (kGenreNames[juce::jlimit (0, kGenreCount - 1, juce::roundToInt (getParam (proc, "genre")))])
                                                + " " + juce::String (bpmNow, 0) + "bpm #" + juce::String ((int) (seedNow % 100000)));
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
        PrismPattern p; PrismInfo in; api->getPattern (p, in);
        auto dir = exportDir().getChildFile (baseName() + " stems");
        dir.createDirectory();
        for (int l = 0; l < kPads; ++l)
        {
            bool any = false; for (int s = 0; s < p.steps; ++s) any = any || p.lane[(size_t) l][(size_t) s].vel > 0;
            if (! any) continue;
            std::vector<float> L, R;
            auto f = dir.getChildFile (juce::String (l + 1).paddedLeft ('0', 2) + " " + juce::String (padName (l)) + ".wav");
            if (api->renderLoop (l, bpmNow, rate, L, R) && writeWav (f, L, R, rate)) out.add (f.getFullPathName());
        }
        return out;
    }
    void showStatus (const juce::String& s) { status = s; statusAlpha = 5.0f; repaint (statusArea); }

    void timerCallback() override
    {
        if (api != nullptr)
        {
            PrismPattern p; PrismInfo in;
            api->getPattern (p, in);
            bpmNow = in.hostBpm; seedNow = in.seed;
            pageCount = juce::jmax (1, p.steps / 16);
            if (grid.page >= pageCount) grid.page = pageCount - 1;
            if (follow.getToggleState() && in.playStep >= 0) grid.page = juce::jlimit (0, pageCount - 1, (int) in.playStep / 16);
            grid.dim = getParam (proc, "playmode") < 0.5f && ! in.previewing;
            grid.update (p, in);
            lanes.setLights (in.padLevel);
            pads.setLights (in.padLevel);
            refreshPageButtons();
            undo.setEnabled (in.canUndo);
            histPrev.setEnabled (in.historyPos > 0); histNext.setEnabled (in.historyPos + 1 < in.historySize);
            const juce::String lt = in.historySize > 0 ? "LOOP " + juce::String (in.historyPos + 1) + " / " + juce::String (in.historySize) : juce::String();
            if (lt != loopText) { loopText = lt; repaint (histArea); }
            if (play.getToggleState() != in.previewing) play.setToggleState (in.previewing, juce::dontSendNotification);
            play.setButtonText (in.previewing ? "STOP" : "PLAY LOOP");
            padPanel.refresh();
            if (++nameTick % 15 == 1)
            {
                std::array<juce::String, kPads> nm;
                for (int l = 0; l < kPads; ++l)
                {
                    PrismPadView v; api->getPad (l, v);
                    juce::String s (v.name);
                    if (v.user) s = s.containsChar ('.') ? s.upToLastOccurrenceOf (".", false, false) : s;
                    else s = kKitNames[juce::jlimit (0, 5, juce::roundToInt (getParam (proc, "kit")))];
                    nm[(size_t) l] = s;
                }
                pads.setNames (nm);
            }
            if (std::abs (in.outLevel - meter) > 0.01f) { meter = in.outLevel; repaint (meterArea.expanded (2)); }
        }
        const int mode = juce::roundToInt (getParam (proc, "mode"));
        if (modeDirty || mode != shownMode) { modeDirty = false; if (mode != shownMode) buildModeKnobs(); }
        const int pm = juce::roundToInt (getParam (proc, "playmode"));
        if (pm != shownPlayMode) { shownPlayMode = pm; repaint (loopArea.withHeight (34)); }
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
    PrismApi* api;
    PadGrid pads;
    PadPanel padPanel;
    StepGrid grid;
    LaneStrip lanes;
    Segmented playMode, bars, swingGrid, modeTabs;
    ChoiceBox kit, groove;
    DragTile loopTile, stemTile, midiTile;
    juce::ComboBox presets;
    juce::TextButton prevGenre { "<" }, nextGenre { ">" }, generate { "GENERATE" }, histPrev { "<" }, histNext { ">" }, undo { "UNDO" }, play { "PLAY LOOP" };
    juce::ToggleButton follow, fills;
    juce::OwnedArray<juce::TextButton> pageBtns;
    std::vector<std::unique_ptr<KnobCell>> knobs, modeKnobs;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> fillsAtt;
    juce::Rectangle<int> padsArea, loopArea, modeArea, outArea, genreArea, histArea, meterArea, statusArea;
    juce::Image bg;
    juce::String status, loopText;
    float statusAlpha = 0, meter = 0;
    double bpmNow = 120;
    uint32_t seedNow = 0;
    int pageCount = 2, barsNow = -1, genreNow = -1, genAfterFrames = 0, shownMode = -1, shownPlayMode = -1, nameTick = 0;
    bool modeDirty = false;
};

//==============================================================================
class PrismEditor : public juce::AudioProcessorEditor
{
public:
    explicit PrismEditor (SuiteProcessor& p) : juce::AudioProcessorEditor (&p), content (p)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (content);
        tooltips.setLookAndFeel (&lnf);
        setResizable (true, true);
        setResizeLimits (kW * 6 / 10, kH * 6 / 10, kW * 2, kH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / (double) kH);
        setSize (kW, kH);
    }
    ~PrismEditor() override { tooltips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff060515)); }
    void resized() override
    {
        const float s = (float) getWidth() / (float) kW;
        content.setTransform (juce::AffineTransform::scale (s));
        content.setBounds (0, 0, kW, kH);
    }
private:
    PrismLnF lnf;
    Content content;
    juce::TooltipWindow tooltips { this, 600 };
};
} // namespace

juce::AudioProcessorEditor* createCustomEditor (SuiteProcessor& p) { return new PrismEditor (p); }

} // namespace suite
