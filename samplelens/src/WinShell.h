#pragma once
// Windows shell integration (File Explorer Space-bar preview). Pure Win32 + COM, no JUCE.
#include <functional>
#include <string>

namespace winshell
{
    struct Callbacks
    {
        std::function<bool()> enabled;          // is Space-bar preview switched on?
        std::function<void()> onSpace;          // Space pressed on an Explorer item view (schedule work, don't block)
        std::function<void()> onEscape;         // Escape pressed in Explorer while the preview is showing
        std::function<bool()> previewVisible;
    };

    void initCom();
    bool installHook (Callbacks);
    void removeHook();
    bool explorerHasFocus();                    // the file list of an Explorer window (or the desktop) has keyboard focus
    std::wstring selectedFile();                // focused / selected item of the foreground Explorer window, or ""
    void resendSpace();                         // hand the Space key back to Explorer
    void showNoActivate (void* nativeWindow, bool topmost);
    bool getRunAtLogin (const std::wstring& name);
    void setRunAtLogin (const std::wstring& name, const std::wstring& command, bool enable);
    void bringToFront (void* nativeWindow);
}
