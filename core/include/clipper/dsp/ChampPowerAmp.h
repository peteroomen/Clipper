// 5F1 single-ended 6V6GT power stage. Original Fender 5F1 schematic:
// https://robrobinette.com/images/Guitar/HowAmpsWork/5F1_Schematic.gif
// B1 feeds the OT; 10 k / 8 uF B2 feeds the screen and the preamp ladder.
// ChampAmp closes the 22 k secondary-to-V1B cathode loop; the switch here is
// an AC-loop measurement seam (DC feedback-resistor loading stays connected).
// Tube parameters retain the two-point datasheet checks from docs section 73.
// OT ratio/bandwidth and the 332.3333 V / 680 ohm source remain reconstructions.
// kFullScaleSecV retains the prior digital normalization for preset continuity;
// it is not a claim about the new circuit's maximum output. See docs section 78.
#pragma once

#include "clipper/dsp/Jcm800PowerAmp.h"   // El34Params + the shared Koren evaluators
#include "clipper/dsp/Oversampler.h"
#include "clipper/dsp/TriodeStage.h"

namespace clipper::dsp {

struct Tube6V6Params {
    double mu = 10.70;
    double ex = 1.310;
    double kg1 = 1672.0;
    double kp = 41.16;
    double kvb = 12.7;
    double kg2 = 10148.2;   // DERIVED (published fits say 4500 — finding 10)
};

inline constexpr double kPublished6V6Kg2 = 4500.0;

inline El34Params to6V6(const Tube6V6Params& p) {
    El34Params e;
    e.mu = p.mu; e.ex = p.ex; e.kg1 = p.kg1; e.kp = p.kp; e.kvb = p.kvb; e.kg2 = p.kg2;
    return e;
}

class ChampPowerAmp {
public:
    enum ParamId : int {
        PARAM_DRIVE = 0,   // input drive trim (0..1) — how hard the volume signal hits
        PARAM_COUNT = 1,
    };

    ChampPowerAmp();

    void prepare(double sampleRate, int maxBlockSize);
    void setOversampling(int factor);
    int oversampling() const { return os_.factor(); }
    int latencySamples() const { return os_.latencySamples(); }

    void setParameter(int paramId, float value);

    void reset();

    void setFeedbackEnabled(bool enabled) { feedbackEnabled_ = enabled; }
    bool feedbackEnabled() const { return feedbackEnabled_; }
    double secondaryVoltage() const { return secondaryVoltage_; }
    double screenIdle() const { return vScreenIdle_; }
    double screenNow() const { return vScreen_; }
    void setPreampCurrent(double amps) { preampCurrent_ = amps; }

    void process(const float* in, float* out, int numFrames);

    double tubeQuiescentPlateCurrent() const { return iqTube_; }   // A
    double tubeQuiescentScreenCurrent() const { return ig2qTube_; }
    double railIdle() const { return vRailIdle_; }
    double cathodeIdle() const { return vkIdle_; }
    double railNow() const { return vRail_; }
    double cathodeNow() const { return vk_; }
    double lastOutputPeak() const { return lastOutPeak_; }
    const El34Params& tube() const { return tube6V6_; }

    double plateAtCurrent(double vg1k, double vg2, double rail, double& ipOut) const;

    static constexpr double kRload = 5000.0;         // OT reflected primary load (Ω)
    static constexpr double kOtTurns = 25.0;         // 25:1, sqrt(5000/8)
    static constexpr double kRkCathode = 470.0;      // 6V6 cathode resistor (Ω)
    static constexpr double kCkCathode = 25.0e-6;    // 6V6 cathode BYPASS cap (F)
    static constexpr double kRgl = 220.0e3;            // 6V6 grid leak (Ω)
    static constexpr double kCoupCc = 20.0e-9;       // V1B plate → 6V6 grid cap (F)

    static constexpr double kRrect5Y3 = 480.0;       // SOURCED: 60 V @ 125 mA
    static constexpr double kRptSecondary = 200.0;   // reconstruction (small combo)
    static constexpr double kRsupply = kRrect5Y3 + kRptSecondary;   // 680 Ω
    static constexpr double kVsupply = 332.3333;     // B+ Thévenin no-load (V)
    static constexpr double kRscreen = 10000.0;
    static constexpr double kCscreen = 8.0e-6;
    static constexpr double kCreservoir = 16.0e-6;   // reservoir (F) — τ = 10.9 ms

    static constexpr double kOtLfHz = 150.0;         // OT LF corner (Hz)
    static constexpr double kOtHfHz = 9000.0;        // OT HF corner (Hz)

    static constexpr double kFullScaleSecV = 15.6969;

    double maxAbsRestingState() const;

private:
    inline float processSampleOS(float x);
    inline double solveTubePlate(double vg1k, double vg2, double rail,
                                 double& vpOut, double& baseOut) const;
    inline double solveTubeGrid(double vDriveAC, double& vCc, double& vgWarm) const;
    void solveOperatingPoint();

    Oversampler os_;
    Tube6V6Params card_{};
    El34Params tube6V6_{};

    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 128;
    double drive_ = 1.0;

    double iqTube_ = 0.0, ig2qTube_ = 0.0;
    double vRailIdle_ = 0.0, vkIdle_ = 0.0;

    bool feedbackEnabled_ = true;
    double secondaryVoltage_ = 0.0;
    double vScreen_ = 0.0, vScreenIdle_ = 0.0;
    double preampCurrent_ = 0.0, gScreen_ = 0.0;
    double vRail_ = 0.0, vk_ = 0.0;
    double vCc_ = 0.0, vgWarm_ = 0.0, vpWarm_ = 0.0;
    double otLpS_ = 0.0, otHpS_ = 0.0;
    double lastOutPeak_ = 0.0;

    double gRes_ = 0.0, gCk_ = 0.0, gCc_ = 0.0, gRg_ = 0.0;
    double otLpA_ = 0.0, otHpA_ = 0.0;
    double gridVgn_ = 0.0, gridRgk_ = 0.0;

    double otTurnsRatio() const { return kOtTurns; }
};

}  // namespace clipper::dsp
