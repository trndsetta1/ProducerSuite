#include "Processor.h"
#include "FileTools.h"
#include "Editor.h"

juce::PropertiesFile& slSettings()
{
    static std::unique_ptr<juce::PropertiesFile> pf = []
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "SampleLens";
        o.filenameSuffix = ".settings";
        o.folderName = "SampleLens";
        o.osxLibrarySubFolder = "Application Support";
        o.commonToAllUsers = false;
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        return std::make_unique<juce::PropertiesFile> (o);
    }();
    return *pf;
}

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto semis = [] (float v, int) { return (v >= 0 ? "+" : "") + String (v, 2) + " st"; };
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "vari", 1 }, "Varispeed", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (std::pow (2.0f, v / 12.0f), 3) + "x"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pitch", 1 }, "Pitch", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (semis)));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "fine", 1 }, "Fine Tune", NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return (v >= 0 ? "+" : "") + String (v, 1) + " ct"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "stretch", 1 }, "Speed", NormalisableRange<float> (-2.0f, 2.0f, 0.001f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (std::pow (2.0f, v) * 100.0f, 1) + "%"; })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "volume", 1 }, "Volume", NormalisableRange<float> (-60.0f, 12.0f, 0.1f, 2.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v <= -59.9f ? String ("-inf dB") : String (v, 1) + " dB"; })));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "loop", 1 }, "Loop", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "reverse", 1 }, "Reverse", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "smode", 1 }, "Key Mode", StringArray { "Repitch", "Keytrack", "Slices" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "trigger", 1 }, "Trigger", StringArray { "Gate", "One-shot" }, 0));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "root", 1 }, "Root Note", 0, 127, 60,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 4); })));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "slices", 1 }, "Slices", StringArray { "4", "8", "16", "32", "Transients" }, 2));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", NormalisableRange<float> (0.0f, 1000.0f, 0.1f, 0.35f), 2.0f,
        AudioParameterFloatAttributes().withLabel ("ms")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", NormalisableRange<float> (1.0f, 4000.0f, 0.1f, 0.35f), 150.0f,
        AudioParameterFloatAttributes().withLabel ("ms")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "velsens", 1 }, "Velocity", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 70.0f,
        AudioParameterFloatAttributes().withLabel ("%")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "sens", 1 }, "Transient Sensitivity", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f,
        AudioParameterFloatAttributes().withLabel ("%")));
    return l;
}

static float pv (const juce::AudioProcessorValueTreeState& s, const char* id) { return s.getRawParameterValue (id)->load(); }

SampleLensProcessor::SampleLensProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "SampleLens", makeLayout())
{
    formatManager.registerBasicFormats();
    tmpL.assign (8192, 0.0f); tmpR.assign (8192, 0.0f);
}

SampleLensProcessor::~SampleLensProcessor()
{
    alive->store (false);
    loader.removeAllJobs (true, 10000);
    stopRecording();
    recThread.stopThread (2000);
}

bool SampleLensProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void SampleLensProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSr = sampleRate;
    const juce::SpinLock::ScopedLockType l (audioLock);
    transport.prepare (juce::jmax (44100.0, sampleRate));
    sampler.prepare (juce::jmax (44100.0, sampleRate));
    meter.prepare (sampleRate);
    if ((int) tmpL.size() < samplesPerBlock) { tmpL.assign ((size_t) samplesPerBlock, 0.0f); tmpR.assign ((size_t) samplesPerBlock, 0.0f); }
    activeData = nullptr;       // forces the sources to be re-attached
    playing = false;
}

slcore::PlayParams SampleLensProcessor::currentPlayParams (double outSr, double fileSr) const
{
    slcore::PlayParams p;
    p.vari = std::pow (2.0, pv (params, "vari") / 12.0);
    p.pitch = std::pow (2.0, (pv (params, "pitch") + pv (params, "fine") / 100.0) / 12.0);
    p.stretch = std::pow (2.0, (double) pv (params, "stretch"));
    p.srRatio = fileSr / juce::jmax (1.0, outSr);
    return p;
}

slcore::SamplerSettings SampleLensProcessor::currentSamplerSettings() const
{
    slcore::SamplerSettings s;
    s.mode = (int) pv (params, "smode");
    s.trigger = (int) pv (params, "trigger");
    s.rootNote = (int) pv (params, "root");
    s.attackMs = pv (params, "attack");
    s.releaseMs = pv (params, "release");
    s.velSens = pv (params, "velsens") / 100.0f;
    return s;
}

void SampleLensProcessor::resetEffects()
{
    for (auto* id : { "vari", "pitch", "fine", "stretch" })
        if (auto* p = params.getParameter (id)) p->setValueNotifyingHost (p->getDefaultValue());
}

//==============================================================================
void SampleLensProcessor::loadFile (const juce::File& f, bool autoPlay)
{
    if (! f.existsAsFile()) { loadError = "File not found"; sendChangeMessage(); return; }
    const int gen = ++loadGeneration;
    loading = true; loadError = {};
    sendChangeMessage();
    auto flag = alive;
    loader.addJob ([this, f, autoPlay, gen, flag]
    {
        juce::String err;
        auto s = filetools::loadAndAnalyse (formatManager, f, err);
        juce::MessageManager::callAsync ([this, s, err, autoPlay, gen, flag]
        {
            if (! flag->load() || gen != loadGeneration.load()) return;
            loading = false;
            if (s == nullptr) { loadError = err; sendChangeMessage(); return; }
            stop();
            {
                const juce::SpinLock::ScopedLockType l (sampleLock);
                sample = s;
            }
            muted.fill (false); soloed.fill (false);
            selStart = 0; selEnd = 0; cursor = 0; playheadPos = 0;
            rebuildPlayData();
            rebuildSlices();
            if (autoPlay) play();
            sendChangeMessage();
        });
    });
}

void SampleLensProcessor::setChannelMute (int ch, bool m) { if (ch >= 0 && ch < 64) { muted[(size_t) ch] = m; rebuildPlayData(); sendChangeMessage(); } }
void SampleLensProcessor::setChannelSolo (int ch, bool s) { if (ch >= 0 && ch < 64) { soloed[(size_t) ch] = s; rebuildPlayData(); sendChangeMessage(); } }

void SampleLensProcessor::rebuildPlayData()
{
    auto s = getSample();
    if (s == nullptr) return;
    auto pd = std::make_shared<PlayData>();
    const int nc = s->numChannels;
    const int64_t n = s->length;
    pd->length = n; pd->sampleRate = s->sampleRate;
    pd->L.assign ((size_t) n, 0.0f); pd->R.assign ((size_t) n, 0.0f);
    bool anySolo = false; for (int c = 0; c < nc && c < 64; ++c) anySolo |= soloed[(size_t) c];
    auto on = [&] (int c) { return c < 64 && ! muted[(size_t) c] && (! anySolo || soloed[(size_t) c]); };
    auto addTo = [&] (std::vector<float>& dst, int c, float g)
    {
        if (! on (c) || g == 0) return;
        const float* x = s->original.getReadPointer (c);
        for (int64_t i = 0; i < n; ++i) dst[(size_t) i] += x[i] * g;
    };
    if (nc == 1) { addTo (pd->L, 0, 1); addTo (pd->R, 0, 1); }
    else if (nc == 2) { addTo (pd->L, 0, 1); addTo (pd->R, 1, 1); }
    else if (nc == 6 || nc == 8)
    {
        // L R C LFE Ls Rs (Lb Rb)
        addTo (pd->L, 0, 1); addTo (pd->R, 1, 1);
        addTo (pd->L, 2, 0.7071f); addTo (pd->R, 2, 0.7071f);
        addTo (pd->L, 4, 0.7071f); addTo (pd->R, 5, 0.7071f);
        if (nc == 8) { addTo (pd->L, 6, 0.7071f); addTo (pd->R, 7, 0.7071f); }
    }
    else
    {
        const int perSide = (nc + 1) / 2;
        const float g = 1.0f / std::sqrt ((float) perSide);
        for (int c = 0; c < nc; ++c) addTo ((c % 2 == 0) ? pd->L : pd->R, c, g);
        if (nc % 2 == 1) addTo (pd->R, nc - 1, g);   // odd channel count: last one centred
    }
    pd->revL.assign (pd->L.rbegin(), pd->L.rend());
    pd->revR.assign (pd->R.rbegin(), pd->R.rend());

    std::shared_ptr<PlayData> old;
    {
        const juce::SpinLock::ScopedLockType l (audioLock);
        old = std::move (playData);
        playData = pd;
    }
}

void SampleLensProcessor::rebuildSlices()
{
    auto s = getSample();
    auto pd = playData;
    std::vector<int64_t> sl;
    if (s != nullptr && pd != nullptr)
    {
        const int choice = (int) pv (params, "slices");
        const int64_t rs = hasSelection() ? selStart.load() : 0, re = hasSelection() ? selEnd.load() : pd->length;
        if (choice == 4)
        {
            const float sens = pv (params, "sens") / 100.0f;
            auto on = slcore::findOnsets (pd->L.data() + rs, pd->R.data() + rs, re - rs, pd->sampleRate, sens, 64);
            for (auto o : on) sl.push_back (rs + o);
        }
        else
        {
            const int count = 4 << choice;
            for (int i = 0; i < count; ++i) sl.push_back (rs + (re - rs) * i / count);
        }
    }
    {
        const juce::SpinLock::ScopedLockType l (sampleLock);
        slicesCopy = sl;
    }
    slicesDirty = true;
    sendChangeMessage();
}

//==============================================================================
void SampleLensProcessor::play()
{
    auto pd = playData;
    if (pd == nullptr) return;
    int64_t pos = cursor.load();
    if (hasSelection() && (pos < selStart.load() || pos >= selEnd.load())) pos = selStart.load();
    if (pos >= pd->length) pos = hasSelection() ? selStart.load() : 0;
    requestedPos = pos;
    ++startRequest;
    playing = true;
    sendChangeMessage();
}

void SampleLensProcessor::pause()
{
    cursor = (int64_t) playheadPos.load();
    ++stopRequest;
    playing = false;
    sendChangeMessage();
}

void SampleLensProcessor::stop()
{
    ++stopRequest;
    playing = false;
    cursor = hasSelection() ? selStart.load() : 0;
    playheadPos = (double) cursor.load();
    sendChangeMessage();
}

void SampleLensProcessor::setCursor (int64_t pos)
{
    cursor = juce::jmax<int64_t> (0, pos);
    playheadPos = (double) cursor.load();
    if (playing.load()) { requestedPos = cursor.load(); ++startRequest; }
    sendChangeMessage();
}

void SampleLensProcessor::setSelection (int64_t s, int64_t e)
{
    if (e <= s) { selStart = 0; selEnd = 0; }
    else { selStart = s; selEnd = e; }
    if ((int) pv (params, "smode") == 2) rebuildSlices();
    if (playing.load())
    {
        // keep playing inside the new region
        int64_t pos = (int64_t) playheadPos.load();
        if (hasSelection() && (pos < selStart.load() || pos >= selEnd.load())) pos = selStart.load();
        requestedPos = pos; ++startRequest;
    }
    sendChangeMessage();
}

//==============================================================================
void SampleLensProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();
    keyboardState.processNextMidiBuffer (midi, 0, n, true);

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    if (R == nullptr) { if ((int) tmpR.size() < n) return; R = tmpR.data(); std::fill (R, R + n, 0.0f); }

    {
        const juce::SpinLock::ScopedTryLockType lock (audioLock);
        if (! lock.isLocked()) return;
        PlayData* pd = playData.get();
        const bool rev = pv (params, "reverse") > 0.5f;
        const bool loop = pv (params, "loop") > 0.5f;
        auto mirror = [&] (int64_t p) { return pd != nullptr ? pd->length - p : p; };

        if (pd != activeData || rev != activeReverse)
        {
            const bool wasPlaying = playing.load() && activeData != nullptr && pd == activeData;
            const double here = playheadPos.load();
            activeData = pd; activeReverse = rev;
            if (pd != nullptr)
            {
                const float* sl = rev ? pd->revL.data() : pd->L.data();
                const float* sr = rev ? pd->revR.data() : pd->R.data();
                transport.setSource (sl, sr, pd->length);
                sampler.setSource (sl, sr, pd->length);
                slicesDirty = true;
                if (wasPlaying) { requestedPos = (int64_t) here; ++startRequest; }
                else if (startRequest.load() == 0) playing = false;
            }
            else playing = false;
        }
        if (slicesDirty.exchange (false))
        {
            const juce::SpinLock::ScopedTryLockType sl (sampleLock);
            if (sl.isLocked())
            {
                activeSlices = slicesCopy;
                if (rev && pd != nullptr)
                {
                    // play order stays left-to-right on the screen: map each slice to the reversed buffer
                    std::vector<int64_t> m; m.reserve (activeSlices.size());
                    for (size_t i = 0; i < activeSlices.size(); ++i)
                    {
                        const int64_t end = i + 1 < activeSlices.size() ? activeSlices[i + 1] : (hasSelection() ? selEnd.load() : pd->length);
                        m.push_back (pd->length - end);
                    }
                    activeSlices = m;
                }
                sampler.setSlices (activeSlices);
            }
            else slicesDirty = true;
        }

        if (stopRequest.exchange (0) > 0 && startRequest.load() == 0) playing = false;
        if (startRequest.exchange (0) > 0 && pd != nullptr)
        {
            int64_t s = hasSelection() ? selStart.load() : 0, e = hasSelection() ? selEnd.load() : pd->length;
            int64_t pos = juce::jlimit<int64_t> (s, juce::jmax (s, e - 1), requestedPos.load());
            if (rev)
            {
                // reversed: play leftwards from the cursor; from the region start means "from the end"
                const int64_t ns = mirror (e), ne = mirror (s);
                const int64_t rp = pos <= s ? ns : mirror (pos);
                s = ns; e = ne;
                pos = juce::jlimit<int64_t> (s, juce::jmax (s, e - 1), rp);
            }
            activeRegionStart = s; activeRegionEnd = e;
            transport.setRegion (s, e, loop);
            transport.start (pos);
            playing = true;
        }
        transport.setLoop (loop);

        if (pd != nullptr)
        {
            const auto pp = currentPlayParams (currentSr, pd->sampleRate);
            if (playing.load())
            {
                const bool stillPlaying = transport.process (L, R, n, pp);
                double pos = transport.currentSourcePos();
                if (rev) pos = (double) pd->length - pos;
                playheadPos = pos;
                if (! stillPlaying)
                {
                    playing = false;
                    const int64_t back = hasSelection() ? selStart.load() : 0;
                    cursor = back; playheadPos = (double) back;
                }
            }
            // sampler, sample-accurate MIDI
            const auto st = currentSamplerSettings();
            int64_t rs = hasSelection() ? selStart.load() : 0, re = hasSelection() ? selEnd.load() : pd->length;
            if (rev) { const int64_t a = mirror (re), b = mirror (rs); rs = a; re = b; }
            int pos = 0;
            for (const auto meta : midi)
            {
                const int t = juce::jlimit (0, n, meta.samplePosition);
                if (t > pos) { sampler.render (L + pos, R + pos, t - pos, pp, st, currentSr); pos = t; }
                const auto m = meta.getMessage();
                if (m.isNoteOn()) sampler.noteOn (m.getNoteNumber(), m.getFloatVelocity(), rs, re, st);
                else if (m.isNoteOff()) sampler.noteOff (m.getNoteNumber(), st);
                else if (m.isAllNotesOff() || m.isAllSoundOff()) sampler.allOff();
            }
            if (pos < n) sampler.render (L + pos, R + pos, n - pos, pp, st, currentSr);
        }
    }

    // volume (+ loudness-target preview), smoothed
    const float vol = pv (params, "volume");
    const float target = vol <= -59.9f ? 0.0f : juce::Decibels::decibelsToGain (vol + previewGainDb.load());
    float g = smoothedGain;
    const float k = 1.0f - std::exp (-1.0f / (0.02f * (float) currentSr));
    float pl = 0, pr = 0;
    for (int i = 0; i < n; ++i)
    {
        g += (target - g) * k;
        L[i] *= g; R[i] *= g;
        pl = juce::jmax (pl, std::abs (L[i])); pr = juce::jmax (pr, std::abs (R[i]));
    }
    smoothedGain = g;
    if (buffer.getNumChannels() == 1) for (int i = 0; i < n; ++i) L[i] = 0.5f * (L[i] + R[i]);

    const float decay = std::pow (0.5f, (float) n / (0.25f * (float) currentSr));
    peakL = juce::jmax (pl, peakL.load() * decay);
    peakR = juce::jmax (pr, peakR.load() * decay);
    meter.process (L, R, n);
    momentary = meter.momentary();
    shortTerm = meter.shortTerm();

    if (recording.load())
    {
        const juce::ScopedTryLock rl (recLock);
        if (rl.isLocked() && recWriter != nullptr)
        {
            const float* chans[2] = { L, R };
            recWriter->write (chans, n);
            recSamples += n;
        }
    }
}

//==============================================================================
bool SampleLensProcessor::startRecording()
{
    if (recording.load()) return true;
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("SampleLens").getChildFile ("Recordings");
    dir.createDirectory();
    auto f = dir.getNonexistentChildFile ("SampleLens Rec " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".wav", false);
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    if (os == nullptr) return false;
    juce::WavAudioFormat wav;
    auto* w = wav.createWriterFor (os.get(), currentSr, 2, 24, {}, 0);
    if (w == nullptr) return false;
    os.release();
    if (! recThread.isThreadRunning()) recThread.startThread();
    auto tw = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (w, recThread, 65536);
    {
        const juce::ScopedLock l (recLock);
        recWriter = std::move (tw);
    }
    recSamples = 0;
    lastRecording = f;
    recording = true;
    sendChangeMessage();
    return true;
}

void SampleLensProcessor::stopRecording()
{
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
    {
        const juce::ScopedLock l (recLock);
        old = std::move (recWriter);
    }
    const bool was = recording.exchange (false);
    old.reset();   // flushes and closes the file
    if (was) sendChangeMessage();
}

//==============================================================================
void SampleLensProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = params.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    if (auto s = getSample()) xml->setAttribute ("file", s->file.getFullPathName());
    xml->setAttribute ("selStart", juce::String (selStart.load()));
    xml->setAttribute ("selEnd", juce::String (selEnd.load()));
    xml->setAttribute ("octave", keyboardOctave);
    copyXmlToBinary (*xml, dest);
}

void SampleLensProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml == nullptr || ! xml->hasTagName (params.state.getType())) return;
    params.replaceState (juce::ValueTree::fromXml (*xml));
    keyboardOctave = xml->getIntAttribute ("octave", 4);
    const juce::File f (xml->getStringAttribute ("file"));
    const auto s = xml->getStringAttribute ("selStart").getLargeIntValue(), e = xml->getStringAttribute ("selEnd").getLargeIntValue();
    if (f.existsAsFile())
    {
        juce::MessageManager::callAsync ([this, f, s, e, flag = alive]
        {
            if (! flag->load()) return;
            loadFile (f, false);
            // selection is restored once the file has loaded
            auto tries = std::make_shared<int> (0);
            auto holder = std::make_shared<std::function<void()>>();
            *holder = [this, s, e, flag, tries, holder]
            {
                if (! flag->load()) return;
                if (isLoading() && ++*tries < 200) { juce::Timer::callAfterDelay (50, *holder); return; }
                if (e > s) setSelection (s, e);
            };
            juce::Timer::callAfterDelay (50, *holder);
        });
    }
}

juce::AudioProcessorEditor* SampleLensProcessor::createEditor() { return new SampleLensEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SampleLensProcessor(); }
