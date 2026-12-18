#pragma once

#include <juce_events/juce_events.h>
#include <functional>
#include <memory>

namespace clipper::native {

// No processor or plug-in dependency. The handler runs only on the message
// thread. Create and destroy the session on that same thread.
class TakeCapture;
class ToneBridge final : private juce::Thread {
public:
    enum class Client { panel, riff, verse, verseLocal };
    using Handler = std::function<juce::String(const juce::String&)>;
    static constexpr int port = 48763;
    static const char* origin(Client);
    static std::unique_ptr<ToneBridge> start(Client, Handler, TakeCapture* = nullptr);
    ~ToneBridge() override;
    const Client client;
    const juce::String key;

private:
    ToneBridge(Client, Handler);
    void run() override;
    void serve(juce::StreamingSocket&);
    juce::String dispatch(const juce::String&);
    std::shared_ptr<Handler> handler;
    TakeCapture* capture = nullptr;
    juce::StreamingSocket listener;
};
}  // namespace clipper::native
