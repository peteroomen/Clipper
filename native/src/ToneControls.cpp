#include "ToneControls.h"

namespace clipper::native {
namespace {
using namespace pid;
constexpr const char* controls[] = {bass, middle, treble, reverb, jcmGain, jcmPresence};
constexpr const char* observed[] = {ampModel, ampOn, cab, bright, volume, jcmMaster,
                                    sdOn, sdDrive, sdLevel, sdTone, chorusMode};
}

ToneControls::Patch ToneControls::apply(const Patch& patch) {
    // A preset or a bridge edit is ONE step in the plug-in's own history too.
    ClipperAudioProcessor::ScopedUserEdit edit(proc);
    Patch before;
    for (const auto& [id, value] : patch.values) {
        auto* p = proc.apvts.getParameter(id);
        before.values[id] = p->convertFrom0to1(p->getValue());
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(value));
        p->endChangeGesture();
    }
    if (patch.board) {
        before.board = proc.chainOrder();
        proc.setChainOrder(*patch.board);
    }
    if (patch.cabinet) {
        before.cabinet = proc.cabChoice();
        proc.setCabChoice(*patch.cabinet);
    }
    return before;
}

juce::String ToneControls::state() const {
    auto* object = new juce::DynamicObject();
    juce::var result(object);
    auto* knobs = new juce::DynamicObject();
    object->setProperty("settings", juce::var(knobs));
    juce::Array<juce::var> writable, board;
    for (auto id : controls) {
        writable.add(id);
        knobs->setProperty(id, proc.apvts.getRawParameterValue(id)->load());
    }
    for (auto id : observed)
        knobs->setProperty(id, proc.apvts.getRawParameterValue(id)->load());
    for (int pedal : proc.chainOrder()) board.add(pedal);
    object->setProperty("chain", board);
    object->setProperty("controls", writable);
    object->setProperty("cabinet", proc.cabChoice());
    object->setProperty("canUndo", previous.has_value());
    object->setProperty("amp", proc.ampModelChoices()[static_cast<int>(
        proc.apvts.getRawParameterValue(pid::ampModel)->load())]);
    object->setProperty("presets", juce::Array<juce::var>{"paranoid", "downtown", "rhythm", "fills", "texture"});
    return juce::JSON::toString(result, true);
}

juce::String ToneControls::operator()(const juce::String& command) {
    jassert(juce::MessageManager::getInstance()->isThisTheMessageThread());
    using namespace pid;
    if (command == "state") return state();
    if (command == "undo") {
        if (!previous) return {};
        apply(*previous);
        previous.reset();
        return state();
    }
    Patch patch;
    if (command == "preset/paranoid") {
        // Early heavy rock approximation using the available British head and SD.
        patch.board = std::vector<int>{PEDAL_SD};
        patch.cabinet = CAB_BRIT412;
        patch.values = {{ampOn, 1}, {ampModel, AMP_JCM800}, {cab, 1},
                        {sdOn, 1}, {sdDrive, .15f}, {sdTone, .65f}, {sdLevel, .42f},
                        {jcmGain, .64f}, {jcmMaster, .24f}, {jcmPresence, .54f},
                        {bass, .40f}, {middle, .76f}, {treble, .62f}, {reverb, 0},
                        {chorusMode, 0}, {bright, 0}};
    } else if (command == "preset/downtown") {
        patch.board = std::vector<int>{};
        patch.cabinet = CAB_CLEAN212;
        patch.values = {{ampOn, 1}, {ampModel, AMP_TWIN}, {cab, 1},
                        {volume, .35f}, {bright, 1}, {bass, .36f}, {middle, .52f},
                        {treble, .65f}, {reverb, .14f}, {chorusMode, 0}};
    } else if (command == "preset/rhythm") {
        patch.board = std::vector<int>{PEDAL_COMP};
        patch.cabinet = CAB_CLEAN212;
        patch.values = {{ampOn, 1}, {ampModel, AMP_TWIN}, {cab, 1},
                        {compOn, 1}, {compSustain, .32f}, {compLevel, .5f},
                        {volume, .40f}, {bright, 1}, {bass, .45f}, {middle, .50f},
                        {treble, .55f}, {reverb, .09f}, {chorusMode, 0}};
    } else if (command == "preset/fills") {
        patch.board = std::vector<int>{};
        patch.cabinet = CAB_CLEAN212;
        patch.values = {{ampOn, 1}, {ampModel, AMP_AC30}, {cab, 1},
                        {volume, .58f}, {bass, .45f}, {treble, .55f},
                        {jcmPresence, .40f}, {reverb, .13f}, {chorusMode, 0}};
    } else if (command == "preset/texture") {
        patch.board = std::vector<int>{};
        patch.cabinet = CAB_TWEED8;
        patch.values = {{ampOn, 1}, {ampModel, AMP_CHAMP}, {cab, 1}, {champVolume, .19f}};
    } else if (command.startsWith("set/")) {
        auto path = command.substring(4);
        auto id = path.upToFirstOccurrenceOf("/", false, false);
        auto digits = path.fromFirstOccurrenceOf("/", false, false);
        if (digits.isEmpty() || digits.length() > 3 || !digits.containsOnly("0123456789")
            || digits.getIntValue() > 100) return {};
        for (auto allowed : controls)
            if (id == allowed) patch.values[id] = (float)digits.getIntValue() / 100.0f;
        if (patch.values.empty()) return {};
    } else return {};
    previous = apply(patch);
    return state();
}
}  // namespace clipper::native
