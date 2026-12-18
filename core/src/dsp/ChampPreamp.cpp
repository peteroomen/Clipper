// Clipper — portable DSP core (M10.10). See ChampPreamp.h for the circuit rationale.

#include "clipper/dsp/ChampPreamp.h"

#include "clipper/dsp/OutputPotTaper.h"
#include "clipper/dsp/ParamGuard.h"

#include <algorithm>

namespace clipper::dsp {

ChampPreamp::ChampPreamp() {
    wiper_ = pot::audioTaperWiper(volumeKnob_);
}

// The two preamp nodes hang off the power section's B1 through the transcribed
// 10 k / 22 k decoupling pair. Solved self-consistently (each stage's current sets
// the drop that sets its own rail) rather than guessed, once per prepare.
void ChampPreamp::solveRails() {
    // Solve the scalar load line before preparing recursive state. Repeatedly
    // preparing/settling both triodes inside a rail iteration is unnecessary.
    const auto current = [](double rail, const TriodeStage::Config& c) {
        double lo = 0.0, hi = rail / c.Ra;
        for (int it = 0; it < 60; ++it) {
            const double i = (lo + hi) * 0.5;
            const double tubeI = TriodeStage::korenPlateCurrent(rail - i * c.Ra, -i * c.Rk, c.tube);
            if (i > tubeI) hi = i; else lo = i;
        }
        return (lo + hi) * 0.5;
    };
    auto ca = v1a_.config(), cb = v1b_.config();
    const double source = screenRail_ > 0.0 ? screenRail_ : b1_;
    const double resistance = kRdecB3 + (screenRail_ > 0.0 ? 0.0 : kRdecB2);
    double lo = 1.0, hi = source;
    for (int it = 0; it < 60; ++it) {
        const double rail = (lo + hi) * 0.5;
        const double load = current(rail, ca) + current(rail, cb);
        if (rail + resistance * load > source) hi = rail; else lo = rail;
    }
    rail1a_ = rail1b_ = (lo + hi) * 0.5;
    // Refine using the settled grid-conduction current as well. The scalar
    // estimate above omits the tiny DC grid current; the prepared stages do not.
    for (int it = 0; it < 12; ++it) {
        ca.bPlus = cb.bPlus = rail1a_;
        v1a_.configure(ca); v1b_.configure(cb);
        v1a_.prepare(sampleRate_, maxBlockSize_);
        v1b_.prepare(sampleRate_, maxBlockSize_);
        const double load = idleCurrent();
        const double residual = source - resistance * load - rail1a_;
        if (std::abs(residual) < 1e-8) break;
        rail1a_ += residual / (1.0 + resistance * load / rail1a_);
        rail1b_ = rail1a_;
    }
}

void ChampPreamp::setMainRail(double b1Volts) {
    if (b1Volts > 0.0) b1_ = b1Volts;
}

void ChampPreamp::prepare(double sampleRate, int maxBlockSize) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    maxBlockSize_ = maxBlockSize > 0 ? maxBlockSize : 128;
    scratch_.assign(static_cast<size_t>(maxBlockSize_), 0.0f);

    TriodeStage::Config a;
    a.Ra = kRa; a.Rk = kRk; a.Ck = kCk;
    a.Rg = kRgStopper;            // input 1: two 68 k resistors in parallel
    a.Cc = kCcIn;                 // 25 nF in
    a.Rgl = kVolPot;              // V1A's load IS the volume pot
    a.topology = TriodeStage::Topology::CommonCathode;
    v1a_.configure(a);

    TriodeStage::Config b;
    // Parallel 1.5 k / 22 k shunt plus feedback Norton current in the cathode
    // KCL. The V1B cathode is unbypassed on the original Fender drawing.
    b.Ra = kRa; b.Rk = kRkLoaded; b.Ck = kCkV1b;
    b.Rg = 0.0;                   // no grid stopper on V1B in the 5F1
    b.Cc = kCcInter;              // 20 nF out, into the 6V6's 220 k grid leak
    b.Rgl = kRgl;
    b.topology = TriodeStage::Topology::CommonCathode;
    v1b_.configure(b);

    volumeSm_.prepare(0.008, sampleRate_);
    volumeSm_.setTarget(wiper_);
    primed_ = false;
    solveRails();   // configures + prepares both stages at their solved rails
}

void ChampPreamp::setOversampling(int factor) {
    v1a_.setOversampling(factor);
    v1b_.setOversampling(factor);
}

void ChampPreamp::setParameter(int paramId, float value) {
    if (paramId == PARAM_VOLUME) {
        volumeKnob_ = clampParam01(static_cast<double>(value));
        // BARE audio taper — the pot is its own grid leak, so there is no wiper
        // load to correct for (see the header, and §68's loaded-vs-bare rule).
        wiper_ = pot::audioTaperWiper(volumeKnob_);
        volumeSm_.setTarget(wiper_);
    }
}

void ChampPreamp::reset() {
    volumeSm_.reset();
    v1a_.reset();
    v1b_.reset();
}

void ChampPreamp::process(const float* in, float* out, int numFrames) {
    if (!primed_) { volumeSm_.reset(); primed_ = true; }
    int off = 0;
    while (off < numFrames) {
        const int n = std::min(maxBlockSize_, numFrames - off);
        v1a_.process(in + off, scratch_.data(), n);
        // The VOLUME pot sits BETWEEN the two stages, so it sets how hard V1B is
        // driven — this amp's only knob is a gain control, not an output level.
        for (int i = 0; i < n; ++i)
            scratch_[static_cast<size_t>(i)] *= static_cast<float>(volumeSm_.next());
        v1b_.process(scratch_.data(), out + off, n);
        off += n;
    }
}

}  // namespace clipper::dsp
