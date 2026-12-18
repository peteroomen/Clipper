#pragma once
#include "PluginProcessor.h"
#include <map>
#include <optional>

namespace clipper::native {

// One undo slot per connection. Capture only what this command changes.
class ToneControls {
public:
    explicit ToneControls(ClipperAudioProcessor& processor, bool allowRecording = false)
        : proc(processor), recordingAllowed(allowRecording) {}
    juce::String operator()(const juce::String& command);

private:
    struct Patch {
        std::map<juce::String, float> values;
        std::optional<std::vector<int>> board;
        std::optional<int> cabinet;
    };
    ClipperAudioProcessor& proc;
    bool recordingAllowed;
    std::optional<Patch> previous;
    Patch apply(const Patch&);
    juce::String state() const;
};
}  // namespace clipper::native
