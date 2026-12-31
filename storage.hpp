// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <infiltratr/file_providers_v1.h>
#include <infiltratr/graphics.h>

// Compilers may lower large aggregate initialisers and copies to these calls.
// Keep them local, including in freestanding builds with link-time optimisation.
extern "C" __attribute__((used, visibility("hidden")))
void *memset(void *p, int value, size_t n) {
    auto *out = static_cast<volatile unsigned char *>(p);
    for (size_t i = 0; i < n; ++i) out[i] = static_cast<unsigned char>(value);
    return p;
}
extern "C" __attribute__((used, visibility("hidden")))
void *memcpy(void *p, const void *q, size_t n) {
    auto *out = static_cast<volatile unsigned char *>(p);
    auto *in = static_cast<const unsigned char *>(q);
    for (size_t i = 0; i < n; ++i) out[i] = in[i];
    return p;
}

namespace {
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i64 = int64_t;
constexpr int OK = INFILTRATR_FILE_OK, BAD = INFILTRATR_FILE_DAMAGED;
constexpr int LIMIT = INFILTRATR_FILE_LIMIT, INVALID = INFILTRATR_FILE_INVALID;
constexpr int UNAVAILABLE = INFILTRATR_FILE_UNSUPPORTED, NOMEM = INFILTRATR_FILE_NO_MEMORY;
constexpr int MISS = INFILTRATR_FILE_NO_MATCH;
constexpr size_t max_pixels = 64u * 1024 * 1024;
constexpr size_t max_input = 128u * 1024 * 1024;

#if !defined(__linux__) || !defined(__x86_64__)
#error This standalone module targets the InfiltratorOS amd64 Linux kernel ABI.
#endif
// Anonymous pages, released with the reader or on leaving a decode pass.
// No userspace allocator or runtime startup code.
static void *pages(size_t bytes) {
    if (!bytes) return nullptr;
    register long flags asm("r10") = 0x22; // MAP_PRIVATE | MAP_ANONYMOUS
    register long fd asm("r8") = -1;
    register long offset asm("r9") = 0;
    unsigned long address;
    asm volatile("syscall" : "=a"(address)
        : "a"(9L), "D"(0L), "S"(bytes), "d"(3L), "r"(flags), "r"(fd), "r"(offset)
        : "rcx", "r11", "memory", "cc");
    return address >= static_cast<unsigned long>(-4095L) ? nullptr : reinterpret_cast<void *>(address);
}
static void release(void *p, size_t bytes) {
    if (!p) return;
    long status;
    asm volatile("syscall" : "=a"(status) : "a"(11L), "D"(p), "S"(bytes)
                 : "rcx", "r11", "memory", "cc");
}
struct Temp {
    void *p;
    size_t size;
    explicit Temp(size_t bytes) : p(pages(bytes)), size(bytes) {}
    Temp(const Temp &) = delete;
    Temp &operator=(const Temp &) = delete;
    ~Temp() { release(p, size); }
};
template<class T> constexpr T smaller(T a, T b) { return a < b ? a : b; }
template<class T> constexpr T bigger(T a, T b) { return a > b ? a : b; }
constexpr u32 argb(u32 a, u32 r, u32 g, u32 b) {
    return (a << 24) | (r << 16) | (g << 8) | b;
}
struct Picture {
    u32 w, h, depth, alpha;
    u32 *pixels;
    const u8 *vector;
    size_t length;
    int allocate(u32 width, u32 height) {
        if (!width || !height) return BAD;
        if (width > 65535 || height > 65535 || u64(width)*height > max_pixels) return LIMIT;
        w = width; h = height;
        pixels = static_cast<u32 *>(pages(size_t(w)*h*4));
        return pixels ? OK : NOMEM;
    }
};
} // namespace
