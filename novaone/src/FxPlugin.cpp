// NOVA ONE - stand-alone FX pedal plug-ins (one build per pedal, selected with NOVA_FX_KIND 0..4)
#include <JuceHeader.h>
#include "core/FX.h"
#include "core/Params.h"
#include "ui/Widgets.h"

#ifndef NOVA_FX_KIND
 #define NOVA_FX_KIND 0
#endif

using namespace juce;

namespace
{
const char* kPrefix[] = { "sat_", "flu_", "dw_", "dub_", "ag_" };
const char* kName[]   = { "SAT-77", "FlutterFLX", "DualWave", "DUB-09", "Afterglow" };

AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    const String pre = kPrefix[NOVA_FX_KIND];
    for (const auto& d : nova::paramDefs())
    {
        if (! String (d.id).startsWith (pre)) continue;
        const ParameterID pid { d.id, 1 };
        // the pedal starts switched on when used as its own plug-in
        const float def = String (d.id).endsWith ("_on") ? 1.f : d.def;
        switch (d.type)
        {
            case nova::PType::Float:
            {
                NormalisableRange<float> r (d.min, d.max);
                if (d.centre > d.min && d.centre < d.max) r.setSkewForCentre (d.centre);
                layout.add (std::make_unique<AudioParameterFloat> (pid, d.name, r, def, AudioParameterFloatAttributes().withLabel (d.unit)));
                break;
            }
            case nova::PType::Bool: layout.add (std::make_unique<AudioParameterBool> (pid, d.name, def > 0.5f)); break;
            case nova::PType::Choice: { StringArray ch; for (auto& c : d.choices) ch.add (c); layout.add (std::make_unique<AudioParameterChoice> (pid, d.name, ch, (int) def)); break; }
            case nova::PType::Int: layout.add (std::make_unique<AudioParameterInt> (pid, d.name, (int) d.min, (int) d.max, (int) def)); break;
        }
    }
    return layout;
}
}

//==============================================================================
class NovaFxProcessor : public AudioProcessor
{
public:
    NovaFxProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true).withOutput ("Output", AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "NOVAFX", makeLayout()) {}

    void prepareToPlay (double sr, int) override
    {
        sat.prepare (sr); flu.prepare (sr); dw.prepare (sr); dub.prepare (sr); ag.prepare (sr);
        bypassMix.setTime (sr, 0.02); bypassMix.reset (on() ? 1.f : 0.f);
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == AudioChannelSet::stereo() && l.getMainInputChannelSet() == AudioChannelSet::stereo();
    }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        ScopedNoDenormals nd;
        const int n = buffer.getNumSamples();
        for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, n);
        if (buffer.getNumChannels() < 2) return;
        double bpm = 120;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto b = pos->getBpm()) bpm = *b;

        dry.makeCopyOf (buffer, true);
        float* L = buffer.getWritePointer (0); float* R = buffer.getWritePointer (1);
        switch (NOVA_FX_KIND)
        {
            case 0: sat.p.mode = (int) v ("sat_mode"); sat.p.drive = v ("sat_drive"); sat.p.tone = v ("sat_tone"); sat.p.mix = v ("sat_mix"); sat.p.outDb = v ("sat_out"); sat.process (L, R, n); break;
            case 1: flu.p.wow = v ("flu_wow"); flu.p.flutter = v ("flu_flutter"); flu.p.detune = v ("flu_detune"); flu.p.lofi = v ("flu_lofi");
                    flu.p.noise = v ("flu_noise"); flu.p.tone = v ("flu_tone"); flu.p.mix = v ("flu_mix"); flu.process (L, R, n); break;
            case 2: dw.p.mode = (int) v ("dw_mode"); dw.p.rate = v ("dw_rate"); dw.p.depth = v ("dw_depth"); dw.p.fb = v ("dw_fb"); dw.p.width = v ("dw_width"); dw.p.mix = v ("dw_mix"); dw.process (L, R, n); break;
            case 3: dub.p.timeMs = v ("dub_sync") > 0.5f ? (float) (60000.0 / bpm * nova::syncDivBeats ((int) v ("dub_div"))) : v ("dub_time");
                    dub.p.fb = v ("dub_fb"); dub.p.tone = v ("dub_tone"); dub.p.wow = v ("dub_wow"); dub.p.sat = v ("dub_sat"); dub.p.pingPong = v ("dub_pp") > 0.5f; dub.p.mix = v ("dub_mix");
                    dub.process (L, R, n); break;
            default: ag.p.size = v ("ag_size"); ag.p.decay = v ("ag_decay"); ag.p.damp = v ("ag_damp"); ag.p.preMs = v ("ag_pre"); ag.p.mod = v ("ag_mod");
                     ag.p.width = v ("ag_width"); ag.p.mix = v ("ag_mix"); ag.process (L, R, n); break;
        }
        // click-free bypass with the footswitch
        bypassMix.target = on() ? 1.f : 0.f;
        const float* dL = dry.getReadPointer (0); const float* dR = dry.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = bypassMix.next();
            L[i] = dL[i] + (L[i] - dL[i]) * m; R[i] = dR[i] + (R[i] - dR[i]) * m;
            if (! std::isfinite (L[i]) || ! std::isfinite (R[i])) { L[i] = R[i] = 0; sat.reset(); flu.reset(); dw.reset(); dub.reset(); ag.reset(); }
        }
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return kName[NOVA_FX_KIND]; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return NOVA_FX_KIND >= 3 ? 10.0 : 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock& d) override { if (auto x = apvts.copyState().createXml()) copyXmlToBinary (*x, d); }
    void setStateInformation (const void* data, int size) override
    {
        if (auto x = getXmlFromBinary (data, size)) if (x->hasTagName (apvts.state.getType())) apvts.replaceState (ValueTree::fromXml (*x));
    }

    AudioProcessorValueTreeState apvts;
private:
    nova::SatPedal sat; nova::FlutterPedal flu; nova::DualWavePedal dw; nova::DubPedal dub; nova::ReverbPedal ag;
    nova::Smoother bypassMix;
    AudioBuffer<float> dry;
    float v (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    bool on() const { return v ((String (kPrefix[NOVA_FX_KIND]) + "on").toRawUTF8()) > 0.5f; }
};

//==============================================================================
class NovaFxEditor : public AudioProcessorEditor
{
public:
    explicit NovaFxEditor (NovaFxProcessor& p) : AudioProcessorEditor (&p)
    {
        setLookAndFeel (&look);
        pedal = novaui::makePedal (p.apvts, NOVA_FX_KIND);
        addAndMakeVisible (*pedal);
        setSize (300, 470);
    }
    ~NovaFxEditor() override { setLookAndFeel (nullptr); }
    void paint (Graphics& g) override
    {
        const auto& t = novaui::T();
        g.fillAll (t.bg);
        novaui::glow (g, t.accent, getLocalBounds().toFloat().withSizeKeepingCentre (2, 2), 260, 0.25f);
        g.setColour (t.dim); g.setFont (novaui::uiFont (10.f, true));
        g.drawText ("NOVA ONE  |  FX PEDAL", getLocalBounds().removeFromBottom (18), Justification::centred, false);
    }
    void resized() override { pedal->setBounds (getLocalBounds().reduced (14, 10).withTrimmedBottom (14)); }
private:
    novaui::NovaLook look;
    std::unique_ptr<novaui::Pedal> pedal;
};

AudioProcessorEditor* NovaFxProcessor::createEditor() { return new NovaFxEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NovaFxProcessor(); }
