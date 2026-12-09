#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

//==============================================================================
AudioProcessorValueTreeState::ParameterLayout NovaProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto& d : nova::paramDefs())
    {
        const ParameterID pid { d.id, 1 };
        switch (d.type)
        {
            case nova::PType::Float:
            {
                NormalisableRange<float> r (d.min, d.max);
                if (d.centre > d.min && d.centre < d.max) r.setSkewForCentre (d.centre);
                auto unit = String (d.unit);
                layout.add (std::make_unique<AudioParameterFloat> (pid, d.name, r, d.def,
                    AudioParameterFloatAttributes().withLabel (unit)
                        .withStringFromValueFunction ([unit] (float v, int)
                        {
                            if (unit == "Hz") return v >= 1000.f ? String (v / 1000.f, 2) + " kHz" : String (v, v < 100 ? 1 : 0) + " Hz";
                            if (unit == "s") return v < 1.f ? String (v * 1000.f, 0) + " ms" : String (v, 2) + " s";
                            if (unit == "ms") return String (v, 0) + " ms";
                            if (unit == "dB") return String (v, 1) + " dB";
                            if (unit == "ct") return String (v, 0) + " ct";
                            if (unit == "BPM") return String (v, 0) + " BPM";
                            return String (v, 2);
                        })));
                break;
            }
            case nova::PType::Bool:
                layout.add (std::make_unique<AudioParameterBool> (pid, d.name, d.def > 0.5f));
                break;
            case nova::PType::Choice:
            {
                StringArray ch; for (auto& c : d.choices) ch.add (c);
                layout.add (std::make_unique<AudioParameterChoice> (pid, d.name, ch, (int) d.def));
                break;
            }
            case nova::PType::Int:
                layout.add (std::make_unique<AudioParameterInt> (pid, d.name, (int) d.min, (int) d.max, (int) d.def));
                break;
        }
    }
    return layout;
}

NovaProcessor::NovaProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "NOVA", createLayout())
{
    for (const auto& d : nova::paramDefs())
        raw.push_back (apvts.getRawParameterValue (d.id));
    formats.registerBasicFormats();

    PropertiesFile::Options o;
    o.applicationName = "NOVA ONE"; o.filenameSuffix = ".settings"; o.folderName = "NOVA ONE";
    o.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<PropertiesFile> (o);
    favourites.addTokens (settings->getValue ("favourites"), "|", "");
    favourites.removeEmptyStrings();

    nova::FactoryContent::get();      // build wavetables / one-shots once
    for (int i = 0; i < 3; ++i) synth.customShapes[i] = shapes[i];
}

bool NovaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

void NovaProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    for (size_t i = 0; i < raw.size(); ++i) synth.params.v[i] = raw[i]->load();
    synth.prepare (sampleRate, samplesPerBlock);
    oneNote.prepare (sampleRate);
    arp.prepare (sampleRate);
    evIn.reserve (1024); evOne.reserve (2048); evArp.reserve (2048);
}

//==============================================================================
void NovaProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (n <= 0) return;

    for (size_t i = 0; i < raw.size(); ++i) synth.params.v[i] = raw[i]->load();

    keyboardState.processNextMidiBuffer (midi, 0, n, true);

    // transport
    nova::Transport tp;
    tp.bpm = synth.params.get ("bpm");
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) tp.bpm = *b;
            if (auto q = pos->getPpqPosition()) tp.ppq = *q;
            tp.playing = pos->getIsPlaying();
        }
    lastBpm.store (tp.bpm);

    // MIDI -> engine events
    evIn.clear();
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int off = jlimit (0, n - 1, meta.samplePosition);
        if (m.isNoteOn()) evIn.push_back ({ off, nova::MidiEv::NoteOn, m.getNoteNumber(), m.getVelocity() });
        else if (m.isNoteOff()) evIn.push_back ({ off, nova::MidiEv::NoteOff, m.getNoteNumber(), 0 });
        else if (m.isController()) evIn.push_back ({ off, nova::MidiEv::CC, m.getControllerNumber(), m.getControllerValue() });
        else if (m.isPitchWheel()) evIn.push_back ({ off, nova::MidiEv::Bend, m.getPitchWheelValue(), 0 });
        else if (m.isChannelPressure()) evIn.push_back ({ off, nova::MidiEv::AfterTouch, m.getChannelPressureValue(), 0 });
        else if (m.isAftertouch()) evIn.push_back ({ off, nova::MidiEv::AfterTouch, m.getAfterTouchValue(), 0 });
        else if (m.isAllNotesOff() || m.isAllSoundOff()) evIn.push_back ({ off, nova::MidiEv::AllOff, 0, 0 });
    }
    // on-screen wheels
    const float b = uiBend.load(), mw = uiModWheel.load();
    if (b != lastBendSent) { evIn.push_back ({ 0, nova::MidiEv::Bend, jlimit (0, 16383, (int) std::round ((b + 1.f) * 8191.5f)), 0 }); lastBendSent = b; }
    if (mw != lastModSent) { evIn.push_back ({ 0, nova::MidiEv::CC, 1, jlimit (0, 127, (int) std::round (mw * 127.f)) }); lastModSent = mw; }
    std::stable_sort (evIn.begin(), evIn.end(), [] (const nova::MidiEv& x, const nova::MidiEv& y) { return x.offset < y.offset; });
    midi.clear();

    // custom shapes / user samples handed over from the message thread
    {
        const SpinLock::ScopedTryLockType sl (shapeLock);
        if (sl.isLocked()) for (int i = 0; i < 3; ++i) synth.customShapes[i] = shapes[i];
    }
    {
        const SpinLock::ScopedTryLockType sl (sampleLock);
        if (sl.isLocked()) for (int i = 0; i < 3; ++i) if (pendingSamples[i] != synth.userSamples[i]) synth.userSamples[i] = pendingSamples[i];
    }

    const nova::OneNoteSettings os = currentOneNoteSettings();
    nova::Arpeggiator::Settings as;
    as.on = synth.params.get ("arp_on") > 0.5f; as.mode = (int) synth.params.get ("arp_mode"); as.div = (int) synth.params.get ("arp_rate");
    as.octaves = (int) synth.params.get ("arp_oct"); as.gate = synth.params.get ("arp_gate"); as.swing = synth.params.get ("arp_swing");
    as.latch = synth.params.get ("arp_latch") > 0.5f;

    oneNote.process (os, evIn, evOne, n, tp);
    arp.process (as, evOne, evArp, n, tp);

    buffer.clear();
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    if (R != nullptr) synth.process (L, R, n, evArp.data(), (int) evArp.size(), tp);
    else
    {
        HeapBlock<float> tmp ((size_t) n);
        synth.process (L, tmp.get(), n, evArp.data(), (int) evArp.size(), tp);
        for (int i = 0; i < n; ++i) L[i] = 0.5f * (L[i] + tmp[i]);
    }
}

nova::OneNoteSettings NovaProcessor::currentOneNoteSettings() const
{
    nova::OneNoteSettings os;
    auto g = [&] (const char* id) { return raw[(size_t) nova::paramIndex (id)]->load(); };
    os.on = g ("one_on") > 0.5f; os.mood = (int) g ("one_mood"); os.scale = (int) g ("one_scale"); os.bars = (int) g ("one_bars");
    os.density = g ("one_density"); os.variation = g ("one_variation"); os.swing = g ("one_swing");
    os.octave = (int) g ("one_octave"); os.speed = (int) g ("one_speed"); os.seed = (int) g ("one_seed");
    os.mute[0] = g ("one_mute_mel") > 0.5f; os.mute[1] = g ("one_mute_chd") > 0.5f; os.mute[2] = g ("one_mute_bas") > 0.5f; os.mute[3] = g ("one_mute_arp") > 0.5f;
    return os;
}

std::vector<nova::PatNote> NovaProcessor::previewPattern (int& usedScale) const
{
    return nova::generateOneNotePattern (currentOneNoteSettings(), &usedScale);
}

//==============================================================================
float NovaProcessor::getParam (const String& id) const
{
    const int i = nova::paramIndex (id.toStdString());
    return i < 0 ? 0.f : raw[(size_t) i]->load();
}
void NovaProcessor::setParam (const String& id, float v)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}
void NovaProcessor::applyValues (const nova::ParamValues& pv)
{
    const auto& defs = nova::paramDefs();
    for (size_t i = 0; i < defs.size(); ++i)
        if (auto* p = apvts.getParameter (defs[i].id))
        {
            const float n = p->convertTo0to1 (pv.v[i]);
            if (std::abs (p->getValue() - n) > 1e-7f) p->setValueNotifyingHost (n);
        }
}

void NovaProcessor::rollDice()
{
    setParam ("one_seed", (float) Random::getSystemRandom().nextInt (99999));
}

//==============================================================================
File NovaProcessor::userPresetFolder()
{
    auto f = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("NOVA ONE").getChildFile ("Presets");
    f.createDirectory(); return f;
}
File NovaProcessor::midiExportFolder()
{
    auto f = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("NOVA ONE").getChildFile ("MIDI");
    f.createDirectory(); return f;
}
File NovaProcessor::userSampleFolder()
{
    auto f = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("NOVA ONE").getChildFile ("Samples");
    f.createDirectory(); return f;
}

const std::vector<PresetEntry>& NovaProcessor::getPresetList()
{
    if (! presetListBuilt) rescanUserPresets();
    return presetList;
}

void NovaProcessor::rescanUserPresets()
{
    presetList.clear();
    const auto& fp = nova::factoryPresets();
    for (int i = 0; i < (int) fp.size(); ++i)
    {
        PresetEntry e; e.name = fp[(size_t) i].name; e.author = fp[(size_t) i].author; e.bank = fp[(size_t) i].bank; e.type = fp[(size_t) i].type; e.factoryIndex = i;
        presetList.push_back (e);
    }
    for (auto& f : userPresetFolder().findChildFiles (File::findFiles, true, "*.novapreset"))
    {
        if (auto xml = parseXML (f))
        {
            PresetEntry e; e.name = xml->getStringAttribute ("name", f.getFileNameWithoutExtension());
            e.author = xml->getStringAttribute ("author", "User"); e.bank = "User Presets"; e.type = xml->getStringAttribute ("type", "USER");
            e.file = f; presetList.push_back (e);
        }
    }
    presetListBuilt = true;
}

void NovaProcessor::loadInitPatch()
{
    applyValues (nova::ParamValues());
    for (int i = 0; i < 3; ++i) setLfoPoints (i, nova::LfoShape().pts);
    String m[4] { "Tone", "Motion", "Space", "Grit" };
    for (int i = 0; i < 4; ++i) macroNames[i] = m[i];
    presetName = "INIT"; presetBank = "Factory"; presetType = ""; currentPresetIndex = -1;
    if (onPresetChanged) onPresetChanged();
}

void NovaProcessor::loadPreset (const PresetEntry& e)
{
    const auto& list = getPresetList();
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == e.name && list[(size_t) i].bank == e.bank) currentPresetIndex = i;

    if (e.factoryIndex >= 0)
    {
        const auto& p = nova::factoryPresets()[(size_t) e.factoryIndex];
        nova::ParamValues pv; nova::LfoShape sh[3];
        nova::applyPreset (p, pv, sh);
        // keep the user's tempo when browsing
        pv.set ("bpm", getParam ("bpm"));
        applyValues (pv);
        for (int i = 0; i < 3; ++i) setLfoPoints (i, sh[i].pts);
        for (int i = 0; i < 4; ++i) macroNames[i] = p.macroNames[i];
    }
    else if (auto xml = parseXML (e.file))
    {
        nova::ParamValues pv;
        if (auto* ps = xml->getChildByName ("Params"))
            for (int i = 0; i < ps->getNumAttributes(); ++i)
                pv.set (ps->getAttributeName (i).toStdString(), (float) ps->getAttributeValue (i).getDoubleValue());
        pv.set ("bpm", getParam ("bpm"));
        applyValues (pv);
        if (auto* ex = xml->getChildByName ("Extra")) restoreExtra (ValueTree::fromXml (*ex));
    }
    presetName = e.name; presetBank = e.bank; presetType = e.type;
    if (onPresetChanged) onPresetChanged();
}

bool NovaProcessor::saveUserPreset (const String& name, const String& type)
{
    XmlElement root ("NovaPreset");
    root.setAttribute ("name", name); root.setAttribute ("type", type.isEmpty() ? "USER" : type); root.setAttribute ("author", "User");
    auto* ps = root.createNewChildElement ("Params");
    for (const auto& d : nova::paramDefs()) ps->setAttribute (juce::Identifier (juce::String (d.id)), (double) getParam (juce::String (d.id)));
    if (auto ex = extraState().createXml()) { ex->setTagName ("Extra"); root.addChildElement (ex.release()); }
    const auto file = userPresetFolder().getChildFile (File::createLegalFileName (name) + ".novapreset");
    const bool ok = root.writeTo (file);
    rescanUserPresets();
    presetName = name; presetBank = "User Presets"; presetType = type;
    const auto& list = getPresetList();
    for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].file == file) currentPresetIndex = i;
    if (onPresetChanged) onPresetChanged();
    return ok;
}

void NovaProcessor::stepPreset (int delta, const std::vector<int>* subset)
{
    const auto& list = getPresetList();
    if (list.empty()) return;
    if (subset != nullptr && ! subset->empty())
    {
        int pos = -1;
        for (int i = 0; i < (int) subset->size(); ++i) if ((*subset)[(size_t) i] == currentPresetIndex) pos = i;
        pos = pos < 0 ? (delta > 0 ? 0 : (int) subset->size() - 1) : (pos + delta + (int) subset->size()) % (int) subset->size();
        loadPreset (list[(size_t) (*subset)[(size_t) pos]]);
        return;
    }
    const int idx = currentPresetIndex < 0 ? (delta > 0 ? 0 : (int) list.size() - 1) : (currentPresetIndex + delta + (int) list.size()) % (int) list.size();
    loadPreset (list[(size_t) idx]);
}

void NovaProcessor::toggleFavourite (const String& name)
{
    if (favourites.contains (name)) favourites.removeString (name); else favourites.add (name);
    settings->setValue ("favourites", favourites.joinIntoString ("|"));
    settings->saveIfNeeded();
}

//==============================================================================
std::vector<std::pair<float, float>> NovaProcessor::getLfoPoints (int i) const
{
    const SpinLock::ScopedLockType sl (shapeLock);
    return shapes[jlimit (0, 2, i)].pts;
}
void NovaProcessor::setLfoPoints (int i, const std::vector<std::pair<float, float>>& pts)
{
    auto p = pts;
    std::sort (p.begin(), p.end());
    if (p.empty()) p = nova::LfoShape().pts;
    p.front().first = 0.f; p.back().first = 1.f;
    const SpinLock::ScopedLockType sl (shapeLock);
    shapes[jlimit (0, 2, i)].pts = p;
}

bool NovaProcessor::loadUserSample (int osc, const File& f)
{
    std::unique_ptr<AudioFormatReader> r (formats.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples <= 0) return false;
    const int len = (int) jmin<int64> (r->lengthInSamples, (int64) (r->sampleRate * 30.0));   // up to 30 s
    AudioBuffer<float> b ((int) jmin (2u, r->numChannels), len);
    r->read (&b, 0, len, 0, true, b.getNumChannels() > 1);
    auto sd = std::make_shared<nova::SampleData>();
    sd->name = f.getFileNameWithoutExtension().toStdString();
    sd->sampleRate = r->sampleRate; sd->rootNote = 60;
    sd->L.assign (b.getReadPointer (0), b.getReadPointer (0) + len);
    if (b.getNumChannels() > 1) sd->R.assign (b.getReadPointer (1), b.getReadPointer (1) + len);
    // normalise quiet files a little
    float pk = 1e-6f; for (float v : sd->L) pk = jmax (pk, std::abs (v)); for (float v : sd->R) pk = jmax (pk, std::abs (v));
    if (pk < 0.5f) { const float g = 0.8f / pk; for (auto& v : sd->L) v *= g; for (auto& v : sd->R) v *= g; }
    {
        const SpinLock::ScopedLockType sl (sampleLock);
        pendingSamples[osc] = sd;
    }
    sampleKeepAlive.push_back (sd);
    if (sampleKeepAlive.size() > 12) sampleKeepAlive.erase (sampleKeepAlive.begin());
    userSampleFile[osc] = f;
    const String o = "osc" + String (osc + 1) + "_";
    setParam (o + "mode", 2.f);
    setParam (o + "sample", 127.f);
    return true;
}

const nova::SampleData* NovaProcessor::getSampleForDisplay (int osc) const
{
    const int si = (int) getParam ("osc" + String (osc + 1) + "_sample");
    const auto& fc = nova::FactoryContent::get();
    if (si >= (int) fc.oneShots.size())
    {
        const SpinLock::ScopedLockType sl (sampleLock);
        if (pendingSamples[osc] != nullptr) return pendingSamples[osc].get();
        return fc.oneShots[0].get();
    }
    return fc.oneShots[(size_t) jmax (0, si)].get();
}

//==============================================================================
File NovaProcessor::exportOneNoteMidi (const File& target)
{
    int usedScale = 0;
    const auto os = currentOneNoteSettings();
    const auto pat = nova::generateOneNotePattern (os, &usedScale);
    int root = oneNote.displayRoot.load(); if (root < 0) root = 60;
    const double speed = os.speed == 0 ? 0.5 : (os.speed == 2 ? 2.0 : 1.0);
    const int ppq = 960;
    MidiMessageSequence seqs[4];
    const char* names[] = { "Melody", "Chords", "Bass", "Counter" };
    for (const auto& p : pat)
    {
        if (os.mute[jlimit (0, 3, p.layer)]) continue;
        const int note = jlimit (0, 127, root + p.semis);
        const double t0 = p.start / speed * ppq, t1 = (p.start + p.len) / speed * ppq;
        auto& s = seqs[jlimit (0, 3, p.layer)];
        s.addEvent (MidiMessage::noteOn (1, note, (uint8) jlimit (1, 127, (int) (p.vel * 127.f))), t0);
        s.addEvent (MidiMessage::noteOff (1, note), t1);
    }
    MidiFile mf; mf.setTicksPerQuarterNote (ppq);
    {
        MidiMessageSequence tempo;
        tempo.addEvent (MidiMessage::tempoMetaEvent ((int) (60000000.0 / jmax (20.0, lastBpm.load()))), 0);
        tempo.addEvent (MidiMessage::timeSignatureMetaEvent (4, 4), 0);
        mf.addTrack (tempo);
    }
    for (int i = 0; i < 4; ++i)
    {
        if (seqs[i].getNumEvents() == 0) continue;
        seqs[i].addEvent (MidiMessage::textMetaEvent (3, names[i]), 0);
        seqs[i].sort(); seqs[i].updateMatchedPairs();
        mf.addTrack (seqs[i]);
    }
    const String scaleName = nova::scaleNames()[(size_t) jlimit (0, 9, usedScale)];
    File f = target;
    if (f == File())
        f = midiExportFolder().getChildFile (File::createLegalFileName (String (nova::noteName (root)) + " " + scaleName + " - "
                                           + nova::moodNames()[(size_t) os.mood] + " " + String (os.seed) + ".mid"));
    f.deleteFile();
    FileOutputStream out (f);
    if (out.openedOk()) mf.writeTo (out);
    return f;
}

//==============================================================================
ValueTree NovaProcessor::extraState() const
{
    ValueTree t ("NovaExtra");
    for (int i = 0; i < 3; ++i)
    {
        String s;
        for (auto& p : getLfoPoints (i)) s << String (p.first, 4) << "," << String (p.second, 4) << ";";
        t.setProperty ("lfo" + String (i + 1), s, nullptr);
        t.setProperty ("sample" + String (i + 1), userSampleFile[i].getFullPathName(), nullptr);
    }
    for (int i = 0; i < 4; ++i) t.setProperty ("macro" + String (i + 1), macroNames[i], nullptr);
    t.setProperty ("preset", presetName, nullptr);
    t.setProperty ("presetBank", presetBank, nullptr);
    t.setProperty ("presetType", presetType, nullptr);
    return t;
}

void NovaProcessor::restoreExtra (const ValueTree& t)
{
    for (int i = 0; i < 3; ++i)
    {
        const String s = t.getProperty ("lfo" + String (i + 1)).toString();
        if (s.isNotEmpty())
        {
            std::vector<std::pair<float, float>> pts;
            StringArray items; items.addTokens (s, ";", ""); items.removeEmptyStrings();
            for (auto& it : items) pts.push_back ({ it.upToFirstOccurrenceOf (",", false, false).getFloatValue(), it.fromFirstOccurrenceOf (",", false, false).getFloatValue() });
            if (pts.size() >= 2) setLfoPoints (i, pts);
        }
        const String sp = t.getProperty ("sample" + String (i + 1)).toString();
        if (sp.isNotEmpty() && File (sp).existsAsFile())
        {
            const float mode = getParam ("osc" + String (i + 1) + "_mode"), smp = getParam ("osc" + String (i + 1) + "_sample");
            loadUserSample (i, File (sp));
            setParam ("osc" + String (i + 1) + "_mode", mode); setParam ("osc" + String (i + 1) + "_sample", smp);
        }
    }
    for (int i = 0; i < 4; ++i) { const String m = t.getProperty ("macro" + String (i + 1)).toString(); if (m.isNotEmpty()) macroNames[i] = m; }
    if (t.hasProperty ("preset")) { presetName = t.getProperty ("preset").toString(); presetBank = t.getProperty ("presetBank").toString(); presetType = t.getProperty ("presetType").toString(); }
}

void NovaProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.removeChild (state.getChildWithName ("NovaExtra"), nullptr);
    state.appendChild (extraState(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void NovaProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto t = ValueTree::fromXml (*xml);
        if (! t.hasType (apvts.state.getType())) return;
        auto extra = t.getChildWithName ("NovaExtra");
        t.removeChild (extra, nullptr);
        apvts.replaceState (t);
        if (extra.isValid()) restoreExtra (extra);
        if (onPresetChanged) MessageManager::callAsync ([this] { if (onPresetChanged) onPresetChanged(); });
    }
}

AudioProcessorEditor* NovaProcessor::createEditor() { return new NovaEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NovaProcessor(); }
