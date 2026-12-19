// Clipper native shell — the plug-in's own UNDO / REDO history.
//
// Drives the real ClipperAudioProcessor the way the editor does (parameter
// gestures, ScopedUserEdit around board and cab edits) and asserts what a player
// sees after pressing Undo:
//
//   1. a knob drag undoes to its exact starting value and redoes to its end value
//   2. remove / swap / move a pedal undo to the exact previous board
//   3. "add a pedal" (board change + engage gesture) is ONE step
//   4. host AUTOMATION (value changes with no gesture) records NOTHING
//   5. a session load clears the history; a new edit after an undo clears redo
//   6. the history keeps the newest 64 steps
//   7. a custom IR load undoes to the previous cab AND path
//   8. an undo is itself a host-visible gesture but never records a step
//
// RigHistory.h says why the plug-in needs this at all: a host's undo only sees
// parameters, and the board and the IR path are not parameters.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <cstdio>

#include "PluginProcessor.h"

using namespace clipper::native;

namespace {

bool failed = false;

void check(bool ok, const char* what) {
    std::printf("  %s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failed = true;
}

juce::RangedAudioParameter& param(ClipperAudioProcessor& proc, const char* id) {
    return *proc.apvts.getParameter(id);
}

// A knob drag as a SliderAttachment performs it: begin, several values, end.
void drag(ClipperAudioProcessor& proc, const char* id, std::initializer_list<float> path) {
    auto& p = param(proc, id);
    p.beginChangeGesture();
    for (float v : path) p.setValueNotifyingHost(v);
    p.endChangeGesture();
}

// Host automation: values with no gesture at all.
void automate(ClipperAudioProcessor& proc, const char* id, float v) {
    param(proc, id).setValueNotifyingHost(v);
}

bool near(float a, float b) { return std::abs(a - b) < 1e-6f; }

// The editor's board edits, reproduced through the same processor calls.
void addPedal(ClipperAudioProcessor& proc, int type, const char* onId) {
    ClipperAudioProcessor::ScopedUserEdit edit(proc);
    auto chain = proc.chainOrder();
    chain.push_back(type);
    proc.setChainOrder(chain);
    auto& on = param(proc, onId);
    on.beginChangeGesture();
    on.setValueNotifyingHost(1.0f);
    on.endChangeGesture();
}

void setBoard(ClipperAudioProcessor& proc, std::vector<int> chain) {
    ClipperAudioProcessor::ScopedUserEdit edit(proc);
    proc.setChainOrder(chain);
}

bool writeTestIr(const juce::File& f) {
    f.deleteFile();
    juce::AudioBuffer<float> buf(1, 256);
    buf.clear();
    buf.setSample(0, 0, 1.0f);
    buf.setSample(0, 40, -0.4f);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> os(f.createOutputStream());
    if (os == nullptr) return false;
    std::unique_ptr<juce::AudioFormatWriter> w(
        wav.createWriterFor(os.get(), 48000.0, 1, 16, {}, 0));
    if (w == nullptr) return false;
    os.release();
    return w->writeFromAudioSampleBuffer(buf, 0, 256);
}

}  // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;  // gestures count on the message thread
    std::printf("=== Clipper undo / redo test ===\n");

    // ---- 1. a knob drag ---------------------------------------------------------
    std::printf("\n--- knob drag ---\n");
    {
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        auto& dist = param(proc, pid::ratDist);
        const float start = dist.getValue();
        check(!proc.canUndo() && !proc.canRedo(), "a fresh instance has no history");
        drag(proc, pid::ratDist, {0.75f, 0.80f, 0.91f});
        check(proc.canUndo(), "a drag records a step");
        check(proc.undo(), "undo reports that it moved");
        check(near(dist.getValue(), start), "undo restores the value before the drag, exactly");
        check(proc.canRedo(), "the step is now redoable");
        check(proc.redo(), "redo reports that it moved");
        check(near(dist.getValue(), 0.91f), "redo restores the value at the END of the drag");
        proc.undo();
        check(!proc.undo(), "one drag is one step: a second undo has nothing to do");

        // A click that does not move the knob is not a step.
        drag(proc, pid::ratDist, {dist.getValue()});
        check(!proc.canUndo(), "a gesture that changes nothing records nothing");
    }

    // ---- 2. board edits ---------------------------------------------------------
    std::printf("\n--- remove / swap / move ---\n");
    {
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        setBoard(proc, {PEDAL_RAT, PEDAL_TS, PEDAL_MUFF});
        const auto three = proc.chainOrder();
        setBoard(proc, {PEDAL_RAT, PEDAL_MUFF});  // remove the Screamer
        setBoard(proc, {PEDAL_RAT, PEDAL_SD});    // swap the Pi for the SD-1
        setBoard(proc, {PEDAL_SD, PEDAL_RAT});    // move
        proc.undo();
        check(proc.chainOrder() == std::vector<int>({PEDAL_RAT, PEDAL_SD}), "undo a move");
        proc.undo();
        check(proc.chainOrder() == std::vector<int>({PEDAL_RAT, PEDAL_MUFF}), "undo a swap");
        proc.undo();
        check(proc.chainOrder() == three, "undo a remove: the pedal returns in its slot");
        proc.redo();
        proc.redo();
        proc.redo();
        check(proc.chainOrder() == std::vector<int>({PEDAL_SD, PEDAL_RAT}), "redo all three");
    }

    // ---- 3. add a pedal is one step ---------------------------------------------
    std::printf("\n--- add pedal ---\n");
    {
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        automate(proc, pid::tsOn, 0.0f);  // start it disengaged, without a step
        check(!proc.canUndo(), "automation before the edit left no step");
        addPedal(proc, PEDAL_TS, pid::tsOn);
        check(proc.chainOrder() == std::vector<int>({PEDAL_RAT, PEDAL_TS}), "the pedal was added");
        check(param(proc, pid::tsOn).getValue() >= 0.5f, "and arrived engaged");
        proc.undo();
        check(proc.chainOrder() == ClipperAudioProcessor::defaultChain(),
              "ONE undo takes the pedal off the board...");
        check(param(proc, pid::tsOn).getValue() < 0.5f, "...and restores its engaged flag");
        check(!proc.canUndo(), "nothing else was recorded");
    }

    // ---- 4. automation records nothing ------------------------------------------
    std::printf("\n--- automation ---\n");
    {
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        drag(proc, pid::ratLevel, {0.30f});
        for (int i = 0; i < 20; ++i) automate(proc, pid::ratDist, (float)i / 19.0f);
        check(proc.canUndo(), "the drag is still on the stack");
        proc.undo();
        check(!proc.canUndo(), "20 automated values added ZERO steps");
        check(near(param(proc, pid::ratDist).getValue(), 1.0f),
              "undo did not rewind the automated parameter");
    }

    // ---- 5. session load clears; a new edit clears redo -------------------------
    std::printf("\n--- clearing ---\n");
    {
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        juce::MemoryBlock blob;
        proc.getStateInformation(blob);
        drag(proc, pid::sdDrive, {0.9f});
        drag(proc, pid::sdTone, {0.1f});
        proc.undo();
        check(proc.canRedo(), "an undo leaves a redo");
        drag(proc, pid::sdLevel, {0.2f});
        check(!proc.canRedo(), "a new edit after an undo clears redo");
        const int version = proc.historyVersion();
        proc.setStateInformation(blob.getData(), (int)blob.getSize());
        check(!proc.canUndo() && !proc.canRedo(), "a session load clears both stacks");
        check(proc.historyVersion() != version, "and tells the editor to refresh");

        // A session load landing mid-drag must not record a step against a rig
        // the old snapshot no longer describes.
        auto& p = param(proc, pid::sdDrive);
        p.beginChangeGesture();
        p.setValueNotifyingHost(0.33f);
        proc.setStateInformation(blob.getData(), (int)blob.getSize());
        p.endChangeGesture();
        check(!proc.canUndo(), "a load during a drag discards that drag's step");
    }

    // ---- 6. capacity ------------------------------------------------------------
    std::printf("\n--- capacity ---\n");
    {
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        for (int i = 0; i < 70; ++i) drag(proc, pid::inputTrim, {(float)(i + 1) / 100.0f});
        int steps = 0;
        while (proc.undo()) ++steps;
        check(steps == (int)RigHistory::kDefaultCapacity, "70 edits keep the newest 64 steps");
        check(near(param(proc, pid::inputTrim).getValue(), 0.06f),
              "the oldest surviving step undoes to edit 6's starting value");
    }

    // ---- 7. custom IR -----------------------------------------------------------
    std::printf("\n--- custom IR ---\n");
    {
        const juce::File ir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("clipper_undo_test_ir.wav");
        check(writeTestIr(ir), "wrote a test IR");
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        proc.setCabChoice(CAB_BRIT412);
        check(proc.loadCustomIrFile(ir), "the IR loaded");
        check(proc.cabChoice() == CAB_CUSTOM, "Custom is selected");
        proc.undo();
        check(proc.cabChoice() == CAB_BRIT412, "ONE undo returns to the Brit 4x12");
        check(proc.customIrPath().isEmpty(), "and the IR path is gone with it");
        proc.redo();
        check(proc.cabChoice() == CAB_CUSTOM && proc.customIrPath() == ir.getFullPathName(),
              "redo brings back the custom IR");
        check(proc.cabLabel() == "clipper_undo_test_ir", "and the engine label follows");
        proc.undo();
        proc.undo();
        check(proc.cabChoice() == CAB_CLEAN212, "the cab pick before it is its own step");
        ir.deleteFile();
    }

    // ---- 8. an undo is host-visible but records nothing -------------------------
    std::printf("\n--- restore gestures ---\n");
    {
        struct GestureCounter : juce::AudioProcessorParameter::Listener {
            int gestures = 0;
            void parameterValueChanged(int, float) override {}
            void parameterGestureChanged(int, bool starting) override { gestures += starting; }
        } counter;
        ClipperAudioProcessor proc;
        proc.prepareToPlay(48000.0, 128);
        drag(proc, pid::reverb, {0.4f});
        param(proc, pid::reverb).addListener(&counter);
        proc.undo();
        param(proc, pid::reverb).removeListener(&counter);
        check(counter.gestures == 1, "the restore reached the host as one complete gesture");
        check(!proc.canUndo() && proc.canRedo(), "the restore did not record a step of its own");
    }

    std::printf("\n%s\n", failed ? "UNDO TEST FAILED" : "undo test passed");
    return failed ? 1 : 0;
}
