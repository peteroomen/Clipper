// Clipper — ChampAmp (M10.10, docs §73). See ChampAmp.h.

#include "clipper/dsp/ChampAmp.h"

#include "clipper/dsp/ReverbModel.h"

#include <algorithm>
#include <cmath>

namespace clipper::dsp {

ChampAmp::ChampAmp() : reverb_(std::make_unique<ReverbModel>()) {}
ChampAmp::~ChampAmp() = default;

// Both halves prepared AT THE OVERSAMPLED RATE with their own resamplers at 1x
// (an exact pass-through — Oversampler.h). One band-limiting in, one out.
void ChampAmp::rebuild() {
    os_.prepare(maxBlockSize_);
    os_.setFactor(oversampling_);
    const int f = os_.factor();
    const double osRate = sampleRate_ * static_cast<double>(f);
    const int osBlock = maxBlockSize_ * f;
    power_.setOversampling(1);
    preamp_.setOversampling(1);
    // Solve the DC loading of BOTH triodes through B2's 10 k and B3's 22 k.
    // Fixed-point iteration only during prepare, never in the render callback.
    double load = 0.002;
    for (int it = 0; it < 12; ++it) {
        power_.setPreampCurrent(load);
        power_.prepare(osRate, osBlock);
        preamp_.setScreenRail(power_.screenIdle());
        preamp_.prepare(osRate, osBlock);
        const double next = preamp_.idleCurrent();
        if (std::abs(next - load) < 1e-9) break;
        load = next;
    }
    buf_.assign(static_cast<size_t>(osBlock), 0.0f);
}

void ChampAmp::prepare(double sampleRate, int maxBlockSize) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    maxBlockSize_ = maxBlockSize > 0 ? maxBlockSize : 128;
    reverb_->prepare(sampleRate_);
    rebuild();
    prepared_ = true;
}

void ChampAmp::setOversampling(int factor) {
    oversampling_ = factor;
    if (prepared_) rebuild();
}

void ChampAmp::reset() {
    os_.reset();
    preamp_.reset();
    power_.reset();
    reverb_->reset();
}

void ChampAmp::setParameter(int paramId, float value) {
    switch (paramId) {
        case PARAM_VOLUME: preamp_.setParameter(ChampPreamp::PARAM_VOLUME, value); break;
        case PARAM_REVERB: reverb_->setMix(value); break;
        default: break;
    }
}

void ChampAmp::process(const float* in, float* out, int numFrames) {
    const int f = os_.factor();
    int off = 0;
    while (off < numFrames) {
        const int n = std::min(maxBlockSize_, numFrames - off);
        const int m = n * f;
        os_.upsample(in + off, n);
        float* w = os_.buffer();
        for (int i = 0; i < m; ++i) {
            // Choose the OT winding polarity that opposes V1B's grid drive.
            // Previous oversampled secondary voltage: a causal one-sample loop.
            preamp_.setFeedbackVoltage(power_.feedbackEnabled() ? -power_.secondaryVoltage() : 0.0);
            preamp_.process(w + i, buf_.data() + i, 1);
            power_.process(buf_.data() + i, w + i, 1);
        }
        os_.downsample(out + off, n);
        off += n;
    }
    reverb_->process(out, out, numFrames);
}

}  // namespace clipper::dsp
