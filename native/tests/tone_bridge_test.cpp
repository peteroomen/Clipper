#include "ToneBridge.h"
#include "ToneControls.h"

#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace clipper::native;
using Client = ToneBridge::Client;

static void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static juce::String request(juce::String path, juce::String token,
                            juce::String origin = ToneBridge::origin(Client::riff),
                            juce::String method = "POST",
                            juce::String host = "127.0.0.1:48763") {
    juce::StreamingSocket socket;
    check(socket.connect("127.0.0.1", ToneBridge::port, 1500), "connect");
    juce::String headers;
    headers << method << " /v1/" << path << " HTTP/1.1\r\nHost: " << host
            << "\r\nOrigin: " << origin << "\r\nAuthorization: Bearer " << token
            << "\r\nAccess-Control-Request-Method: POST\r\nContent-Length: 0\r\n\r\n";
    int len = (int)headers.getNumBytesAsUTF8();
    check(socket.write(headers.toRawUTF8(), len) == len, "send");
    char buffer[4096];
    std::string data;
    while (socket.waitUntilReady(true, 3000) == 1) {
        int n = socket.read(buffer, sizeof(buffer), false);
        if (n <= 0) break;
        data.append(buffer, (size_t)n);
    }
    return juce::String(data);
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    auto processor = std::make_unique<ClipperAudioProcessor>();
    auto& p = *processor;
    p.prepareToPlay(48000, 256);
    ToneControls control(p);
    auto before = control("state");
    check(control("set/inputTrim/42").isEmpty() && control("set/treble/101").isEmpty()
          && control("preset/missing").isEmpty() && control("state") == before, "reject invalid edits");
    check(control("preset/paranoid").isNotEmpty() && p.cabChoice() == CAB_BRIT412
          && p.chainOrder() == std::vector<int>{PEDAL_SD}, "heavy board");
    check(control("undo") == before && control("undo").isEmpty(), "restore board and settings");
    check(control("preset/downtown").isNotEmpty() && p.cabChoice() == CAB_CLEAN212
          && p.chainOrder().empty(), "clean board");
    check(control("undo") == before, "restore clean changes");
    check(control("preset/rhythm").contains("Twin Sixty-Five")
          && p.chainOrder() == std::vector<int>{PEDAL_COMP}, "compressed rhythm");
    check(control("undo") == before, "restore rhythm");
    check(control("preset/fills").contains("AC30") && p.chainOrder().empty(), "fills");
    check(control("undo") == before, "restore fills");
    check(control("preset/texture").isNotEmpty() && p.cabChoice() == CAB_TWEED8, "texture");
    check(control("undo") == before, "restore texture");
    const bool local = argc == 2 && juce::String(argv[1]) == "--verse-local";
    auto bridge = ToneBridge::start(local ? Client::verseLocal : Client::panel, ToneControls(p));
    check(bridge != nullptr, "bridge listen");
    if (local || (argc == 2 && juce::String(argv[1]) == "--panel")) {
        // Explicit developer fixture only. No keys are printed in normal tests or builds.
        std::puts(bridge->key.toRawUTF8());
        std::fflush(stdout);
        juce::MessageManager::getInstance()->runDispatchLoop();
        return 0;
    }
    auto key = bridge->key;
    check(!ToneBridge::start(Client::panel, ToneControls(p)), "busy port");
    bridge.reset();
    bridge = ToneBridge::start(Client::riff, ToneControls(p));
    check(bridge && bridge->key != key, "rotate key");
    auto* messages = juce::MessageManager::getInstance();
    std::thread client([&] {
        const auto allowed = ToneBridge::origin(Client::riff);
        check(request("state", key).startsWith("HTTP/1.1 403"), "reject stale key");
        check(request("state", bridge->key, allowed, "POST", "other.example").startsWith("HTTP/1.1 400"), "host");
        check(request("preset/paranoid", bridge->key, "https://example.org").startsWith("HTTP/1.1 403"), "origin");
        check(request("state", "", allowed, "OPTIONS").contains("Access-Control-Allow-Origin: https://riff-green.vercel.app"), "preflight");
        check(request("state", bridge->key, ToneBridge::origin(Client::verse)).startsWith("HTTP/1.1 403"),
              "another Full Stack origin cannot use the session");
        check(request("state", bridge->key).endsWith(before), "initial state unchanged");
        check(request("preset/paranoid", bridge->key).contains("JCM800"), "load heavy");
        check(request("preset/downtown", bridge->key).contains("Twin Sixty-Five"), "load clean");
        check(request("undo", bridge->key).contains("JCM800"), "restore heavy");
        check(request("set/treble/34", bridge->key).startsWith("HTTP/1.1 200"), "set treble");
        messages->stopDispatchLoop();
    });
    messages->runDispatchLoop();
    client.join();
    bridge.reset();
    check(std::abs(p.apvts.getRawParameterValue(pid::treble)->load() - .34f) < .001f, "live parameter");
    p.releaseResources();
    std::puts("PASS: Clipper native bridge");
}
