cmake_minimum_required(VERSION 3.22)

# Clipper native shell: a JUCE audio plugin (Standalone + VST3 + AU) + a console
# "identical-core" test, all wrapping the IDENTICAL portable C++ DSP core (../core)
# — a re-wrap, not a rewrite. See docs/DEVELOPMENT.md "Native app (JUCE)".
project(clipper_native VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# --- Build git hash (shown in the editor corner) -----------------------------
# Configured at CMake time; falls back to "dev" outside a git checkout.
set(CLIPPER_GIT_HASH "dev")
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        OUTPUT_VARIABLE _git_hash
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(_git_hash)
        set(CLIPPER_GIT_HASH "${_git_hash}")
    endif()
endif()
message(STATUS "Clipper native build hash: ${CLIPPER_GIT_HASH}")

# --- The portable DSP core (consumed AS-IS; no modifications) -----------------
# Adds the clipper_dsp target (RatModel/SdModel/AmpModel/ChorusModel/Cab*/…). Core
# also builds its own ctest suites; that is harmless here and proves nothing broke.
#
# The VST3/AU wrappers are SHARED modules, so every object linked into them must be
# position-independent. clipper_dsp is a STATIC lib in core/CMakeLists.txt (no -fPIC
# there); rather than edit core, request PIC globally here BEFORE adding it, so the
# core targets are compiled -fPIC for the shared-module link. Additive, core-source
# untouched.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../core ${CMAKE_CURRENT_BINARY_DIR}/core)

# --- JUCE (FetchContent, PINNED) ---------------------------------------------
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4        # pinned; a recent JUCE 8 release
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# --- The shared native code (engine + plugin + editor) -----------------------
# juce_add_plugin creates the shared-code target `Clipper` plus the format wrappers
# Clipper_Standalone / Clipper_VST3 / (Clipper_AU on Apple).
set(CLIPPER_FORMATS Standalone VST3)
if(APPLE)
    list(APPEND CLIPPER_FORMATS AU)   # AudioUnit is macOS-only (Logic target)
endif()

juce_add_plugin(Clipper
    PRODUCT_NAME "Clipper"
    COMPANY_NAME "Clipper"
    BUNDLE_ID "com.clipper.native"
    PLUGIN_MANUFACTURER_CODE Clpr
    PLUGIN_CODE Clp1
    FORMATS ${CLIPPER_FORMATS}
    IS_SYNTH FALSE
    # Without this the macOS Standalone gets NO input at all — the OS silently
    # denies the device (any input, muted or not) because the app never asks
    # for mic permission. Injects NSMicrophoneUsageDescription + the runtime
    # permission request. (Field bug: "audio doesn't work at all" on Mac.)
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Clipper needs your audio interface to hear the guitar."
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_STEP FALSE
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(Clipper PRIVATE
    src/ClipperEngine.cpp
    src/PluginProcessor.cpp
    src/CabIrFile.cpp
    src/ClipperLookAndFeel.cpp
    src/UiSound.cpp
    src/PedalCard.cpp
    src/ToneBridge.cpp
    src/ToneControls.cpp
    src/RigHistory.cpp
    src/PluginEditor.cpp)

target_compile_definitions(Clipper PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    CLIPPER_GIT_HASH="${CLIPPER_GIT_HASH}")

target_link_libraries(Clipper PRIVATE
    clipper_dsp
    juce::juce_audio_utils)
target_link_libraries(Clipper PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# --- Identical-core console test ---------------------------------------------
# A JUCE console app so it can instantiate the real ClipperAudioProcessor. It
# compares the plugin's stereo output against a from-scratch chain built from the
# core classes directly (RatModel/SdModel/AmpModel/Cab*/OutputLimiter). Linking
# `Clipper` (shared code) brings ClipperAudioProcessor + all JUCE modules; linking
# clipper_dsp gives the reference chain the same core classes.
juce_add_console_app(clipper_identical_test PRODUCT_NAME clipper_identical_test)
target_sources(clipper_identical_test PRIVATE tests/identical_core_test.cpp)
target_link_libraries(clipper_identical_test PRIVATE
    Clipper
    clipper_dsp
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
target_include_directories(clipper_identical_test PRIVATE src)

# --- Chain-edit (declick) console test ---------------------------------------
# Drives ClipperEngine directly (no JUCE needed for the engine itself) and asserts
# that reordering / bypassing / adding / removing a pedal MID-SIGNAL never steps the
# output beyond the 6 ms declick envelope — and that a knob move never arms it.
juce_add_console_app(clipper_chain_edit_test PRODUCT_NAME clipper_chain_edit_test)
target_sources(clipper_chain_edit_test PRIVATE
    tests/chain_edit_test.cpp
    src/ClipperEngine.cpp)
target_link_libraries(clipper_chain_edit_test PRIVATE
    clipper_dsp
    juce::juce_recommended_config_flags)
target_include_directories(clipper_chain_edit_test PRIVATE src)

# --- Cab/IR picker STATE test -------------------------------------------------
# Drives the real ClipperAudioProcessor: the cab choice (a parameter) and the custom
# IR's path (a state-tree property, NOT a parameter) must round-trip through
# get/setStateInformation like a DAW session, a missing IR must fall back to the
# Clean 2x12 with a note, and the reported latency must not move for any cab.
juce_add_console_app(clipper_cab_state_test PRODUCT_NAME clipper_cab_state_test)
target_sources(clipper_cab_state_test PRIVATE tests/cab_state_test.cpp)
target_link_libraries(clipper_cab_state_test PRIVATE
    Clipper
    clipper_dsp
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
target_include_directories(clipper_cab_state_test PRIVATE src)

# AMP VOICE REACHABILITY (docs §71). M10.4 wired the Mesa into ClipperEngine and
# left the plugin's kAmpModelChoices at six entries, so the Choice parameter could
# not express voice 6 and the amp was unreachable from every host — while every
# other suite stayed green, because identical_core_test can only compare voices it
# can SELECT. This asserts the parameter offers exactly AMP_MODEL_COUNT voices,
# that selecting the Mesa renders the Mesa rather than the fall-through Clean 120,
# and that its three switch parameters reach the engine.
juce_add_console_app(clipper_amp_voice_test PRODUCT_NAME clipper_amp_voice_test)
target_sources(clipper_amp_voice_test PRIVATE tests/amp_voice_test.cpp)
target_link_libraries(clipper_amp_voice_test PRIVATE
    Clipper
    clipper_dsp
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
target_include_directories(clipper_amp_voice_test PRIVATE src)

# UNDO / REDO (RigHistory.h). Drives the real ClipperAudioProcessor through the same
# gestures and ScopedUserEdits the editor uses: knob drags, board edits, an IR load,
# automation (which must record nothing), session loads and the 64-step cap.
juce_add_console_app(clipper_undo_test PRODUCT_NAME clipper_undo_test)
target_sources(clipper_undo_test PRIVATE tests/undo_test.cpp)
target_link_libraries(clipper_undo_test PRIVATE
    Clipper
    clipper_dsp
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
target_include_directories(clipper_undo_test PRIVATE src)

enable_testing()
add_test(NAME clipper_identical_core COMMAND clipper_identical_test)
add_test(NAME clipper_chain_edit COMMAND clipper_chain_edit_test)
# NOTE for whoever adds a test here: the native CI job filters with
# -R 'clipper_identical_core|clipper_chain_edit|clipper_cab_state' (the native build
# registers the CORE's tests too, without building them), AND builds an explicit
# --target list. A new entry must be added to BOTH or ctest reports it "Not Run" and
# exits 8 — adding it to the filter alone is what turned this job red on PR #35.
add_test(NAME clipper_cab_state COMMAND clipper_cab_state_test)
add_test(NAME clipper_amp_voice COMMAND clipper_amp_voice_test)
add_test(NAME clipper_undo COMMAND clipper_undo_test)

# --- Dev-only editor SNAPSHOT tool (NOT shipped) -----------------------------
# A headless console app that opens the real editor and writes a
# Component::createComponentSnapshot PNG per amp voice — the visual-pass
# deliverable. Guarded behind CLIPPER_BUILD_SNAPSHOT_TOOL (default OFF) so it never
# links into a release plugin/standalone build. Build + run headless under xvfb:
#   cmake -B build -DCLIPPER_BUILD_SNAPSHOT_TOOL=ON && cmake --build build --target clipper_editor_snap
#   xvfb-run -a build/.../clipper_editor_snap <out-dir>
option(CLIPPER_BUILD_SNAPSHOT_TOOL "Build the dev-only headless editor snapshot tool" OFF)
if(CLIPPER_BUILD_SNAPSHOT_TOOL)
    juce_add_console_app(clipper_editor_snap PRODUCT_NAME clipper_editor_snap)
    target_sources(clipper_editor_snap PRIVATE tools/editor_snapshot.cpp)
    target_compile_definitions(clipper_editor_snap PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        CLIPPER_GIT_HASH="${CLIPPER_GIT_HASH}")
    target_link_libraries(clipper_editor_snap PRIVATE
        Clipper
        clipper_dsp
        juce::juce_audio_utils
        juce::juce_gui_basics
        juce::juce_recommended_config_flags)
    target_include_directories(clipper_editor_snap PRIVATE src)
    add_test(NAME clipper_editor_layout COMMAND clipper_editor_snap --check-layout)
    add_test(NAME clipper_standalone_layout COMMAND clipper_editor_snap --check-layout --standalone)
endif()

# Use the JUCE objects already in Clipper's shared-code archive.
add_executable(clipper_bridge_test tests/tone_bridge_test.cpp)
target_include_directories(clipper_bridge_test PRIVATE src "${JUCE_MODULES_DIR}")
target_compile_definitions(clipper_bridge_test PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1)
target_link_libraries(clipper_bridge_test PRIVATE Clipper clipper_dsp)
add_test(NAME clipper_bridge COMMAND clipper_bridge_test)
set_tests_properties(clipper_bridge PROPERTIES TIMEOUT 30)
