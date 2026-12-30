#include "PresetLink.h"

namespace micchain
{
namespace
{
ImportedPreset refused(const juce::String& why) { return { {}, why, {} }; }
// The Location of a redirect, which may be relative to the link that sent it.
juce::String resolve(const juce::String& from, const juce::String& to)
{
    const auto scheme = from.upToFirstOccurrenceOf("//", false, false);
    if (to.startsWith("//")) return scheme + to;
    const auto rest = from.substring(scheme.length() + 2).upToFirstOccurrenceOf("?", false, false).upToFirstOccurrenceOf("#", false, false);
    const auto origin = scheme + "//" + rest.upToFirstOccurrenceOf("/", false, false);
    if (to.startsWithChar('/')) return origin + to;
    if (to.upToFirstOccurrenceOf("/", false, false).containsChar(':')) return to; // it has its own scheme
    const auto path = rest.fromFirstOccurrenceOf("/", true, false);
    return origin + (path.isEmpty() ? juce::String("/") : path.upToLastOccurrenceOf("/", true, false)) + to;
}
}

bool isAllowedLink(const juce::String& link, bool allowLocalHttp)
{
    if (link.startsWithIgnoreCase("https://")) return link.length() > 8;
    if (!allowLocalHttp || !link.startsWith("http://127.0.0.1:")) return false;
    return !link.substring(7).upToFirstOccurrenceOf("/", false, false).containsChar('@'); // else that is a password, not the host
}

ImportedPreset presetFromResponse(int status, juce::InputStream& in)
{
    if (status != 200) return refused("The server answered with error " + juce::String(status) + ".");
    return readPreset(in);
}

// The stack is for JUCE's JSON reader, which goes 256 calls deep before it refuses.
PresetLink::PresetLink(Limits l) : juce::Thread("preset link", 4 * 1024 * 1024), limits(l) {}
PresetLink::~PresetLink() { stop(); }

void PresetLink::load(const juce::String& newLink, std::function<void(ImportedPreset)> whenDone)
{
    stop();
    link = newLink;
    done = std::move(whenDone);
    timedOut = false;
    startTimer(limits.totalMs);
    startThread();
}

void PresetLink::stop()
{
    stopTimer();
    signalThreadShouldExit();
    // Cancelled again and again: a cancel that comes while the connection is being made can be lost.
    while (isThreadRunning())
    {
        cancelStream();
        waitForThreadToExit(20);
    }
    cancelPendingUpdate();
}

void PresetLink::cancelStream()
{
    std::shared_ptr<juce::WebInputStream> current;
    {
        const juce::ScopedLock lock(streamLock);
        current = stream;
    }
    if (current != nullptr) current->cancel();
}

void PresetLink::timerCallback()
{
    timedOut = true;
    startTimer(20);
    cancelStream();
}

void PresetLink::run()
{
    result = fetch();
    {
        const juce::ScopedLock lock(streamLock);
        stream.reset();
    }
    if (!threadShouldExit()) triggerAsyncUpdate();
}

ImportedPreset PresetLink::fetch()
{
    auto url = link;
    for (int redirects = 0; !threadShouldExit() && !timedOut; ++redirects)
    {
        if (!isAllowedLink(url, limits.allowLocalHttp)) return refused("A link must start with https://.");
        auto s = std::make_shared<juce::WebInputStream>(juce::URL::createWithoutParsing(url), false);
        s->withConnectionTimeout(limits.connectMs).withNumRedirectsToFollow(0); // followed here, so each step can be checked
        {
            const juce::ScopedLock lock(streamLock);
            stream = s;
        }
        if (!s->connect(nullptr)) break;
        const int status = s->getStatusCode();
        const auto next = s->getResponseHeaders()["Location"];
        if (status < 300 || status >= 400 || next.isEmpty())
        {
            auto preset = presetFromResponse(status, *s);
            if (timedOut) break;
            return preset;
        }
        if (redirects >= limits.redirects) return refused("The link has too many redirects.");
        url = resolve(url, next);
    }
    return refused(timedOut ? "Loading the link took too long." : "The link could not be loaded. Check the link and the network.");
}

void PresetLink::handleAsyncUpdate()
{
    stop(); // the thread is ending; stop the deadline
    if (auto call = std::exchange(done, nullptr)) call(std::move(result));
}
}
