// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"

namespace {
// PNG IDAT payloads form a single zlib stream. The output size is known
// from the colour model and the seven possible interlacing passes.
struct Bits {
    const u8 *p, *end;
    unsigned cache = 0, available = 0;
    bool good = true;
    unsigned take(unsigned count) {
        while (available < count) {
            if (p == end) { good = false; return 0; }
            cache |= unsigned(*p++) << available;
            available += 8;
        }
        const unsigned v = cache & ((1u << count) - 1);
        cache >>= count;
        available -= count;
        return v;
    }
    void align() { available = cache = 0; }
};

struct Codes {
    unsigned count[16], first[16], offset[16];
    u16 symbols[288];
    int depth;
    bool make(const u8 *lengths, unsigned n, bool complete = false) {
        for (auto &v : count) v = 0;
        depth = 0;
        for (unsigned i=0; i<n; ++i) {
            ++count[lengths[i]];
            depth = bigger(depth, int(lengths[i]));
        }
        unsigned code = 0, used = 0, next[16]{};
        for (int len=1; len<=depth; ++len) {
            first[len] = code;
            offset[len] = next[len] = used;
            used += count[len];
            code += count[len];
            if (code > (1u << len)) return false;
            code <<= 1;
        }
        if ((depth > 1 || complete) && code != (2u << depth)) return false;
        for (unsigned i=0; i<n; ++i)
            if (lengths[i]) symbols[next[lengths[i]]++] = u16(i);
        return true;
    }
    int read(Bits &bits) const {
        unsigned code = 0;
        for (int len=1; len<=depth; ++len) {
            code = code*2 + bits.take(1);
            const unsigned index = code - first[len];
            if (index < count[len]) return symbols[offset[len] + index];
        }
        return -1;
    }
};

static bool tables(Bits &bits, unsigned mode, Codes &lit, Codes &dist) {
    u8 lens[320]{};
    if (mode == 1) {
        for (unsigned i=0; i<288; ++i) lens[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for (unsigned i=288; i<320; ++i) lens[i] = 5;
        return lit.make(lens,288) && dist.make(lens+288,32);
    }
    const unsigned nl = 257 + bits.take(5);
    const unsigned nd = 1 + bits.take(5);
    const unsigned nc = 4 + bits.take(4);
    if (nl > 286 || nd > 32) return false;
    constexpr u8 order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    u8 header[19]{};
    for (unsigned i=0; i<nc; ++i) header[order[i]] = u8(bits.take(3));
    Codes codes;
    if (!codes.make(header,19,true)) return false;
    for (unsigned i=0; i<nl+nd;) {
        const int v = codes.read(bits);
        if (!bits.good || v < 0 || (v == 16 && !i)) return false;
        if (v < 16) { lens[i++] = u8(v); continue; }
        const unsigned repeat = v == 16 ? 3+bits.take(2) : v == 17 ? 3+bits.take(3) : 11+bits.take(7);
        if (repeat > nl + nd - i) return false;
        const u8 value = v == 16 ? lens[i-1] : 0;
        for (unsigned k=0; k<repeat; ++k) lens[i++] = value;
    }
    return bits.good && lens[256] && lit.make(lens,nl) && dist.make(lens+nl,nd);
}

static bool inflate(const u8 *data, size_t size, u8 *out, size_t length) {
    if (size < 6 || (data[0] & 15) != 8 || data[0] >> 4 > 7 || (data[1] & 32) ||
        (256*data[0] + data[1]) % 31) return false;
    const unsigned window = 256u << (data[0] >> 4);
    Bits bits{data+2, data+size-4};
    size_t pos = 0;
    bool last = false;
    unsigned blocks = 0;
    while (!last) {
        if (++blocks > 1048576) return false;
        last = bits.take(1) != 0;
        const unsigned mode = bits.take(2);
        if (!bits.good || mode == 3) return false;
        if (!mode) {
            bits.align();
            const unsigned count = bits.take(16);
            if ((count ^ bits.take(16)) != 65535 || !bits.good || count > length - pos ||
                count > size_t(bits.end-bits.p)) return false;
            for (unsigned i=0; i<count; ++i) out[pos++] = *bits.p++;
            continue;
        }
        Codes lit, dist;
        if (!tables(bits, mode, lit, dist)) return false;
        for (;;) {
            const int token = lit.read(bits);
            if (!bits.good || token < 0 || token > 285) return false;
            if (token == 256) break;
            if (pos == length) return false;
            if (token < 256) { out[pos++] = u8(token); continue; }
            constexpr u16 bases[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
                                     35,43,51,59,67,83,99,115,131,163,195,227,258};
            const int i = token-257;
            unsigned count = bases[i] + bits.take(i < 8 || i == 28 ? 0 : i/4 - 1);
            const int d = dist.read(bits);
            if (d < 0 || d > 29) return false;
            const unsigned extra = d < 4 ? 0 : d/2-1;
            const unsigned distance = d < 4 ? unsigned(d+1) :
                1 + ((2u + (d & 1)) << extra) + bits.take(extra);
            if (!bits.good || distance > pos || distance > window || count > length - pos) return false;
            while (count--) { out[pos] = out[pos-distance]; ++pos; }
        }
    }
    if (pos != length || bits.p != bits.end) return false;
    u32 a = 1, b = 0;
    for (size_t i=0; i<length; ++i) {
        a += out[i]; if (a >= 65521) a -= 65521;
        b += a; if (b >= 65521) b -= 65521;
    }
    return b == 256u*bits.end[0]+bits.end[1] && a == 256u*bits.end[2]+bits.end[3];
}
} // namespace
