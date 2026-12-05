// 808 SCOUT - the extra things the 808 Scout editor can ask the engine for
// (on top of the suite's generic Engine interface). Shared by Def.cpp and ScoutEditor.cpp.
#pragma once
#include <string>
#include <vector>

namespace suite
{
struct ScoutNote
{
    double start = 0, len = 1;    // beats (at the sample's tempo)
    int pitch = 60;               // MIDI note as exported (FL Studio: 60 = C5)
    float vel = 0.85f;
    bool slide = false;
    bool check = false;           // the detector isn't sure about this one
};

struct ScoutChord { double start = 0, end = 0; std::string name; };

struct ScoutInfo
{
    bool analysing = false, hasSample = false;
    std::string keyName;          // "D major"
    bool keyAuto = true;
    double bpm = 120;             // tempo the sample is read at
    std::string tempoSource;      // "LOOP", "FILE", "SONG", "SET"
    double lengthBeats = 0;       // sample length in beats
    int toCheck = 0;
    bool canUndo = false;
    bool previewing = false;
    double playBeat = -1;         // where playback is, in beats (-1 = stopped)
    std::string genre;            // genre found in the sample ("Trap", "Drill", ...)
    bool genreSure = false;       // false = a best guess (e.g. no drums)
    std::string style;            // style used for 808 ideas / rerolls
    bool styleAuto = true;        // style follows the genre
    double audioBpm = 0;          // tempo found in the audio (0 = none)
    std::vector<std::string> ideas;   // names of the 808 ideas ready to use
    int activeIdea = -1;
};

class ScoutApi
{
public:
    virtual ~ScoutApi() = default;
    virtual bool getScout (std::vector<ScoutNote>& notes, std::vector<ScoutChord>& chords, ScoutInfo& info) const = 0;
    virtual void beginEdit() = 0;                          // saves an undo step
    virtual void setNote (int index, const ScoutNote& n) = 0;
    virtual int addNote (const ScoutNote& n) = 0;
    virtual void removeNote (int index) = 0;
    virtual void undo() = 0;
    virtual void setFileBpm (double bpm) = 0;              // tempo found in the file name (0 = none)
    virtual void setPreview (bool on) = 0;                 // play the 808 + sample without the DAW
    virtual void useIdea (int index) = 0;                  // put 808 idea #index in the roll
    virtual void newIdeas() = 0;                           // make a fresh set of 808 ideas
};
} // namespace suite
