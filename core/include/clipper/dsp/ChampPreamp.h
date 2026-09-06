// 5F1 preamp, bypassed-V1A production variant. Both 100 k plate loads share B3,
// downstream of the 22 k resistor. V1B's 1.5 k cathode is unbypassed; the 22 k
// feedback resistor is modeled as a Norton source plus its shunt conductance.
// Input 1 sees the two 68 k stoppers in parallel. The 6V6 grid leak is 220 k.
// Shared TriodeStage's duplicated coupling remains an approximation; at 220 k
// the 20 nF corner is 36 Hz, so it must not be described as harmless. B3 is a
// DC operating point: its dynamic 8 uF ripple and load modulation are not modeled.
#pragma once

#include "clipper/dsp/TriodeStage.h"

#include <vector>
#include "clipper/dsp/OnePoleSmoother.h"

namespace clipper::dsp {

class ChampPreamp {
public:
    enum ParamId : int {
        PARAM_VOLUME = 0,   // the amp's ONLY knob
        PARAM_COUNT = 1,
    };

    ChampPreamp();

    void prepare(double sampleRate, int maxBlockSize);
    void setOversampling(int factor);
    int oversampling() const { return v1a_.oversampling(); }
    int latencySamples() const { return v1a_.latencySamples() + v1b_.latencySamples(); }

    void setParameter(int paramId, float value);
    void reset();

    void process(const float* in, float* out, int numFrames);

    double rail1a() const { return rail1a_; }   // B3 — the most-filtered node
    double rail1b() const { return rail1b_; }   // B3
    double volumeWiper() const { return wiper_; }
    const TriodeStage& v1a() const { return v1a_; }
    const TriodeStage& v1b() const { return v1b_; }

    static constexpr double kRa = 100.0e3;      // both plate loads (Ω)
    static constexpr double kRk = 1500.0;       // both cathode resistors (Ω)
    static constexpr double kCk = 25.0e-6;      // V1A cathode bypass cap (F)
    static constexpr double kCkV1b = 0.0;
    static constexpr double kRgl = 220.0e3;       // 6V6 grid leak (Ω)
    static constexpr double kCcIn = 25.0e-9;    // input coupling (F) — 6.4 Hz
    static constexpr double kCcInter = 20.0e-9; // interstage coupling (F) — 8.0 Hz
    static constexpr double kVolPot = 1.0e6;    // VOLUME pot (Ω), LOG
    static constexpr double kRgStopper = 34.0e3;
    static constexpr double kRdecB2 = 10.0e3;
    static constexpr double kRdecB3 = 22.0e3;

    void setMainRail(double b1Volts);
    void setScreenRail(double volts) { screenRail_ = volts; }
    void setFeedbackVoltage(double volts) { v1b_.setCathodeCurrent(volts / kRfeedback); }
    double idleCurrent() const { return v1a_.quiescentCurrent() + v1b_.quiescentCurrent(); }
    static constexpr double kRfeedback = 22000.0;
    static constexpr double kRkLoaded = kRk * kRfeedback / (kRk + kRfeedback);

private:
    void solveRails();

    TriodeStage v1a_, v1b_;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 128;
    double screenRail_ = 0.0;
    double b1_ = 305.0;
    double rail1a_ = 0.0, rail1b_ = 0.0;
    double volumeKnob_ = 0.5, wiper_ = 0.0;
    OnePoleSmootherD volumeSm_;
    bool primed_ = false;
    std::vector<float> scratch_;
};

}  // namespace clipper::dsp
