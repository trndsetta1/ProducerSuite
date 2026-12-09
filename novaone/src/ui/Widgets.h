// NOVA ONE - parameter-bound controls shared by the synth and the FX plug-ins
#pragma once
#include "Style.h"

namespace novaui
{
using APVTS = AudioProcessorValueTreeState;

//==============================================================================
class Knob : public Component
{
public:
    Knob (APVTS& s, const String& paramId, const String& label, Colour tint = Colours::white) : name (label)
    {
        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        slider.setPopupDisplayEnabled (true, true, nullptr, 1200);
        slider.setColour (Slider::rotarySliderFillColourId, tint);
        slider.setMouseDragSensitivity (220);
        slider.setVelocityBasedMode (false);
        if (auto* p = s.getParameter (paramId)) { slider.setTooltip (p->getName (64)); paramName = p->getName (64); }
        addAndMakeVisible (slider);
        att = std::make_unique<APVTS::SliderAttachment> (s, paramId, slider);
        slider.setDoubleClickReturnValue (true, (double) s.getParameterRange (paramId).convertFrom0to1 (s.getParameter (paramId)->getDefaultValue()));
    }
    void resized() override
    {
        auto r = getLocalBounds();
        const int lh = name.isEmpty() ? 0 : 12;
        auto lab = r.removeFromBottom (lh);
        juce::ignoreUnused (lab);
        const int d = jmin (r.getWidth(), r.getHeight());
        slider.setBounds (r.withSizeKeepingCentre (d, d));
    }
    void paint (Graphics& g) override
    {
        if (name.isEmpty()) return;
        g.setColour (labelColour);
        g.setFont (uiFont (9.5f, true));
        g.drawText (name.toUpperCase(), getLocalBounds().removeFromBottom (12), Justification::centred, false);
    }
    Slider slider;
    Colour labelColour = T().dim;
private:
    String name, paramName;
    std::unique_ptr<APVTS::SliderAttachment> att;
};

//==============================================================================
class ParamToggle : public ToggleButton
{
public:
    ParamToggle (APVTS& s, const String& paramId, const String& label, Colour c = Colours::white) : ToggleButton (label)
    {
        setColour (ToggleButton::tickColourId, c);
        if (auto* p = s.getParameter (paramId)) setTooltip (p->getName (64));
        att = std::make_unique<APVTS::ButtonAttachment> (s, paramId, *this);
    }
private:
    std::unique_ptr<APVTS::ButtonAttachment> att;
};

//==============================================================================
class ParamCombo : public ComboBox
{
public:
    ParamCombo (APVTS& s, const String& paramId)
    {
        if (auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (paramId)))
        {
            addItemList (p->choices, 1);
            setTooltip (p->getName (64));
        }
        else if (auto* pi = dynamic_cast<AudioParameterInt*> (s.getParameter (paramId)))
        {
            for (int i = pi->getRange().getStart(); i <= pi->getRange().getEnd(); ++i) addItem (String (i), i - pi->getRange().getStart() + 1);
            setTooltip (pi->getName (64));
        }
        att = std::make_unique<APVTS::ComboBoxAttachment> (s, paramId, *this);
    }
private:
    std::unique_ptr<APVTS::ComboBoxAttachment> att;
};

//==============================================================================
// small draggable number box ("OCT -1", "VOICES 4")
class ValueBox : public Slider
{
public:
    ValueBox (APVTS& s, const String& paramId, const String& label, std::function<String (double)> fmt = {}) : caption (label), formatter (std::move (fmt))
    {
        setSliderStyle (Slider::LinearBarVertical);
        setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        setMouseDragSensitivity (120);
        if (auto* p = s.getParameter (paramId)) setTooltip (p->getName (64) + " (drag up/down)");
        att = std::make_unique<APVTS::SliderAttachment> (s, paramId, *this);
    }
    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (t.lcd.withAlpha (0.9f)); g.fillRoundedRectangle (r, 4.f);
        g.setColour (isMouseOverOrDragging() ? t.accent : t.line); g.drawRoundedRectangle (r, 4.f, 1.f);
        auto top = r.removeFromTop (r.getHeight() * 0.42f);
        g.setColour (t.dim); g.setFont (uiFont (8.5f, true));
        g.drawText (caption, top, Justification::centred, false);
        const double v = getValue();
        String txt = formatter ? formatter (v) : (std::abs (v - std::round (v)) < 1e-6 ? String ((int) std::round (v)) : String (v, 0));
        if (! formatter && getMinimum() < 0 && v > 0) txt = "+" + txt;
        g.setColour (t.accent3); g.setFont (monoFont (11.5f, true));
        g.drawText (txt, r, Justification::centred, false);
    }
private:
    String caption;
    std::function<String (double)> formatter;
    std::unique_ptr<APVTS::SliderAttachment> att;
};

//==============================================================================
// horizontal bipolar amount slider (mod matrix)
class AmountSlider : public Slider
{
public:
    AmountSlider (APVTS& s, const String& paramId)
    {
        setSliderStyle (Slider::LinearHorizontal);
        setTextBoxStyle (Slider::TextBoxRight, false, 44, 18);
        setPopupDisplayEnabled (false, false, nullptr);
        att = std::make_unique<APVTS::SliderAttachment> (s, paramId, *this);
        setDoubleClickReturnValue (true, 0.0);
        textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + String ((int) std::round (v * 100)) + "%"; };
        updateText();
    }
private:
    std::unique_ptr<APVTS::SliderAttachment> att;
};

//==============================================================================
// a stomp-box style FX pedal
class Pedal : public Component
{
public:
    struct Ctl { String id, label; };
    Pedal (APVTS& s, const String& title, const String& subtitle, Colour body, const String& onId, std::vector<Ctl> knobs, const String& modeId = {}, std::vector<Ctl> toggleCtls = {})
        : apvts (s), name (title), sub (subtitle), colour (body), footswitch ("", body.brighter (0.6f))
    {
        footAtt = std::make_unique<APVTS::ButtonAttachment> (s, onId, footswitch);
        footswitch.setClickingTogglesState (true);
        footswitch.setTooltip (title + " on/off");
        addAndMakeVisible (footswitch);
        for (auto& k : knobs)
        {
            auto kn = std::make_unique<Knob> (s, k.id, k.label, Colours::white);
            kn->slider.setColour (Slider::rotarySliderFillColourId, Colour (0xff1b0b3a));
            kn->labelColour = Colour (0xff1b0b3a);
            addAndMakeVisible (*kn);
            this->knobs.push_back (std::move (kn));
        }
        if (modeId.isNotEmpty())
        {
            mode = std::make_unique<ParamCombo> (s, modeId);
            addAndMakeVisible (*mode);
        }
        for (auto& tc : toggleCtls)
        {
            auto tg = std::make_unique<ParamToggle> (s, tc.id, tc.label, Colour (0xffffffff));
            tg->setColour (ToggleButton::tickColourId, Colour (0xff12052a));
            addAndMakeVisible (*tg);
            toggles.push_back (std::move (tg));
        }
        onParam = s.getRawParameterValue (onId);
        startTimerFn();
    }
    ~Pedal() override { timer.stopTimer(); }

    void paint (Graphics& g) override
    {
        const auto& t = T();
        auto r = getLocalBounds().toFloat().reduced (4);
        // drop shadow + glossy enamel body
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (r.translated (0, 5), 14);
        g.setGradientFill (ColourGradient (colour.brighter (0.25f), r.getX(), r.getY(), colour.darker (0.35f), r.getRight(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 14);
        g.setColour (Colours::white.withAlpha (0.18f)); g.drawRoundedRectangle (r.reduced (1), 13, 1.5f);
        // screws
        for (auto p : { r.getTopLeft() + Point<float> (10, 10), r.getTopRight() + Point<float> (-10, 10), r.getBottomLeft() + Point<float> (10, -10), r.getBottomRight() + Point<float> (-10, -10) })
        { g.setColour (Colours::black.withAlpha (0.35f)); g.fillEllipse (p.x - 3.5f, p.y - 3.5f, 7, 7); g.setColour (Colours::white.withAlpha (0.4f)); g.drawLine (p.x - 2, p.y, p.x + 2, p.y, 1); }
        // LED
        const bool on = onParam != nullptr && onParam->load() > 0.5f;
        auto led = Rectangle<float> (r.getCentreX() - 5, r.getY() + 12, 10, 10);
        if (on) glow (g, Colour (0xffff3355), led, 18, 0.8f);
        g.setColour (on ? Colour (0xffff3355) : Colour (0xff3a0f18)); g.fillEllipse (led);
        // title plate
        auto plate = Rectangle<float> (r.getX() + 12, r.getBottom() - 104, r.getWidth() - 24, 40);
        g.setColour (Colours::black.withAlpha (0.25f)); g.fillRoundedRectangle (plate, 8);
        g.setColour (Colour (0xff12052a)); g.setFont (uiFont (22.f, true));
        g.drawText (name, plate.translated (0, 1), Justification::centred, false);
        g.setColour (Colours::white); g.drawText (name, plate, Justification::centred, false);
        g.setColour (Colour (0xff12052a).withAlpha (0.8f)); g.setFont (uiFont (9.5f, true));
        g.drawText (sub.toUpperCase(), Rectangle<float> (r.getX(), plate.getBottom() + 1, r.getWidth(), 12), Justification::centred, false);
        juce::ignoreUnused (t);
    }
    void paintOverChildren (Graphics& g) override
    {
        // knob labels get dark ink on the coloured pedal
        juce::ignoreUnused (g);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        r.removeFromTop (24);
        if (mode) mode->setBounds (r.removeFromTop (20).reduced (8, 0));
        r.removeFromTop (4);
        if (! toggles.empty())
        {
            auto tr = r.removeFromTop (20);
            const int tw = tr.getWidth() / (int) toggles.size();
            for (auto& tg : toggles) tg->setBounds (tr.removeFromLeft (tw).reduced (2, 0));
            r.removeFromTop (4);
        }
        auto foot = getLocalBounds().reduced (4).removeFromBottom (54).withSizeKeepingCentre (44, 44);
        footswitch.setBounds (foot);
        auto knobArea = r.withTrimmedBottom (118);
        const int n = (int) knobs.size();
        const int cols = n <= 4 ? 2 : 3;
        const int rows = (n + cols - 1) / cols;
        const int kw = knobArea.getWidth() / cols, kh = jmin (64, knobArea.getHeight() / jmax (1, rows));
        for (int i = 0; i < n; ++i)
        {
            const int row = i / cols, col = i % cols;
            const int inRow = jmin (cols, n - row * cols);
            const int xOff = (knobArea.getWidth() - inRow * kw) / 2;
            knobs[(size_t) i]->setBounds (knobArea.getX() + xOff + col * kw, knobArea.getY() + row * kh, kw, kh);
        }
    }

    // round metal footswitch
    struct Foot : public ToggleButton
    {
        Foot (const String& s, Colour c) : ToggleButton (s), tint (c) {}
        Colour tint;
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (2);
            g.setGradientFill (ColourGradient (Colour (0xffe9e6f5), r.getX(), r.getY(), Colour (0xff5d5870), r.getRight(), r.getBottom(), false));
            g.fillEllipse (r);
            auto in = r.reduced (down ? 7 : 6);
            g.setGradientFill (ColourGradient (Colour (0xff8a85a0), in.getX(), in.getY(), Colour (0xfff4f2fb), in.getRight(), in.getBottom(), false));
            g.fillEllipse (in);
            if (over) { g.setColour (Colours::white.withAlpha (0.2f)); g.fillEllipse (in); }
            g.setColour (Colours::black.withAlpha (0.4f)); g.drawEllipse (r, 1.2f);
        }
    };

private:
    APVTS& apvts;
    String name, sub;
    Colour colour;
    Foot footswitch;
    std::unique_ptr<APVTS::ButtonAttachment> footAtt;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::unique_ptr<ParamCombo> mode;
    std::vector<std::unique_ptr<ParamToggle>> toggles;
    std::atomic<float>* onParam = nullptr;
    struct T2 : public Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } timer;
    bool lastOn = false;
    void startTimerFn()
    {
        timer.fn = [this] { const bool on = onParam && onParam->load() > 0.5f; if (on != lastOn) { lastOn = on; repaint(); } };
        timer.startTimerHz (15);
    }
};

// colours + controls of the five pedals (shared with the stand-alone FX plug-ins)
inline std::unique_ptr<Pedal> makePedal (APVTS& s, int which)
{
    switch (which)
    {
        case 0: return std::make_unique<Pedal> (s, "SAT-77", "Tape / Tube Saturation", Colour (0xffff4f8b), "sat_on",
                    std::vector<Pedal::Ctl> { { "sat_drive", "Drive" }, { "sat_tone", "Tone" }, { "sat_mix", "Mix" }, { "sat_out", "Output" } }, "sat_mode");
        case 1: return std::make_unique<Pedal> (s, "FlutterFLX", "Lo-Fi / Vintage Detune", Colour (0xff1fc8ff), "flu_on",
                    std::vector<Pedal::Ctl> { { "flu_wow", "Wow" }, { "flu_flutter", "Flutter" }, { "flu_detune", "Detune" }, { "flu_lofi", "Lo-Fi" }, { "flu_noise", "Noise" }, { "flu_tone", "Tone" }, { "flu_mix", "Mix" } });
        case 2: return std::make_unique<Pedal> (s, "DualWave", "Chorus / Phaser", Colour (0xff3df58a), "dw_on",
                    std::vector<Pedal::Ctl> { { "dw_rate", "Rate" }, { "dw_depth", "Depth" }, { "dw_fb", "Feedback" }, { "dw_width", "Width" }, { "dw_mix", "Mix" } }, "dw_mode");
        case 3: return std::make_unique<Pedal> (s, "DUB-09", "Tape Delay", Colour (0xffffb21f), "dub_on",
                    std::vector<Pedal::Ctl> { { "dub_time", "Time" }, { "dub_fb", "Feedback" }, { "dub_tone", "Tone" }, { "dub_wow", "Wow" }, { "dub_sat", "Saturate" }, { "dub_mix", "Mix" } }, "dub_div",
                    std::vector<Pedal::Ctl> { { "dub_sync", "Sync" }, { "dub_pp", "Ping-Pong" } });
        default: return std::make_unique<Pedal> (s, "AFTERGLOW", "Lush Reverb", Colour (0xff9d6bff), "ag_on",
                    std::vector<Pedal::Ctl> { { "ag_size", "Size" }, { "ag_decay", "Decay" }, { "ag_damp", "Damping" }, { "ag_pre", "Pre-Delay" }, { "ag_mod", "Modulate" }, { "ag_width", "Width" }, { "ag_mix", "Mix" } });
    }
}
} // namespace novaui
