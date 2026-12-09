// NOVA ONE - vibrant theme + look and feel (shared by the synth and the FX plug-ins)
#pragma once
#include <JuceHeader.h>

namespace novaui
{
using namespace juce;

struct Theme
{
    Colour bg       { 0xff0c0524 };
    Colour body     { 0xff160a38 };
    Colour panel    { 0xff1d0f4a };
    Colour panel2   { 0xff2a1663 };
    Colour line     { 0xff4c2e9c };
    Colour ink      { 0xfffdf8ff };
    Colour dim      { 0xffb4a2ea };
    Colour accent   { 0xffff2bd6 };   // magenta
    Colour accent2  { 0xffff8a1f };   // orange
    Colour accent3  { 0xff00e5ff };   // cyan
    Colour violet   { 0xff8b5cff };
    Colour good     { 0xff39ff88 };
    Colour warn     { 0xffffe23f };
    Colour lcd      { 0xff070214 };

    ColourGradient rainbow (float x1, float y1, float x2, float y2) const
    {
        ColourGradient g (accent3, x1, y1, accent2, x2, y2, false);
        g.addColour (0.5, accent);
        return g;
    }
    // per-section accent colours (oscillators, filters, mod, arp...)
    Colour section (int i) const
    {
        static const Colour c[] = { Colour (0xff00e5ff), Colour (0xffff2bd6), Colour (0xffff8a1f), Colour (0xff39ff88), Colour (0xffffe23f), Colour (0xff8b5cff) };
        return c[(size_t) ((i % 6) + 6) % 6];
    }
};
inline Theme& T() { static Theme t; return t; }
inline Font uiFont (float size, bool bold = false) { return Font (FontOptions (size, bold ? Font::bold : Font::plain)); }
inline Font monoFont (float size, bool bold = false) { return Font (FontOptions (Font::getDefaultMonospacedFontName(), size, bold ? Font::bold : Font::plain)); }

// soft neon glow behind a shape
inline void glow (Graphics& g, Colour c, Rectangle<float> r, float radius, float alpha = 0.35f)
{
    ColourGradient gr (c.withAlpha (alpha), r.getCentreX(), r.getCentreY(), c.withAlpha (0.f), r.getCentreX() + radius, r.getCentreY(), true);
    g.setGradientFill (gr);
    g.fillEllipse (r.getCentreX() - radius, r.getCentreY() - radius, radius * 2, radius * 2);
}

// a translucent rounded card with a coloured title bar
inline void drawCard (Graphics& g, Rectangle<float> r, const String& title, Colour accent, bool titleBar = true)
{
    const auto& t = T();
    g.setColour (t.panel.withAlpha (0.82f));
    g.fillRoundedRectangle (r, 10.f);
    g.setColour (t.line.withAlpha (0.9f));
    g.drawRoundedRectangle (r.reduced (0.5f), 10.f, 1.f);
    if (titleBar && title.isNotEmpty())
    {
        auto tb = r.removeFromTop (20.f).reduced (8.f, 0);
        g.setGradientFill (ColourGradient (accent, tb.getX(), tb.getY(), accent.withAlpha (0.f), tb.getRight(), tb.getY(), false));
        g.fillRect (tb.withHeight (2.f).translated (0, 17.f));
        g.setColour (t.ink);
        g.setFont (uiFont (11.5f, true));
        g.drawText (title, tb, Justification::centredLeft, false);
    }
}

//==============================================================================
struct NovaLook : public LookAndFeel_V4
{
    NovaLook()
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
        setColour (PopupMenu::headerTextColourId, t.accent3);
        setColour (TextButton::buttonColourId, t.panel2);
        setColour (TextButton::buttonOnColourId, t.accent);
        setColour (TextButton::textColourOffId, t.ink);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (Label::textColourId, t.ink);
        setColour (Slider::textBoxTextColourId, t.ink);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (TextEditor::backgroundColourId, t.lcd);
        setColour (TextEditor::textColourId, t.ink);
        setColour (TextEditor::outlineColourId, t.line);
        setColour (TextEditor::focusedOutlineColourId, t.accent);
        setColour (TextEditor::highlightColourId, t.accent.withAlpha (0.35f));
        setColour (CaretComponent::caretColourId, t.accent);
        setColour (ScrollBar::thumbColourId, t.line);
        setColour (TooltipWindow::backgroundColourId, t.panel2);
        setColour (TooltipWindow::textColourId, t.ink);
        setColour (TooltipWindow::outlineColourId, t.line);
        setColour (ListBox::backgroundColourId, Colours::transparentBlack);
        setColour (TableHeaderComponent::backgroundColourId, t.panel2);
        setColour (TableHeaderComponent::textColourId, t.dim);
        setColour (TableHeaderComponent::outlineColourId, t.line);
        setColour (AlertWindow::backgroundColourId, t.panel);
        setColour (AlertWindow::textColourId, t.ink);
        setColour (AlertWindow::outlineColourId, t.line);
        setColour (BubbleComponent::backgroundColourId, t.panel2);
        setColour (BubbleComponent::outlineColourId, t.accent);
    }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s) override
    {
        const auto& t = T();
        auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2);
        const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const float cx = b.getCentreX(), cy = b.getCentreY();
        const float thick = jlimit (2.5f, 5.f, r * 0.16f);
        const float arcR = r - thick * 0.6f;
        Path track; track.addCentredArc (cx, cy, arcR, arcR, 0, start, end, true);
        g.setColour (t.line.withAlpha (0.9f)); g.strokePath (track, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));
        const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
        const float zero = bipolar ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;
        const float ang = start + pos * (end - start);
        const Colour tint = s.findColour (Slider::rotarySliderFillColourId);
        if (std::abs (ang - zero) > 0.01f)
        {
            Path val; val.addCentredArc (cx, cy, arcR, arcR, 0, jmin (zero, ang), jmax (zero, ang), true);
            if (tint.getAlpha() == 0xff && tint != Colours::white) g.setColour (tint);
            else g.setGradientFill (t.rainbow (cx - r, cy + r, cx + r, cy - r));
            g.strokePath (val, PathStrokeType (thick, PathStrokeType::curved, PathStrokeType::rounded));
        }
        const float kr = r - thick * 2.0f;
        if (kr > 3)
        {
            g.setGradientFill (ColourGradient (t.panel2.brighter (0.35f), cx, cy - kr, t.panel.darker (0.4f), cx, cy + kr, false));
            g.fillEllipse (cx - kr, cy - kr, kr * 2, kr * 2);
            g.setColour (t.line.brighter (0.2f)); g.drawEllipse (cx - kr, cy - kr, kr * 2, kr * 2, 1.0f);
            Path p; p.addRoundedRectangle (-1.4f, -kr + 2, 2.8f, kr * 0.55f, 1.4f);
            g.setColour (s.isEnabled() ? t.ink : t.dim);
            g.fillPath (p, AffineTransform::rotation (ang).translated (cx, cy));
        }
    }

    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle style, Slider& s) override
    {
        const auto& t = T();
        if (style == Slider::LinearBar || style == Slider::LinearBarVertical) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s); return; }
        if (style == Slider::LinearVertical)
        {
            const float cx = (float) x + (float) w * 0.5f;
            auto track = Rectangle<float> (cx - 2.5f, (float) y, 5.0f, (float) h);
            g.setColour (t.line); g.fillRoundedRectangle (track, 2.5f);
            g.setGradientFill (t.rainbow (cx, (float) (y + h), cx, (float) y));
            g.fillRoundedRectangle (track.withTop (pos), 2.5f);
            g.setColour (t.ink); g.fillRoundedRectangle (cx - 9, pos - 4, 18, 8, 3);
            return;
        }
        const float cy = (float) y + (float) h * 0.5f;
        auto track = Rectangle<float> ((float) x, cy - 2.5f, (float) w, 5.0f);
        g.setColour (t.line); g.fillRoundedRectangle (track, 2.5f);
        const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
        const float zx = bipolar ? (float) x + (float) s.valueToProportionOfLength (0.0) * (float) w : (float) x;
        auto fill = Rectangle<float> (jmin (zx, pos), cy - 2.5f, std::abs (pos - zx), 5.f);
        g.setGradientFill (t.rainbow ((float) x, cy, (float) (x + w), cy));
        g.fillRoundedRectangle (fill, 2.5f);
        g.setColour (t.ink); g.fillEllipse (pos - 6, cy - 6, 12, 12);
        g.setColour (t.accent); g.drawEllipse (pos - 6, cy - 6, 12, 12, 1.6f);
    }

    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
    {
        const auto& t = T();
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        if (on) g.setGradientFill (ColourGradient (t.accent, r.getX(), r.getY(), t.accent2, r.getRight(), r.getBottom(), false));
        else g.setColour (t.panel2.brighter (over ? 0.2f : 0.0f).darker (down ? 0.2f : 0.0f));
        g.fillRoundedRectangle (r, 6.0f);
        if (! on) { g.setColour (t.line); g.drawRoundedRectangle (r, 6.0f, 1.0f); }
    }
    Font getTextButtonFont (TextButton&, int h) override { return uiFont (jmin (12.5f, (float) h * 0.55f), true); }

    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
    {
        const auto& t = T();
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (t.lcd.withAlpha (0.9f)); g.fillRoundedRectangle (r, 5.0f);
        g.setColour (box.hasKeyboardFocus (true) ? t.accent : t.line); g.drawRoundedRectangle (r, 5.0f, 1.0f);
        Path a; const float ax = (float) w - 10, ay = (float) h * 0.5f;
        a.startNewSubPath (ax - 3.5f, ay - 1.5f); a.lineTo (ax, ay + 2); a.lineTo (ax + 3.5f, ay - 1.5f);
        g.setColour (t.accent3); g.strokePath (a, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    Font getComboBoxFont (ComboBox& b) override { return uiFont (jmin (12.0f, (float) b.getHeight() * 0.62f)); }
    void positionComboBoxText (ComboBox& box, Label& l) override { l.setBounds (4, 0, box.getWidth() - 16, box.getHeight()); l.setFont (getComboBoxFont (box)); }
    Font getPopupMenuFont() override { return uiFont (13.5f); }
    void drawPopupMenuBackground (Graphics& g, int w, int h) override
    {
        g.fillAll (T().panel);
        g.setColour (T().line); g.drawRect (0, 0, w, h, 1);
    }
    Font getLabelFont (Label& l) override { return l.getFont(); }

    void drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool) override
    {
        const auto& t = T();
        const bool on = b.getToggleState();
        auto r = b.getLocalBounds().toFloat().reduced (1);
        const Colour c = b.findColour (ToggleButton::tickColourId);
        const Colour col = (c == Colours::white || c.getAlpha() == 0) ? t.accent : c;
        // LED + text pill
        g.setColour (on ? col.withAlpha (0.22f) : t.lcd.withAlpha (over ? 0.9f : 0.7f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (on ? col : t.line);
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.f);
        const float d = jmin (8.f, r.getHeight() - 6);
        auto led = Rectangle<float> (r.getX() + 6, r.getCentreY() - d * 0.5f, d, d);
        if (on) glow (g, col, led, d * 1.6f, 0.6f);
        g.setColour (on ? col : t.line.darker (0.3f)); g.fillEllipse (led);
        g.setColour (on ? t.ink : t.dim);
        g.setFont (uiFont (jmin (11.5f, r.getHeight() * 0.62f), true));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (d + 10).withTrimmedRight (4), Justification::centredLeft, true);
    }
};
} // namespace novaui
