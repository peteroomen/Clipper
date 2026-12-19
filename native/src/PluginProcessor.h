// Clipper native shell — JUCE AudioProcessor.
//
// Thin wrapper: it owns an AudioProcessorValueTreeState (the parameter store +
// state save/restore) and a ClipperEngine (the shared DSP that uses the portable
// core directly). Every block it snapshots the APVTS atomics into a
// clipper::native::Params and hands them to the engine, then runs mono-in ->
// stereo-out. No DSP lives here — this file is purely the host/JUCE glue.

#ifndef CLIPPER_NATIVE_PLUGIN_PROCESSOR_H
#define CLIPPER_NATIVE_PLUGIN_PROCESSOR_H

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <vector>

#include "ClipperEngine.h"
#include "RigHistory.h"

namespace clipper::native {

// Parameter identifiers (APVTS). Stable strings — the saved state keys off these,
// so do not rename without a migration. NATIVE PARITY added the ts*/muff*/phaser*
// ids; every pre-existing id is untouched, so old sessions still load.
namespace pid {
inline constexpr const char* inputTrim   = "inputTrim";
inline constexpr const char* ratOn       = "ratOn";
inline constexpr const char* ratDist     = "ratDist";
inline constexpr const char* ratFilter   = "ratFilter";
inline constexpr const char* ratLevel    = "ratLevel";
inline constexpr const char* sdOn        = "sdOn";
inline constexpr const char* sdDrive     = "sdDrive";
inline constexpr const char* sdTone      = "sdTone";
inline constexpr const char* sdLevel     = "sdLevel";
// Native parity: the three pedals the fixed chain never had. Same 0..1 knob shape;
// names/defaults mirror web PEDAL_KNOB_DEFAULTS.
inline constexpr const char* tsOn        = "tsOn";
inline constexpr const char* tsDrive     = "tsDrive";
inline constexpr const char* tsTone      = "tsTone";
inline constexpr const char* tsLevel     = "tsLevel";
inline constexpr const char* muffOn      = "muffOn";
inline constexpr const char* muffSustain = "muffSustain";
inline constexpr const char* muffTone    = "muffTone";
inline constexpr const char* muffVolume  = "muffVolume";
inline constexpr const char* phaserOn    = "phaserOn";
inline constexpr const char* phaserSpeed = "phaserSpeed";
// v1.1 item 6: the GOLD "Myth" transparent overdrive. Same three-knob shape as the
// other dirt boxes; defaults mirror web GOLD_KNOB_DEFAULTS.
inline constexpr const char* goldOn      = "goldOn";
inline constexpr const char* goldGain    = "goldGain";
inline constexpr const char* goldTreble  = "goldTreble";
inline constexpr const char* goldLevel   = "goldLevel";
// M13.1: the "Squash" OTA compressor. TWO knobs only — the shared slot-1 has no
// meaning for a compressor, and exposing an inert host parameter would be lying
// about what the pedal does (the phaser precedent).
inline constexpr const char* compOn      = "compOn";
inline constexpr const char* compSustain = "compSustain";
inline constexpr const char* compLevel   = "compLevel";
// M13.4 — the "Echoman" BBD analog delay (docs §60). DELAY is the bucket-brigade
// CLOCK, so it lengthens the echo AND darkens the repeats; BLEND 0 is bypass.
inline constexpr const char* delayOn       = "delayOn";
inline constexpr const char* delayTime     = "delayTime";
inline constexpr const char* delayFeedback = "delayFeedback";
inline constexpr const char* delayBlend    = "delayBlend";
// M13.6a: the "Curfew" noise gate. TWO knobs, for the same reason as the
// compressor's — the reference's third control changes the FOOTSWITCH, not the
// audio, and this board's footswitch is bypass on every pedal.
inline constexpr const char* gateOn        = "gateOn";
inline constexpr const char* gateThreshold = "gateThreshold";
inline constexpr const char* gateDecay     = "gateDecay";
// M13.3 — the "Lumen" optical compressor. THREE real controls; optoMode is a
// DISCRETE two-position switch stored in a normalized float slot (< 0.5 COMPRESS,
// >= 0.5 LIMIT), exactly as ce1Mode is.
inline constexpr const char* optoOn            = "optoOn";
inline constexpr const char* optoPeakReduction = "optoPeakReduction";
inline constexpr const char* optoMode          = "optoMode";
inline constexpr const char* optoGain          = "optoGain";
// M13.5 the "Swirl" Uni-Vibe. SPEED / INTENSITY / MODE — all three real
// controls; MODE is DISCRETE (< 0.5 chorus, >= 0.5 vibrato) but stays a float
// parameter because the slot is, and it reaches the model as a smoothed weight.
inline constexpr const char* vibeOn            = "vibeOn";
inline constexpr const char* vibeSpeed         = "vibeSpeed";
inline constexpr const char* vibeIntensity     = "vibeIntensity";
inline constexpr const char* vibeMode          = "vibeMode";
// M13.10 the "Cellar" drop-tune. ONE real control, AMOUNT — a 9-position
// ROTARY that the core quantizes (docs §70.2), kept as a plain 0..1 knob rather
// than a Choice for the same reason ce1Mode is: it is the shared slot-0 of the
// pedal-agnostic positional ABI, and making it a Choice here would put the
// native and web parameter spaces out of step for one pedal. Slots 1/2 are not
// exposed at all, because the reference has no MIX and this board does not ship
// a knob that does nothing.
inline constexpr const char* dropOn            = "dropOn";
inline constexpr const char* dropAmount        = "dropAmount";
// M13.6: the "Decade" ten-band graphic EQ — the first pedal here with more than
// three parameters. GAIN and VOLUME ride the shared slots (eqGain/eqVolume); the
// ten BANDS are their own ids, named by their nominal ISO centre so a saved
// session is readable and a band can never be silently re-pointed by a
// renumbering. Every one defaults to 0.5, which for this pedal is EXACT
// transparency rather than a convention (docs §73.3).
inline constexpr const char* eqOn               = "eqOn";
inline constexpr const char* eqGain             = "eqGain";
inline constexpr const char* eqVolume           = "eqVolume";
inline constexpr const char* eqBand31          = "eqBand31";
inline constexpr const char* eqBand63          = "eqBand63";
inline constexpr const char* eqBand125         = "eqBand125";
inline constexpr const char* eqBand250         = "eqBand250";
inline constexpr const char* eqBand500         = "eqBand500";
inline constexpr const char* eqBand1k          = "eqBand1k";
inline constexpr const char* eqBand2k          = "eqBand2k";
inline constexpr const char* eqBand4k          = "eqBand4k";
inline constexpr const char* eqBand8k          = "eqBand8k";
inline constexpr const char* eqBand16k         = "eqBand16k";
// M13.7: the CE-1 "Ensemble" chorus. THREE knobs — RATE, DEPTH and MODE. MODE is
// a plain 0..1 knob rather than a Choice deliberately: it is the shared slot-2 of
// the pedal-agnostic positional ABI, so making it a Choice here would put the
// native and web parameter spaces out of step for one pedal. The model applies
// the < 0.5 / >= 0.5 threshold (docs §62).
// NAME NOTE: `ce1*`, not `chorus*`. The AMP's chorus already owns `chorusMode`
// and `chorusDepth` in this same namespace, and these strings are also the HOST
// automation ids — a collision would be a redefinition AND would point two
// different controls at one automation lane.
inline constexpr const char* ce1On    = "ce1On";
inline constexpr const char* ce1Rate  = "ce1Rate";
inline constexpr const char* ce1Depth = "ce1Depth";
inline constexpr const char* ce1Mode  = "ce1Mode";
// Post-v1.1 — the "Weeper" wah / envelope filter, the board's first FILTER pedal
// (docs §58). POSITION is the treadle (heel->toe) and is an ordinary automatable
// parameter; SENSE at 0 is exactly that manual pedal and above 0 hands the same
// resonant tank to an envelope follower; VOICE is the "vocal mod" (width only).
inline constexpr const char* wahOn       = "wahOn";
inline constexpr const char* wahPosition = "wahPosition";
inline constexpr const char* wahSense    = "wahSense";
inline constexpr const char* wahVoice    = "wahVoice";
inline constexpr const char* ampOn       = "ampOn";
inline constexpr const char* volume      = "volume";
inline constexpr const char* bass        = "bass";
inline constexpr const char* middle      = "middle";
inline constexpr const char* treble      = "treble";
inline constexpr const char* bright      = "bright";
inline constexpr const char* cab         = "cab";
// The cab/IR PICKER (2026-07-31): which cabinet IR is loaded. A choice parameter —
// automatable, and it round-trips with the session like every other parameter. The
// custom IR's FILE PATH is deliberately NOT a parameter (a host cannot automate a
// path, and a path is not a control); it lives in the state tree, next to the board.
inline constexpr const char* cabModel    = "cabModel";
inline constexpr const char* chorusMode  = "chorusMode";
inline constexpr const char* chorusSpeed = "chorusSpeed";
inline constexpr const char* chorusDepth = "chorusDepth";
inline constexpr const char* reverb      = "reverb";
// M9.4 JCM800: the amp-voice choice + the three JCM-only knobs.
inline constexpr const char* ampModel    = "ampModel";
inline constexpr const char* jcmGain     = "jcmGain";
inline constexpr const char* jcmMaster   = "jcmMaster";
inline constexpr const char* jcmPresence = "jcmPresence";
// M10.3 Orange OR120 F.A.C. — a 0..1 knob the core snaps to six detents.
inline constexpr const char* orangeFac   = "orangeFac";
// M10.4 Mesa Dual Rectifier (docs §69). THREE NEW IDS rather than reused amp
// slots, for the reason §57 gives for the OR120's F.A.C.: no other voice has a
// five-position channel/mode selector or a rectifier select, so reusing a slot
// would make a stale saved rig silently mean something else. All three are plain
// 0..1 knobs — MODE is FIVE positions and the core quantizes it, which no
// two-or-three-state switch widget could express, and the web ships them as
// knobs for the same reason.
inline constexpr const char* mesaMode      = "mesaMode";
inline constexpr const char* mesaRectifier = "mesaRectifier";
inline constexpr const char* mesaPowerMode = "mesaPowerMode";
// M10.10 Champ (docs §73) — its OWN id, not the shared `volume`. This knob is
// the amp's only gain control and needs its own default; see the web's
// AMP_PARAM_CHAMP_VOLUME for the full reasoning.
inline constexpr const char* champVolume = "champVolume";
inline constexpr const char* oversampling = "oversampling";
}  // namespace pid

class ClipperAudioProcessor : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::AudioProcessorParameter::Listener,
                              private juce::AsyncUpdater {
public:
    void watchInput(bool enabled) noexcept {
        meterActive_.store(enabled, std::memory_order_relaxed);
    }
    float takeInputPeak() noexcept { return inputPeak_.exchange(0, std::memory_order_relaxed); }
    ClipperAudioProcessor();
    ~ClipperAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // Conservative bound: 0.55 s delay at 0.92 feedback needs ~46 s to -60 dB.
    // Keep tails after bypass/parameter edits too; no allocation or state scan here.
    double getTailLengthSeconds() const override { return 60.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // The amp voice labels the `ampModel` Choice parameter is built from,
    // indexed by clipper::native::AmpModel. The EDITOR's top-bar selector is
    // populated from this same array rather than a second hardcoded list —
    // it used to carry its own five-entry copy against a seven-choice
    // parameter, so two voices were unlisted and every item after AC30 chose
    // the wrong amp (the owner's "missing amps, don't line up"). One array,
    // one order, checked against AMP_MODEL_COUNT.
    static const juce::StringArray& ampModelChoices();

    // Read the current APVTS values into a Params snapshot (used by processBlock
    // and reusable by the editor / tests).
    Params snapshotParams() const;

    // ---- THE BOARD (chain order + membership) --------------------------------
    // Which pedal types are on the board, in signal order. This is deliberately
    // NOT an automatable parameter: it is a topology, not a continuous control, and
    // hosts have no sane way to automate "the RAT moved after the Muff". It lives
    // as a child node of the APVTS state tree, so it round-trips through the DAW
    // session with everything else (getStateInformation is the whole tree).
    //
    // The audio thread never reads the ValueTree: setChainOrder also publishes a
    // PACKED snapshot into an atomic (a 4-bit length + kMaxChain × 4-bit type
    // slots), which snapshotParams() unpacks lock-free. The fields were widened
    // from 3 bits when the GOLD pedal made the board six deep: 3-bit slots would
    // still have fitted six types, but only just, and a seventh would have silently
    // aliased. Four bits keeps a whole spare type per slot and still fits a single
    // uint64 — so the publish stays ONE relaxed atomic store, never a lock. M13.1's
    // compressor is that seventh type, and it fits the 4-bit slots unchanged, which
    // is exactly the headroom the widening was for.
    std::vector<int> chainOrder() const;
    void setChainOrder(const std::vector<int>& types);
    // Bumped on every board change (including a host state load), so the editor can
    // notice an external edit and rebuild its cards.
    int chainVersion() const { return chainVersion_.load(); }

    // The board a FRESH instance opens with — the web app's DEFAULT_RIG: one RAT.
    static std::vector<int> defaultChain() { return {PEDAL_RAT}; }
    // The board a PRE-PARITY saved session migrates to: the old fixed pair, so a
    // session saved by the two-pedal build reloads sounding exactly the same (its
    // ratOn/sdOn flags still say which of the two were engaged).
    static std::vector<int> legacyChain() { return {PEDAL_RAT, PEDAL_SD}; }

    // ---- THE CAB / IR PICKER (MESSAGE THREAD ONLY) ---------------------------
    // The engine owns the real-time discipline (ClipperEngine's banner); this side
    // owns the state: which cab is chosen (an APVTS parameter) and, for a custom
    // IR, WHERE it came from (a state-tree property, not a parameter).
    //
    // The path lives in a `cab` child node of the APVTS state, exactly like the
    // board's `order` — so it travels with the DAW session, survives a preset
    // switch, and never appears in a host's automation lane.
    int cabChoice() const;                     // CAB_CLEAN212 / _BRIT412 / _CUSTOM
    void setCabChoice(int choice);             // set the parameter + rebuild the cab
    juce::String customIrPath() const;
    void setCustomIrPath(const juce::String&);
    // Decode `file`, select it as the custom cab, and rebuild. False (with a note
    // set) if the file cannot be used; the previous cab keeps playing.
    bool loadCustomIrFile(const juce::File& file);

    // What the UI shows: the current cab's name, and a one-line note that is empty
    // unless something needs saying (a missing IR, a truncated one).
    juce::String cabLabel() const;
    juce::String customIrLabel() const { return customIrLabel_; }
    juce::String cabNote() const { return cabNote_; }
    // The display name of a cab choice, as the Cab Model parameter lists it.
    static juce::String cabChoiceName(int choice);
    // Bumped on every cab change, so the editor can notice one it did not make
    // (host automation, a session load) the same way it watches the board.
    int cabVersion() const { return cabVersion_.load(); }
    // Give the engine's retired convolver pair back on the message thread. The
    // editor's timer calls this; nothing breaks if it does not (the next prepare
    // reclaims it), it just happens sooner.
    void retireCab() { engine_.retireCab(); }

    // ---- UNDO / REDO (MESSAGE THREAD ONLY) -----------------------------------
    // The plug-in's own history (RigHistory.h says why a host's undo cannot cover
    // this rig). One USER edit is one step:
    //   - a parameter gesture, begin to end (a knob drag, a switch click, a combo
    //     pick). Host automation sends no gestures, so playback never adds steps.
    //   - anything inside a ScopedUserEdit: the editor wraps each board edit, so
    //     "add a pedal" (board change + engage gesture) is ONE step. setCabChoice,
    //     loadCustomIrFile and the tone bridge's apply wrap themselves.
    // Edits nest; the step is recorded when the outermost one ends. A session load
    // (setStateInformation) clears the history.
    void beginUserEdit();
    void endUserEdit();
    struct ScopedUserEdit {
        explicit ScopedUserEdit(ClipperAudioProcessor& p) : proc(p) { proc.beginUserEdit(); }
        ~ScopedUserEdit() { proc.endUserEdit(); }
        ClipperAudioProcessor& proc;
        JUCE_DECLARE_NON_COPYABLE(ScopedUserEdit)
    };
    bool canUndo() const { return history_.canUndo(); }
    bool canRedo() const { return history_.canRedo(); }
    bool undo();  // false if there was nothing to undo
    bool redo();
    // Bumped whenever the history changes, so the editor can refresh its buttons.
    int historyVersion() const { return historyVersion_.load(); }
    // The whole rig as one value (every parameter, the board, the IR path).
    RigSnapshot rigSnapshot() const;

private:
    // AudioProcessorParameter::Listener. Value changes can arrive on the AUDIO
    // thread and are ignored; gestures are the edit boundaries.
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int index, bool starting) override;
    // Apply one history step: every parameter the step changed goes to its
    // `to` value as a complete gesture (so the host sees and records it too), then
    // the board and the cab if the step changed them. Nothing the step did not
    // touch is written. Never records a step of its own.
    void applyStep(const RigHistory::Step& step);
    RigHistory history_;
    int editDepth_ = 0;
    bool editDiscarded_ = false;  // a session load landed mid-edit
    bool restoring_ = false;
    RigSnapshot editBefore_;
    std::atomic<int> historyVersion_{0};

    std::atomic<bool> meterActive_{false};
    std::atomic<float> inputPeak_{0};
    // Rebuild the selected cab into the engine's spare pair. `immediate` performs
    // the swap on the spot instead of arming it for the audio thread's fade zero,
    // and is legal ONLY where no audio thread is running (the constructor,
    // prepareToPlay).
    // `force` skips the idempotence check below — a USER action (a menu pick, a
    // file load) must always be honoured, even when the request looks identical to
    // the last one, because the world may have changed under it (the IR file was
    // deleted and the player is asking us to try again).
    void applyCabFromState(bool immediate, bool force = false);
    // APVTS listener: the ONLY reason the processor is one. Host automation of
    // cabModel can arrive on the AUDIO thread, and rebuilding a cab means file I/O
    // and allocation — so this just wakes the message thread.
    void parameterChanged(const juce::String& id, float value) override;
    void handleAsyncUpdate() override;  // ...and here is the message thread.

    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();

    // Recompute + publish latency to the host from the current param snapshot.
    void updateLatency(const Params& p);

    // Re-read the board out of the state tree into the packed atomic (after a host
    // state load), creating/repairing the node if it is missing or malformed.
    void syncChainFromState(bool legacyFallback);

    ClipperEngine engine_;
    std::vector<float> monoScratch_, rightScratch_;
    int lastReportedLatency_ = -1;

    // Packed board snapshot for the audio thread (see chainOrder above).
    std::atomic<juce::uint64> packedChain_{0};
    std::atomic<int> chainVersion_{0};

    // Cab-picker presentation state (message thread only).
    juce::String customIrLabel_;  // "" until a custom IR has actually loaded
    juce::String cabNote_;        // "" unless there is something to tell the player
    bool cabFallback_ = false;    // Custom selected, IR missing: the Clean 2x12 plays
    std::atomic<int> cabVersion_{0};
    double engineRate_ = 48000.0;  // the rate an IR must be resampled to
    // What the engine was last ASKED for ("choice|path"). A user's click reaches
    // applyCabFromState twice — once directly, once through the parameter listener's
    // async hop — and without this the second pass would arm a SECOND swap, which
    // the player would hear as two declick fades on one click.
    juce::String lastCabSig_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipperAudioProcessor)
};

}  // namespace clipper::native

#endif  // CLIPPER_NATIVE_PLUGIN_PROCESSOR_H
