#pragma once
#include "PluginProcessor.h"
#include "ui/Widgets.h"

class NovaEditor : public juce::AudioProcessorEditor,
                   public juce::DragAndDropContainer
{
public:
    explicit NovaEditor (NovaProcessor&);
    ~NovaEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kW = 1200, kH = 760;

private:
    NovaProcessor& proc;
    novaui::NovaLook look;
    struct Content;
    std::unique_ptr<Content> content;
    juce::TooltipWindow tips { this, 700 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NovaEditor)
};
