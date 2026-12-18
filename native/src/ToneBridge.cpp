#include "ToneBridge.h"
#include "TakeCapture.h"
#include "TonePanel.h"

#include <map>
#include <random>

#if JUCE_MAC || JUCE_LINUX
#include <sys/socket.h>
#include <fcntl.h>
#endif

namespace clipper::native {
namespace {
const juce::String address = "127.0.0.1:48763";

juce::String makeKey() {
    std::random_device entropy;
    juce::String key;
    for (int i = 0; i < 4; ++i)
        key += juce::String::toHexString((juce::uint32)entropy()).paddedLeft('0', 8);
    return key;
}

// One small, bodyless request per connection. Never accept HTTP pipelining.
struct Request {
    juce::String method, path;
    std::map<juce::String, juce::String> headers;

    bool parse(const std::string& data) {
        if (data.find("\r\n\r\n") != data.size() - 4) return false;
        for (char c : data)
            if (c != '\r' && c != '\n' && (c < 32 || c > 126)) return false;
        auto lines = juce::StringArray::fromLines(juce::String(data));
        auto first = juce::StringArray::fromTokens(lines[0], " ", "");
        if (first.size() != 3 || first[2] != "HTTP/1.1") return false;
        method = first[0];
        path = first[1];
        for (int i = 1; i < lines.size(); ++i) {
            const auto& line = lines[i];
            if (line.isEmpty()) continue;
            auto name = line.upToFirstOccurrenceOf(":", false, false).toLowerCase();
            if (!line.containsChar(':') || name.isEmpty() || name.containsChar(' ')
                || headers.count(name)) return false;
            headers[name] = line.fromFirstOccurrenceOf(":", false, false).trim();
        }
        return headers["host"] == address && !headers.count("transfer-encoding")
            && (!headers.count("content-length") || headers["content-length"] == "0");
    }
};

void reply(juce::StreamingSocket& socket, int status, const juce::String& body,
           const juce::String& allowed = {}, bool html = false) {
    juce::String response;
    response << "HTTP/1.1 " << status << (status == 200 ? " OK" : " Error")
             << "\r\nConnection: close\r\nCache-Control: no-store\r\n"
                "X-Content-Type-Options: nosniff\r\n"
                "Content-Security-Policy: default-src 'none'; frame-ancestors 'none'; "
                "style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self'\r\n";
    if (allowed.isNotEmpty())
        response << "Access-Control-Allow-Origin: " << allowed
                 << "\r\nAccess-Control-Allow-Methods: POST\r\n"
                    "Access-Control-Allow-Headers: Authorization\r\n"
                    "Access-Control-Allow-Private-Network: true\r\n";
    response << "Content-Type: " << (html ? "text/html" : "application/json")
             << "; charset=utf-8\r\nContent-Length: " << (int)body.getNumBytesAsUTF8()
             << "\r\n\r\n" << body;
    const char* ptr = response.toRawUTF8();
    int left = (int)response.getNumBytesAsUTF8();
   #if JUCE_MAC
    int yes = 1;
    setsockopt(socket.getRawSocketHandle(), SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
   #endif
    while (left > 0 && socket.waitUntilReady(false, 50) == 1) {
       #if JUCE_LINUX
        int sent = (int)send(socket.getRawSocketHandle(), ptr, (size_t)left, MSG_NOSIGNAL);
       #else
        int sent = socket.write(ptr, left);
       #endif
        if (sent <= 0) break;
        ptr += sent;
        left -= sent;
    }
}
}  // namespace

const char* ToneBridge::origin(Client c) {
    if (c == Client::riff) return "https://riff-green.vercel.app";
    if (c == Client::verseLocal) return "http://localhost:3000";
    if (c == Client::verse) return "https://verse-sigma-blush.vercel.app";
    return "http://127.0.0.1:48763";
}

ToneBridge::ToneBridge(Client c, Handler fn)
    : Thread("Clipper tone bridge"), client(c), key(makeKey()),
      handler(std::make_shared<Handler>(std::move(fn))) {}

std::unique_ptr<ToneBridge> ToneBridge::start(Client c, Handler fn, TakeCapture* recorder) {
    auto session = std::unique_ptr<ToneBridge>(new ToneBridge(c, std::move(fn)));
    if (!session->listener.createListener(port, "127.0.0.1")) return {};
   #if JUCE_MAC || JUCE_LINUX
    // A connection can disappear between poll and accept. Don't let that
    // block the editor waiting for the worker at shutdown.
    const int fd = session->listener.getRawSocketHandle();
    const int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return {};
   #endif
    if (c == Client::verse || c == Client::verseLocal) session->capture = recorder;
    if (!session->startThread()) return {};
    return session;
}

ToneBridge::~ToneBridge() {
    signalThreadShouldExit();
    waitForThreadToExit(-1);
    if (capture) capture->clear();
    handler.reset();
}

void ToneBridge::run() {
    while (!threadShouldExit()) {
        int ready = listener.waitUntilReady(true, 40);
        if (ready < 0) break;
        if (!ready) continue;
        std::unique_ptr<juce::StreamingSocket> socket(listener.waitForNextConnection());
        if (socket) serve(*socket);
    }
}

void ToneBridge::serve(juce::StreamingSocket& socket) {
    const auto end = juce::Time::getMillisecondCounterHiRes() + 1500;
    std::string data;
    while (!threadShouldExit() && juce::Time::getMillisecondCounterHiRes() < end) {
        int ready = socket.waitUntilReady(true, 40);
        if (ready < 0) return;
        if (!ready) continue;
        char buf[1024];
        const int n = socket.read(buf, sizeof(buf), false);
        if (n <= 0) return;
        data.append(buf, (size_t)n);
        if (data.size() > 8192) return reply(socket, 431, "{}");
        if (data.find("\r\n\r\n") == std::string::npos) continue;
        Request req;
        if (!req.parse(data)) return reply(socket, 400, "{}");
        if (client == Client::panel && req.method == "GET" && req.path == "/")
            return reply(socket, 200, juce::String::fromUTF8(tonePanel), {}, true);
        const juce::String allowed = origin(client);
        if (!req.path.startsWith("/v1/") || req.headers["origin"] != allowed)
            return reply(socket, 403, "{}");
        if (req.method == "OPTIONS" && req.headers["access-control-request-method"] == "POST")
            return reply(socket, 200, "{}", allowed);
        if (req.method != "POST" || req.headers["authorization"] != "Bearer " + key)
            return reply(socket, 403, "{}", allowed);
        const auto path = req.path.substring(4);
        const auto result = path.startsWith("take/")
            ? (capture ? capture->command(path) : juce::String()) : dispatch(path);
        if (result.isEmpty()) return reply(socket, 400, "{}", allowed);
        return reply(socket, 200, result, allowed);
    }
}

// The worker never waits on the message-thread lock. Closing the editor drops
// queued actions, including callbacks posted but not yet handled during shutdown.
juce::String ToneBridge::dispatch(const juce::String& path) {
    struct Job {
        juce::WaitableEvent done;
        std::atomic<bool> claimed{false};
        juce::String result;
    };
    auto job = std::make_shared<Job>();
    std::weak_ptr<Handler> weak(handler);
    if (!juce::MessageManager::callAsync([job, weak, path] {
        if (job->claimed.exchange(true)) return;
        if (auto fn = weak.lock()) job->result = (*fn)(path);
        job->done.signal();
    })) return {};
    for (int i = 0; !threadShouldExit(); ++i) {
        if (job->done.wait(25)) return job->result;
        if (i == 79 && !job->claimed.exchange(true)) break;
    }
    return {};
}
}  // namespace clipper::native
