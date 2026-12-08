// The SampleLens desktop app: a background previewer that pops up when you press Space on an audio file in
// File Explorer (like macOS Quick Look), plus tray icon, single instance, "Preview with SampleLens" handling.
#include <JuceHeader.h>
#include "Processor.h"
#include "FileTools.h"
#include "WinShell.h"

using namespace juce;

static Image makeLensImage (int size)
{
    Image img (Image::ARGB, size, size, true);
    Graphics g (img);
    const float s = (float) size;
    auto lens = Rectangle<float> (s * 0.08f, s * 0.08f, s * 0.66f, s * 0.66f);
    g.setGradientFill (ColourGradient (Colour (0xff8b5cf6), lens.getX(), lens.getY(), Colour (0xffff6b6b), lens.getRight(), lens.getBottom(), false));
    g.drawEllipse (lens.reduced (s * 0.05f), s * 0.1f);
    Path h; h.startNewSubPath (lens.getRight() - s * 0.08f, lens.getBottom() - s * 0.08f); h.lineTo (s * 0.92f, s * 0.92f);
    g.setColour (Colour (0xffff6b6b)); g.strokePath (h, PathStrokeType (s * 0.13f, PathStrokeType::curved, PathStrokeType::rounded));
    Path w;
    for (int i = 0; i <= 12; ++i)
    {
        const float x = lens.getX() + s * 0.15f + i * s * 0.03f;
        const float y = lens.getCentreY() + std::sin (i * 1.4f) * s * (0.11f - std::abs (i - 6) * 0.014f);
        if (i == 0) w.startNewSubPath (x, y); else w.lineTo (x, y);
    }
    g.setColour (Colour (0xff2dd4bf)); g.strokePath (w, PathStrokeType (jmax (1.5f, s * 0.05f)));
    return img;
}

class SLApp;

//==============================================================================
class MainWindow : public DocumentWindow
{
public:
    MainWindow (SLApp& a, AudioProcessorEditor* editor);
    void closeButtonPressed() override;
private:
    SLApp& app;
};

class TrayIcon : public SystemTrayIconComponent
{
public:
    explicit TrayIcon (SLApp& a);
    void mouseDown (const MouseEvent&) override;
    void mouseDoubleClick (const MouseEvent&) override;
private:
    SLApp& app;
};

//==============================================================================
class SLApp : public JUCEApplication, private Timer, private ChangeListener
{
public:
    const String getApplicationName() override { return "SampleLens"; }
    const String getApplicationVersion() override { return "1.0.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const String& commandLine) override
    {
        winshell::initCom();
        processor = std::make_unique<SampleLensProcessor>();
        processor->isStandaloneApp = true;
        processor->deviceManager = &deviceManager;

        std::unique_ptr<XmlElement> saved (slSettings().getXmlValue ("audio_device"));
        deviceManager.initialise (0, 2, saved.get(), true);
        if (! slSettings().getBoolValue ("midi_init", false))
        {
            for (auto& d : MidiInput::getAvailableDevices()) deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
            slSettings().setValue ("midi_init", true);
        }
        deviceManager.addMidiInputDeviceCallback ({}, &player);
        player.setProcessor (processor.get());
        deviceManager.addAudioCallback (&player);

        // parameters from last time (the previewed file itself is not restored)
        if (auto xml = slSettings().getXmlValue ("params"))
            if (xml->hasTagName (processor->params.state.getType()))
                processor->params.replaceState (ValueTree::fromXml (*xml));

        processor->onAudioSettings = [this] { showAudioSettings(); };
        processor->onPinChanged = [this] (bool on) { if (window) window->setAlwaysOnTop (on); };
        processor->addChangeListener (this);

        window = std::make_unique<MainWindow> (*this, processor->createEditorIfNeeded());
        tray = std::make_unique<TrayIcon> (*this);

        winshell::Callbacks cb;
        cb.enabled = [] { return slSettings().getBoolValue ("space_preview", true); };
        cb.onSpace = [this] { MessageManager::callAsync ([this] { explorerSpace(); }); };
        cb.onEscape = [this] { MessageManager::callAsync ([this] { if (poppedUp) { processor->pause(); hideWindow(); } }); };
        cb.previewVisible = [this] { return window != nullptr && window->isVisible(); };
        winshell::installHook (std::move (cb));

        syncRunAtLogin();
        startTimer (150);

        const bool trayOnly = commandLine.contains ("--tray");
        if (! handleCommandLine (commandLine) && ! trayOnly) showWindow (true);
    }

    void shutdown() override
    {
        stopTimer();
        winshell::removeHook();
        if (processor != nullptr)
        {
            if (auto xml = processor->params.copyState().createXml()) slSettings().setValue ("params", xml.get());
            processor->removeChangeListener (this);
            processor->stopRecording();
        }
        if (auto st = deviceManager.createStateXml()) slSettings().setValue ("audio_device", st.get());
        if (window != nullptr) slSettings().setValue ("window", window->getWindowStateAsString());
        slSettings().saveIfNeeded();
        deviceManager.removeAudioCallback (&player);
        deviceManager.removeMidiInputDeviceCallback ({}, &player);
        player.setProcessor (nullptr);
        tray = nullptr;
        window = nullptr;          // deletes the editor before the processor
        processor = nullptr;
    }

    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const String& commandLine) override
    {
        if (! handleCommandLine (commandLine)) showWindow (true);
    }

    //==========================================================================
    bool handleCommandLine (const String& cmd)
    {
        StringArray args; args.addTokens (cmd, true);
        for (auto a : args)
        {
            a = a.unquoted().trim();
            if (a.isEmpty() || a.startsWith ("--")) continue;
            File f (a);
            if (f.existsAsFile())
            {
                poppedUp = false;
                processor->loadFile (f, slSettings().getBoolValue ("autoplay", true));
                showWindow (true);
                return true;
            }
        }
        return false;
    }

    void showWindow (bool activate)
    {
        if (window == nullptr) return;
        if (! window->isVisible())
        {
            const auto st = slSettings().getValue ("window");
            if (st.isEmpty() || ! window->restoreWindowStateFromString (st)) window->centreWithSize (window->getWidth(), window->getHeight());
        }
        window->setVisible (true);
        if (activate) { window->toFront (true); winshell::bringToFront (window->getWindowHandle()); }
        window->setAlwaysOnTop (processor->pinned);
    }

    void popUp()
    {
        // show without taking focus away from Explorer, so arrow keys keep moving the selection
        if (window == nullptr) return;
        if (! window->isVisible())
        {
            const auto st = slSettings().getValue ("window");
            if (st.isEmpty() || ! window->restoreWindowStateFromString (st)) window->centreWithSize (window->getWidth(), window->getHeight());
        }
        window->setVisible (true);
        window->toFront (false);
        winshell::showNoActivate (window->getWindowHandle(), true);
        poppedUp = true;
    }

    void hideWindow()
    {
        if (window == nullptr || ! window->isVisible()) return;
        slSettings().setValue ("window", window->getWindowStateAsString());
        window->setVisible (false);
        poppedUp = false;
    }

    void closeRequested()
    {
        processor->pause();
        if (slSettings().getBoolValue ("close_to_tray", true)) hideWindow();
        else quit();
    }

    void explorerSpace()
    {
        const auto path = winshell::selectedFile();
        const File f (String (path.c_str()));
        if (path.empty() || ! f.existsAsFile() || ! filetools::isAudioFile (f))
        {
            winshell::resendSpace();    // not an audio file: Explorer gets its Space back
            return;
        }
        auto cur = processor->getSample();
        if (window->isVisible() && cur != nullptr && cur->file == f)
        {
            // Quick Look style: Space again closes the preview
            processor->pause();
            hideWindow();
            return;
        }
        lastPolled = path;
        processor->loadFile (f, slSettings().getBoolValue ("autoplay", true));
        popUp();
    }

    void timerCallback() override
    {
        // follow the Explorer selection while the pop-up is open (arrow keys in Explorer switch files)
        if (window != nullptr && window->isVisible() && poppedUp && slSettings().getBoolValue ("follow_selection", true) && winshell::explorerHasFocus())
        {
            const auto path = winshell::selectedFile();
            if (! path.empty() && path != lastPolled)
            {
                lastPolled = path;
                const File f (String (path.c_str()));
                auto cur = processor->getSample();
                if (f.existsAsFile() && filetools::isAudioFile (f) && (cur == nullptr || cur->file != f))
                    processor->loadFile (f, slSettings().getBoolValue ("autoplay", true));
            }
        }
        if (++ticks % 7 == 0) syncRunAtLogin();
    }

    void syncRunAtLogin()
    {
        const bool want = slSettings().getBoolValue ("start_with_windows", true);
        if (want == lastRunAtLogin) return;
        lastRunAtLogin = want;
        const auto exe = File::getSpecialLocation (File::currentExecutableFile).getFullPathName();
        const String cmd = "\"" + exe + "\" --tray";
        winshell::setRunAtLogin (L"SampleLens", std::wstring ((const wchar_t*) cmd.toWideCharPointer()), want);
    }

    void changeListenerCallback (ChangeBroadcaster*) override
    {
        if (window == nullptr) return;
        auto s = processor->getSample();
        window->setName (s != nullptr ? s->file.getFileName() + "  -  SampleLens" : String ("SampleLens"));
    }

    void showAudioSettings()
    {
        auto* sel = new AudioDeviceSelectorComponent (deviceManager, 0, 0, 2, 2, true, false, true, false);
        sel->setSize (540, 460);
        DialogWindow::LaunchOptions o;
        o.content.setOwned (sel);
        o.dialogTitle = "Audio and MIDI settings";
        o.dialogBackgroundColour = window != nullptr ? window->getBackgroundColour() : Colours::black;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.launchAsync();
    }

    void trayMenu()
    {
        PopupMenu m;
        m.addItem (1, "Open SampleLens");
        m.addItem (2, "Open a file...");
        m.addSeparator();
        m.addItem (3, "Space-bar preview in File Explorer", true, slSettings().getBoolValue ("space_preview", true));
        m.addItem (4, "Follow the Explorer selection", true, slSettings().getBoolValue ("follow_selection", true));
        m.addItem (5, "Start with Windows", true, slSettings().getBoolValue ("start_with_windows", true));
        m.addSeparator();
        m.addItem (6, "Audio and MIDI settings...");
        m.addSeparator();
        m.addItem (9, "Quit SampleLens");
        Process::makeForegroundProcess();
        m.showMenuAsync (PopupMenu::Options(), [this] (int r)
        {
            auto toggle = [] (const char* k, bool def) { slSettings().setValue (k, ! slSettings().getBoolValue (k, def)); slSettings().saveIfNeeded(); };
            switch (r)
            {
                case 1: showWindow (true); break;
                case 2: showWindow (true); openFromTray(); break;
                case 3: toggle ("space_preview", true); break;
                case 4: toggle ("follow_selection", true); break;
                case 5: toggle ("start_with_windows", true); syncRunAtLogin(); break;
                case 6: showWindow (true); showAudioSettings(); break;
                case 9: quit(); break;
                default: break;
            }
        });
    }

    void openFromTray()
    {
        chooser = std::make_unique<FileChooser> ("Open audio file", File::getSpecialLocation (File::userMusicDirectory), filetools::audioWildcard());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f.existsAsFile()) { poppedUp = false; processor->loadFile (f, slSettings().getBoolValue ("autoplay", true)); showWindow (true); }
        });
    }

    std::unique_ptr<SampleLensProcessor> processor;
    AudioDeviceManager deviceManager;
    AudioProcessorPlayer player;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<TrayIcon> tray;
    std::unique_ptr<FileChooser> chooser;
    bool poppedUp = false;
    std::wstring lastPolled;
    int ticks = 0;
    bool lastRunAtLogin = ! slSettings().getBoolValue ("start_with_windows", true);
};

//==============================================================================
MainWindow::MainWindow (SLApp& a, AudioProcessorEditor* editor)
    : DocumentWindow ("SampleLens", Colour (0xff0c0a19), DocumentWindow::closeButton | DocumentWindow::minimiseButton), app (a)
{
    setUsingNativeTitleBar (true);
    setIcon (makeLensImage (64));
    setContentOwned (editor, true);
    setResizable (true, false);
    if (auto* c = editor->getConstrainer()) setResizeLimits (c->getMinimumWidth(), c->getMinimumHeight(), c->getMaximumWidth(), c->getMaximumHeight());
    centreWithSize (getWidth(), getHeight());
}

void MainWindow::closeButtonPressed() { app.closeRequested(); }

TrayIcon::TrayIcon (SLApp& a) : app (a)
{
    const auto img = makeLensImage (64);
    setIconImage (img, img);
    setIconTooltip ("SampleLens - select an audio file in File Explorer and press Space");
}
void TrayIcon::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) app.trayMenu();
    else app.showWindow (true);
}
void TrayIcon::mouseDoubleClick (const MouseEvent&) { app.showWindow (true); }

//==============================================================================
#ifdef JUCE_CREATE_APPLICATION_DEFINE
 JUCE_CREATE_APPLICATION_DEFINE (SLApp)
#else
 juce::JUCEApplicationBase* juce_CreateApplication();
 juce::JUCEApplicationBase* juce_CreateApplication() { return new SLApp(); }
#endif
