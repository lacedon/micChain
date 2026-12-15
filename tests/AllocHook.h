#pragma once
// Test-only global operator new/delete hook (defined in AllocHook.cpp, linked into micchain_tests only).
// Counts allocations AND frees made by the *current thread* while a NoAlloc guard is alive.
// (malloc itself is not hooked; C++ allocations — JUCE containers, std::vector, unique_ptr — are.)
namespace allochook
{
long& violations();      // thread-local counter
bool& forbidden();       // thread-local flag
struct NoAlloc
{
    NoAlloc() : before(violations()) { forbidden() = true; }
    ~NoAlloc() { forbidden() = false; }
    long count() const { return violations() - before; }
    long before;
};
}
