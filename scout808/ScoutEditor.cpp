// 808 SCOUT - "Black & Gold" editor.
// A dedicated interface for 808 Scout: carbon-black body, machined gold knobs, a big animated
// 3D 808 speaker that pumps with the output, and the bass line drawn as polished gold tubes.
// Plugged in through SuiteProcessor::createEditor() when SUITE_CUSTOM_EDITOR is defined.
#include "juce/SuiteProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace suite
{
namespace
{
constexpr int kW = 1100, kH = 730;
const juce::Colour kGold (0xfff0c766), kGoldDim (0xff9b8a62), kGoldDark (0xff6f6448), kInk (0xfff4ead2),
                   kPanelTop (0xff1c1a1f), kPanelBot (0xff121114), kEdge (0xff2b2620), kWell (0xff0b0a0d);

juce::Font uiFont (float h, bool bold = true) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
juce::Font logoFont (float h) { return juce::Font (juce::FontOptions ("Impact", h, juce::Font::plain)); }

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
    g.drawText (spaced.trimEnd(), r.getX() + 16, r.getY() + 10, r.getWidth() - 32, 14, juce::Justification::centredLeft);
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
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float a0, float a1, juce::Slider& s) override
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto c = r.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const bool hot = s.isMouseOverOrDragging();

        // value ring
        juce::Path track; track.addCentredArc (c.x, c.y, R - 2, R - 2, 0, a0, a1, true);
        g.setColour (kGold.withAlpha (0.10f)); g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (pos > 0.002f)
        {
            juce::Path val; val.addCentredArc (c.x, c.y, R - 2, R - 2, 0, a0, ang, true);
            g.setColour (kGold.withAlpha (hot ? 0.35f : 0.22f)); g.strokePath (val, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (kGold); g.strokePath (val, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // knurled black body with drop shadow
        const float bodyR = R - 8.0f;
        juce::Path body; body.addEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2);
        juce::DropShadow (juce::Colours::black.withAlpha (0.85f), 10, { 0, 6 }).drawForPath (g, body);
        g.setColour (juce::Colour (0xff141216)); g.fillPath (body);
        for (int i = 0; i < 60; ++i)
        {
            const float t = juce::MathConstants<float>::twoPi * (float) i / 60.0f;
            g.setColour ((i % 2) ? juce::Colour (0xff26232a) : juce::Colour (0xff0a090c));
            g.drawLine (c.x + std::sin (t) * bodyR * 0.72f, c.y - std::cos (t) * bodyR * 0.72f,
                        c.x + std::sin (t) * bodyR, c.y - std::cos (t) * bodyR, 1.6f);
        }
        g.setColour (juce::Colour (0xff3a3226)); g.drawEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2, bodyR * 2, 1.6f);

        // gold face
        const float faceR = bodyR * 0.68f;
        juce::ColourGradient fg (juce::Colour (0xfffff3c4), c.x - faceR * 0.35f, c.y - faceR * 0.45f,
                                 juce::Colour (0xff7a4e0e), c.x + faceR, c.y + faceR, true);
        fg.addColour (0.45, juce::Colour (0xffd9a23c));
        g.setGradientFill (fg);
        g.fillEllipse (c.x - faceR, c.y - faceR, faceR * 2, faceR * 2);
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawEllipse (c.x - faceR, c.y - faceR, faceR * 2, faceR * 2, 1.0f);

        // pointer
        const juce::Point<float> d (std::sin (ang), -std::cos (ang));
        auto p0 = c + d * (bodyR * 0.28f), p1 = c + d * (bodyR * 0.95f);
        g.setColour (kGold.withAlpha (0.4f)); g.drawLine ({ p0, p1 }, 6.0f);
        g.setColour (juce::Colour (0xfffff3c4)); g.drawLine ({ p0, p1 }, 3.0f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (2.0f, 3.0f);
        if (down) r.translate (0, 1.0f);
        const bool hot = (bool) b.getProperties()["hot"];
        juce::Path outer; outer.addRoundedRectangle (r, 10.0f);
        if (! down) juce::DropShadow (juce::Colours::black.withAlpha (0.75f), 12, { 0, 6 }).drawForPath (g, outer);
        g.setGradientFill (goldGradient (r));
        g.fillPath (outer);
        auto in = r.reduced (2.0f);
        juce::Path inner; inner.addRoundedRectangle (in, 8.0f);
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
        g.drawHorizontalLine ((int) in.getY() + 1, in.getX() + 8, in.getRight() - 8);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        const bool hot = (bool) b.getProperties()["hot"];
        g.setColour (hot ? juce::Colour (0xff2a1a02) : kInk);
        g.setFont (uiFont (12.5f));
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
            juce::Path o; o.addRoundedRectangle (r.reduced (1, 2), 10.0f);
            juce::DropShadow (juce::Colours::black.withAlpha (0.7f), 12, { 0, 6 }).drawForPath (g, o);
            g.setGradientFill (goldGradient (r)); g.fillPath (o);
            juce::Path in; in.addRoundedRectangle (r.reduced (3, 4), 8.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2620), 0, 0, juce::Colour (0xff111013), 0, (float) h, false));
            g.fillPath (in);
        }
        else
        {
            juce::Path in; in.addRoundedRectangle (r, 8.0f);
            g.setColour (kWell); g.fillPath (in);
            g.setColour (juce::Colours::black); g.strokePath (in, juce::PathStrokeType (2.0f));
            g.setColour (juce::Colour (0xff3a3226)); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
        }
        juce::Path arrow;
        const float ax = (float) w - 18.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 5, ay - 3, ax + 5, ay - 3, ax, ay + 4);
        g.setColour (kGold); g.fillPath (arrow);
    }
    juce::Font getComboBoxFont (juce::ComboBox& b) override { return uiFont ((bool) b.getProperties()["gold"] ? 13.5f : 12.5f); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (10, 1, box.getWidth() - 34, box.getHeight() - 2);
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
        auto sw = r.removeFromLeft (50.0f).withSizeKeepingCentre (48.0f, 24.0f);
        const bool on = b.getToggleState();
        if (on)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a5a12), sw.getX(), 0, kGold, sw.getRight(), 0, false));
            juce::Path gl; gl.addRoundedRectangle (sw, 12.0f);
            juce::DropShadow (kGold.withAlpha (0.45f), 10, {}).drawForPath (g, gl);
        }
        else g.setColour (kWell);
        g.fillRoundedRectangle (sw, 12.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawRoundedRectangle (sw, 12.0f, 1.5f);
        auto knob = juce::Rectangle<float> (20.0f, 20.0f).withCentre ({ on ? sw.getRight() - 12.0f : sw.getX() + 12.0f, sw.getCentreY() });
        g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xff3a3740) : juce::Colour (0xfffff3c4), knob.getX(), knob.getY(),
                                                 on ? juce::Colour (0xff0b0a0d) : juce::Colour (0xff8a5a12), knob.getRight(), knob.getBottom(), false));
        g.fillEllipse (knob);
        g.setColour (over ? kInk : kGoldDim);
        g.setFont (uiFont (10.5f));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (8.0f), juce::Justification::centredLeft);
    }
};

//==============================================================================
// Animated 3D 808 speaker that pumps with the output.
class Speaker : public juce::Component
{
public:
    explicit Speaker (SuiteProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); }
    void tick()
    {
        const float lv = juce::jmin (1.0f, proc.outputLevel.load() * 1.4f);
        level = juce::jmax (lv, level * 0.86f);
        t += 1.0f / 30.0f;
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        plate (g, r, 22.0f);
        const auto c = r.getCentre();
        const float pump = 1.0f + 0.045f * level;
        const float ringR = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f - 18.0f;

        // gold mounting ring
        juce::Path ring; ring.addEllipse (c.x - ringR, c.y - ringR, ringR * 2, ringR * 2);
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 24, { 0, 10 }).drawForPath (g, ring);
        g.setGradientFill (goldGradient (juce::Rectangle<float> (ringR * 2, ringR * 2).withCentre (c)));
        g.fillPath (ring);
        // rubber surround
        const float surR = ringR - 10.0f;
        juce::ColourGradient sur (juce::Colour (0xff2e2c33), c.x, c.y - surR * 0.2f, juce::Colour (0xff0b0b0d), c.x, c.y + surR, true);
        g.setGradientFill (sur);
        g.fillEllipse (c.x - surR, c.y - surR, surR * 2, surR * 2);
        // cone (pumps)
        const float coneR = (surR - 14.0f) * pump;
        juce::ColourGradient cone (juce::Colour (0xff3a3740), c.x - coneR * 0.2f, c.y - coneR * 0.3f, juce::Colour (0xff070608), c.x + coneR, c.y + coneR, true);
        g.setGradientFill (cone);
        g.fillEllipse (c.x - coneR, c.y - coneR, coneR * 2, coneR * 2);
        for (int i = 1; i < 12; ++i)
        {
            const float rr = coneR * (0.35f + 0.6f * (float) i / 12.0f);
            g.setColour (juce::Colours::white.withAlpha (0.025f));
            g.drawEllipse (c.x - rr, c.y - rr, rr * 2, rr * 2, 1.0f);
        }
        // pulse ring
        g.setColour (kGold.withAlpha (0.15f + 0.55f * level));
        g.drawEllipse (c.x - coneR + 3, c.y - coneR + 3, coneR * 2 - 6, coneR * 2 - 6, 2.0f);
        // dust cap
        const float capR = 41.0f * (1.0f + 0.08f * level);
        juce::Path cap; cap.addEllipse (c.x - capR, c.y - capR, capR * 2, capR * 2);
        juce::DropShadow (kGold.withAlpha (0.25f + 0.5f * level), 30, {}).drawForPath (g, cap);
        juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 16, { 0, 8 }).drawForPath (g, cap);
        juce::ColourGradient cg (juce::Colour (0xfffff6d6), c.x - capR * 0.35f, c.y - capR * 0.45f, juce::Colour (0xff3a2706), c.x + capR, c.y + capR, true);
        cg.addColour (0.3, juce::Colour (0xffe8b955));
        cg.addColour (0.7, juce::Colour (0xff8a5a12));
        g.setGradientFill (cg); g.fillPath (cap);
        g.setColour (juce::Colour (0xff3a2706));
        g.setFont (logoFont (26.0f));
        g.drawText ("808", juce::Rectangle<float> (capR * 2, capR * 2).withCentre (c), juce::Justification::centred);
        // bolts
        for (int i = 0; i < 4; ++i)
        {
            const float a = juce::MathConstants<float>::halfPi * (float) i;
            const juce::Point<float> b (c.x + std::sin (a) * (ringR + 5), c.y - std::cos (a) * (ringR + 5));
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff3c4), b.x - 3, b.y - 3, juce::Colour (0xff8a5a12), b.x + 4, b.y + 4, false));
            g.fillEllipse (b.x - 6, b.y - 6, 12, 12);
        }
    }
private:
    SuiteProcessor& proc;
    float level = 0, t = 0;
};

//==============================================================================
// Note roll: the detected 808 line as gold tubes over the sample's waveform. Drag to edit.
class Roll : public juce::Component
{
public:
    explicit Roll (SuiteProcessor& p) : proc (p) {}
    std::function<void (const juce::String&)> onStatus;

    void tick()
    {
        if (dragNote < 0)
        {
            std::vector<NoteInfo> n;
            if (proc.getEngine().getNotes (n)) notes = std::move (n);
            else notes.clear();
            if (! notes.empty())
            {
                float lo = 127, hi = 0; double end = 0;
                for (auto& x : notes) { lo = juce::jmin (lo, x.pitch + x.shift); hi = juce::jmax (hi, x.pitch + x.shift); end = juce::jmax (end, x.start + x.timeShift + x.length); }
                rollLo = std::floor (lo) - 3; rollHi = std::ceil (hi) + 4; rollLen = juce::jmax (2.0, end + 0.25);
            }
        }
        int slices = 0; peaks.clear();
        proc.getEngine().getWaveOverview (peaks, slices);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto full = getLocalBounds().toFloat().reduced (2.0f);
        plate (g, full, 22.0f);
        auto r = area();

        // header line
        int count = 0; for (auto& n : notes) if (n.length > 0.001) ++count;
        g.setFont (uiFont (11.0f));
        g.setColour (kGoldDim);
        const juce::String head = notes.empty() ? juce::String ("NO SAMPLE LOADED") : juce::String (count) + " NOTES FOUND";
        g.drawText (head, (int) full.getX() + 18, (int) full.getY() + 12, 300, 16, juce::Justification::centredLeft);
        g.setColour (kGoldDark);
        g.setFont (uiFont (11.0f, false));
        g.drawText (proc.getLoadedFileName(), (int) full.getRight() - 318, (int) full.getY() + 12, 300, 16, juce::Justification::centredRight);

        // well
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.expanded (4.0f), 8.0f);

        if (notes.empty() && proc.getEngine().vis[0].load() > 0.5f)
        {
            const int dots = (int) (juce::Time::getMillisecondCounter() / 300) % 4;
            g.setColour (kGold); g.setFont (uiFont (17.0f));
            g.drawText ("ANALYSING" + juce::String::repeatedString (".", dots), r, juce::Justification::centred);
            g.setColour (kGoldDim); g.setFont (uiFont (11.5f, false));
            g.drawText ("finding the key and the bass notes", r.translated (0, 26), juce::Justification::centred);
            return;
        }
        if (notes.empty())
        {
            juce::Path dash; dash.addRoundedRectangle (r.reduced (20.0f), 14.0f);
            juce::Path dashed; const float pat[] = { 8.0f, 6.0f };
            juce::PathStrokeType (1.5f).createDashedStroke (dashed, dash, pat, 2);
            g.setColour (kGold.withAlpha (0.45f)); g.fillPath (dashed);
            g.setColour (kInk); g.setFont (uiFont (17.0f));
            g.drawText (juce::String (proc.def.dropHint), r, juce::Justification::centred);
            g.setColour (kGoldDim); g.setFont (uiFont (11.5f, false));
            g.drawText ("808 Scout finds the bass notes and the key, then plays an 808 under it", r.translated (0, 26), juce::Justification::centred);
            return;
        }

        const float rowH = r.getHeight() / juce::jmax (1.0f, rollHi - rollLo);
        for (int m = (int) rollLo; m < (int) rollHi; ++m)
        {
            const int pc = ((m % 12) + 12) % 12;
            const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
            const float y = r.getBottom() - (float) (m - rollLo + 1) * rowH;
            g.setColour (kGold.withAlpha (black ? 0.02f : 0.045f));
            g.fillRect (r.getX(), y, r.getWidth(), rowH - 1.0f);
            if (pc == 0 || pc == 7)
            {
                static const char* nn[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
                g.setColour (kGoldDark); g.setFont (uiFont (9.5f));
                g.drawText (juce::String (nn[pc]) + juce::String (m / 12 - 1), juce::Rectangle<float> (r.getX() - 36, y, 32, rowH), juce::Justification::centredRight);
            }
        }
        for (int i = 0; i <= 16; ++i)
        {
            const float x = r.getX() + r.getWidth() * (float) i / 16.0f;
            g.setColour (kGold.withAlpha (i % 4 == 0 ? 0.13f : 0.05f));
            g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        }
        // waveform
        if (! peaks.empty())
        {
            juce::Path w; const float cy = r.getCentreY(), hh = r.getHeight() * 0.22f;
            const int n = (int) peaks.size();
            w.startNewSubPath (r.getX(), cy);
            for (int i = 0; i < n; ++i) w.lineTo (r.getX() + r.getWidth() * (float) i / (float) (n - 1), cy - peaks[(size_t) i] * hh);
            for (int i = n - 1; i >= 0; --i) w.lineTo (r.getX() + r.getWidth() * (float) i / (float) (n - 1), cy + peaks[(size_t) i] * hh);
            w.closeSubPath();
            g.setColour (kGold.withAlpha (0.07f)); g.fillPath (w);
            g.setColour (kGold.withAlpha (0.16f)); g.strokePath (w, juce::PathStrokeType (0.7f));
        }
        // gold tube notes
        for (size_t i = 0; i < notes.size(); ++i)
        {
            const auto& n = notes[i];
            if (n.length <= 0.001) continue;
            auto nr = noteRect (n, r);
            const bool edited = std::abs (n.shift) > 0.01f || std::abs (n.timeShift) > 0.001;
            const bool active = (int) i == dragNote;
            const float rad = nr.getHeight() * 0.5f;
            juce::Path tube; tube.addRoundedRectangle (nr, rad);
            juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 6, { 0, 4 }).drawForPath (g, tube);
            if (active) juce::DropShadow (kGold.withAlpha (0.7f), 14, {}).drawForPath (g, tube);
            juce::ColourGradient tg (edited ? juce::Colours::white : juce::Colour (0xfffff3c4), 0, nr.getY(),
                                     edited ? juce::Colour (0xffa8a8b2) : juce::Colour (0xffc8923a), 0, nr.getBottom(), false);
            tg.addColour (0.35, edited ? juce::Colour (0xffd8d8e0) : juce::Colour (0xffe5b84f));
            tg.addColour (0.75, edited ? juce::Colour (0xff6a6a74) : juce::Colour (0xff8a5a12));
            g.setGradientFill (tg); g.fillPath (tube);
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.fillRoundedRectangle (nr.getX() + 2, nr.getY() + 1.5f, juce::jmax (2.0f, nr.getWidth() - 4), nr.getHeight() * 0.28f, nr.getHeight() * 0.14f);
            if (nr.getWidth() > 30)
            {
                static const char* nn[12] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
                const int m = (int) std::lround (n.pitch + n.shift);
                g.setColour (juce::Colour (0xff2a1a02)); g.setFont (uiFont (9.0f));
                g.drawText (juce::String (nn[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1), nr.withTrimmedLeft (7), juce::Justification::centredLeft);
            }
        }
        // playhead
        const double pos = proc.getEngine().getPlayPosition();
        if (pos >= 0)
        {
            const float x = r.getX() + (float) (pos / rollLen) * r.getWidth();
            juce::ColourGradient beam (kGold.withAlpha (0.0f), x - 8, 0, kGold.withAlpha (0.0f), x + 8, 0, false);
            beam.addColour (0.5, kGold.withAlpha (0.35f));
            g.setGradientFill (beam); g.fillRect (x - 8, r.getY(), 16.0f, r.getHeight());
            g.setColour (juce::Colour (0xfffff3c4)); g.fillRect (x - 1, r.getY(), 2.0f, r.getHeight());
        }
        g.setColour (kGoldDark); g.setFont (uiFont (10.5f, false));
        g.drawText ("DRAG A NOTE TO MOVE IT   |   SHIFT-DRAG FOR PITCH ONLY   |   DOUBLE-CLICK TO RESET",
                    juce::Rectangle<float> (r.getX(), full.getBottom() - 26, r.getWidth(), 16), juce::Justification::centredLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto r = area();
        dragStart = e.position; dragNote = -1;
        for (int i = (int) notes.size() - 1; i >= 0; --i)
            if (notes[(size_t) i].length > 0.001 && noteRect (notes[(size_t) i], r).expanded (2.0f).contains (e.position)) { dragNote = i; break; }
        if (dragNote >= 0) { shift0 = notes[(size_t) dragNote].shift; time0 = notes[(size_t) dragNote].timeShift; }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragNote < 0) return;
        auto r = area();
        const float rowH = r.getHeight() / juce::jmax (1.0f, rollHi - rollLo);
        auto& n = notes[(size_t) dragNote];
        n.shift = shift0 + std::round ((dragStart.y - e.position.y) / rowH);
        n.timeShift = e.mods.isShiftDown() ? time0 : time0 + (double) ((e.position.x - dragStart.x) / r.getWidth()) * rollLen;
        proc.getEngine().setNoteEdit (dragNote, n.shift, n.timeShift);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { dragNote = -1; }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto r = area();
        for (int i = (int) notes.size() - 1; i >= 0; --i)
            if (noteRect (notes[(size_t) i], r).contains (e.position)) { proc.getEngine().setNoteEdit (i, 0.0f, 0.0); if (onStatus) onStatus ("Note reset"); break; }
    }

private:
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (2.0f).withTrimmedLeft (44).withTrimmedRight (16).withTrimmedTop (40).withTrimmedBottom (34); }
    juce::Rectangle<float> noteRect (const NoteInfo& n, juce::Rectangle<float> r) const
    {
        const float rowH = r.getHeight() / juce::jmax (1.0f, rollHi - rollLo);
        const float x = r.getX() + (float) ((n.start + n.timeShift) / rollLen) * r.getWidth();
        const float w = juce::jmax (6.0f, (float) (n.length / rollLen) * r.getWidth() - 2.0f);
        const float h = juce::jlimit (6.0f, 16.0f, rowH * 0.9f);
        const float y = r.getBottom() - (n.pitch + n.shift - rollLo + 0.5f) * rowH - h * 0.5f;
        return { x + 1.0f, y, w, h };
    }

    SuiteProcessor& proc;
    std::vector<NoteInfo> notes;
    std::vector<float> peaks;
    float rollLo = 30, rollHi = 50; double rollLen = 8.0;
    int dragNote = -1; float shift0 = 0; double time0 = 0;
    juce::Point<float> dragStart;
};

//==============================================================================
class KnobCell : public juce::Component
{
public:
    KnobCell (SuiteProcessor& p, const juce::String& id, const juce::String& title) : label (title)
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
    void resized() override { slider.setBounds (getLocalBounds().withHeight (getWidth() - 8).reduced (4, 0).withY (0)); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        r.removeFromTop (getWidth() - 8);
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        g.drawText (label, r.removeFromTop (16), juce::Justification::centred);
        g.setColour (kInk); g.setFont (uiFont (12.0f));
        g.drawText (slider.getTextFromValue (slider.getValue()), r.removeFromTop (16), juce::Justification::centred);
    }
    juce::Slider slider;
private:
    juce::String label;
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
    void resized() override { box.setBounds (getLocalBounds().withTrimmedTop (16)); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (kGoldDim); g.setFont (uiFont (9.5f));
        g.drawText (label, getLocalBounds().removeFromTop (14), juce::Justification::centredLeft);
    }
    juce::ComboBox box;
private:
    juce::String label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att;
};

//==============================================================================
// Everything is laid out at 1100x730 and scaled as one piece when the window is resized.
class Content : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit Content (SuiteProcessor& p) : proc (p), speaker (p), roll (p)
    {
        addAndMakeVisible (speaker);
        addAndMakeVisible (roll);
        roll.onStatus = [this] (const juce::String& s) { showStatus (s); };

        for (size_t i = 0; i < p.def.presets.size(); ++i) presets.addItem (juce::String (p.def.presets[i].name), (int) i + 1);
        presets.setTextWhenNothingSelected ("Presets");
        presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
        presets.getProperties().set ("gold", true);
        presets.onChange = [this] { proc.loadPreset (presets.getSelectedId() - 1); };
        addAndMakeVisible (presets);

        reroll.getProperties().set ("hot", true);
        reroll.setTooltip ("A new 808 pattern over the detected notes. Press again for another.");
        original.setTooltip ("Go back to the notes 808 Scout detected");
        reroll.onClick   = [this] { proc.getEngine().triggerAction (0); showStatus ("New 808 pattern"); };
        original.onClick = [this] { proc.getEngine().triggerAction (1); showStatus ("Back to the detected notes"); };
        load.onClick     = [this] { chooseFile(); };
        exportMidi.onClick = [this] { writeMidi(); };
        for (auto* b : { &reroll, &original, &load, &exportMidi }) addAndMakeVisible (b);

        auto knob = [this] (const char* id, const char* t) { knobs.push_back (std::make_unique<KnobCell> (proc, id, t)); addAndMakeVisible (*knobs.back()); };
        knob ("bpm", "SAMPLE BPM"); knob ("sens", "SENSITIVITY"); knob ("samplelvl", "SAMPLE LVL");
        knob ("basslvl", "808 LEVEL"); knob ("decay", "DECAY"); knob ("punch", "PUNCH"); knob ("drive", "DRIVE"); knob ("glide", "GLIDE");
        knob ("duck", "DUCK SAMPLE"); knob ("sub", "SUB LAYER"); knob ("click", "CLICK");
        auto box = [this] (const char* id, const char* t) { boxes.push_back (std::make_unique<BoxCell> (proc, id, t)); addAndMakeVisible (*boxes.back()); };
        box ("temposrc", "SAMPLE TEMPO"); box ("key", "KEY"); box ("scale", "SCALE"); box ("style", "NOTE STYLE");
        box ("grid", "SNAP"); box ("octave", "808 OCTAVE"); box ("minlen", "SHORTEST NOTE");
        box ("groove", "REROLL STYLE"); box ("type", "808 TYPE");
        lock.setButtonText ("LOCK TO KEY");
        addAndMakeVisible (lock);
        lockAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "lock", lock);
        followKick.setButtonText ("FOLLOW KICK");
        followKick.setTooltip ("Rerolls put 808 hits where the sample's kick drum hits");
        addAndMakeVisible (followKick);
        followAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "followkick", followKick);
        limiter.setButtonText ("LIMITER");
        limiter.setTooltip ("Keeps the 808 + sample from clipping");
        addAndMakeVisible (limiter);
        limitAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "limit", limiter);

        status.setJustificationType (juce::Justification::centredRight);
        status.setFont (uiFont (11.0f, false));
        status.setColour (juce::Label::textColourId, kGold);
        addAndMakeVisible (status);

        setSize (kW, kH);
        startTimerHz (30);
    }

    // The static artwork (carbon, logo, plates) is drawn once into a 2x image and reused.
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
        // carbon fibre
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff17161a), 0, 0, juce::Colour (0xff0a090c), 0, (float) kH, false));
        g.fillAll();
        for (int y = 0; y < kH; y += 4)
            for (int x = (y / 4) % 2 * 4; x < kW; x += 8)
            {
                g.setColour (juce::Colours::white.withAlpha (0.018f)); g.fillRect (x, y, 4, 2);
                g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRect (x, y + 2, 4, 2);
            }
        // header rule
        g.setColour (kEdge); g.drawHorizontalLine (78, 0, (float) kW);
        g.setColour (kGold.withAlpha (0.08f)); g.drawHorizontalLine (79, 0, (float) kW);

        // gold logo with depth
        juce::GlyphArrangement ga; ga.addLineOfText (logoFont (46.0f), "808 SCOUT", 24.0f, 50.0f);
        juce::Path logo; ga.createPath (logo);
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 8, { 0, 5 }).drawForPath (g, logo);
        g.setColour (juce::Colour (0xff3a2706)); g.fillPath (logo, juce::AffineTransform::translation (0, 2.5f));
        auto lb = logo.getBounds();
        juce::ColourGradient lg (juce::Colour (0xfffff6d6), 0, lb.getY(), juce::Colour (0xffb9852a), 0, lb.getBottom(), false);
        lg.addColour (0.40, juce::Colour (0xfff0c766));
        lg.addColour (0.55, juce::Colour (0xff9a6a18));
        lg.addColour (0.80, juce::Colour (0xffffe39a));
        g.setGradientFill (lg); g.fillPath (logo);
        g.setColour (kGoldDim); g.setFont (uiFont (10.0f));
        g.drawText ("S I G N A T U R E   B A S S   F I N D E R", 26, 56, 300, 14, juce::Justification::centredLeft);

        // control plates
        for (auto& pr : { sampleArea, voiceArea, detectArea })
            plate (g, pr.toFloat(), 18.0f);
        plateTitle (g, sampleArea.toFloat(), "SAMPLE + MIX");
        plateTitle (g, voiceArea.toFloat(), "808 VOICE");
        plateTitle (g, detectArea.toFloat(), "DETECTION");
    }

    void resized() override
    {
        // header buttons, right to left
        auto h = juce::Rectangle<int> (0, 18, kW - 22, 42);
        exportMidi.setBounds (h.removeFromRight (136)); h.removeFromRight (8);
        load.setBounds (h.removeFromRight (80)); h.removeFromRight (8);
        original.setBounds (h.removeFromRight (118)); h.removeFromRight (8);
        reroll.setBounds (h.removeFromRight (122)); h.removeFromRight (10);
        presets.setBounds (h.removeFromRight (200));
        status.setBounds (330, 56, 380, 18);

        speaker.setBounds (18, 94, 300, 300);
        roll.setBounds (334, 94, kW - 352, 300);

        sampleArea = { 18, 410, 282, 302 };
        voiceArea  = { 316, 410, 450, 302 };
        detectArea = { 782, 410, 300, 302 };
        bg = {};
        const int cw = 84, ch = cw - 8 + 36;
        auto place = [&] (size_t i, juce::Rectangle<int> a, int n, int k, int row)
        {
            const int x0 = a.getX() + (a.getWidth() - n * cw) / 2;
            knobs[i]->setBounds (x0 + k * cw, a.getY() + 32 + row * (ch + 2), cw, ch);
        };
        // knobs: 0 bpm 1 sens 2 samplelvl | 3 level 4 decay 5 punch 6 drive 7 glide | 8 duck | 9 sub 10 click
        place (0, sampleArea, 3, 0, 0); place (1, sampleArea, 3, 1, 0); place (2, sampleArea, 3, 2, 0);
        place (8, sampleArea, 3, 0, 1);
        limiter.setBounds (sampleArea.getX() + 112, sampleArea.getY() + 32 + ch + 2 + 30, 150, 30);
        for (int k = 0; k < 5; ++k) place ((size_t) (3 + k), voiceArea, 5, k, 0);
        place (9, voiceArea, 5, 0, 1); place (10, voiceArea, 5, 1, 1);
        // boxes: 0 temposrc 1 key 2 scale 3 style 4 grid 5 octave 6 minlen 7 groove 8 type
        boxes[8]->setBounds (voiceArea.getX() + (voiceArea.getWidth() - 5 * cw) / 2 + 2 * cw + 12, voiceArea.getY() + 32 + ch + 2 + 22, 190, 46);
        for (size_t i = 0; i < 7; ++i)
        {
            const int col = (int) i % 2, row = (int) i / 2;
            boxes[i]->setBounds (detectArea.getX() + 14 + col * 140, detectArea.getY() + 32 + row * 52, 132, 46);
        }
        lock.setBounds (detectArea.getX() + 14 + 140, detectArea.getY() + 32 + 3 * 52 + 14, 140, 30);
        boxes[7]->setBounds (detectArea.getX() + 14, detectArea.getY() + 32 + 4 * 52, 132, 46);
        followKick.setBounds (detectArea.getX() + 14 + 140, detectArea.getY() + 32 + 4 * 52 + 14, 140, 30);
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
            if (proc.loadAudioFile (juce::File (path))) { showStatus ("Loaded " + juce::File (path).getFileName()); return; }
        showStatus ("Couldn't read that file");
    }

private:
    void timerCallback() override
    {
        speaker.tick();
        roll.tick();
        if (presets.getSelectedId() != proc.getCurrentProgram() + 1)
            presets.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
        if (statusTimer > 0 && --statusTimer == 0) status.setText ({}, juce::dontSendNotification);
    }
    void showStatus (const juce::String& s) { status.setText (s, juce::dontSendNotification); statusTimer = 120; }

    void chooseFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a melody or sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto f = fc.getResult();
                                  if (f.existsAsFile()) showStatus (proc.loadAudioFile (f) ? "Loaded " + f.getFileName() : "Couldn't read that file");
                              });
    }

    void writeMidi()
    {
        std::vector<MidiNoteOut> notes;
        if (! proc.getEngine().getMidiExport (notes) || notes.empty()) { showStatus ("Load a sample first"); return; }
        const int tpq = 960;
        juce::MidiMessageSequence seq;
        for (const auto& n : notes)
        {
            const double on = n.startBeat * tpq, off = (n.startBeat + juce::jmax (0.01, n.lengthBeats)) * tpq;
            seq.addEvent (juce::MidiMessage::noteOn (1, juce::jlimit (0, 127, n.pitch), (juce::uint8) juce::jlimit (1, 127, (int) (n.velocity * 127.0f))), on);
            seq.addEvent (juce::MidiMessage::noteOff (1, juce::jlimit (0, 127, n.pitch)), off);
        }
        seq.updateMatchedPairs();
        juce::MidiFile mf; mf.setTicksPerQuarterNote (tpq); mf.addTrack (seq);
        auto f = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getNonexistentChildFile ("808 Scout export", ".mid", false);
        juce::FileOutputStream out (f);
        if (out.openedOk() && mf.writeTo (out)) { out.flush(); showStatus ("Saved " + f.getFileName() + " to Desktop"); f.revealToUser(); }
        else showStatus ("Couldn't write the MIDI file");
    }

    SuiteProcessor& proc;
    Speaker speaker;
    Roll roll;
    juce::ComboBox presets;
    juce::TextButton reroll { "REROLL" }, original { "ORIGINAL" }, load { "LOAD" }, exportMidi { "EXPORT MIDI" };
    std::vector<std::unique_ptr<KnobCell>> knobs;
    std::vector<std::unique_ptr<BoxCell>> boxes;
    juce::ToggleButton lock, followKick, limiter;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> lockAtt, followAtt, limitAtt;
    juce::Label status;
    int statusTimer = 0;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> sampleArea, voiceArea, detectArea;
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
