#pragma once
#include "Processor.h"

namespace filetools
{
    // decode + analyse (runs on a background thread)
    std::shared_ptr<LoadedSample> loadAndAnalyse (juce::AudioFormatManager& fm, const juce::File& f, juce::String& error);

    bool isAudioFile (const juce::File& f);
    juce::String audioWildcard();
    juce::String channelLayoutName (int numCh);
    juce::String formatDuration (double seconds, bool withMillis = true);
    juce::String formatSize (int64_t bytes);

    struct ExportOptions
    {
        int format = 0;          // 0 WAV, 1 AIFF, 2 FLAC, 3 OGG, 4 MP3
        int bits = 24;           // 16 / 24 / 32 (32 = float for WAV)
        int sampleRate = 0;      // 0 = keep
        int channels = 0;        // 0 = keep, 1 = mono, 2 = stereo
        int mp3Kbps = 320;
        int oggQuality = 8;      // index into Vorbis quality options
        bool applyEffects = true;
        bool selectionOnly = true;
    };
    static const char* const kFormatNames[] = { "WAV", "AIFF", "FLAC", "OGG", "MP3" };
    static const char* const kFormatExt[]   = { ".wav", ".aiff", ".flac", ".ogg", ".mp3" };
    bool mp3Available();

    // What the processor would play (effects, reverse, mute/solo, gain), as an offline job.
    struct RenderJob
    {
        std::shared_ptr<LoadedSample> sample;
        std::shared_ptr<PlayData> play;
        slcore::PlayParams fx;    // srRatio is filled in by the renderer
        bool reverse = false;
        float gainDb = 0;
        int64_t selStart = 0, selEnd = 0;
    };
    // Renders and writes; progress (0..1) may be called from the worker thread.
    juce::Result exportAudio (const RenderJob& job, const ExportOptions& opt, const juce::File& outFile, std::function<void (float)> progress = {});
    juce::File defaultExportFile (const juce::File& source, const ExportOptions& opt, bool selection);
}
