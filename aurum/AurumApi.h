// AURUM - extra things the AURUM editor can ask the engine for. Shared by Def.cpp and AurumEditor.cpp.
#pragma once

namespace suite
{
constexpr int kAurumCategories = 6, kAurumPerCategory = 8;
inline const char* aurumCategoryName (int c)
{
    static const char* n[kAurumCategories] = { "KEYS", "BELLS", "PLUCKS", "LEADS", "SYNTHS", "PADS" };
    return c >= 0 && c < kAurumCategories ? n[c] : "";
}

class AurumApi
{
public:
    virtual ~AurumApi() = default;
    virtual void previewNote (int note, bool on, float velocity) = 0;   // play from the on-screen keyboard
    virtual float outputLevel() const = 0;                              // 0..1, for the meter
    virtual int activeVoices() const = 0;
};
} // namespace suite
