// Clipper native shell — headless editor SNAPSHOT tool (dev-only, NOT shipped).
//
// Guarded behind the CMake option CLIPPER_BUILD_SNAPSHOT_TOOL (default OFF), so it
// never links into a release plugin/standalone build. It instantiates the real
// ClipperAudioProcessor + ClipperAudioProcessorEditor and writes
// Component::createComponentSnapshot PNGs of:
//
//   * one shot per AMP VOICE (the visual-pass deliverable),
//   * the NATIVE PARITY scenes: the default board, a full board with every pedal
//     type (cables + lit LEDs), the same board after a reorder, a bypassed pedal,
//     and the amp faces at the smallest and largest window sizes (the overlap /
//     occlusion audit), and
//   * the SCROLLING BOARD scenes (native_scroll_*): a six-pedal board at both
//     scroll extremes and mid-scroll, the rail, the minimum window, and the GOLD
//     'Myth' plate face lit and bypassed.
//
// Run headless under xvfb:
//   xvfb-run -a ./clipper_editor_snap <out-dir>
//
// It sets a few parameters purely so the screenshots read richly; nothing here
// affects the shipped plugin.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <vector>

#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace {
void setParam(juce::AudioProcessorValueTreeState& apvts, const char* id, float denorm) {
    if (auto* p = apvts.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(denorm));
}

bool writeSnapshot(clipper::native::ClipperAudioProcessorEditor& ed, const juce::File& out) {
    juce::Image img = ed.createComponentSnapshot(ed.getLocalBounds(), true, 2.0f);
    if (!img.isValid()) return false;
    out.deleteFile();
    juce::FileOutputStream os(out);
    if (!os.openedOk()) return false;
    juce::PNGImageFormat png;
    return png.writeImageToStream(img, os);
}

int failures = 0;

// A tiny valid .wav so the CUSTOM-IR scenes photograph the real path (decode ->
// mono-ise -> resample -> cap -> engine) rather than a faked label.
bool writeTestIr(const juce::File& f) {
    f.deleteFile();
    juce::AudioBuffer<float> buf(1, 512);
    buf.clear();
    float* d = buf.getWritePointer(0);
    d[0] = 1.0f;
    d[64] = -0.5f;
    d[191] = 0.25f;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> os(f.createOutputStream());
    if (os == nullptr) return false;
    std::unique_ptr<juce::AudioFormatWriter> w(
        wav.createWriterFor(os.get(), 48000.0, 1, 16, {}, 0));
    if (w == nullptr) return false;
    os.release();
    return w->writeFromAudioSampleBuffer(buf, 0, 512);
}

// Check siblings in their own coordinate space. A pedal may be scrolled
// out of view, but its controls must always fit inside its enclosure.
void checkControls(juce::Component& parent, const char* scene) {
    using namespace clipper::native;
    std::vector<juce::Rectangle<int>> controls;
    for (auto* child : parent.getChildren()) {
        if (!child->isVisible()) continue;
        if (dynamic_cast<NeuKnob*>(child) || dynamic_cast<ModeSwitch*>(child) ||
            dynamic_cast<LeverToggle*>(child) || dynamic_cast<PowerControl*>(child) ||
            dynamic_cast<Footswitch*>(child) || dynamic_cast<ChipButton*>(child) ||
            dynamic_cast<juce::ComboBox*>(child)) {
            const auto r = child->getBounds();
            if (!parent.getLocalBounds().contains(r) || r.getWidth() < 16 || r.getHeight() < 16 ||
                std::any_of(controls.begin(), controls.end(),
                            [r](const auto& other) { return r.intersects(other); })) {
                std::printf("FAILED %s control bounds %s\n", scene, r.toString().toRawUTF8());
                ++failures;
            }
            controls.push_back(r);
        } else {
            checkControls(*child, scene);
        }
    }
}

void shoot(clipper::native::ClipperAudioProcessorEditor& ed, const juce::File& dir,
           const char* file, const char* label) {
    ed.refreshFromState();  // synchronous board/face rebuild + relayout
    ed.resized();
    checkControls(ed, file);
    juce::File out = dir.getChildFile(file);
    if (writeSnapshot(ed, out)) {
        std::printf("wrote %s  (%s)\n", out.getFullPathName().toRawUTF8(), label);
    } else {
        std::printf("FAILED to write %s\n", out.getFullPathName().toRawUTF8());
        ++failures;
    }
}
}  // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juceInit;

    const bool checkOnly = argc > 1 && juce::String(argv[1]) == "--check-layout";
    juce::File outDir = (argc > 1) ? juce::File::getCurrentWorkingDirectory().getChildFile(
                                         juce::String(argv[1]))
                                   : juce::File::getCurrentWorkingDirectory();
    if (!checkOnly) outDir.createDirectory();

    using namespace clipper::native;
    const bool standalone = argc > 2 && juce::String(argv[2]) == "--standalone";
    if (standalone)
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    ClipperAudioProcessor proc;
    proc.setRateAndBufferSizeDetails(48000.0, 512);
    proc.prepareToPlay(48000.0, 512);

    // A richer default scene for the shots (does not touch the shipped plugin).
    setParam(proc.apvts, pid::reverb, 0.30f);

    auto editor = std::make_unique<ClipperAudioProcessorEditor>(proc);

    if (checkOnly) {
        const bool hasBridge = std::any_of(editor->getChildren().begin(), editor->getChildren().end(),
            [](auto* c) { return dynamic_cast<ChipButton*>(c) && c->getName() == "Bridge"; });
        if (standalone != hasBridge) ++failures;
        std::vector<int> all;
        for (int type = 0; type < PEDAL_TYPE_COUNT; ++type)
            if (pedalHasFace(type)) all.push_back(type);
        for (auto size : {juce::Point<int>(1040, 560), juce::Point<int>(1360, 640),
                          juce::Point<int>(2400, 1200)}) {
            editor->setSize(size.x, size.y);
            for (const auto& chain : {std::vector<int>{}, ClipperAudioProcessor::defaultChain(), all}) {
                proc.setChainOrder(chain);
                for (int i = 0; i < AMP_MODEL_COUNT; ++i) {
                    setParam(proc.apvts, pid::ampModel, (float)i);
                    editor->refreshFromState();
                    editor->resized();
                    checkControls(*editor, proc.ampModelChoices()[i].toRawUTF8());
                    if ((editor->boardOverflow() > 0) != (chain == all)) ++failures;
                }
            }
        }
        std::printf("Layout checks completed with %d failures\n", failures);
        return failures == 0 ? 0 : 1;
    }

    // ---- 1. NATIVE PARITY scenes ---------------------------------------------
    // The shipped default board: one RAT, guitar straight into the amp.
    proc.setChainOrder(ClipperAudioProcessor::defaultChain());
    setParam(proc.apvts, pid::ampModel, 0.0f);
    shoot(*editor, outDir, "native_parity_default_board.png",
          "default board - one RAT, cables, LED lit");

    // A FULL board: four pedal types in chain order, all engaged. This is the shot
    // that proves add/reorder, the cables, and the LEDs together.
    proc.setChainOrder({PEDAL_RAT, PEDAL_MUFF, PEDAL_TS, PEDAL_PHASER});
    for (const char* id : {pid::ratOn, pid::muffOn, pid::tsOn, pid::phaserOn})
        setParam(proc.apvts, id, 1.0f);
    editor->setSize(1560, 660);
    shoot(*editor, outDir, "native_parity_four_pedals.png",
          "4-pedal board - cables + LEDs lit");

    // The same four, REORDERED (the phaser moved to the front of the chain) — the
    // parity behaviour the fixed chain could never do.
    proc.setChainOrder({PEDAL_PHASER, PEDAL_RAT, PEDAL_MUFF, PEDAL_TS});
    shoot(*editor, outDir, "native_parity_reordered.png",
          "same four, phaser moved to the front");

    // A BYPASSED pedal: its LED goes dark and its knobs dim while the rest stay
    // lit — the engaged state must read at a glance.
    setParam(proc.apvts, pid::muffOn, 0.0f);
    shoot(*editor, outDir, "native_parity_bypassed_pedal.png",
          "Pi bypassed - LED dark, knobs dimmed");
    setParam(proc.apvts, pid::muffOn, 1.0f);

    // All five types at once, at the widest layout (the board's worst case).
    proc.setChainOrder({PEDAL_RAT, PEDAL_SD, PEDAL_TS, PEDAL_MUFF, PEDAL_PHASER});
    setParam(proc.apvts, pid::sdOn, 1.0f);
    editor->setSize(2000, 700);
    shoot(*editor, outDir, "native_parity_full_board_large.png",
          "all five pedals, large window");

    // The SMALLEST window with a crowded board. This used to be the SQUEEZE audit —
    // the window's minimum grew until the board fitted. It is now the SCROLL audit:
    // the window stays at 1040 and the board runs off the edge.
    editor->setSize(1040, 560);
    shoot(*editor, outDir, "native_parity_full_board_small.png",
          "all five pedals, minimum window - the board scrolls instead");

    // ---- 1b. the SCROLLING BOARD + the RAIL + the GOLD pedal ------------------
    // The board no longer grows the window; it scrolls inside a viewport while the
    // INPUT card and the AMP face stay pinned outside it. These shots are the proof:
    // overflow, the rail the pedals stand on, and the boundary cables at both scroll
    // extremes. `shootScrolled` parks the board at a proportion of its overflow.
    auto shootScrolled = [&](const char* file, const char* label, double proportion) {
        editor->refreshFromState();
        editor->resized();
        editor->setBoardScroll(proportion);
        shoot(*editor, outDir, file, label);
    };

    // The shipped default board, now sitting on the rail with room to spare.
    proc.setChainOrder(ClipperAudioProcessor::defaultChain());
    setParam(proc.apvts, pid::ampModel, 0.0f);
    editor->setSize(1360, 640);
    shootScrolled("native_scroll_default_board.png",
                  "default board - one RAT on the rail, board fits (no scrollbar)", 0.0);

    // ALL SEVEN types at once — the board the old grow-the-window build would have
    // demanded ~1622 px of desk for. Photographed mid-scroll, so the rail runs off
    // both edges and both boundary cables terminate at their grommets.
    const std::vector<int> full = {PEDAL_RAT,  PEDAL_SD,     PEDAL_TS,
                                   PEDAL_MUFF, PEDAL_PHASER, PEDAL_GOLD,
                                   PEDAL_COMP};
    proc.setChainOrder(full);
    for (const char* id : {pid::ratOn, pid::sdOn, pid::tsOn, pid::muffOn, pid::phaserOn,
                           pid::goldOn, pid::compOn})
        setParam(proc.apvts, id, 1.0f);
    shootScrolled("native_scroll_six_pedals_midscroll.png",
                  "full board mid-scroll - rail overflows, edge veils on both sides",
                  0.5);
    shootScrolled("native_scroll_six_pedals_start.png",
                  "the same board, scrolled hard left - input cable reaches the first pedal",
                  0.0);
    shootScrolled("native_scroll_six_pedals_end.png",
                  "the same board, scrolled hard right - last pedal meets the amp cable",
                  1.0);
    if (editor->boardOverflow() <= 0) {
        std::printf("FAILED: the full board did not overflow the viewport\n");
        ++failures;
    }

    // The SMALLEST window with that same full board: the fixed INPUT card and
    // the full AMP face still stand outside a board that is mostly off screen.
    editor->setSize(1040, 560);
    shootScrolled("native_scroll_small_window.png",
                  "minimum window - fixed input + amp, board scrolled", 0.45);

    // The M13.1 "Squash" compressor's face: the first TWO-knob box on the board,
    // alone so the two-vs-three knob morphology cue is unmistakable.
    proc.setChainOrder({PEDAL_COMP});
    editor->setSize(1120, 700);
    shootScrolled("native_scroll_comp_face.png",
                  "the 'Squash' compressor - two knobs, teal accent", 0.0);

    // The GOLD pedal's face, close enough to judge: the engraved nameplate, the
    // hairline gold rules, the round stomp. Alone on the board so nothing crowds it.
    proc.setChainOrder({PEDAL_GOLD});
    editor->setSize(1120, 700);
    shootScrolled("native_scroll_gold_face.png",
                  "the GOLD 'Myth' plate face - engraved nameplate, gold accent", 0.0);

    // The gold box BYPASSED: the LED goes dark, the knobs dim, and the engraving
    // fades with them — the plate has to read as off, not merely unlit.
    setParam(proc.apvts, pid::goldOn, 0.0f);
    shootScrolled("native_scroll_gold_bypassed.png",
                  "Myth bypassed - engraving and LED both go quiet", 0.0);
    setParam(proc.apvts, pid::goldOn, 1.0f);

    // ---- 2. the amp voices (the original visual-pass deliverable) -------------
    struct Voice {
        int index;
        const char* file;
        const char* label;
    };
    const Voice voices[] = {{0, "clipper_native_clean120.png", "Clean 120"},
                            {1, "clipper_native_eight_hundred.png", "Eight Hundred"},
                            {2, "clipper_native_twin.png", "Twin Sixty-Five"},
                            {3, "clipper_native_thirty.png", "Thirty"},
                            {4, "clipper_native_overdrive.png", "Overdrive 120"},
                            {5, "clipper_native_rockerverb.png", "Rocker Verb"},
                            {6, "clipper_native_mesa.png", "Dual Rectifier"},
                            {7, "clipper_native_cadet.png", "Cadet"}};
    static_assert(sizeof(voices) / sizeof(voices[0]) == AMP_MODEL_COUNT,
                  "Add a snapshot scene for each amp voice");

    proc.setChainOrder({PEDAL_RAT, PEDAL_SD});
    editor->setSize(1360, 640);
    for (const auto& v : voices) {
        setParam(proc.apvts, pid::ampModel, (float)v.index);
        shoot(*editor, outDir, v.file, v.label);
    }

    // ---- 3. the amp-face audit (the chorus-row overlap fix) ------------------
    setParam(proc.apvts, pid::ampModel, 0.0f);
    setParam(proc.apvts, pid::chorusMode, 1.0f);
    shoot(*editor, outDir, "native_parity_clean120_chorus.png",
          "Clean 120 chorus row - divider clear of the knobs");
    editor->setSize(1040, 560);
    shoot(*editor, outDir, "native_parity_clean120_chorus_small.png",
          "Clean 120 chorus row, minimum window");
    editor->setSize(2000, 1000);
    shoot(*editor, outDir, "native_parity_clean120_chorus_large.png",
          "Clean 120 chorus row, maximum window");

    // The Twin's tremolo row shares the same divider code path — audit it too.
    setParam(proc.apvts, pid::ampModel, 2.0f);
    editor->setSize(1360, 640);
    shoot(*editor, outDir, "native_parity_twin_tremolo.png",
          "Twin tremolo row - same divider band");

    // ---- 4. BOTH THEMES x every amp voice (visual pass 3) --------------------
    // The editor ships the web's two token contexts. The mode is set with
    // persist=false so photographing them never rewrites the user's own setting.
    // The board carries two pedals so the pinned-dark chassis (which must NOT move
    // between themes) and its cast shadow on the rail are in every frame.
    {
        proc.setChainOrder({PEDAL_RAT, PEDAL_SD});
        editor->setSize(1360, 640);
        setParam(proc.apvts, pid::chorusMode, 1.0f);
        struct ThemeShot {
            clipper::native::skin::ThemeMode mode;
            const char* tag;
        };
        const ThemeShot themes[] = {{clipper::native::skin::ThemeMode::Light, "light"},
                                    {clipper::native::skin::ThemeMode::Dark, "dark"}};
        for (const auto& t : themes) {
            editor->setThemeMode(t.mode, /*persist=*/false);
            for (const auto& v : voices) {
                setParam(proc.apvts, pid::ampModel, (float)v.index);
                const juce::String file =
                    juce::String("native_theme_") + t.tag + "_" +
                    juce::String(v.file).replace("clipper_native_", "");
                shoot(*editor, outDir, file.toRawUTF8(),
                      (juce::String(v.label) + " - " + t.tag + " theme").toRawUTF8());
            }
        }
        // The full six-pedal board in each theme: the rail, the edge veils, the
        // cables and the pedal cast shadows all have to survive the flip.
        proc.setChainOrder(full);
        setParam(proc.apvts, pid::ampModel, 1.0f);
        for (const auto& t : themes) {
            editor->setThemeMode(t.mode, /*persist=*/false);
            editor->refreshFromState();
            editor->resized();
            editor->setBoardScroll(0.5);
            shoot(*editor, outDir,
                  (juce::String("native_theme_") + t.tag + "_board.png").toRawUTF8(),
                  (juce::String("6-pedal board mid-scroll - ") + t.tag + " theme")
                      .toRawUTF8());
        }
        editor->setThemeMode(clipper::native::skin::ThemeMode::Light, /*persist=*/false);
    }

    // ---- 4b. the DISCRETE-CONTROL pedals (2026-08-25) ------------------------
    // The four pedal slots the models QUANTIZE: the Cellar's nine-position drop
    // selector and the three two-state MODE switches. They were all drawn as 0-100
    // dials until this pass, so the readout named nothing — "the cellar pedal knob
    // is a pain, it's a drop pedal give me semitones not a 0-100 knob". Nothing had
    // ever photographed these cards, which is part of why it survived.
    {
        proc.setChainOrder({PEDAL_DROP, PEDAL_OPTO});
        editor->setSize(1360, 640);
        setParam(proc.apvts, pid::ampModel, 6.0f);
        shoot(*editor, outDir, "native_discrete_controls.png",
              "Cellar drop selector + the three MODE switches - named positions");
        // The far end of the drop selector: OCT+DRY, the position that sums the dry
        // signal back in and reads as "the pitch jumped back up" if it is unlabelled.
        setParam(proc.apvts, pid::dropAmount, 1.0f);
        shoot(*editor, outDir, "native_discrete_drop_octdry.png",
              "Cellar at the last detent - OCT+DRY, named rather than \"100\"");
        setParam(proc.apvts, pid::dropAmount, 0.0f);
    }

    // Dense layout at minimum host size and a three-pedal spread.
    editor->setThemeMode(skin::ThemeMode::Light, false);
    editor->setSize(1040, 560);
    proc.setChainOrder({PEDAL_EQ});
    setParam(proc.apvts, pid::eqOn, 1);
    setParam(proc.apvts, pid::ampModel, 6);
    shoot(*editor, outDir, "native_compact_eq.png", "Decade and Dual Rectifier");
    editor->setThemeMode(skin::ThemeMode::Dark, false);
    editor->setSize(1480, 660);
    proc.setChainOrder({PEDAL_TS, PEDAL_MUFF, PEDAL_DELAY});
    for (auto id : {pid::tsOn, pid::muffOn, pid::delayOn}) setParam(proc.apvts, id, 1);
    setParam(proc.apvts, pid::ampModel, 1);
    shoot(*editor, outDir, "native_stack.png", "Eight Hundred with three pedals");

    // ---- 5. the CAB / IR PICKER, in BOTH themes (2026-07-31) -----------------
    // The chip sits under the Cab lever on the amp card and says which cabinet is in
    // the room. Four states are worth photographing: both built-ins, a loaded custom
    // IR (the label becomes the file name), and the missing-file FALLBACK, whose
    // note under the chip is the whole error surface — there is no dialog.
    {
        using clipper::native::skin::ThemeMode;
        proc.setChainOrder({PEDAL_RAT});
        editor->setSize(1360, 640);
        setParam(proc.apvts, pid::ampModel, 2.0f);  // the Twin: Bright + Cab + Power
        setParam(proc.apvts, pid::chorusMode, 1.0f);

        const juce::File irDir =
            juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getChildFile("clipper_cab_snapshot");
        irDir.createDirectory();
        const juce::File ir = irDir.getChildFile("Greenback 4x12 A.wav");
        if (!writeTestIr(ir)) {
            std::printf("FAILED to write the snapshot IR fixture\n");
            ++failures;
        }

        const struct { ThemeMode mode; const char* tag; } themes2[] = {
            {ThemeMode::Light, "light"}, {ThemeMode::Dark, "dark"}};
        for (const auto& t : themes2) {
            editor->setThemeMode(t.mode, /*persist=*/false);

            proc.setCabChoice(clipper::native::CAB_CLEAN212);
            shoot(*editor, outDir,
                  (juce::String("native_cab_clean212_") + t.tag + ".png").toRawUTF8(),
                  (juce::String("cab picker: Clean 2x12 - ") + t.tag + " theme").toRawUTF8());

            proc.setCabChoice(clipper::native::CAB_BRIT412);
            shoot(*editor, outDir,
                  (juce::String("native_cab_brit412_") + t.tag + ".png").toRawUTF8(),
                  (juce::String("cab picker: Brit 4x12 - ") + t.tag + " theme").toRawUTF8());

            proc.loadCustomIrFile(ir);
            shoot(*editor, outDir,
                  (juce::String("native_cab_custom_") + t.tag + ".png").toRawUTF8(),
                  (juce::String("cab picker: a loaded custom IR - ") + t.tag + " theme")
                      .toRawUTF8());

            // Pull the file out from under the session and re-apply: the fallback
            // note is what a player sees when a drive is not mounted.
            ir.deleteFile();
            proc.setCabChoice(clipper::native::CAB_CUSTOM);
            shoot(*editor, outDir,
                  (juce::String("native_cab_missing_") + t.tag + ".png").toRawUTF8(),
                  (juce::String("cab picker: missing IR -> Clean 2x12 + note - ") + t.tag +
                   " theme").toRawUTF8());
            writeTestIr(ir);  // put it back for the next theme's pass
        }
        // The MINIMUM window with the Twin's modulation row: the tightest place the
        // chip has to live, because the divider line is directly beneath it.
        editor->setThemeMode(ThemeMode::Light, /*persist=*/false);
        proc.loadCustomIrFile(ir);
        editor->setSize(1040, 560);
        shoot(*editor, outDir, "native_cab_small_window.png",
              "cab picker at the 1040x560 minimum - chip clear of the tremolo divider");
        editor->setSize(1360, 640);

        irDir.deleteRecursively();
    }

    editor = nullptr;
    return failures == 0 ? 0 : 1;
}
