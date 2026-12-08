// name_patch.cpp  --  rename the Custom station on the radio wheel.
//
// The wheel shows Custom with the name of text label 0xFD094486 (the UI entry the PS5 mod borrows),
// which in English is "Thrillbilly Mud Club Radio". The PS5 build hooked the game's text lookup for
// that label; on PC (no code hook yet) the loaded text is found by its content and rewritten.
// A scan for string pointers next to the label hash found none on PC, so the text is matched directly.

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



// Finds every copy of the borrowed station's display name (UTF-8 and UTF-16) and overwrites it.
// If the new name is longer than the old one, pointers to the old text are redirected instead.
void scan(LogFn L, std::string old_name, std::string new_name)
{
    const DWORD t0 = GetTickCount();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    ULONG_PTR stk_lo = 0, stk_hi = 0;
    GetCurrentThreadStackLimits(&stk_lo, &stk_hi);

    // Patterns live in our own allocation (excluded from the scan) so they can't match themselves.
    const std::wstring wold = [&] {
        std::wstring w(old_name.size(), L'\0');
        w.resize(MultiByteToWideChar(CP_UTF8, 0, old_name.c_str(), (int)old_name.size(), w.data(), (int)w.size()));
        return w;
    }();
    const std::wstring wnew = [&] {
        std::wstring w(new_name.size() + 1, L'\0');
        w.resize(MultiByteToWideChar(CP_UTF8, 0, new_name.c_str(), (int)new_name.size(), w.data(), (int)w.size()));
        return w;
    }();
    uint8_t* pat8 = reinterpret_cast<uint8_t*>(g_name) + 1024;
    uint8_t* pat16 = reinterpret_cast<uint8_t*>(g_name) + 2048;
    wchar_t* gw = reinterpret_cast<wchar_t*>(reinterpret_cast<uint8_t*>(g_name) + 512);
    const size_t n8 = old_name.size(), n16 = wold.size() * 2;
    memcpy(pat8, old_name.data(), n8);
    memcpy(pat16, wold.data(), n16);
    wcsncpy(gw, wnew.c_str(), 250);
    L("name: looking for \"%s\" to rename it to \"%s\"", old_name.c_str(), new_name.c_str());

    struct Hit { uintptr_t a; bool wide; };
    std::vector<Hit> found;
    std::vector<uint8_t> buf((1 << 20) + 1024);

    auto walk = [&](auto&& on_chunk) {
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
            const bool slow = (mbi.Protect & (PAGE_WRITECOMBINE | PAGE_NOCACHE)) != 0;
            const bool mine = ((uintptr_t)g_name - rb < rs) || (stk_lo - rb < rs) || (stk_hi - 1 - rb < rs);
            if (mbi.State == MEM_COMMIT && readable && !slow && !mine && !(mbi.Protect & PAGE_GUARD) &&
                (mbi.Type == MEM_PRIVATE || mbi.Type == MEM_IMAGE) && rs <= (1ull << 31)) {
                const bool writable = pr == PAGE_READWRITE || pr == PAGE_WRITECOPY;
                for (size_t off = 0; off < rs; off += (1 << 20)) {
                    const size_t n = rs - off < buf.size() ? rs - off : buf.size();   // 1 KB overlap
                    if (!rd(rb + off, buf.data(), n)) break;
                    on_chunk(rb + off, buf.data(), n, writable);
                }
            }
            if (GetTickCount() - t0 > 90000) { L("name: scan stopped after 90 s"); return; }
            if (rb + rs <= addr) break;
            addr = rb + rs;
        }
    };

    // Pass 1: the text itself.
    walk([&](uintptr_t base, const uint8_t* p, size_t n, bool writable) {
        if (!writable) return;
        const size_t lim = n > (1 << 20) ? (1 << 20) : n;   // only start matches in the non-overlap part
        for (size_t i = 0; i < lim; ++i) {
            if (p[i] == pat8[0] && i + n8 <= n && memcmp(p + i, pat8, n8) == 0 && (i + n8 == n || p[i + n8] == 0))
                found.push_back({base + i, false});
            else if ((i & 1) == 0 && p[i] == pat16[0] && i + n16 + 2 <= n && memcmp(p + i, pat16, n16) == 0 &&
                     p[i + n16] == 0 && p[i + n16 + 1] == 0)
                found.push_back({base + i, true});
        }
    });
    L("name: %zu copies of the old name found (%lu ms)", found.size(), GetTickCount() - t0);

    // Overwrite in place (truncated to the old length) ...
    const size_t keep8 = new_name.size() < n8 ? new_name.size() : n8;
    const size_t keep16 = wnew.size() < wold.size() ? wnew.size() : wold.size();
    int written = 0;
    for (const Hit& h : found) {
        bool ok;
        if (h.wide) {
            std::vector<wchar_t> w(wold.size() + 1, L'\0');
            memcpy(w.data(), wnew.data(), keep16 * 2);
            ok = wr(h.a, w.data(), (wold.size() + 1) * 2);
        } else {
            std::vector<char> c(n8 + 1, '\0');
            memcpy(c.data(), new_name.data(), keep8);
            ok = wr(h.a, c.data(), n8 + 1);
        }
        if (ok) ++written;
        L("name:   %s copy @%llx %s", h.wide ? "UTF-16" : "UTF-8", (unsigned long long)h.a, ok ? "renamed" : "not writable");
    }

    // ... and, if the new name is longer, point references at our full-length copy.
    int redirected = 0;
    if (!found.empty() && new_name.size() > n8) {
        walk([&](uintptr_t base, const uint8_t* p, size_t n, bool writable) {
            if (!writable) return;
            const size_t lim = (n > (1 << 20) ? (1 << 20) : n) & ~(size_t)7;
            for (size_t i = 0; i + 8 <= lim; i += 8) {
                uint64_t q;
                memcpy(&q, p + i, 8);
                for (const Hit& h : found) {
                    if (q != h.a) continue;
                    const uint64_t np = h.wide ? (uint64_t)(uintptr_t)gw : (uint64_t)(uintptr_t)g_name;
                    if (wr(base + i, &np, 8)) ++redirected;
                }
            }
        });
        L("name: %d reference(s) pointed at the full-length name", redirected);
    }
    L("name: done: %d copies renamed. Close and reopen the radio wheel.%s", written,
      found.empty() ? " The old name was not found: check borrowed_name in radio.ini matches what the wheel shows."
                    : (new_name.size() > n8 && !redirected ? " (name was cut to the old name's length)" : ""));
}

} // namespace

void name_patch_start(LogFn L, const std::string& old_name, const std::string& new_name)
{
    if (old_name.empty() || new_name.empty() || old_name.size() > 200) return;
    if (g_running.exchange(true)) return;
    if (!g_name) g_name = static_cast<char*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!g_name) { L("name: alloc failed"); g_running = false; return; }
    strncpy(g_name, new_name.c_str(), 255);
    g_name[255] = 0;
    std::thread([L, old_name, new_name] {
        scan(L, old_name, new_name);
        g_running = false;
    }).detach();
}

} // namespace fm
