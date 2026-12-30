#pragma once
#include <csignal>
#include <sys/resource.h>
#include <juce_core/juce_core.h>

namespace micchain::test
{
// A full disk for this process: no file can grow past `bytes`, so writes stop part way.
struct FileSizeLimit
{
    rlimit old {};
    void (*handler)(int);
    explicit FileSizeLimit(juce::int64 bytes) : handler(std::signal(SIGXFSZ, SIG_IGN))
    {
        getrlimit(RLIMIT_FSIZE, &old);
        rlimit r { (rlim_t) bytes, old.rlim_max };
        setrlimit(RLIMIT_FSIZE, &r);
    }
    ~FileSizeLimit() { setrlimit(RLIMIT_FSIZE, &old); std::signal(SIGXFSZ, handler); }
};
}
