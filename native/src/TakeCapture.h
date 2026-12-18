#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <vector>

namespace clipper::native {
// One audio writer, one bridge worker. Only the worker allocates or exports.
// While armed, ownership of the sample storage belongs to the audio callback.
class TakeCapture {
public:
    void configure(int hz) noexcept {
        deviceRate.store(hz);
        generation.fetch_add(1);
    }
    bool recording() const noexcept { return armed.load(); }

    void append(const float* dry, const float* left, const float* right, int count,
                int latencySamples, float inputTrim) noexcept {
        if (!armed.load()) return;
        writing.store(true);
        // Recheck after announcing the writer so stop() can safely reclaim storage.
        if (armed.load()) {
            if (generation.load() != takeGeneration) {
                armed.store(false);
            } else {
                if (!frames) {
                    latency = latencySamples;
                    trim = inputTrim;
                }
                const int n = juce::jmin(count, limit - frames);
                auto* dst = samples.data() + 3 * frames;
                for (int i = 0; i < n; ++i) {
                    *dst++ = dry[i];
                    *dst++ = left[i];
                    *dst++ = right[i];
                }
                frames += n;
                if (frames == limit) armed.store(false);
            }
        }
        writing.store(false);
    }

    // Worker only, or after joining the worker on bridge shutdown.
    void clear() {
        stop();
        id.clear();
        std::vector<float>().swap(samples);
    }
    juce::String command(const juce::String& path) {
        auto parts = juce::StringArray::fromTokens(path, "/", "");
        if (parts.size() < 3 || parts[0] != "take" || parts[2].length() != 32
            || !parts[2].containsOnly("0123456789abcdef")) return {};
        if (parts[1] == "start" && parts.size() == 3) {
            if (armed.load()) return {};
            clear();
            takeGeneration = generation.load();
            rate = deviceRate.load();
            if (rate < 8000 || rate > 384000) return {};
            limit = juce::jmin(rate * 60, 2880000);
            samples.resize(static_cast<size_t>(limit) * 3);
            frames = 0;
            id = parts[2];
            armed.store(true);
            return "{\"rate\":" + juce::String(rate) + ",\"limit\":" + juce::String(limit) + "}";
        }
        if (parts[2] != id) return {};
        if (parts[1] == "clear" && parts.size() == 3) {
            clear();
            return "{}";
        }
        if (parts[1] == "stop" && parts.size() == 3) {
            stop();
            if (!frames) return "{\"frames\":0}";
            return "{\"frames\":" + juce::String(frames) + ",\"rate\":" + juce::String(rate)
                 + ",\"latencySamples\":" + juce::String(latency)
                 + ",\"trim\":" + juce::String(trim) + "}";
        }
        if (parts[1] == "read" && parts.size() == 4 && !armed.load()
            && parts[3].isNotEmpty() && parts[3].length() <= 7 && parts[3].containsOnly("0123456789")) {
            stop();
            const int offset = parts[3].getIntValue();
            if (offset >= frames) return {};
            const int n = juce::jmin(16384, frames - offset);
            // Little-endian IEEE float triplets (dry, wet L, wet R).
            static_assert(JUCE_LITTLE_ENDIAN && sizeof(float) == 4);
            return "\"" + juce::Base64::toBase64(samples.data() + 3 * offset,
                       static_cast<size_t>(n) * 3 * sizeof(float)) + "\"";
        }
        return {};
    }
private:
    void stop() {
        armed.store(false);
        while (writing.load()) juce::Thread::yield();
    }
    std::atomic<bool> armed{false}, writing{false};
    std::atomic<int> deviceRate{0}, generation{0};
    int takeGeneration = 0, rate = 0, limit = 0, frames = 0, latency = 0;
    float trim = 0;
    juce::String id;
    std::vector<float> samples;
};
}
