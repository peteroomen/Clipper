// 5F1: V1A -> volume -> V1B -> 6V6 -> OT, with the 22 k feedback path back
// to V1B's cathode. One shared oversampling domain; the causal loop has one
// oversampled sample of delay. Output winding polarity opposes V1B grid drive.
// Reverb is an app convenience after the power stage, absent on the real 5F1.
// No fitted interstage attenuation. Sources, residuals and tests: docs section 78.
#pragma once

#include "clipper/dsp/ChampPowerAmp.h"
#include "clipper/dsp/ChampPreamp.h"
#include "clipper/dsp/Oversampler.h"

#include <memory>
#include <vector>

namespace clipper::dsp {

class ReverbModel;

class ChampAmp {
public:
    enum ParamId : int {
        PARAM_VOLUME = 0,   // the amp's ONLY real knob
        PARAM_REVERB = 1,   // usability convenience (§19 precedent), default 0
        PARAM_COUNT = 2,
    };

    ChampAmp();
    ~ChampAmp();

    void prepare(double sampleRate, int maxBlockSize);
    void setOversampling(int factor);
    int oversampling() const { return os_.factor(); }
    int latencySamples() const { return os_.latencySamples(); }

    void setParameter(int paramId, float value);
    void reset();

    void process(const float* in, float* out, int numFrames);

    const ChampPreamp& preamp() const { return preamp_; }
    const ChampPowerAmp& power() const { return power_; }
    ChampPowerAmp& powerMutable() { return power_; }

    static constexpr double kInterstageScale = 1.0;

private:
    void rebuild();

    Oversampler os_;
    ChampPreamp preamp_;
    ChampPowerAmp power_;
    std::unique_ptr<ReverbModel> reverb_;

    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 128;
    int oversampling_ = 4;
    bool prepared_ = false;
    std::vector<float> buf_;
};

}  // namespace clipper::dsp
