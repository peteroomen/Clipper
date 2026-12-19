#include "PluginEditor.h"
#include "ToneControls.h"
#include "Hardware.h"

#ifndef CLIPPER_GIT_HASH
#define CLIPPER_GIT_HASH "dev"
#endif

namespace clipper::native {

namespace {
constexpr int kMargin = 18;
// The gap BETWEEN chain units is wider than the general gap: a patch cable needs a
// span to sag across, or it reads as a smudge between two touching boxes.
constexpr int kChainGap = 34;
constexpr int kTopBar = 70;
constexpr int kInputW = 106;
constexpr int kTrayW = 174;
constexpr int kAmpMinW = 396;
// A pedal card's width scales with its knob count (the phaser's one-knob face is
// genuinely narrower — its morphology). Cards now ALWAYS take this width: they never
// squeeze, because a crowded board scrolls instead of grinding its pedals into
// slivers. That is the whole point of the viewport.
constexpr int kPedalMaxW = 222;
constexpr int kPedalMinW = 180;
constexpr int kMinWidth = 1040;
constexpr int kMinHeight = 560;

// The scrolled content's own margins, so the rail's rounded ends and the first
// card's cast shadow have somewhere to sit instead of being clipped at x=0.
constexpr int kRailPad = 20;
// How much rail shows BELOW the cards — the lip a real pedalboard leaves in front.
constexpr int kRailLip = 26;
// How far the rail rides UP behind the cards. Only the slivers between enclosures
// and this lip are ever visible, which is exactly how a loaded board looks.
constexpr int kRailRise = 84;
constexpr int kScrollBarH = 11;
// Drag auto-scroll: how close to the viewport edge starts the pump, and how far each
// tick slides the board.
constexpr int kAutoScrollEdge = 56;
constexpr int kAutoScrollStep = 22;
constexpr int kAutoScrollMs = 24;
// The edge veil's width (the "more board that way" affordance).
constexpr int kFadeW = 34;
// The cab/IR picker chip under the amp's Cab lever: caption line, chip, and the
// note line that only appears when something needs saying.
constexpr int kCabChipH = 26;
constexpr int kCabCaptionH = 13;
constexpr int kCabNoteH = 26;
const juce::String kCabMenuClean = juce::String::fromUTF8("Clean 2\xc3\x97" "12");
const juce::String kCabMenuBrit = juce::String::fromUTF8("Brit 4\xc3\x97" "12");
const juce::String kCabMenuOrange = juce::String::fromUTF8("Orange 4\xc3\x97" "12");

int preferredPedalWidth(int type) {
    const int knobs = (int)pedalFace(type).knobs.size();
    // The GOLD box's engraved nameplate needs its tracking to breathe, so the plate
    // face is the one card that asks for more than the knob count implies.
    if (type == PEDAL_EQ) return 338;
    if (pedalFace(type).layout == PedalFace::Layout::Plate) return 236;
    return juce::jlimit(kPedalMinW, kPedalMaxW, 46 + 56 * knobs);
}
}  // namespace

void BoardEdgeFade::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    const float w = juce::jmin((float)kFadeW, r.getWidth() * 0.25f);
    // Fades to the bench, not to white: the board reads as passing UNDER the edge of
    // the working area rather than being wiped out by a gradient. Theme-resolved, so
    // a dark bench veils to charcoal rather than to porcelain.
    const juce::Colour bench = skin::ground();
    if (left_) {
        juce::ColourGradient grad(bench.withAlpha(0.72f), r.getX(), 0.0f,
                                  bench.withAlpha(0.0f), r.getX() + w, 0.0f, false);
        g.setGradientFill(grad);
        g.fillRect(r.withWidth(w));
    }
    if (right_) {
        juce::ColourGradient grad(bench.withAlpha(0.72f), r.getRight(), 0.0f,
                                  bench.withAlpha(0.0f), r.getRight() - w, 0.0f, false);
        g.setGradientFill(grad);
        g.fillRect(r.withTrimmedLeft((int)(r.getWidth() - w)));
    }
}

ClipperAudioProcessorEditor::ClipperAudioProcessorEditor(ClipperAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), proc_(p) {
    setLookAndFeel(&lnf_);

    // ---- THEME (visual pass 3) -------------------------------------------------
    // Resolve before ANY widget is constructed with an accent or a scheme: the
    // saved mode, then the OS state Auto may defer to.
    themeMode_ = skin::loadThemeMode();
    skin::setThemeMode(themeMode_);
    skin::setSystemDark(juce::Desktop::getInstance().isDarkModeActive());
    juce::Desktop::getInstance().addDarkModeSettingListener(this);

    // ---- knob helper: name, accent, visible + APVTS slider attachment ----------
    auto knob = [this](NeuKnob& k, std::unique_ptr<SliderAttach>& at, const char* id,
                       const juce::String& nm, juce::Colour ac) {
        k.setName(nm);
        k.setAccent(ac);
        addAndMakeVisible(k);
        at = std::make_unique<SliderAttach>(proc_.apvts, id, k.slider());
    };

    // ---- INPUT ----------------------------------------------------------------
    knob(inputTrim_, inputTrimAttach_, pid::inputTrim, "Trim",
         hardware::amber);

    // ---- THE BOARD ------------------------------------------------------------
    // Cards are built from the processor's chain (see rebuildBoard); the gear tray
    // adds whatever is not on the board yet. Both live inside the SCROLLED content,
    // so the board can be any length without the window growing.
    boardContent_.onPaint = [this](juce::Graphics& g) { paintBoardContent(g); };
    boardView_.setViewedComponent(&boardContent_, false);
    // Horizontal only. The vertical axis is the card's own business; letting the
    // board scroll vertically would just let a user lose the pedals off the top.
    boardView_.setScrollBarsShown(false, true);
    boardView_.setScrollBarThickness(kScrollBarH);
    // A plain wheel with no horizontal component still scrolls the board: JUCE routes
    // deltaY to the x axis when x is the only scrollable one, which is what makes a
    // mouse (not just a trackpad) able to reach the far end of a long chain.
    boardView_.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    boardView_.onScroll = [this] {
        updateScrollButtons();
        // The boundary cables are drawn by the EDITOR but end inside the content, so
        // they have to be re-struck every time the content moves.
        repaint();
        const int hidden = boardOverflow();
        const int at = boardView_.getViewPositionX();
        boardFade_.setEdges(hidden > 0 && at > 0, hidden > 0 && at < hidden);
    };
    addAndMakeVisible(boardView_);
    addAndMakeVisible(boardFade_);  // added AFTER the viewport, so it veils it

    trayAdd_.setTint(hardware::amber);
    addAndMakeVisible(trayAdd_);
    addChildComponent(scrollBack_);
    addChildComponent(scrollForward_);
    scrollBack_.setTooltip("Scroll to earlier pedals");
    scrollForward_.setTooltip("Scroll to later pedals");
    scrollBack_.onClick = [this] {
        boardView_.setViewPosition(juce::jmax(0, boardView_.getViewPositionX() - 246), 0);
    };
    scrollForward_.onClick = [this] {
        boardView_.setViewPosition(juce::jmin(boardOverflow(), boardView_.getViewPositionX() + 246), 0);
    };
    for (auto& add : quickAdd_) boardContent_.addAndMakeVisible(add);
    inputTrim_.showTrimDb();
    trayAdd_.setTooltip("Browse available pedals");
    cabChip_.setTooltip("Choose a speaker cabinet or load an impulse response");
    themeChip_.setTooltip("Cycle between system, light and dark");
    oversampleBox_.setTooltip("Higher oversampling reduces aliasing and uses more CPU");
    for (juce::Component* control : std::initializer_list<juce::Component*>{
             &bright_, &cab_, &power_, &chorusMode_, &mesaRectSw_, &mesaPowerSw_})
        control->setMouseCursor(juce::MouseCursor::PointingHandCursor);
    trayAdd_.onClick = [this] { showTrayMenu(); };

    for (auto* chip : {&undoChip_, &redoChip_}) {
        chip->setTint(skin::ink);
        addAndMakeVisible(*chip);
    }
    undoChip_.setTooltip(juce::String("Undo the last change (") +
                         juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0).getTextDescriptionWithIcons() + ")");
    redoChip_.setTooltip(juce::String("Redo (") +
                         juce::KeyPress('z', juce::ModifierKeys::commandModifier |
                                                 juce::ModifierKeys::shiftModifier, 0)
                             .getTextDescriptionWithIcons() + ")");
    undoChip_.onClick = [this] { stepHistory(false); };
    redoChip_.onClick = [this] { stepHistory(true); };
    // Wanting focus lets a click on the bench take it, so Command-Z lands here
    // rather than in a component that has no use for it.
    setWantsKeyboardFocus(true);

    autoScroll_.onTick = [this] {
        if (draggingCard_ < 0) {
            autoScroll_.stopTimer();
            return;
        }
        const int visW = boardView_.getMaximumVisibleWidth();
        int dir = 0;
        if (dragViewX_ < kAutoScrollEdge) dir = -1;
        else if (dragViewX_ > visW - kAutoScrollEdge) dir = 1;
        if (dir == 0) {
            autoScroll_.stopTimer();
            return;
        }
        const int was = boardView_.getViewPositionX();
        const int want = juce::jlimit(0, juce::jmax(0, boardOverflow()),
                                      was + dir * kAutoScrollStep);
        if (want == was) {  // already against the end — nothing left to reveal
            autoScroll_.stopTimer();
            return;
        }
        boardView_.setViewPosition(want, 0);
        // The pointer has not moved, but the board under it has — so the card the
        // drag is hovering over has changed. Re-run the reorder from the new content x.
        reorderUnderPointer(want + dragViewX_);
    };

    // ---- AMP knobs (superset; per-voice visibility set in updateAmpFace) -------
    // Web parity (visual pass 2): the amp's controls resolve the LIGHT token
    // context on the web (the dark pinning is .pedal-scoped) — amp knobs paint as
    // porcelain on the light amp panel.
    knob(volume_, volumeAttach_, pid::volume, "Vol", skin::accent(skin::AccentId::Clean));
    knob(bass_, bassAttach_, pid::bass, "Bass", skin::accent(skin::AccentId::Clean));
    knob(middle_, middleAttach_, pid::middle, "Mid", skin::accent(skin::AccentId::Clean));
    knob(treble_, trebleAttach_, pid::treble, "Treble", skin::accent(skin::AccentId::Clean));
    knob(presence_, presenceAttach_, pid::jcmPresence, "Presence", skin::accent(skin::AccentId::Jcm));
    knob(master_, masterAttach_, pid::jcmMaster, "Master", skin::accent(skin::AccentId::Jcm));
    knob(gain_, gainAttach_, pid::jcmGain, "Gain", skin::accent(skin::AccentId::Jcm));
    knob(reverb_, reverbAttach_, pid::reverb, "Reverb", skin::accent(skin::AccentId::Clean));
    knob(modSpeed_, modSpeedAttach_, pid::chorusSpeed, "Speed", skin::accent(skin::AccentId::Clean));
    knob(modDepth_, modDepthAttach_, pid::chorusDepth, "Depth", skin::accent(skin::AccentId::Clean));
    knob(fac_, facAttach_, pid::orangeFac, "F.A.C.", skin::accent(skin::AccentId::Orange));
    knob(mesaMode_, mesaModeAttach_, pid::mesaMode, "Mode", skin::accent(skin::AccentId::Mesa));
    knob(champVol_, champVolAttach_, pid::champVolume, "Vol", skin::accent(skin::AccentId::Champ));
    // The DISCRETE amp controls are selectors, not pots: the core quantizes each
    // of them, and drawing them as 0-100 dials meant the readout named nothing and
    // the pointer could sit visually between two clicks. Labels and detent order
    // are the ABI's own (docs §57 for the F.A.C., §69 for the Mesa's three).
    // NOTE the Champ's knob is NOT in this list: it is a real continuous pot (the
    // 5F1's 1 MOhm audio-taper volume), not a selector.
    fac_.setPositions({"1", "2", "3", "4", "5", "6"});
    mesaMode_.setPositions({"CLEAN", "VNTG", "MODRN", "R-VNT", "R-MOD"});
    for (NeuKnob* k : {&volume_, &bass_, &middle_, &treble_, &presence_, &master_, &gain_,
                       &reverb_, &modSpeed_, &modDepth_, &fac_, &mesaMode_, &champVol_})
        k->setScheme(skin::benchScheme());

    // The Mesa's two two-state switches. Bound to the same 0..1 parameters the
    // dials used to drive, so automation, saved sessions and the C ABI are
    // untouched — only the WIDGET changed.
    for (auto* sw : {&mesaRectSw_, &mesaPowerSw_}) addChildComponent(*sw);
    mesaRectSw_.setLabels({"Silicon", "5U4"});
    mesaPowerSw_.setLabels({"Bold", "Spongy"});
    mesaRectSwAttach_ = std::make_unique<ParamAttach>(
        *proc_.apvts.getParameter(pid::mesaRectifier),
        [this](float v) { mesaRectSw_.setSelected(v >= 0.5f ? 1 : 0); }, nullptr);
    mesaPowerSwAttach_ = std::make_unique<ParamAttach>(
        *proc_.apvts.getParameter(pid::mesaPowerMode),
        [this](float v) { mesaPowerSw_.setSelected(v >= 0.5f ? 1 : 0); }, nullptr);
    mesaRectSw_.onSelect = [this](int idx) {
        mesaRectSwAttach_->setValueAsCompleteGesture(idx >= 1 ? 1.0f : 0.0f);
    };
    mesaPowerSw_.onSelect = [this](int idx) {
        mesaPowerSwAttach_->setValueAsCompleteGesture(idx >= 1 ? 1.0f : 0.0f);
    };

    // Levers + power + chorus mode.
    bright_.setCaption("Bright");
    cab_.setCaption("Cab");
    addAndMakeVisible(bright_);
    addAndMakeVisible(cab_);
    addAndMakeVisible(power_);
    addAndMakeVisible(chorusMode_);
    brightAttach_ = std::make_unique<ParamAttach>(
        *proc_.apvts.getParameter(pid::bright),
        [this](float v) { bright_.setOn(v >= 0.5f); }, nullptr);
    bright_.onClick = [this] {
        brightAttach_->setValueAsCompleteGesture(bright_.isOn() ? 0.0f : 1.0f);
    };
    cabAttach_ = std::make_unique<ParamAttach>(
        *proc_.apvts.getParameter(pid::cab), [this](float v) { cab_.setOn(v >= 0.5f); },
        nullptr);
    cab_.onClick = [this] {
        cabAttach_->setValueAsCompleteGesture(cab_.isOn() ? 0.0f : 1.0f);
    };
    // The CAB / IR picker chip. Its label is the CURRENT cab (or the loaded IR's
    // file name), so the amp card always says which cabinet is in the room.
    cabChip_.setTint(hardware::ivory);
    addAndMakeVisible(cabChip_);
    cabChip_.onClick = [this] { showCabMenu(); };

    ampOnAttach_ = std::make_unique<ParamAttach>(
        *proc_.apvts.getParameter(pid::ampOn),
        [this](float v) { power_.setOn(v >= 0.5f); updateEnablement(); }, nullptr);
    power_.onClick = [this] {
        ampOnAttach_->setValueAsCompleteGesture(power_.isOn() ? 0.0f : 1.0f);
    };
    chorusModeAttach_ = std::make_unique<ParamAttach>(
        *proc_.apvts.getParameter(pid::chorusMode),
        [this](float v) { chorusMode_.setSelected((int)(v + 0.5f)); }, nullptr);
    chorusMode_.onSelect = [this](int idx) {
        chorusModeAttach_->setValueAsCompleteGesture((float)idx);
    };

    // ---- top-bar selectors ----------------------------------------------------
    // Built from the PARAMETER's own label array, never a second hardcoded list.
    // This used to carry five entries against a seven-choice `ampModel` parameter,
    // so Rocker Verb and Dual Rectifier were unselectable and the ComboBox's item
    // index no longer matched the choice index — the owner's "amp selector is
    // dogfooded, missing amps, don't line up". A ComboBoxAttachment maps item i to
    // choice i, so the two lists agreeing is not cosmetic, it is correctness.
    ampVoiceBox_.addItemList(ClipperAudioProcessor::ampModelChoices(), 1);
    jassert(ampVoiceBox_.getNumItems() == clipper::native::AMP_MODEL_COUNT);
    addAndMakeVisible(ampVoiceBox_);
    ampVoiceAttach_ = std::make_unique<ComboAttach>(proc_.apvts, pid::ampModel, ampVoiceBox_);
    oversampleBox_.addItemList({juce::String::fromUTF8("1×"), juce::String::fromUTF8("2×"),
                               juce::String::fromUTF8("4×"), juce::String::fromUTF8("8×")},
                              1);
    addAndMakeVisible(oversampleBox_);
    oversampleAttach_ =
        std::make_unique<ComboAttach>(proc_.apvts, pid::oversampling, oversampleBox_);

    // The THEME override chip: Auto -> Light -> Dark -> Auto. Auto is the default
    // and follows the OS; the other two pin it. Not a parameter — see PluginEditor.h.
    themeChip_.setTint(skin::ink);
    themeChip_.setText(skin::themeModeName(themeMode_).toUpperCase());
    themeChip_.onClick = [this] { cycleTheme(); };
    addAndMakeVisible(themeChip_);
    if (proc_.wrapperType == juce::AudioProcessor::wrapperType_Standalone) {
        bridgeChip_.setName("Bridge");
        bridgeChip_.setTint(skin::inkDim);
        bridgeChip_.onClick = [this] { showBridgeMenu(); };
        addAndMakeVisible(bridgeChip_);
    }

    // Re-layout the amp face whenever the voice parameter changes (user or host).
    ampModelListen_ = std::make_unique<ParamAttach>(
        *proc_.apvts.getParameter(pid::ampModel), [this](float) { updateAmpFace(); },
        nullptr);

    // ---- build stamp ----------------------------------------------------------
    buildStamp_.setTooltip(juce::String("Clipper build ") + CLIPPER_GIT_HASH);
    buildStamp_.setJustificationType(juce::Justification::centredRight);
    buildStamp_.setColour(juce::Label::textColourId, skin::benchInkDim());
    buildStamp_.setFont(skin::monoFont(11.0f));
    addAndMakeVisible(buildStamp_);

    setResizable(true, true);
    // A FIXED minimum again. The board no longer votes on how wide the window has to
    // be — it scrolls. 1040x560 fits the input card, a couple of pedals, and a full
    // amp face; everything past that is the user's choice of desk space.
    setResizeLimits(kMinWidth, kMinHeight, 2400, 1200);
    setSize(1360, 640);

    rebuildBoard();
    refreshFromState();  // pull face + toggle + dim states from the APVTS
    refreshHistoryButtons();
    proc_.takeInputPeak();
    proc_.watchInput(true);
    timerCallback();
    startTimerHz(24);
}

ClipperAudioProcessorEditor::~ClipperAudioProcessorEditor() {
    endDragEdit();  // closed mid-drag: still record what moved
    bridge_.reset();
    proc_.watchInput(false);
    stopTimer();
    autoScroll_.stopTimer();
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    setLookAndFeel(nullptr);
}

// ---------------------------------------------------------------------------
// Theme
// ---------------------------------------------------------------------------
void ClipperAudioProcessorEditor::darkModeSettingChanged() {
    skin::setSystemDark(juce::Desktop::getInstance().isDarkModeActive());
    if (themeMode_ == skin::ThemeMode::Auto) applyTheme();  // Light/Dark pin it
}

void ClipperAudioProcessorEditor::cycleTheme() {
    switch (themeMode_) {
        case skin::ThemeMode::Auto:  setThemeMode(skin::ThemeMode::Light); break;
        case skin::ThemeMode::Light: setThemeMode(skin::ThemeMode::Dark); break;
        default:                     setThemeMode(skin::ThemeMode::Auto); break;
    }
}

void ClipperAudioProcessorEditor::setThemeMode(skin::ThemeMode m, bool persist) {
    themeMode_ = m;
    skin::setThemeMode(m);
    if (persist) skin::saveThemeMode(m);
    applyTheme();
}

// Every theme-dependent colour a widget CACHED (accents set once, label colours,
// knob schemes) is re-resolved here; everything painted from skin:: at paint time
// follows for free. Only ever runs on a flip, so the cost does not matter.
void ClipperAudioProcessorEditor::applyTheme() {
    themeChip_.setText(skin::themeModeName(themeMode_).toUpperCase());
    themeChip_.setTint(skin::ink);
    trayAdd_.setTint(hardware::amber);
    buildStamp_.setColour(juce::Label::textColourId, skin::benchInkDim());

    cabChip_.setTint(hardware::ivory);
    inputTrim_.setAccent(hardware::amber);
    for (NeuKnob* k : {&volume_, &bass_, &middle_, &treble_, &presence_, &master_, &gain_,
                       &reverb_, &modSpeed_, &modDepth_, &fac_, &mesaMode_, &champVol_})
        k->setScheme(skin::benchScheme());
    // The INPUT card is a dark island in both themes (like the pedals), so its knob
    // keeps the pinned-dark scheme; only its accent follows the theme.
    inputTrim_.setScheme(skin::darkIsland());

    for (auto* card : cards_) card->applyTheme();

    updateAmpFace();  // re-resolves ampAccent_ + re-applies it to every amp widget
    repaint();
}

void ClipperAudioProcessorEditor::refreshFromState() {
    if (boardVersion_ != proc_.chainVersion()) rebuildBoard();
    brightAttach_->sendInitialUpdate();
    cabAttach_->sendInitialUpdate();
    ampOnAttach_->sendInitialUpdate();
    chorusModeAttach_->sendInitialUpdate();
    refreshCab();
    updateAmpFace();  // reads ampModel from the param, lays out + repaints
}

void ClipperAudioProcessorEditor::timerCallback() {
    const auto db = juce::Decibels::gainToDecibels(proc_.takeInputPeak(), -60.0f);
    const int lit = juce::jmax(litSegments_ - 1, juce::jlimit(0, 24, (int)std::ceil((db + 48) / 2)));
    const int hold = db >= 0 ? 24 : juce::jmax(0, overloadTicks_ - 1);
    if (lit != litSegments_ || (hold > 0) != (overloadTicks_ > 0)) repaint(meter_);
    litSegments_ = lit;
    overloadTicks_ = hold;

    refreshTick_ = (refreshTick_ + 1) % 6;
    if (refreshTick_ != 1) return;
    const double rate = proc_.getSampleRate();
    buildStamp_.setText(rate > 0 ? juce::String(rate / 1000, 1) + " kHz   /   "
                                   + juce::String(proc_.getLatencySamples()) + " samples latency"
                                 : "Waiting for host", juce::dontSendNotification);
    // The board can change under us: a host session load, or a preset switch. The
    // version counter makes that cheap to notice.
    if (boardVersion_ != proc_.chainVersion()) {
        rebuildBoard();
        resized();
        repaint();
    }
    // ...and so can the cab: host automation of cabModel, a session load, or the
    // missing-IR fallback firing on the message thread. Same version-counter trick.
    if (cabVersion_ != proc_.cabVersion()) {
        refreshCab();
        resized();
        repaint();
    }
    if (historyVersion_ != proc_.historyVersion()) refreshHistoryButtons();
    // Hand the engine's retired convolver pair back on the MESSAGE thread. Nothing
    // depends on this being prompt (the next prepare reclaims it anyway) — it just
    // means the memory of a cab you switched away from goes back at human speed
    // instead of waiting for the next switch.
    proc_.retireCab();
}

// ---------------------------------------------------------------------------
// The cab / IR picker
// ---------------------------------------------------------------------------
void ClipperAudioProcessorEditor::refreshCab() {
    cabVersion_ = proc_.cabVersion();
    cabChip_.setText(proc_.cabLabel().toUpperCase());
    const juce::String note = proc_.cabNote();
    if (note != cabNote_) {
        cabNote_ = note;
        resized();  // the note takes a line, so the chip's box moves
    }
    repaint();
}

void ClipperAudioProcessorEditor::showBridgeMenu() {
    using Client = ToneBridge::Client;
    juce::PopupMenu menu;
    if (!bridge_) {
        menu.addSectionHeader("Allow local rig changes from");
        menu.addItem(1, "Browser test panel");
        menu.addItem(2, "Riff  (riff-green.vercel.app)");
        menu.addItem(3, "Verse  (verse-sigma-blush.vercel.app)");
        menu.addItem(7, "Verse local  (localhost:3000)");
    } else {
        menu.addSectionHeader(ToneBridge::origin(bridge_->client));
        menu.addItem(4, "Copy session key");
        if (bridge_->client == Client::panel) menu.addItem(5, "Open test panel");
        menu.addItem(6, "Disconnect and turn off");
    }
    juce::Component::SafePointer<ClipperAudioProcessorEditor> self(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bridgeChip_),
        [self](int choice) {
            if (self == nullptr || choice == 0) return;
            auto& session = self->bridge_;
            if (choice == 6) {
                session.reset();
                self->bridgeChip_.setText("BRIDGE OFF");
                self->bridgeChip_.setTint(skin::inkDim);
                return;
            }
            if ((choice <= 3 || choice == 7) && !session) {
                auto client = choice == 1 ? Client::panel : choice == 2 ? Client::riff :
                              choice == 7 ? Client::verseLocal : Client::verse;
                session = ToneBridge::start(client, ToneControls(self->proc_));
                if (!session) {
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Bridge unavailable", "Cannot listen on 127.0.0.1:48763. Check for another instance.");
                    return;
                }
                self->bridgeChip_.setTint(juce::Colour(0xff74cfb8));
                self->bridgeChip_.setText(choice == 1 ? "BRIDGE: TEST" :
                                          choice == 2 ? "BRIDGE: RIFF" : "BRIDGE: VERSE");
                self->showBridgeMenu();
                return;
            }
            if (!session) return;
            if (choice == 4) juce::SystemClipboard::copyTextToClipboard(session->key);
            if (choice == 5 && session->client == Client::panel)
                juce::URL(ToneBridge::origin(Client::panel)).launchInDefaultBrowser();
        });
}

void ClipperAudioProcessorEditor::showCabMenu() {
    const int choice = proc_.cabChoice();
    const juce::String custom = proc_.customIrLabel();
    juce::PopupMenu m;
    m.addSectionHeader("Cabinet");
    m.addItem(1, kCabMenuClean, true, choice == CAB_CLEAN212);
    m.addItem(2, kCabMenuBrit, true, choice == CAB_BRIT412);
    // M10.3. The MENU ids are 1-based popup ids, not CabChoice values (the popup
    // reserves 0 for "dismissed"), so the Orange takes menu id 5 while its
    // CabChoice is 3 — no arithmetic relationship, mapped in the callback.
    m.addItem(5, kCabMenuOrange, true, choice == CAB_ORANGE412);
    if (custom.isNotEmpty())
        m.addItem(3, juce::String("Custom: ") + custom, true, choice == CAB_CUSTOM);
    m.addSeparator();
    m.addItem(4, custom.isNotEmpty()
                     ? juce::String::fromUTF8("Load another IR\xe2\x80\xa6")
                     : juce::String::fromUTF8("Load IR\xe2\x80\xa6"));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&cabChip_),
                    [this, self = juce::Component::SafePointer<ClipperAudioProcessorEditor>(this)](int result) {
                        if (!self) return;
                        if (result == 1) proc_.setCabChoice(CAB_CLEAN212);
                        else if (result == 2) proc_.setCabChoice(CAB_BRIT412);
                        else if (result == 3) proc_.setCabChoice(CAB_CUSTOM);
                        else if (result == 5) proc_.setCabChoice(CAB_ORANGE412);
                        else if (result == 4) { chooseIrFile(); return; }
                        else return;
                        refreshCab();
                    });
}

void ClipperAudioProcessorEditor::chooseIrFile() {
    // Async, and the chooser OUTLIVES this call — hence the member. Cancelling
    // leaves the current cab exactly as it was; an unreadable file leaves it too,
    // and puts the reason in the note under the chip (proc_.cabNote()).
    irChooser_ = std::make_unique<juce::FileChooser>(
        "Load a cabinet impulse response", juce::File(), "*.wav;*.aif;*.aiff");
    irChooser_->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            const juce::File f = fc.getResult();
            if (f != juce::File()) proc_.loadCustomIrFile(f);
            refreshCab();
        });
}

// ---------------------------------------------------------------------------
// The board: cards, the gear tray, and the chain edits they request
// ---------------------------------------------------------------------------
void ClipperAudioProcessorEditor::rebuildBoard() {
    cards_.clear();
    const std::vector<int> chain = proc_.chainOrder();
    for (int i = 0; i < (int)chain.size(); ++i) {
        auto* card = new PedalCard(proc_, chain[(size_t)i]);
        cards_.add(card);
        boardContent_.addAndMakeVisible(card);
        card->setPosition(i, (int)chain.size());
        // The callbacks look their own index UP at call time rather than capturing
        // it: a drag permutes the card array under them, and a stale captured index
        // would move the wrong pedal.
        card->onMoveLeft = [this, card] { movePedal(cards_.indexOf(card), cards_.indexOf(card) - 1); };
        card->onMoveRight = [this, card] { movePedal(cards_.indexOf(card), cards_.indexOf(card) + 1); };
        card->onRemove = [this, card] { removePedalAt(cards_.indexOf(card)); };
        card->onSwap = [this, card](int t) { swapPedalAt(cards_.indexOf(card), t); };
        card->onDragTo = [this, card](int x) { dragCardTo(cards_.indexOf(card), x); };
        card->onDragEnd = [this] {
            endDragEdit();
            draggingCard_ = -1;
            autoScroll_.stopTimer();
            repaint();
        };
    }
    // Offer three instant inserts in unused board space. The full menu
    // remains reachable in the toolbar, even while scrolled.
    int q = 0;
    for (int type : {PEDAL_TS, PEDAL_CHORUS, PEDAL_DELAY, PEDAL_MUFF, PEDAL_GATE, PEDAL_COMP}) {
        if (std::find(chain.begin(), chain.end(), type) != chain.end()) continue;
        auto& add = quickAdd_[q++];
        add.setText(juce::String("+  ") + pedalFace(type).wordmark);
        add.setTint(skin::accent(pedalFace(type).accent).withBrightness(1.0f)
                    .interpolatedWith(hardware::ivory, 0.3f));
        add.setTooltip(pedalMenuLabel(type));
        add.onClick = [this, type] { addPedal(type); };
        if (q == 3) break;
    }
    while (q < 3) quickAdd_[q++].onClick = nullptr;
    // Every type already on the board is unavailable to add.
    trayAdd_.setChipEnabled((int)chain.size() < kMaxChain);
    boardVersion_ = proc_.chainVersion();
    layoutBoardContent();
    if (revealLast_) setBoardScroll(1.0);
    revealLast_ = false;
}

int ClipperAudioProcessorEditor::boardOverflow() const {
    return juce::jmax(0, boardContent_.getWidth() - boardView_.getMaximumVisibleWidth());
}

void ClipperAudioProcessorEditor::setBoardScroll(double proportion) {
    const int hidden = boardOverflow();
    if (hidden <= 0) {
        boardView_.setViewPosition(0, 0);
        return;
    }
    boardView_.setViewPosition(
        juce::roundToInt(juce::jlimit(0.0, 1.0, proportion) * hidden), 0);
}

// Lay the chain out INSIDE the scrolled content, at each card's full width — no
// squeeze. The content is as wide as the chain needs (or the viewport, whichever is
// larger, so the rail always reaches both edges) and the viewport does the rest.
void ClipperAudioProcessorEditor::updateScrollButtons() {
    const int hidden = boardOverflow();
    const int pos = boardView_.getViewPositionX();
    scrollBack_.setVisible(hidden > 0);
    scrollForward_.setVisible(hidden > 0);
    scrollBack_.setChipEnabled(pos > 0);
    scrollForward_.setChipEnabled(pos < hidden);
}

void ClipperAudioProcessorEditor::layoutBoardContent() {
    const int visW = juce::jmax(0, boardView_.getWidth());
    int need = 2 * kRailPad + kChainGap * juce::jmax(0, cards_.size() - 1);
    for (auto* c : cards_) need += preferredPedalWidth(c->type());
    const bool quick = visW >= need + kTrayW + kChainGap && quickAdd_[2].onClick;
    if (quick) need += kTrayW + kChainGap;
    const int visH = juce::jmax(0, boardView_.getHeight() - (need > visW ? kScrollBarH : 0));
    boardContent_.setSize(juce::jmax(need, visW), visH);
    const int cardH = juce::jmax(40, visH - kRailLip);
    int x = kRailPad + juce::jmax(0, visW - need) / 2;
    for (auto* card : cards_) {
        const int width = preferredPedalWidth(card->type());
        card->setBounds(x, 0, width, cardH);
        x += width + kChainGap;
    }
    quickPanel_ = quick ? juce::Rectangle<int>(x, 10, kTrayW, 150) : juce::Rectangle<int>();
    int y = quickPanel_.getY() + 34;
    for (auto& add : quickAdd_) {
        add.setVisible(quick);
        add.setBounds(x + 12, y, kTrayW - 24, 32);
        y += 35;
    }

    const int hidden = boardOverflow();
    if (boardView_.getViewPositionX() > hidden) boardView_.setViewPosition(hidden, 0);
    boardFade_.setEdges(hidden > 0 && boardView_.getViewPositionX() > 0,
                        hidden > 0 && boardView_.getViewPositionX() < hidden);
    updateScrollButtons();
    boardContent_.repaint();
}

// Rebuild AFTER the current event finishes. An add/remove/swap is requested from a
// chip's own click callback, and rebuilding inline would delete that very chip
// while its mouse handler is still on the stack.
void ClipperAudioProcessorEditor::scheduleBoardRefresh() {
    juce::Component::SafePointer<ClipperAudioProcessorEditor> self(this);
    juce::MessageManager::callAsync([self] {
        if (self == nullptr) return;
        self->rebuildBoard();
        self->resized();
        self->repaint();
    });
}

void ClipperAudioProcessorEditor::showTrayMenu() {
    const std::vector<int> chain = proc_.chainOrder();
    juce::PopupMenu m;
    m.addSectionHeader("Available pedals");
    for (int t = 0; t < PEDAL_TYPE_COUNT; ++t) {
        // Skip a RESERVED type whose slice has not landed: PEDAL_TYPE_COUNT was
        // widened to 11 ahead of three parallel slices, and offering a pedal with
        // no face would be dead UI at best (docs §61.10).
        if (!pedalHasFace(t)) continue;
        bool taken = false;  // each pedal type is instantiable once
        for (int have : chain) taken = taken || have == t;
        if (!taken) m.addItem(t + 1, pedalMenuLabel(t));
    }
    // The tuner is display-only and has no native implementation yet — say so
    // rather than offer a pedal that would do nothing.
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&trayAdd_),
                    [this, self = juce::Component::SafePointer<ClipperAudioProcessorEditor>(this)](int result) {
                        if (!self) return;
                        if (result > 0 && result <= PEDAL_TYPE_COUNT) addPedal(result - 1);
                    });
}

void ClipperAudioProcessorEditor::addPedal(int type) {
    // The board change and the engage gesture below are ONE undo step.
    ClipperAudioProcessor::ScopedUserEdit edit(proc_);
    std::vector<int> chain = proc_.chainOrder();
    for (int have : chain)
        if (have == type) return;  // already on the board
    revealLast_ = true;
    chain.push_back(type);
    proc_.setChainOrder(chain);
    // A pedal dropped on the board arrives ENGAGED, like the web's makePedal().
    if (auto* p = proc_.apvts.getParameter(pedalFace(type).onParamId)) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(1.0f);
        p->endChangeGesture();
    }
    scheduleBoardRefresh();
}

void ClipperAudioProcessorEditor::removePedalAt(int index) {
    ClipperAudioProcessor::ScopedUserEdit edit(proc_);
    std::vector<int> chain = proc_.chainOrder();
    if (index < 0 || index >= (int)chain.size()) return;
    chain.erase(chain.begin() + index);
    proc_.setChainOrder(chain);
    scheduleBoardRefresh();
}

void ClipperAudioProcessorEditor::swapPedalAt(int index, int newType) {
    ClipperAudioProcessor::ScopedUserEdit edit(proc_);
    std::vector<int> chain = proc_.chainOrder();
    if (index < 0 || index >= (int)chain.size()) return;
    for (int have : chain)
        if (have == newType) return;  // that type is already on the board
    chain[(size_t)index] = newType;
    proc_.setChainOrder(chain);
    if (auto* p = proc_.apvts.getParameter(pedalFace(newType).onParamId)) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(1.0f);
        p->endChangeGesture();
    }
    scheduleBoardRefresh();
}

void ClipperAudioProcessorEditor::movePedal(int from, int to) {
    ClipperAudioProcessor::ScopedUserEdit edit(proc_);  // nests inside a drag's edit
    std::vector<int> chain = proc_.chainOrder();
    const int n = (int)chain.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
    const int moved = chain[(size_t)from];
    chain.erase(chain.begin() + from);
    chain.insert(chain.begin() + to, moved);
    proc_.setChainOrder(chain);

    // A MOVE keeps every card alive — it only permutes them. That matters: a live
    // drag calls this from inside a card's own mouse handler, so destroying and
    // recreating the cards here would pull the ground out from under it.
    cards_.move(from, to);
    for (int i = 0; i < cards_.size(); ++i) cards_[i]->setPosition(i, cards_.size());
    boardVersion_ = proc_.chainVersion();
    resized();
    repaint();
}

// A card's grip reports the pointer in CONTENT coordinates (the card's parent is now
// the scrolled content). Two things follow from a drag: the live reorder, and — if
// the pointer has reached a viewport edge — the auto-scroll pump that lets a pedal be
// dragged somewhere that is currently off screen.
void ClipperAudioProcessorEditor::dragCardTo(int cardIndex, int contentX) {
    if (cardIndex < 0 || cardIndex >= cards_.size()) return;
    if (!dragEdit_) {
        proc_.beginUserEdit();
        dragEdit_ = true;
    }
    draggingCard_ = cardIndex;
    dragViewX_ = contentX - boardView_.getViewPositionX();
    reorderUnderPointer(contentX);
    updateAutoScroll();
}

void ClipperAudioProcessorEditor::reorderUnderPointer(int contentX) {
    // The same rule the web board uses: the drag lands BEFORE the first card whose
    // horizontal centre is right of the pointer.
    if (draggingCard_ < 0 || draggingCard_ >= cards_.size()) return;
    int target = cards_.size() - 1;
    for (int i = 0; i < cards_.size(); ++i) {
        if (contentX < cards_[i]->getBounds().getCentreX()) {
            target = i;
            break;
        }
    }
    if (target != draggingCard_) {
        const int from = draggingCard_;
        draggingCard_ = target;  // the card travels with the pointer
        movePedal(from, target);
    }
}

void ClipperAudioProcessorEditor::endDragEdit() {
    if (!dragEdit_) return;
    dragEdit_ = false;
    proc_.endUserEdit();
}

// ---------------------------------------------------------------------------
// Undo / redo
// ---------------------------------------------------------------------------
void ClipperAudioProcessorEditor::refreshHistoryButtons() {
    historyVersion_ = proc_.historyVersion();
    undoChip_.setChipEnabled(proc_.canUndo());
    redoChip_.setChipEnabled(proc_.canRedo());
}

void ClipperAudioProcessorEditor::stepHistory(bool forward) {
    if (draggingCard_ >= 0) return;  // never while a card is in the hand
    const bool moved = forward ? proc_.redo() : proc_.undo();
    refreshHistoryButtons();
    if (!moved) return;
    // The board may have changed under the cards. Rebuild after this event, as
    // every board edit does (a chip's own click handler is on the stack).
    scheduleBoardRefresh();
    refreshCab();
    updateEnablement();
}

bool ClipperAudioProcessorEditor::keyPressed(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    if (key.getKeyCode() != 'Z' && key.getKeyCode() != 'z') return false;
    if (!mods.isCommandDown() || mods.isAltDown()) return false;
    stepHistory(mods.isShiftDown());
    return true;  // ours either way: the host must not also undo this keypress
}

void ClipperAudioProcessorEditor::updateAutoScroll() {
    const int visW = boardView_.getMaximumVisibleWidth();
    const bool wantsScroll = boardOverflow() > 0 && draggingCard_ >= 0 &&
                             (dragViewX_ < kAutoScrollEdge ||
                              dragViewX_ > visW - kAutoScrollEdge);
    if (wantsScroll && !autoScroll_.isTimerRunning())
        autoScroll_.startTimer(kAutoScrollMs);
    else if (!wantsScroll && autoScroll_.isTimerRunning())
        autoScroll_.stopTimer();
}

void ClipperAudioProcessorEditor::updateAmpFace() {
    auto* mp = proc_.apvts.getParameter(pid::ampModel);
    ampModel_ = juce::jlimit(0, clipper::native::AMP_MODEL_COUNT - 1,
                             (int)(mp->convertFrom0to1(mp->getValue()) + 0.5f));

    // Hide the whole superset, then re-show per voice.
    for (NeuKnob* k : {&volume_, &bass_, &middle_, &treble_, &presence_, &master_, &gain_,
                       &reverb_, &modSpeed_, &modDepth_, &fac_, &mesaMode_, &champVol_})
        k->setVisible(false);
    for (ModeSwitch* sw : {&mesaRectSw_, &mesaPowerSw_}) sw->setVisible(false);
    ampPrimarySwitches_.clear();
    ampPrimaryKnobs_.clear();
    ampModKnobs_.clear();
    modCaption_ = {};
    showMode_ = false;

    auto show = [](NeuKnob& k, const juce::String& nm, juce::Colour ac) {
        k.setName(nm);
        k.setAccent(ac);
        k.setVisible(true);
    };

    switch (ampModel_) {
        case 1:  // JCM800 "Eight Hundred" — gold. Presence Bass Mid Treble Master Gain Reverb
            ampWordmark_ = "Eight Hundred";
            ampEyebrow_ = juce::String::fromUTF8("Head Nº2 · Brit-Type");
            ampAccentId_ = skin::AccentId::Jcm;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = false;
            show(presence_, "Presence", ampAccent_);
            show(bass_, "Bass", ampAccent_);
            show(middle_, "Mid", ampAccent_);
            show(treble_, "Treble", ampAccent_);
            show(master_, "Master", ampAccent_);
            show(gain_, "Gain", ampAccent_);
            show(reverb_, "Reverb", ampAccent_);
            ampPrimaryKnobs_ = {&presence_, &bass_, &middle_, &treble_, &master_, &gain_,
                                &reverb_};
            break;
        case 2:  // Twin "Twin Sixty-Five" — silver-blue. Vol Bass Mid Treble Reverb + tremolo
            ampWordmark_ = "Twin Sixty-Five";
            ampEyebrow_ = juce::String::fromUTF8("Combo Nº3 · Black-Panel");
            ampAccentId_ = skin::AccentId::Twin;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = true;
            show(volume_, "Vol", ampAccent_);
            show(bass_, "Bass", ampAccent_);
            show(middle_, "Mid", ampAccent_);
            show(treble_, "Treble", ampAccent_);
            show(reverb_, "Reverb", ampAccent_);
            show(modSpeed_, "Speed", ampAccent_);
            show(modDepth_, "Intensity", ampAccent_);
            ampPrimaryKnobs_ = {&volume_, &bass_, &middle_, &treble_, &reverb_};
            ampModKnobs_ = {&modSpeed_, &modDepth_};
            modCaption_ = "Tremolo";
            // The trem ON/OFF switch (docs §20 amendment — the field-requested switch;
            // native parity 2026-07-30). Same shared chorusMode param the engine already
            // maps to TwinAmp::PARAM_TREMOLO_ENABLE (index >= 1 == on, declick-bracketed).
            showMode_ = true;
            chorusMode_.setLabels({"Off", "On"});
            chorusMode_.setAccent(ampAccent_);
            break;
        case 4:  // Orange OR120 "Overdrive" — orange. Gain Bass Treble F.A.C. H.F. Boost Reverb.
            // What is ABSENT is the point (docs §57): no Master (GAIN is the whole
            // amp), no Mid (a James stack is bass + treble), no Bright (H.F. BOOST is
            // the brightness control, and it lives at the driver's cathode).
            // PANEL NAMES per the Field Guide (docs §57.11): Input - F.A.C. - Bass -
            // Treble - H.F.Boost - Gain - Reverb. The labels below are the OR120's;
            // the PARAM IDS underneath are the shared amp slots every voice uses, so
            // renaming a label never touches automation, saved state or the C ABI.
            ampWordmark_ = "Overdrive";
            ampEyebrow_ = juce::String::fromUTF8("Head Nº5 · One-Twenty");
            ampAccentId_ = skin::AccentId::Orange;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = false;
            show(volume_, "Gain", ampAccent_);   // pid::volume — printed GAIN here
            show(bass_, "Bass", ampAccent_);
            show(treble_, "Treble", ampAccent_);
            show(fac_, "F.A.C.", ampAccent_);
            show(presence_, "H.F. Boost", ampAccent_);  // pid::presence, printed H.F. BOOST
            show(reverb_, "Reverb", ampAccent_);
            ampPrimaryKnobs_ = {&volume_, &bass_, &treble_, &fac_, &presence_, &reverb_};
            break;
        case 5:  // Rockerverb "Rocker Verb" — orange. Gain Bass Mid Treble Volume Reverb.
            // The MODERN Orange (docs §63), and every difference from case 4 above is
            // a CIRCUIT difference: it HAS a Mid (a Marshall-lineage FMV stack, where
            // the OR120's James network has none) and it HAS a master — the knob
            // printed VOLUME is pid::master, because it sits AFTER the tone stack and
            // is a master by function. It has no F.A.C., no presence of any kind and
            // no bright switch. The PARAM IDS are the shared amp slots, so the panel
            // wording never touches automation or saved state.
            ampWordmark_ = "Rocker Verb";
            ampEyebrow_ = juce::String::fromUTF8("Head Nº6 · One-Hundred");
            ampAccentId_ = skin::AccentId::Orange;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = false;
            show(gain_, "Gain", ampAccent_);
            show(bass_, "Bass", ampAccent_);
            show(middle_, "Mid", ampAccent_);
            show(treble_, "Treble", ampAccent_);
            show(master_, "Volume", ampAccent_);  // pid::master — printed VOLUME here
            show(reverb_, "Reverb", ampAccent_);
            ampPrimaryKnobs_ = {&gain_, &bass_, &middle_, &treble_, &master_, &reverb_};
            break;
        case clipper::native::AMP_MESA:
            // M10.4 the Dual Rectifier (docs §69) — crimson, and the busiest panel
            // on the board at NINE knobs. GAIN rides pid::jcmGain and the MASTER
            // pid::jcmMaster, the house reuse; the three switches take their own
            // ids because no other voice has them.
            //
            // NO REVERB and NO BRIGHT, and both are circuit facts rather than
            // omissions: a reverb tank makes it a Trem-O-Verb, which is a
            // different amp, and the Recto has no bright switch.
            //
            // PRESENCE is shown although it does NOTHING in the two MODERN modes —
            // sheet mbdr7 opens the power amp's feedback loop there, measured at
            // exactly zero loop depth (§69), and presence works through that loop.
            // Hiding it per mode would be worse: the knob is real, the amp is what
            // makes it inert, and the assistant coaches that rather than apologising
            // for it.
            ampWordmark_ = "Dual Rectifier";
            ampEyebrow_ = juce::String::fromUTF8("Head Nº7 · Rectifier");
            ampAccentId_ = skin::AccentId::Mesa;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = false;
            show(gain_, "Gain", ampAccent_);
            show(bass_, "Bass", ampAccent_);
            show(middle_, "Mid", ampAccent_);
            show(treble_, "Treble", ampAccent_);
            show(master_, "Master", ampAccent_);
            show(presence_, "Presence", ampAccent_);
            show(mesaMode_, "Mode", ampAccent_);
            // RECT and POWER are genuine two-position switches on the amp, so they
            // are drawn as switches. They used to be 0-100 dials.
            mesaRectSw_.setAccent(ampAccent_);
            mesaPowerSw_.setAccent(ampAccent_);
            mesaRectSw_.setCaption("Rect");
            mesaPowerSw_.setCaption("Power");
            mesaRectSw_.setVisible(true);
            mesaPowerSw_.setVisible(true);
            ampPrimaryKnobs_ = {&gain_, &bass_, &middle_, &treble_, &master_, &presence_,
                                &mesaMode_};
            ampPrimarySwitches_ = {&mesaRectSw_, &mesaPowerSw_};
            break;
        case 3:  // AC30 "Thirty" — copper. Vol Bass Treble Cut Reverb
            ampWordmark_ = "Thirty";
            ampEyebrow_ = juce::String::fromUTF8("Combo Nº4 · Top-Boost");
            ampAccentId_ = skin::AccentId::Ac30;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = false;
            show(volume_, "Vol", ampAccent_);
            show(bass_, "Bass", ampAccent_);
            show(treble_, "Treble", ampAccent_);
            show(presence_, "Cut", ampAccent_);  // presence param reused as TOP CUT
            show(reverb_, "Reverb", ampAccent_);
            ampPrimaryKnobs_ = {&volume_, &bass_, &treble_, &presence_, &reverb_};
            break;
        case 7:  // M10.10 Champ "Cadet" — lacquered tweed wheat. TWO knobs, and the
                 // sparsest panel in the app by a wide margin.
            //
            // WHAT IS ABSENT IS THE POINT and is listed so it does not read as an
            // unfinished face: a tweed 5F1 has NO TONE STACK AT ALL — no bass, no
            // middle, no treble — because Fender did not put a tone control on a
            // Champ until the 1964 blackface AA764. It has no gain, no master, no
            // presence, no bright switch and no chorus either. The one knob sits
            // BETWEEN the two preamp triodes with nothing downstream to trim it,
            // so how far up it is IS how much distortion you get.
            //
            // The knob rides pid::champVolume, its OWN id rather than the shared
            // pid::volume, because it needs its own DEFAULT: the shared 0.40 opens
            // this amp at ~50 % THD, which is exactly §63.14's "the amp opens at
            // the wall". REVERB is the §19 usability convenience (a real 5F1 has
            // no tank), same as the JCM's.
            ampWordmark_ = "Cadet";
            ampEyebrow_ = juce::String::fromUTF8("Combo Nº8 · Tweed");
            ampAccentId_ = skin::AccentId::Champ;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = false;
            show(champVol_, "Vol", ampAccent_);
            show(reverb_, "Reverb", ampAccent_);
            ampPrimaryKnobs_ = {&champVol_, &reverb_};
            break;
        default:  // Clean 120 — red. Vol Bass Mid Treble Reverb + chorus
            ampModel_ = 0;
            ampWordmark_ = "Clean 120";
            ampEyebrow_ = juce::String::fromUTF8("Solid State · Stereo");
            ampAccentId_ = skin::AccentId::Clean;
            ampAccent_ = skin::accent(ampAccentId_);
            showBright_ = true;
            showMode_ = true;
            show(volume_, "Vol", ampAccent_);
            show(bass_, "Bass", ampAccent_);
            show(middle_, "Mid", ampAccent_);
            show(treble_, "Treble", ampAccent_);
            show(reverb_, "Reverb", ampAccent_);
            show(modSpeed_, "Speed", ampAccent_);
            show(modDepth_, "Depth", ampAccent_);
            ampPrimaryKnobs_ = {&volume_, &bass_, &middle_, &treble_, &reverb_};
            ampModKnobs_ = {&modSpeed_, &modDepth_};
            modCaption_ = "Chorus";
            // Restore the three chorus labels + accent — the Twin panel re-labels the
            // shared switch to its two-state trem ON/OFF.
            chorusMode_.setLabels({"Off", "Chorus", "Vibrato"});
            chorusMode_.setAccent(ampAccent_);
            break;
    }

    bright_.setAccent(ampAccent_);
    cab_.setAccent(ampAccent_);
    power_.setAccent(ampAccent_);
    bright_.setVisible(showBright_);
    chorusMode_.setVisible(showMode_);
    // Re-labeling clamps the displayed index (Twin shows 2 states, Clean 120 three),
    // and switching amps does not fire the param attachment — re-sync the display
    // from the parameter so e.g. Vibrato (2) survives a Twin round-trip intact.
    if (chorusModeAttach_) chorusModeAttach_->sendInitialUpdate();

    updateEnablement();
    resized();
    repaint();
}

void ClipperAudioProcessorEditor::updateEnablement() {
    // Each pedal card dims its own knobs off its engaged parameter; only the amp
    // block is the editor's business.
    const bool ampOn = proc_.apvts.getParameter(pid::ampOn)->getValue() >= 0.5f;
    for (NeuKnob* k : {&volume_, &bass_, &middle_, &treble_, &presence_, &master_, &gain_,
                       &reverb_, &modSpeed_, &modDepth_, &fac_, &mesaMode_, &champVol_})
        k->setDimmed(!ampOn);
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------
void ClipperAudioProcessorEditor::resized() {
    auto r = getLocalBounds().reduced(kMargin, 0);
    auto top = r.removeFromTop(kTopBar).withTrimmedTop(25).withHeight(34);
    themeChip_.setBounds(top.removeFromRight(88));
    top.removeFromRight(14);
    oversampleBox_.setBounds(top.removeFromRight(104));
    top.removeFromRight(14);
    ampVoiceBox_.setBounds(top.removeFromRight(202));
    // Reserve the space between board navigation and the voice selector.
    bridgeChip_.setBounds(ampVoiceBox_.getX() - 138, 25, 128, 34);
    trayAdd_.setBounds(kMargin + 202, 18, 146, 36);
    scrollBack_.setBounds(trayAdd_.getRight() + 12, 18, 36, 36);
    scrollForward_.setBounds(scrollBack_.getRight() + 3, 18, 36, 36);
    {
        auto bottom = r.removeFromBottom(32);
        buildStamp_.setBounds(bottom.removeFromRight(280));
        undoChip_.setBounds(bottom.getX(), bottom.getY() + 3, 64, 26);
        redoChip_.setBounds(undoChip_.getRight() + 6, bottom.getY() + 3, 64, 26);
    }
    r.removeFromTop(16);
    auto row = r.withSizeKeepingCentre(r.getWidth(), juce::jmin(670, r.getHeight()));
    cardInput_ = row.removeFromLeft(kInputW);
    row.removeFromLeft(kChainGap);
    cardAmp_ = row.removeFromRight(juce::jlimit(kAmpMinW, 570, row.getWidth() * 37 / 100));
    row.removeFromRight(kChainGap);
    boardView_.setBounds(row);
    boardFade_.setBounds(row);
    layoutBoardContent();

    auto strip = cardInput_.reduced(14, 18);
    strip.removeFromTop(40);
    inputTrim_.setBounds(strip.removeFromBottom(108));
    meter_ = strip.reduced(2, 12);
    layoutAmpCard(cardAmp_);
}

void ClipperAudioProcessorEditor::layoutAmpCard(juce::Rectangle<int> card) {
    auto panel = card.reduced(15, 11);
    const int count = (int)ampPrimaryKnobs_.size();
    const bool single = count <= 5 && !showMode_;
    const int headHeight = single ? panel.getHeight() * 38 / 100 : panel.getHeight() / 5;
    grille_ = panel.removeFromTop(headHeight);
    panel.removeFromTop(8);

    // A fixed service strip prevents long IR names and missing-file notices
    // from competing with the voice-specific tone controls.
    auto bottom = panel.removeFromBottom(juce::jmax(126, PowerControl::preferredHeight() + 6));
    panelDivider_ = bottom.getY();
    power_.setBounds(bottom.removeFromRight(PowerControl::preferredWidth()).withSizeKeepingCentre(
        PowerControl::preferredWidth(), PowerControl::preferredHeight()));
    auto lever = [&](LeverToggle& toggle) {
        const int w = LeverToggle::preferredWidth() + 4;
        toggle.setBounds(bottom.removeFromRight(w).withSizeKeepingCentre(w, 78).translated(0, 14));
    };
    lever(cab_);
    if (showBright_) lever(bright_);
    bottom.reduce(6, 0);
    auto ir = bottom.withSizeKeepingCentre(bottom.getWidth(), 54 + (cabNote_.isEmpty() ? 0 : kCabNoteH));
    cabChipCaption_ = ir.removeFromTop(kCabCaptionH + 4);
    cabChip_.setBounds(ir.removeFromTop(kCabChipH + 8));
    cabNoteBox_ = ir;

    ampModRowCaption_ = {};
    if (showMode_) {
        auto mod = panel.removeFromBottom(panel.getHeight() / 2);
        ampModDividerY_ = mod.getY();
        const int h = juce::jmin(100, mod.getHeight() - 8);
        const int w = ModeSwitch::preferredWidth();
        chorusMode_.setBounds(mod.removeFromRight(w).withSizeKeepingCentre(w, h));
        const int cell = juce::jmin(92, (mod.getWidth() - 82) / 2);
        for (auto it = ampModKnobs_.rbegin(); it != ampModKnobs_.rend(); ++it)
            (*it)->setBounds(mod.removeFromRight(cell).withSizeKeepingCentre(cell - 2, h));
        ampModRowCaption_ = mod.reduced(4, 0);
    }

    // Two rows for six or more knobs. The Rectifier's selector pair fills
    // the last two cells of the second row.
    const int rows = count > 5 ? 2 : 1;
    const int rowH = panel.getHeight() / rows;
    const int first = (count + rows - 1) / rows;
    int index = 0;
    for (int row = 0; row < rows; ++row) {
        const int n = row == 0 ? first : count - index;
        const int cells = n + (row == 1 ? (int)ampPrimarySwitches_.size() : 0);
        const int width = panel.getWidth() / juce::jmax(1, cells);
        const int h = juce::jmin(count <= 2 ? 156 : 114, rowH - 6);
        auto strip = panel.removeFromTop(rowH);
        for (int i = 0; i < n; ++i)
            ampPrimaryKnobs_[(size_t)index++]->setBounds(
                strip.removeFromLeft(width).withSizeKeepingCentre(width - 4, h));
        if (row == 1)
            for (auto* sw : ampPrimarySwitches_)
                sw->setBounds(strip.removeFromLeft(width).withSizeKeepingCentre(width, juce::jmin(h, 84)));
    }
}

void ClipperAudioProcessorEditor::paintMeter(juce::Graphics& g) {
    g.setFont(skin::monoFont(11));
    g.setColour(juce::Colour(0xff101113));
    g.fillRect(meter_);
    g.setColour(juce::Colour(0x38ffffff));
    g.drawRect(meter_, 1);
    auto scale = meter_.toFloat().reduced(9, 12);
    float step = scale.getHeight() / 24;
    for (int i = 0; i < 24; ++i) {
        const auto lamp = juce::Colour(i < 18 ? 0xff7aefbb : i < 22 ? 0xffffbd4a : 0xffff6246);
        const float y = scale.getY() + step * (i == 23 ? 24 : i);
        g.setColour(lamp.withAlpha(i < litSegments_ || (i == 23 && overloadTicks_) ? 1.f : 0.18f));
        g.fillRoundedRectangle(scale.getX(), scale.getBottom() - step * (i + 1) + 1,
                               26, step - 2, 1);
        if (i % 3 == 0 || i == 23) {
            g.setColour(skin::ink);
            g.drawText(juce::String(i == 23 ? -48 : -2 * i),
                       juce::Rectangle<float>(scale.getRight() - 24, y - 7, 24, 14),
                       juce::Justification::centredRight);
        }
    }
}

void ClipperAudioProcessorEditor::paint(juce::Graphics& g) {
    // The opaque meter updates at 24 Hz. Skip all cabinet shadows and
    // textures on a meter-only repaint.
    if (meter_.contains(g.getClipBounds())) {
        paintMeter(g);
        return;
    }

    auto bounds = getLocalBounds().toFloat();
    hardware::shade(g, bounds, skin::ground(), skin::groundDeep(), 0);
    hardware::grain(g, bounds, 0, 0.09f);
    auto bar = bounds.removeFromTop(kTopBar);
    hardware::shade(g, bar, juce::Colour(0xff323438), juce::Colour(0xff141518), 0);
    hardware::grain(g, bar, 0, 0.04f);
    g.setColour(juce::Colour(0xff090a0b));
    g.fillRect(0, kTopBar - 2, getWidth(), 2);
    g.setColour(hardware::amber);
    for (int i = 0; i < 5; ++i) {
        float x = (float)kMargin + 5 + 7 * i;
        float half = i == 2 ? 16.f : i % 2 ? 10.f : 5.f;
        g.drawLine(x - half * 0.24f, 35 + half, x + half * 0.24f, 35 - half, 4);
    }
    g.setColour(hardware::ivory);
    g.setFont(skin::wordmarkFont(33).italicised().withHorizontalScale(0.94f));
    g.drawText("CLIPPER", kMargin + 46, 13, 145, 44, juce::Justification::centredLeft);
    auto caption = [&](juce::Component& box, const juce::String& text) {
        g.setColour(juce::Colour(0xffc7c6c4));
        g.setFont(skin::monoFont(11.5f));
        g.drawText(text, box.getX() + 3, 8, box.getWidth(), 15, juce::Justification::centredLeft);
    };
    caption(themeChip_, "THEME");
    caption(ampVoiceBox_, "AMP VOICE");
    caption(oversampleBox_, "OVERSAMPLING");

    g.setColour(skin::benchInk().withAlpha(0.8f));
    g.setFont(skin::monoFont(11.5f));
    g.drawText(juce::String(cards_.size()) + (cards_.size() == 1 ? " PEDAL" : " PEDALS") +
               "    /    Drag grip to reorder    /    Double-click a knob to reset",
               redoChip_.getRight() + 14, getHeight() - 32, 560, 32,
               juce::Justification::centredLeft);

    // ---- THE TWO BOUNDARY PATCH CABLES ----------------------------------------
    // Cables between pedals live inside the viewport and scroll with them (see
    // paintBoardContent). These two do not: input.out -> card[0].in and
    // card[last].out -> amp.in each have ONE end on the fixed bench and one end
    // inside the scrolling content.
    //
    // They TRACK the scroll. The board-side end is the real jack position pushed
    // through the viewport transform, so as the board slides the cable's span and
    // sag follow it. When that jack scrolls out past the viewport's edge the end is
    // CLAMPED to the edge and a jack plate is drawn there: the cable then reads as
    // entering a grommet on the side of the board, which is what a real board does
    // with a lead that leaves it. No cable is ever drawn running backwards over the
    // input card, which is what an unclamped transform would do.
    //
    // Drawn BEFORE the child components (JUCE paints the parent first), so each end
    // disappears under a chassis and into its socket — the web's cable z-order.
    {
        const float jackY = (float)cardInput_.getY() + cardInput_.getHeight() * 0.42f;
        const float ampJackY = (float)cardAmp_.getY() + cardAmp_.getHeight() * 0.42f;
        const juce::Point<float> inputOut{(float)cardInput_.getRight(), jackY};
        const juce::Point<float> ampIn{(float)cardAmp_.getX(), ampJackY};

        if (cards_.isEmpty()) {
            skin::drawCable(g, inputOut, ampIn);  // an EMPTY board is valid
        } else {
            const float viewL = (float)boardView_.getX();
            const float viewR = viewL + (float)boardView_.getMaximumVisibleWidth();
            const float dx = viewL - (float)boardView_.getViewPositionX();
            const float dy = (float)boardView_.getY();

            auto toBench = [&](juce::Point<float> p, bool& clamped) {
                juce::Point<float> q{p.x + dx, p.y + dy};
                clamped = q.x < viewL || q.x > viewR;
                q.x = juce::jlimit(viewL, viewR, q.x);
                return q;
            };

            bool clampedIn = false, clampedOut = false;
            const juce::Point<float> firstIn = toBench(cards_.getFirst()->inJack(), clampedIn);
            const juce::Point<float> lastOut = toBench(cards_.getLast()->outJack(), clampedOut);

            skin::drawCable(g, inputOut, firstIn);
            skin::drawCable(g, lastOut, ampIn);
            // The grommet only appears when the cable actually terminates at the
            // board's edge; when the pedal is on screen it already draws its own jack.
            if (clampedIn) skin::drawJack(g, firstIn, 16.0f);
            if (clampedOut) skin::drawJack(g, lastOut, 16.0f);
        }
    }

    // The AMP is a LIGHT bench-style panel (web parity, visual pass 2): amp.css
    // resolves the light token context — the dark pinning is .pedal-scoped. The
    // wordmark takes the amp accent (the JCM/Twin/AC30 winks); Clean 120's
    // wordmark is plain ink, exactly like the web default .amp-name.
    if (!cardInput_.isEmpty()) {
        auto input = cardInput_.toFloat();
        skin::drawChassisCard(g, input, 13);
        hardware::grain(g, input, 13, 0.065f);
        hardware::screw(g, input.getX() + 13, input.getY() + 14);
        hardware::screw(g, input.getRight() - 13, input.getY() + 14);
        g.setColour(hardware::ivory);
        g.setFont(skin::wordmarkFont(19));
        g.drawText("INPUT", cardInput_.withHeight(46), juce::Justification::centred);
        g.setColour(skin::inkDim);
        g.setFont(skin::monoFont(11));
        g.drawText("dBFS", cardInput_.withTrimmedTop(38).withHeight(17), juce::Justification::centred);
        paintMeter(g);
        skin::drawJack(g, {input.getRight(), input.getY() + input.getHeight() * 0.42f}, 16);
    }

    auto shell = cardAmp_.toFloat();
    skin::drawBenchCard(g, shell, 15);
    hardware::grain(g, shell, 15, 0.055f);
    g.setColour(juce::Colour(0xff161719));
    g.drawRoundedRectangle(shell.reduced(3), 13, 6);
    g.setColour(juce::Colour(0xff987749));
    g.drawRoundedRectangle(shell.reduced(6), 10, 1.5f);
    auto cloth = grille_.toFloat();
    hardware::grille(g, cloth, ampAccent_);
    for (float x : {cloth.getX() + 13, cloth.getRight() - 13})
        for (float y : {cloth.getY() + 13, cloth.getBottom() - 13})
            hardware::screw(g, x, y);

    const float height = juce::jmin(52.f, cloth.getHeight() * 0.5f);
    auto badge = cloth.reduced(24, 0).withSizeKeepingCentre(cloth.getWidth() - 48, height)
                      .translated(0, -8);
    g.setFont(skin::serifFont(height).boldened().italicised());
    g.setColour(juce::Colours::black);
    g.drawText(ampWordmark_, badge.translated(1, 3), juce::Justification::centred);
    g.setColour(hardware::ivory);
    g.drawText(ampWordmark_, badge, juce::Justification::centred);
    g.setFont(skin::monoFont(11.5f).boldened());
    g.setColour(juce::Colour(0xffe4c891));
    g.drawText(ampEyebrow_.toUpperCase(), badge.withY(badge.getBottom()).withHeight(16),
               juce::Justification::centred);
    g.setColour(skin::benchInk().withAlpha(0.26f));
    g.drawHorizontalLine(panelDivider_, cloth.getX(), cloth.getRight());
    if (!cardAmp_.isEmpty())
        skin::drawJack(g, {(float)cardAmp_.getX(),
                           (float)cardAmp_.getY() + cardAmp_.getHeight() * 0.42f},
                       16.0f);

    // The CAB / IR picker's caption and its note. The chip itself is a child
    // component; these two are the editor's, so they resolve the amp panel's own
    // token scheme (light porcelain or dark bench) rather than the chip's chassis.
    if (cabChip_.isVisible() && !cabChipCaption_.isEmpty()) {
        const skin::Scheme& sc = skin::benchScheme();
        g.setColour(sc.ink);
        g.setFont(skin::monoFont(11.5f).boldened());
        g.drawText("SPEAKER CABINET", cabChipCaption_, juce::Justification::centredLeft);
        if (!cabNoteBox_.isEmpty() && cabNote_.isNotEmpty()) {
            // The error / fallback surface: a missing IR, an unreadable file, a
            // truncated upload. Amber-ish (the amp accent reads as "this is about
            // your amp"), two lines, never a dialog.
            g.setColour(sc.ink);
            g.setFont(skin::monoFont(11.5f));
            g.drawFittedText(cabNote_, cabNoteBox_, juce::Justification::topLeft, 2);
        }
    }

    // Modulation row divider + caption inside the amp card. The line lives in the
    // MIDDLE of the gap between the tone rows and the mod row, so neither the mod
    // knobs' floating value arcs nor the mode switch can touch it.
    if (!ampModRowCaption_.isEmpty()) {
        auto cap = ampModRowCaption_;
        const skin::Scheme& sc = skin::benchScheme();
        g.setColour(sc.shDarker);  // .amp-chorus border-top on the light panel
        g.drawLine((float)cap.getX(), (float)ampModDividerY_,
                   (float)cardAmp_.getRight() - 24, (float)ampModDividerY_, 1.0f);
        g.setColour(sc.inkDim);
        g.setFont(skin::wordmarkFont(15.0f));
        g.drawText(modCaption_.toUpperCase(), cap.getX(), cap.getCentreY() - 10,
                   cap.getWidth(), 20, juce::Justification::centredLeft);
    }
}

// ---------------------------------------------------------------------------
// The scrolled content: the RAIL the pedals stand on, the cables BETWEEN them, and
// the gear-tray caption. Everything here is in content coordinates and slides with
// the board; the editor draws it through BoardContent::onPaint so the whole board's
// visual language stays in one file.
// ---------------------------------------------------------------------------
void ClipperAudioProcessorEditor::paintBoardContent(juce::Graphics& g) {
    auto area = boardContent_.getLocalBounds();
    if (area.isEmpty()) return;

    // The RAIL. It spans the full content width — so on an overflowing board it runs
    // off both edges of the viewport, which is precisely the cue that there is more
    // board out there. Its top rides up BEHIND the enclosures: only the slivers
    // between them and the lip in front are ever seen, exactly as on a loaded board.
    {
        const int cardH = juce::jmax(40, area.getHeight() - kRailLip);
        auto rail = juce::Rectangle<int>(0, juce::jmax(0, cardH - kRailRise),
                                         area.getWidth(), 0)
                        .withBottom(area.getHeight() - 2);
        skin::drawBoardRail(g, rail.toFloat());
    }

    // The pedal cards' CAST SHADOWS, drawn here — by the parent, onto the rail —
    // rather than by each card. A JUCE component's paint is clipped to its own
    // bounds, so a card painting its own shadow lands the whole thing underneath
    // itself and reads flat; that is why the board's pedals had no shadow while the
    // input and amp cards (which the EDITOR paints) did (visual pass 3, the owner's
    // "the pedals don't have shadows matching the other skeuomorphic things").
    for (auto* card : cards_)
        skin::drawIslandCastShadow(g, card->getBounds().toFloat(), 24.0f);

    // The cables BETWEEN pedals, in content space — they scroll for free, because
    // they are drawn by the same component the cards live in. Drawn after the rail
    // and before the cards (children paint last), so a plug tucks into its socket.
    for (int i = 1; i < cards_.size(); ++i)
        skin::drawCable(g, cards_[i - 1]->outJack(), cards_[i]->inJack());

    if (!quickPanel_.isEmpty()) {
        auto tray = quickPanel_.toFloat();
        hardware::shade(g, tray, juce::Colour(0xff303236), juce::Colour(0xff1b1c1f), 9);
        hardware::screw(g, tray.getX() + 15, tray.getY() + 17);
        hardware::screw(g, tray.getRight() - 15, tray.getY() + 17);
        g.setColour(hardware::ivory);
        g.setFont(skin::monoFont(12).boldened());
        g.drawText("QUICK ADD", quickPanel_.withHeight(34), juce::Justification::centred);
    }
}

}  // namespace clipper::native
