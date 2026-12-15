#include "AllocHook.h"
#include <cstdlib>
#include <new>

namespace allochook
{
long& violations() { thread_local long v = 0; return v; }
bool& forbidden() { thread_local bool f = false; return f; }
}
namespace
{
void* alloc(std::size_t n)
{
    if (allochook::forbidden()) ++allochook::violations();
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* allocAligned(std::size_t n, std::align_val_t a)
{
    if (allochook::forbidden()) ++allochook::violations();
    const auto al = (std::size_t) a;
    if (void* p = std::aligned_alloc(al, (n + al - 1) / al * al)) return p;
    throw std::bad_alloc();
}
void release(void* p) noexcept
{
    if (p != nullptr && allochook::forbidden()) ++allochook::violations();
    std::free(p);
}
}
void* operator new(std::size_t n) { return alloc(n); }
void* operator new[](std::size_t n) { return alloc(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { try { return alloc(n); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { try { return alloc(n); } catch (...) { return nullptr; } }
void* operator new(std::size_t n, std::align_val_t a) { return allocAligned(n, a); }
void* operator new[](std::size_t n, std::align_val_t a) { return allocAligned(n, a); }
void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { release(p); }
