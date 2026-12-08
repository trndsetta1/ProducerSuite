#include "FileTools.h"
#if SL_HAVE_LAME
 #include <lame/lame.h>
#endif

namespace filetools
{
bool mp3Available() { return SL_HAVE_LAME != 0; }

static const juce::StringArray& audioExts()
{
    static juce::StringArray e { ".wav", ".wave", ".aif", ".aiff", ".aifc", ".flac", ".ogg", ".oga", ".mp3", ".bwf" };
    return e;
}
bool isAudioFile (const juce::File& f) { return audioExts().contains (f.getFileExtension().toLowerCase()); }
juce::String audioWildcard() { juce::StringArray w; for (auto& e : audioExts()) w.add ("*" + e); return w.joinIntoString (";"); }

juce::String channelLayoutName (int n)
{
    switch (n)
    {
        case 1: return "Mono"; case 2: return "Stereo"; case 3: return "3 ch (LCR)"; case 4: return "Quad";
        case 6: return "5.1"; case 8: return "7.1"; default: return juce::String (n) + " channels";
    }
}

juce::String formatDuration (double sec, bool ms)
{
    if (! std::isfinite (sec) || sec < 0) sec = 0;
    const int h = (int) (sec / 3600), m = (int) (std::fmod (sec, 3600.0) / 60);
    const double s = std::fmod (sec, 60.0);
    juce::String out;
    if (h > 0) out << h << ":" << juce::String (m).paddedLeft ('0', 2) << ":";
    else out << m << ":";
    if (ms) out << juce::String (s, 3).paddedLeft ('0', 6);
    else out << juce::String ((int) s).paddedLeft ('0', 2);
    return out;
}

juce::String formatSize (int64_t b)
{
    if (b < 1024) return juce::String (b) + " B";
    if (b < 1024 * 1024) return juce::String (b / 1024.0, 1) + " KB";
    if (b < (int64_t) 1024 * 1024 * 1024) return juce::String (b / (1024.0 * 1024.0), 2) + " MB";
    return juce::String (b / (1024.0 * 1024.0 * 1024.0), 2) + " GB";
}

//==============================================================================
// ID3v2 (MP3 tags): JUCE's MP3 reader does not expose them
static juce::String decodeId3Text (const uint8_t* p, int len)
{
    if (len <= 1) return {};
    const int enc = p[0]; ++p; --len;
    if (enc == 0)
    {
        juce::String t; for (int i = 0; i < len && p[i] != 0; ++i) t << (juce::juce_wchar) p[i];
        return t.trim();
    }
    if (enc == 3) return juce::String::fromUTF8 ((const char*) p, (int) strnlen ((const char*) p, (size_t) len)).trim();
    // UTF-16 (with BOM) / UTF-16BE
    bool be = enc == 2;
    if (enc == 1 && len >= 2) { if (p[0] == 0xFE && p[1] == 0xFF) be = true; else be = false; if ((p[0] == 0xFE && p[1] == 0xFF) || (p[0] == 0xFF && p[1] == 0xFE)) { p += 2; len -= 2; } }
    juce::String t;
    for (int i = 0; i + 1 < len; i += 2)
    {
        const juce::juce_wchar c = be ? (juce::juce_wchar) ((p[i] << 8) | p[i + 1]) : (juce::juce_wchar) ((p[i + 1] << 8) | p[i]);
        if (c == 0) break;
        t << c;
    }
    return t.trim();
}

static void readId3 (const juce::File& f, juce::Array<std::pair<juce::String, juce::String>>& rows)
{
    juce::FileInputStream in (f);
    if (! in.openedOk()) return;
    uint8_t h[10];
    if (in.read (h, 10) != 10 || h[0] != 'I' || h[1] != 'D' || h[2] != '3') return;
    const int ver = h[3];
    const int size = (h[6] << 21) | (h[7] << 14) | (h[8] << 7) | h[9];
    if (size <= 0 || size > 64 * 1024 * 1024 || (ver != 3 && ver != 4)) return;
    juce::MemoryBlock tag;
    if (in.readIntoMemoryBlock (tag, size) != (size_t) size) return;
    const auto* d = (const uint8_t*) tag.getData();
    static const std::pair<const char*, const char*> names[] = {
        { "TIT2", "Title" }, { "TPE1", "Artist" }, { "TPE2", "Album artist" }, { "TALB", "Album" }, { "TBPM", "BPM" }, { "TKEY", "Key" },
        { "TCON", "Genre" }, { "TYER", "Year" }, { "TDRC", "Year" }, { "TRCK", "Track" }, { "TCOM", "Composer" }, { "TSSE", "Encoder" },
        { "TENC", "Encoded by" }, { "TCOP", "Copyright" }, { "TPUB", "Publisher" } };
    int pos = 0;
    while (pos + 10 <= size)
    {
        const char id[5] = { (char) d[pos], (char) d[pos + 1], (char) d[pos + 2], (char) d[pos + 3], 0 };
        if (id[0] == 0) break;
        const int fs = ver == 4 ? ((d[pos + 4] << 21) | (d[pos + 5] << 14) | (d[pos + 6] << 7) | d[pos + 7])
                                : ((d[pos + 4] << 24) | (d[pos + 5] << 16) | (d[pos + 6] << 8) | d[pos + 7]);
        if (fs <= 0 || pos + 10 + fs > size) break;
        const uint8_t* body = d + pos + 10;
        bool done = false;
        for (auto& nm : names)
            if (std::strcmp (id, nm.first) == 0) { const auto v = decodeId3Text (body, fs); if (v.isNotEmpty()) rows.add ({ nm.second, v }); done = true; break; }
        if (! done && std::strcmp (id, "COMM") == 0 && fs > 4)
        {
            // enc, lang[3], description\0, text
            const int enc = body[0];
            int i = 4;
            if (enc == 0 || enc == 3) { while (i < fs && body[i] != 0) ++i; ++i; }
            else { while (i + 1 < fs && ! (body[i] == 0 && body[i + 1] == 0)) i += 2; i += 2; }
            if (i < fs)
            {
                juce::MemoryBlock mb; mb.append (&body[0], 1); mb.append (body + i, (size_t) (fs - i));
                const auto v = decodeId3Text ((const uint8_t*) mb.getData(), (int) mb.getSize());
                if (v.isNotEmpty()) rows.add ({ "Comment", v });
            }
        }
        else if (! done && std::strcmp (id, "APIC") == 0)
            rows.add ({ "Artwork", "Embedded image (" + formatSize (fs) + ")" });
        pos += 10 + fs;
    }
}

static juce::String niceKey (const juce::String& k)
{
    static const std::pair<const char*, const char*> map[] = {
        { "bwav description", "Description" }, { "bwav originator", "Originator" }, { "bwav originator ref", "Originator ref" },
        { "bwav origination date", "Origination date" }, { "bwav origination time", "Origination time" }, { "bwav time reference", "Time reference" },
        { "bwav coding history", "Coding history" }, { "INAM", "Title" }, { "IART", "Artist" }, { "IPRD", "Album" }, { "ICMT", "Comment" },
        { "ICOP", "Copyright" }, { "ICRD", "Date" }, { "IGNR", "Genre" }, { "ISFT", "Software" }, { "IENG", "Engineer" }, { "ITRK", "Track" },
        { "IKEY", "Keywords" }, { "ISBJ", "Subject" }, { "ITCH", "Technician" }, { "ISRC", "Source" },
        { "AcidTempo", "Tempo (BPM)" }, { "AcidBeats", "Beats" }, { "AcidNumerator", "Time sig. numerator" }, { "AcidDenominator", "Time sig. denominator" },
        { "AcidOneShot", "One-shot" }, { "MidiUnityNote", "Root note (smpl)" }, { "NumSampleLoops", "Sample loops" }, { "NumCuePoints", "Cue points" },
        { "title", "Title" }, { "artist", "Artist" }, { "album", "Album" }, { "genre", "Genre" }, { "date", "Date" }, { "comment", "Comment" },
        { "encoder", "Encoder" }, { "tracknumber", "Track" }, { "bpm", "BPM" } };
    for (auto& m : map) if (k.equalsIgnoreCase (m.first)) return m.second;
    return k;
}

//==============================================================================
static juce::Colour specColour (float v)   // 0..1
{
    static const juce::Colour stops[] = { juce::Colour (0xff0b0918), juce::Colour (0xff2a1260), juce::Colour (0xff7c3aed),
                                          juce::Colour (0xffe0457b), juce::Colour (0xffff8a5b), juce::Colour (0xffffe08a), juce::Colour (0xffffffff) };
    v = juce::jlimit (0.0f, 1.0f, v) * 6.0f;
    const int i = juce::jmin (5, (int) v);
    return stops[i].interpolatedWith (stops[i + 1], v - (float) i);
}

static juce::Image makeSpectrogram (const juce::AudioBuffer<float>& b, double sr)
{
    const int64_t len = b.getNumSamples();
    if (len < 512) return {};
    const int N = 2048, H = 256;
    const int W = (int) juce::jlimit<int64_t> (64, 2400, len / 128);
    const double hop = (double) len / W;
    slcore::FFT fft; fft.init (N);
    std::vector<std::complex<float>> x ((size_t) N);
    std::vector<float> win ((size_t) N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * slcore::kPi * i / N));
    juce::Image img (juce::Image::RGB, W, H, false, juce::SoftwareImageType());
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
    const double nyq = sr / 2, fmin = 25;
    std::vector<int> rowBin ((size_t) H + 1);
    for (int r = 0; r <= H; ++r) rowBin[(size_t) r] = juce::jlimit (1, N / 2, (int) std::round (fmin * std::pow (nyq / fmin, (double) r / H) * N / sr));
    const int nc = b.getNumChannels();
    std::vector<float> mag ((size_t) N / 2 + 1);
    for (int c = 0; c < W; ++c)
    {
        const int64_t centre = (int64_t) ((c + 0.5) * hop);
        for (int i = 0; i < N; ++i)
        {
            const int64_t j = centre - N / 2 + i;
            float v = 0;
            if (j >= 0 && j < len) for (int ch = 0; ch < nc; ++ch) v += b.getSample (ch, (int) j);
            x[(size_t) i] = { v / (float) nc * win[(size_t) i], 0 };
        }
        fft.run (x.data(), false);
        for (int k = 0; k <= N / 2; ++k) mag[(size_t) k] = std::abs (x[(size_t) k]);
        for (int r = 0; r < H; ++r)
        {
            float m = 0;
            const int a = rowBin[(size_t) r], e = juce::jmax (a, rowBin[(size_t) r + 1] - 1);
            for (int k = a; k <= e; ++k) m = juce::jmax (m, mag[(size_t) k]);
            const float db = 20.0f * std::log10 (m / (N / 4.0f) + 1e-9f);
            bd.setPixelColour (c, H - 1 - r, specColour ((db + 96.0f) / 96.0f));
        }
    }
    return img;
}

std::shared_ptr<LoadedSample> loadAndAnalyse (juce::AudioFormatManager& fm, const juce::File& f, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr) { error = "Can't read this file (unsupported or damaged)"; return nullptr; }
    if (reader->numChannels < 1 || reader->numChannels > 64) { error = "Unsupported channel count"; return nullptr; }
    if (reader->lengthInSamples <= 0) { error = "The file is empty"; return nullptr; }
    if (reader->lengthInSamples > (int64_t) std::numeric_limits<int>::max() - 1) { error = "File is too long to preview"; return nullptr; }

    auto s = std::make_shared<LoadedSample>();
    s->file = f;
    s->formatName = reader->getFormatName();
    s->sampleRate = reader->sampleRate > 0 ? reader->sampleRate : 44100;
    s->numChannels = (int) reader->numChannels;
    s->bitsPerSample = (int) reader->bitsPerSample;
    s->usesFloat = reader->usesFloatingPointData;
    s->length = reader->lengthInSamples;
    s->fileSize = f.getSize();
    s->original.setSize (s->numChannels, (int) s->length);
    s->original.clear();
    reader->read (&s->original, 0, (int) s->length, 0, true, true);
    s->rawMetadata = reader->metadataValues;
    reader.reset();

    // peaks
    const int nc = s->numChannels;
    const int64_t n = s->length;
    s->peaks.resize ((size_t) nc);
    for (int c = 0; c < nc; ++c)
    {
        const float* x = s->original.getReadPointer (c);
        auto& pk = s->peaks[(size_t) c];
        pk.resize ((size_t) ((n + LoadedSample::kPeakBlock - 1) / LoadedSample::kPeakBlock));
        for (size_t b = 0; b < pk.size(); ++b)
        {
            float lo = 0, hi = 0;
            const int64_t a = (int64_t) b * LoadedSample::kPeakBlock, e = juce::jmin (n, a + LoadedSample::kPeakBlock);
            for (int64_t i = a; i < e; ++i) { lo = juce::jmin (lo, x[i]); hi = juce::jmax (hi, x[i]); }
            pk[b] = { lo, hi };
        }
    }
    // loudness
    std::vector<const float*> chans; for (int c = 0; c < nc; ++c) chans.push_back (s->original.getReadPointer (c));
    s->loudness = slcore::analyseLoudness (chans.data(), nc, n, s->sampleRate);
    s->spectrogram = makeSpectrogram (s->original, s->sampleRate);

    // info rows
    const double dur = (double) n / s->sampleRate;
    auto& r = s->info;
    r.add ({ "File", f.getFileName() });
    r.add ({ "Folder", f.getParentDirectory().getFullPathName() });
    juce::String fmt = s->formatName;
    r.add ({ "Format", fmt });
    const auto ext = f.getFileExtension().toLowerCase();
    const bool lossy = ext == ".mp3" || ext == ".ogg" || ext == ".oga";
    if (lossy) r.add ({ "Bitrate", juce::String (juce::roundToInt ((double) s->fileSize * 8.0 / juce::jmax (0.001, dur) / 1000.0)) + " kbps (average)" });
    else r.add ({ "Bit depth", juce::String (s->bitsPerSample) + "-bit " + (s->usesFloat ? "float" : "integer") });
    r.add ({ "Sample rate", juce::String (s->sampleRate / 1000.0, s->sampleRate == std::floor (s->sampleRate / 1000.0) * 1000.0 ? 0 : 1) + " kHz" });
    r.add ({ "Channels", juce::String (nc) + " (" + channelLayoutName (nc) + ")" });
    r.add ({ "Duration", formatDuration (dur) });
    r.add ({ "Samples", juce::String (n) });
    r.add ({ "File size", formatSize (s->fileSize) });
    r.add ({ "Modified", f.getLastModificationTime().toString (true, true, false, true) });
    r.add ({ "Created", f.getCreationTime().toString (true, true, false, true) });
    if (ext == ".mp3") readId3 (f, r);
    for (int i = 0; i < s->rawMetadata.size(); ++i)
    {
        const auto k = s->rawMetadata.getAllKeys()[i];
        auto v = s->rawMetadata.getAllValues()[i].trim();
        if (v.isEmpty()) continue;
        if (k.startsWithIgnoreCase ("Loop") || k.startsWithIgnoreCase ("Cue") || k.startsWithIgnoreCase ("Manufacturer") || k == "Product"
            || k == "SamplePeriod" || k == "SmpteFormat" || k == "SmpteOffset"
            || k == "AcidRootSet" || k == "AcidStretch" || k == "AcidDiskBased" || k == "AcidizerFlag")
            continue;
        if (k == "MidiUnityNote" || k == "AcidRootNote") v = juce::MidiMessage::getMidiNoteName (v.getIntValue(), true, true, 4) + " (" + v + ")";
        if (k == "AcidOneShot") v = v.getIntValue() != 0 ? "Yes" : "No";
        r.add ({ k == "AcidRootNote" ? juce::String ("Root note (acid)") : niceKey (k), v });
    }
    return s;
}

//==============================================================================
juce::File defaultExportFile (const juce::File& src, const ExportOptions& opt, bool selection)
{
    auto name = src.getFileNameWithoutExtension() + (selection ? " (selection)" : "");
    auto dir = src.getParentDirectory();
    if (! dir.hasWriteAccess()) dir = juce::File::getSpecialLocation (juce::File::userDesktopDirectory);
    return dir.getNonexistentChildFile (name, kFormatExt[juce::jlimit (0, 4, opt.format)], false);
}

// Offline render through the same engine the player uses
static void renderPair (const float* inL, const float* inR, int64_t len, int64_t s, int64_t e, double srcSr, double outSr,
                        slcore::PlayParams fx, std::vector<float>& outL, std::vector<float>& outR, std::function<void (float)>& progress, float pBase, float pSpan)
{
    slcore::Pipeline pipe;
    pipe.prepare (juce::jmax (44100.0, srcSr));
    pipe.setSource (inL, inR, len);
    pipe.setRegion (s, e, false);
    pipe.start (s);
    fx.srRatio = srcSr / outSr;
    const double speed = fx.vari * fx.stretch;
    const int64_t expected = (int64_t) std::llround ((double) (e - s) / speed / fx.srRatio);
    outL.assign ((size_t) expected, 0.0f); outR.assign ((size_t) expected, 0.0f);
    const int B = 4096;
    for (int64_t pos = 0; pos < expected; pos += B)
    {
        const int k = (int) juce::jmin<int64_t> (B, expected - pos);
        pipe.process (outL.data() + pos, outR.data() + pos, k, fx);
        if (progress && (pos / B) % 32 == 0) progress (pBase + pSpan * (float) pos / (float) juce::jmax<int64_t> (1, expected));
    }
    // 3 ms fade at the end (the region edge is a hard cut)
    const int fade = juce::jmin<int> ((int) expected, (int) (0.003 * outSr));
    for (int i = 0; i < fade; ++i) { const float g = (float) i / (float) fade; outL[(size_t) (expected - 1 - i)] *= g; outR[(size_t) (expected - 1 - i)] *= g; }
}

#if SL_HAVE_LAME
static juce::Result writeMp3 (const juce::AudioBuffer<float>& b, double sr, int kbps, const juce::File& out)
{
    const int nc = juce::jmin (2, b.getNumChannels());
    lame_t gf = lame_init();
    if (gf == nullptr) return juce::Result::fail ("MP3 encoder failed to start");
    lame_set_in_samplerate (gf, (int) sr);
    lame_set_out_samplerate (gf, (int) sr);
    lame_set_num_channels (gf, nc);
    lame_set_mode (gf, nc == 1 ? MONO : JOINT_STEREO);
    lame_set_VBR (gf, vbr_off);
    lame_set_brate (gf, kbps);
    lame_set_quality (gf, 2);
    if (lame_init_params (gf) < 0) { lame_close (gf); return juce::Result::fail ("MP3 encoder rejected the settings"); }
    out.deleteFile();
    juce::FileOutputStream os (out);
    if (! os.openedOk()) { lame_close (gf); return juce::Result::fail ("Can't write " + out.getFullPathName()); }
    const int n = b.getNumSamples(), chunk = 8192;
    std::vector<unsigned char> buf ((size_t) (chunk * 5 / 4 + 7200));
    for (int pos = 0; pos < n; pos += chunk)
    {
        const int k = juce::jmin (chunk, n - pos);
        const float* l = b.getReadPointer (0, pos);
        const float* r = nc > 1 ? b.getReadPointer (1, pos) : l;
        const int bytes = lame_encode_buffer_ieee_float (gf, l, r, k, buf.data(), (int) buf.size());
        if (bytes < 0) { lame_close (gf); return juce::Result::fail ("MP3 encoding failed"); }
        os.write (buf.data(), (size_t) bytes);
    }
    const int bytes = lame_encode_flush (gf, buf.data(), (int) buf.size());
    if (bytes > 0) os.write (buf.data(), (size_t) bytes);
    lame_close (gf);
    os.flush();
    return juce::Result::ok();
}
#endif

juce::Result exportAudio (const RenderJob& job, const ExportOptions& opt, const juce::File& outFile, std::function<void (float)> progress)
{
    if (job.sample == nullptr || job.play == nullptr) return juce::Result::fail ("Nothing loaded");
    const auto& smp = *job.sample;
    const double srcSr = smp.sampleRate;
    double outSr = opt.sampleRate > 0 ? (double) opt.sampleRate : srcSr;
    if (opt.format == 4 && outSr > 48000) outSr = 48000;      // MP3 tops out at 48 kHz
    int64_t s = 0, e = smp.length;
    if (opt.selectionOnly && job.selEnd > job.selStart) { s = job.selStart; e = job.selEnd; }
    if (e - s < 2) return juce::Result::fail ("The selection is empty");

    const bool fxActive = opt.applyEffects && (std::abs (job.fx.vari - 1) > 1e-6 || std::abs (job.fx.pitch - 1) > 1e-6
                                               || std::abs (job.fx.stretch - 1) > 1e-6 || job.reverse || std::abs (job.gainDb) > 0.01f);
    juce::AudioBuffer<float> out;
    if (fxActive || opt.channels == 2 || smp.numChannels <= 2)
    {
        // stereo path from the (mute/solo-aware) play buffers
        const auto& pd = *job.play;
        const float* L = job.reverse && opt.applyEffects ? pd.revL.data() : pd.L.data();
        const float* R = job.reverse && opt.applyEffects ? pd.revR.data() : pd.R.data();
        int64_t rs = s, re = e;
        if (job.reverse && opt.applyEffects) { rs = pd.length - e; re = pd.length - s; }
        slcore::PlayParams fx = opt.applyEffects ? job.fx : slcore::PlayParams();
        std::vector<float> oL, oR;
        renderPair (L, R, pd.length, rs, re, srcSr, outSr, fx, oL, oR, progress, 0.0f, 0.85f);
        const bool mono = opt.channels == 1 || (opt.channels == 0 && smp.numChannels == 1);
        out.setSize (mono ? 1 : 2, (int) oL.size());
        const float g = opt.applyEffects ? juce::Decibels::decibelsToGain (job.gainDb) : 1.0f;
        for (size_t i = 0; i < oL.size(); ++i)
        {
            if (mono) out.setSample (0, (int) i, 0.5f * (oL[i] + oR[i]) * g);
            else { out.setSample (0, (int) i, oL[i] * g); out.setSample (1, (int) i, oR[i] * g); }
        }
    }
    else
    {
        // keep every channel (multichannel conversion, no effects): resample channel pairs if needed
        const int nc = opt.channels == 1 ? 1 : smp.numChannels;
        if (opt.channels == 1)
        {
            const auto& pd = *job.play;
            std::vector<float> oL, oR;
            renderPair (pd.L.data(), pd.R.data(), pd.length, s, e, srcSr, outSr, slcore::PlayParams(), oL, oR, progress, 0, 0.85f);
            out.setSize (1, (int) oL.size());
            for (size_t i = 0; i < oL.size(); ++i) out.setSample (0, (int) i, 0.5f * (oL[i] + oR[i]));
        }
        else
        {
            for (int c = 0; c < nc; c += 2)
            {
                const float* a = smp.original.getReadPointer (c);
                const float* b = smp.original.getReadPointer (juce::jmin (c + 1, nc - 1));
                std::vector<float> oL, oR;
                renderPair (a, b, smp.length, s, e, srcSr, outSr, slcore::PlayParams(), oL, oR, progress, 0.85f * c / nc, 0.85f * 2 / nc);
                if (out.getNumSamples() == 0) out.setSize (nc, (int) oL.size());
                const int m = juce::jmin (out.getNumSamples(), (int) oL.size());
                for (int i = 0; i < m; ++i) { out.setSample (c, i, oL[(size_t) i]); if (c + 1 < nc) out.setSample (c + 1, i, oR[(size_t) i]); }
            }
        }
    }
    if (progress) progress (0.9f);

    juce::Result res = juce::Result::ok();
    if (opt.format == 4)
    {
#if SL_HAVE_LAME
        if (out.getNumChannels() > 2)
        {
            juce::AudioBuffer<float> st (2, out.getNumSamples()); st.clear();
            for (int c = 0; c < out.getNumChannels(); ++c) st.addFrom (c % 2, 0, out, c, 0, out.getNumSamples(), 1.0f / std::sqrt ((float) ((out.getNumChannels() + 1) / 2)));
            out = std::move (st);
        }
        res = writeMp3 (out, outSr, opt.mp3Kbps, outFile);
#else
        res = juce::Result::fail ("MP3 export is not available in this build");
#endif
    }
    else
    {
        std::unique_ptr<juce::AudioFormat> fmt;
        switch (opt.format)
        {
            case 1: fmt = std::make_unique<juce::AiffAudioFormat>(); break;
            case 2: fmt = std::make_unique<juce::FlacAudioFormat>(); break;
            case 3: fmt = std::make_unique<juce::OggVorbisAudioFormat>(); break;
            default: fmt = std::make_unique<juce::WavAudioFormat>(); break;
        }
        int bits = opt.bits;
        if (opt.format == 2 && bits > 24) bits = 24;    // FLAC: 16 / 24
        if (opt.format == 3) bits = 16;
        if (opt.format == 1 && bits == 32) bits = 24;   // AIFF: integer
        outFile.deleteFile();
        auto os = outFile.createOutputStream();
        if (os == nullptr) return juce::Result::fail ("Can't write " + outFile.getFullPathName());
        int quality = 0;
        if (opt.format == 3) quality = juce::jlimit (0, juce::jmax (0, fmt->getQualityOptions().size() - 1), opt.oggQuality);
        std::unique_ptr<juce::AudioFormatWriter> w (fmt->createWriterFor (os.get(), outSr, (unsigned int) out.getNumChannels(), bits, {}, quality));
        if (w == nullptr) { os.reset(); outFile.deleteFile(); return juce::Result::fail (juce::String (kFormatNames[opt.format]) + " doesn't support these settings"); }
        os.release();
        if (! w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples())) res = juce::Result::fail ("Writing failed");
        w.reset();
    }
    if (progress) progress (1.0f);
    return res;
}
} // namespace filetools
