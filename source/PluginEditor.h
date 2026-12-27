#pragma once
#include "PluginProcessor.h"

namespace ghum
{
class Editor : public juce::AudioProcessorEditor
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    struct Look;
    class Content;
    std::unique_ptr<Look> look;
    std::unique_ptr<Content> content;
};
}
