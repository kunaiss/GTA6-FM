// name_patch.cpp  --  rename the Custom station on the radio wheel.
//
// The wheel shows Custom with the name of text label 0xFD094486 (the UI entry the PS5 mod borrows).
// The PS5 build hooked the game's text lookup for that hash and rewrote the returned string. On PC
// there is no code hook yet, so this scans the game's memory for the label hash, finds string
// pointers stored next to it (the text table entry), and points them at our own copy of the name.
// The scan runs on its own thread and only reads, except for the final pointer swap.

#include "name_patch.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace fm {
namespace {

constexpr uint32_t kLabel = 0xFD094486u;
std::atomic<bool> g_running{false};
char* g_name = nullptr;   // our string, never freed (the game may keep the pointer)

bool rd(uintptr_t a, void* out, size_t n)
{
    if (a < 0x10000) return false;
    __try { memcpy(out, reinterpret_cast<const void*>(a), n); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool wr(uintptr_t a, const void* in, size_t n)
{
    if (a < 0x10000) return false;
    __try { memcpy(reinterpret_cast<void*>(a), in, n); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// A plausible display string: 2..63 bytes, printable ASCII or UTF-8, NUL-terminated.
bool read_cstr(uintptr_t p, std::string& out)
{
    if (p < 0x10000 || p > 0x7FFFFFFFFFFFull) return false;
    char b[64];
    if (!rd(p, b, sizeof b)) return false;
    size_t n = 0;
    while (n < sizeof b && b[n]) {
        const unsigned char c = (unsigned char)b[n];
        if (c < 0x20 && c != '\t') return false;
        ++n;
    }
    if (n < 2 || n == sizeof b) return false;
    out.assign(b, n);
    return true;
}

bool looks_like_display_name(const std::string& s)
{
    bool lower = false, space = false;
    for (char c : s) { if (c >= 'a' && c <= 'z') lower = true; if (c == ' ') space = true; }
    const bool ident = s.find('_') != std::string::npos && !space;
    return (lower || space || s.size() <= 24) && !ident;
}

struct Cand { uintptr_t field; uintptr_t str; std::string text; };

void scan(LogFn L, std::string new_name, bool apply)
{
    L("name: scanning game memory for text label %08X ...", kLabel);
    const DWORD t0 = GetTickCount();
    std::vector<Cand> cands;
    size_t hits = 0;
    unsigned long long scanned = 0, next_report = 1ull << 30;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::vector<uint8_t> buf(1 << 20);

    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uintptr_t addr = (uintptr_t)si.lpMinimumApplicationAddress;
    const uintptr_t end = (uintptr_t)si.lpMaximumApplicationAddress;
    MEMORY_BASIC_INFORMATION mbi;
    while (addr < end && VirtualQuery((LPCVOID)addr, &mbi, sizeof mbi) == sizeof mbi) {
        const uintptr_t rb = (uintptr_t)mbi.BaseAddress;
        const size_t rs = mbi.RegionSize;
        const DWORD pr = mbi.Protect & 0xFF;
        const bool readable = pr == PAGE_READONLY || pr == PAGE_READWRITE || pr == PAGE_WRITECOPY;
        // Skip GPU/upload heaps (write-combined or uncached memory is extremely slow to read).
        const bool slow = (mbi.Protect & (PAGE_WRITECOMBINE | PAGE_NOCACHE)) != 0;
        if (GetTickCount() - t0 > 60000) { L("name: scan stopped after 60 s"); break; }
        if (mbi.State == MEM_COMMIT && readable && !slow && !(mbi.Protect & PAGE_GUARD) &&
            (mbi.Type == MEM_PRIVATE || mbi.Type == MEM_IMAGE) && rs <= (1ull << 31) &&
            (uintptr_t)g_name - rb >= rs) {
            scanned += rs;
            if (scanned >= next_report) {
                L("name:   ... %llu MB scanned", (unsigned long long)(scanned >> 20));
                next_report += 1ull << 30;
            }
            for (size_t off = 0; off < rs; off += buf.size()) {
                const size_t n = rs - off < buf.size() ? rs - off : buf.size();
                if (!rd(rb + off, buf.data(), n)) break;
                for (size_t i = 0; i + 4 <= n; i += 4) {
                    uint32_t v;
                    memcpy(&v, buf.data() + i, 4);
                    if (v != kLabel) continue;
                    ++hits;
                    const uintptr_t a = rb + off + i;
                    for (intptr_t d = -0x20; d <= 0x28; d += 8) {
                        const uintptr_t f = ((a & ~(uintptr_t)7) + d);
                        uint64_t q = 0;
                        std::string s;
                        if (rd(f, &q, 8) && read_cstr((uintptr_t)q, s)) {
                            if (cands.size() < 400) cands.push_back({f, (uintptr_t)q, s});
                            if (cands.size() <= 60)
                                L("name:   hash @%llx  field %+lld -> \"%s\"", (unsigned long long)a, (long long)(f - a),
                                  s.c_str());
                        }
                    }
                }
            }
        }
        if (rb + rs <= addr) break;
        addr = rb + rs;
    }
    L("name: %zu label hits, %zu string candidates, %lu ms", hits, cands.size(), GetTickCount() - t0);

    if (!apply) return;
    // Patch every candidate that looks like a display name; all of them carried the same text in
    // testing on PS5 (one table entry plus cached copies).
    int patched = 0;
    for (const Cand& c : cands) {
        if (!looks_like_display_name(c.text)) continue;
        const uint64_t np = (uint64_t)(uintptr_t)g_name;
        uint64_t cur = 0;
        if (!rd(c.field, &cur, 8) || cur != c.str) continue;   // changed since the scan
        if (wr(c.field, &np, 8)) {
            ++patched;
            L("name:   \"%s\" @%llx -> \"%s\"", c.text.c_str(), (unsigned long long)c.field, new_name.c_str());
        }
    }
    L("name: %d text pointer(s) renamed. Close and reopen the radio wheel to see it.%s", patched,
      patched ? "" : " Nothing matched; send radio.log.");
}

} // namespace

void name_patch_start(LogFn L, const std::string& new_name)
{
    if (g_running.exchange(true)) return;
    const bool apply = !new_name.empty();
    if (apply) {
        if (!g_name) g_name = static_cast<char*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!g_name) { L("name: alloc failed"); g_running = false; return; }
        strncpy(g_name, new_name.c_str(), 255);
        g_name[255] = 0;
    }
    std::thread([L, new_name, apply] {
        scan(L, new_name, apply);
        g_running = false;
    }).detach();
}

} // namespace fm
