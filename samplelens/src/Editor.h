#pragma once
#include "Processor.h"

class SampleLensEditor : public juce::AudioProcessorEditor,
                         public juce::DragAndDropContainer,
                         public juce::FileDragAndDropTarget,
                         private juce::Timer,
                         private juce::ChangeListener
{
public:
    explicit SampleLensEditor (SampleLensProcessor&);
    ~SampleLensEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void mouseDown (const juce::MouseEvent&) override;

    // used by the parts
    SampleLensProcessor& proc;
    void openFileDialog();
    void startDragOut (bool selectionOnly, juce::Component* source);
    void flash (const juce::String& message);
    void applyTheme();
    void zoom (double factor, double anchorFraction);
    void zoomFit();
    void prerenderSelection();

    struct Impl;
    std::unique_ptr<Impl> impl;

private:
    juce::Rectangle<int> sideCard, transportCard, fxCard, timeArea, meterArea, dragHeading;
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleLensEditor)
};
