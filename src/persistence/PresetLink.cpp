#include "PresetLink.h"
#include "platform/Text.h"

namespace micchain
{
namespace
{
ImportedPreset refused(const juce::String& why) { return { {}, why, {} }; }
}

bool isAllowedLink(const juce::String& link, bool allowLocalHttp)
{
    if (link.startsWithIgnoreCase("https://")) return link.length() > 8;
    if (!allowLocalHttp || !link.startsWith("http://127.0.0.1:")) return false;
    return !link.substring(7).upToFirstOccurrenceOf("/", false, false).containsChar('@'); // else that is a password, not the host
}

ImportedPreset presetFromResponse(int status, juce::InputStream& in, const std::function<bool()>& cancelled)
{
    if (status != 200) return refused("The server answered with error " + juce::String(status) + ".");
    return readPreset(in, cancelled);
}

struct PresetLink::Job : juce::Thread
{
    // The stack is for JUCE's JSON reader, which goes 256 calls deep before it refuses.
    Job(const juce::String& l, const Limits& lim) : juce::Thread("preset link", 4 * 1024 * 1024), link(l), limits(lim) {}
    ~Job() override
    {
        signalThreadShouldExit();
        // Cancelled again and again: a cancel that comes while the connection is being made can be lost.
        while (isThreadRunning())
        {
            cancelStream();
            waitForThreadToExit(20);
        }
    }
    void run() override
    {
        result = fetch();
        const juce::ScopedLock lock(streamLock);
        stream.reset();
    }
    void cancelStream()
    {
        std::shared_ptr<juce::WebInputStream> current;
        {
            const juce::ScopedLock lock(streamLock);
            current = stream;
        }
        if (current != nullptr) current->cancel();
    }
    ImportedPreset fetch()
    {
        auto url = link;
        for (int redirects = 0; !threadShouldExit() && !timedOut; ++redirects)
        {
            if (!isAllowedLink(url, limits.allowLocalHttp)) return refused("A link must start with https://.");
            auto s = std::make_shared<juce::WebInputStream>(juce::URL::createWithoutParsing(url), false);
            s->withConnectionTimeout(limits.connectMs).withNumRedirectsToFollow(0); // followed here, so each step can be checked
            s->withExtraHeaders("Accept-Encoding: identity");
            {
                const juce::ScopedLock lock(streamLock);
                stream = s;
            }
            if (!s->connect(nullptr)) break;
            const int status = s->getStatusCode();
            const auto headers = s->getResponseHeaders();
            const auto next = headers["Location"], encoding = headers["Content-Encoding"];
            const bool redirect = status >= 300 && status < 400 && next.isNotEmpty();
            const bool compressed = encoding.isNotEmpty() && !encoding.equalsIgnoreCase("identity");
            // The system unpacks a compressed answer without any limit, so one that was not asked for is not read.
            if (status == 200 && compressed) return refused("The server sent it compressed, which MicChain does not accept.");
            if (!redirect)
            {
                bool stopped = false; // while reading; what is stopped is not parsed
                auto preset = presetFromResponse(status, *s, [this, &stopped] { return stopped = threadShouldExit() || timedOut; });
                if (stopped) break;
                return preset;
            }
            if (redirects >= limits.redirects) return refused("The link has too many redirects.");
            url = platform::resolveUrl(url, next);
        }
        return refused(timedOut ? "Loading the link took too long." : "The link could not be loaded. Check the link and the network.");
    }

    const juce::String link;
    const Limits limits;
    const juce::uint32 started = juce::Time::getMillisecondCounter();
    ImportedPreset result; // the thread's until it has ended
    std::atomic<bool> timedOut { false };
    juce::CriticalSection streamLock;
    std::shared_ptr<juce::WebInputStream> stream; // under streamLock
};

PresetLink::PresetLink(Limits l) : limits(l) {}
PresetLink::~PresetLink()
{
    stopTimer();
    for (auto& job : jobs) job->signalThreadShouldExit(); // all at once, before waiting for each
}

void PresetLink::load(const juce::String& link, std::function<void(ImportedPreset)> whenDone)
{
    cancel();
    done = std::move(whenDone);
    jobs.push_back(std::make_unique<Job>(link, limits));
    jobs.back()->startThread();
    startTimer(20);
}

void PresetLink::cancel()
{
    done = nullptr;
    for (auto& job : jobs)
    {
        job->signalThreadShouldExit();
        job->cancelStream();
    }
}

void PresetLink::timerCallback()
{
    for (size_t i = jobs.size(); i-- > 0;)
    {
        auto& job = *jobs[i];
        const bool wanted = done != nullptr && i + 1 == jobs.size();
        if (job.isThreadRunning())
        {
            if (wanted && juce::Time::getMillisecondCounter() - job.started >= (juce::uint32) limits.totalMs) job.timedOut = true;
            if (!wanted || job.timedOut) job.cancelStream(); // again, see ~Job
        }
        else if (wanted)
        {
            auto result = std::move(job.result);
            const auto call = std::exchange(done, nullptr);
            jobs.erase(jobs.begin() + (std::ptrdiff_t) i);
            call(std::move(result)); // last: it may open a dialog
            return;
        }
        else jobs.erase(jobs.begin() + (std::ptrdiff_t) i);
    }
    if (jobs.empty()) stopTimer();
}
}
