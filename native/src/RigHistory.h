// Clipper native shell — the plug-in's own undo / redo history.
//
// WHY THE PLUG-IN NEEDS ITS OWN: a host's undo (Logic's plug-in header Undo,
// Command-Z) only sees PARAMETER changes. The board (which pedals, in what order)
// and the custom IR's path are deliberately NOT parameters (PluginProcessor.h,
// "THE BOARD"), so removing, swapping or moving a pedal, or loading an IR, could
// never be undone from the host. This history covers every edit the player makes.
//
// WHAT AN ENTRY IS: a pair of whole-rig snapshots, before and after one USER edit.
// A snapshot is every parameter's normalised value, the board order string and the
// custom IR path, i.e. everything getStateInformation saves except the tree's
// shape. The processor decides where an edit begins and ends (a parameter gesture,
// or a ScopedUserEdit around a board/cab change); this class is only the stacks.
//
// THREADING: message thread only. It never touches the audio thread, which sees an
// undo exactly as it sees any other user edit (smoothed knobs, declicked topology).
//
// It is plain C++ over juce::String so the stack behaviour is testable without a
// processor.

#ifndef CLIPPER_NATIVE_RIG_HISTORY_H
#define CLIPPER_NATIVE_RIG_HISTORY_H

#include <juce_core/juce_core.h>

#include <cstddef>
#include <deque>
#include <optional>
#include <vector>

namespace clipper::native {

struct RigSnapshot {
    std::vector<float> values;  // normalised 0..1, in getParameters() order
    juce::String chain;         // the board node's order string
    juce::String cabPath;       // the cab node's custom IR path ("" if none)

    bool operator==(const RigSnapshot& o) const {
        return values == o.values && chain == o.chain && cabPath == o.cabPath;
    }
    bool operator!=(const RigSnapshot& o) const { return !(*this == o); }
};

class RigHistory {
public:
    // 64 steps: a long evening of tweaking, at a few kilobytes per step.
    static constexpr std::size_t kDefaultCapacity = 64;

    explicit RigHistory(std::size_t capacity = kDefaultCapacity)
        : capacity_(capacity == 0 ? 1 : capacity) {}

    // Record one edit. A no-op when nothing changed (a click on a knob that did
    // not move it). A new edit always clears the redo stack.
    void record(RigSnapshot before, RigSnapshot after);

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    std::size_t undoDepth() const { return undo_.size(); }
    std::size_t redoDepth() const { return redo_.size(); }

    // A move through the history: put back only what differs between `from` and
    // `to`. Anything the step did not touch (a knob automation moved since, the
    // host's own undo) is left alone, so an undo never rewinds someone else's
    // change.
    struct Step {
        RigSnapshot from, to;
    };
    // Step back: from the top entry's AFTER to its BEFORE, and move the entry to
    // the redo stack. Empty if there is nothing to undo.
    std::optional<Step> undo();
    // Step forward: from the top redo entry's BEFORE to its AFTER.
    std::optional<Step> redo();

    void clear() {
        undo_.clear();
        redo_.clear();
    }

private:
    struct Entry {
        RigSnapshot before, after;
    };
    std::size_t capacity_;
    std::deque<Entry> undo_;  // back() is the newest edit
    std::vector<Entry> redo_; // back() is the next redo
};

}  // namespace clipper::native

#endif  // CLIPPER_NATIVE_RIG_HISTORY_H
