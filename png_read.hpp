// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "deflate.hpp"
namespace {
constexpr size_t format_limit = max_input;
static bool matches(const u8 *data, size_t len) {
    constexpr u8 magic[] = {137,80,78,71,13,10,26,10};
    if (len < 8) return false;
    for (int i=0; i<8; ++i) if (data[i] != magic[i]) return false;
    return true;
}
static u32 be32(const u8 *p) { return (u32(p[0])<<24) | (p[1]<<16) | (p[2]<<8) | p[3]; }
static u16 be16(const u8 *p) { return u16(p[0]*256 + p[1]); }
struct CRC {
    u32 table[256];
    CRC() {
        for (u32 i=0; i<256; ++i) {
            u32 v = i;
            for (int k=0; k<8; ++k) v = (v>>1) ^ ((v&1) ? 0xedb88320u : 0);
            table[i] = v;
        }
    }
    u32 sum(const u8 *p, size_t count) const {
        u32 v = ~0u;
        for (size_t i=0; i<count; ++i) v = table[(v^p[i])&255] ^ (v>>8);
        return ~v;
    }
};
static u8 paeth(int left, int top, int corner) {
    const int a = __builtin_abs(top-corner), b = __builtin_abs(left-corner);
    const int c = __builtin_abs(left+top-2*corner);
    return u8(a <= b && a <= c ? left : b <= c ? top : corner);
}
struct Pass { u32 x,y,dx,dy; };
constexpr Pass passes[] = {{0,0,8,8},{4,0,8,8},{0,4,4,8},{2,0,4,4},
                           {0,2,2,4},{1,0,2,2},{0,1,1,2},{0,0,1,1}};
struct PNG {
    u32 w, h, bits, type, channels, palette[256], colors;
    bool interlace, key;
    u16 transparent[3];

    bool header(const u8 *v) {
        w = be32(v); h = be32(v+4); bits = v[8]; type = v[9];
        if (!w || !h || v[10] || v[11] || v[12] > 1) return false;
        interlace = v[12] == 1;
        switch (type) {
        case 0: case 3: channels = 1; break;
        case 2: channels = 3; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: return false;
        }
        return bits == 8 || (bits == 16 && type != 3) ||
            (channels == 1 && (bits == 1 || bits == 2 || bits == 4));
    }
    u16 sample(const u8 *row, size_t index) const {
        if (bits == 16) return be16(row+index*2);
        if (bits == 8) return row[index];
        const size_t start = index * bits;
        return (row[start/8] >> (8-bits-start%8)) & ((1u<<bits)-1);
    }
    u32 scale(u32 v) const {
        const u32 maximum = (1u<<bits)-1;
        return (v*255 + maximum/2) / maximum;
    }
    bool color(const u8 *row, u32 x, u32 &out) const {
        const size_t at = x * channels;
        const u16 a = sample(row,at);
        if (type == 3) {
            if (a >= colors) return false;
            out = palette[a];
        } else if (type == 0 || type == 4) {
            const u32 grey = scale(a);
            const u32 opacity = type == 4 ? scale(sample(row,at+1)) : key && a==transparent[0] ? 0 : 255;
            out = argb(opacity,grey,grey,grey);
        } else {
            const u16 g = sample(row,at+1), b = sample(row,at+2);
            const bool clear = key && a==transparent[0] && g==transparent[1] && b==transparent[2];
            out = argb(type==6 ? scale(sample(row,at+3)) : clear ? 0 : 255,scale(a),scale(g),scale(b));
        }
        return true;
    }
    // First measure the exact number of bytes, then reconstruct in place.
    size_t unpack(u8 *data, u32 *dest) const {
        size_t offset = 0;
        const u32 stride = (channels * bits + 7)/8;
        for (int k=interlace ? 0 : 7; k<(interlace ? 7 : 8); ++k) {
            const auto [x0,y0,dx,dy] = passes[k];
            if (x0 >= w || y0 >= h) continue;
            const u32 count = (w-x0+dx-1)/dx;
            const size_t pitch = (size_t(count)*bits*channels+7)/8;
            const u8 *previous = nullptr;
            for (u32 y=y0; y<h; y+=dy) {
                if (!data) { offset += pitch+1; continue; }
                const int filter = data[offset++];
                if (filter > 4) return 0;
                auto *row = data + offset;
                for (size_t i=0; filter && i<pitch; ++i) {
                    const u8 l = i >= stride ? row[i-stride] : 0;
                    const u8 t = previous ? previous[i] : 0;
                    const u8 corner = previous && i>=stride ? previous[i-stride] : 0;
                    row[i] += filter==1 ? l : filter==2 ? t : filter==3 ? (l+t)/2 : paeth(l,t,corner);
                }
                for (u32 x=0; x<count; ++x)
                    if (!color(row,x,dest[size_t(y)*w + x0 + x*dx])) return 0;
                offset += pitch;
                previous = row;
            }
        }
        return offset;
    }
};
static int decode(const u8 *data, size_t length, Picture &im) {
    if (!matches(data,length)) return BAD;
    PNG png{};
    CRC crc;
    Temp packed(length);
    if (!packed.p) return NOMEM;
    auto *stream = static_cast<u8 *>(packed.p);
    size_t used = 0, pos = 8;
    bool have_data = false, ended = false, closed = false;
    while (length - pos >= 12) {
        const size_t n = be32(data+pos);
        if (n > length-pos-12) return BAD;
        const auto *p = data+pos+8;
        for (int i=-4; i<0; ++i)
            if ((p[i]|32) < 'a' || (p[i]|32) > 'z') return BAD;
        if ((p[-2] & 32) || crc.sum(p-4,n+4) != be32(p+n)) return BAD;
        const u32 tag = be32(p-4);
        pos += n+12;
        if (tag == 0x49484452) { // IHDR
            if (png.w || n != 13 || !png.header(p)) return BAD;
            if (png.w > 65535 || png.h > 65535 || u64(png.w)*png.h > max_pixels) return LIMIT;
            continue;
        }
        if (!png.w) return BAD;
        if (tag == 0x49444154) { // IDAT
            if (ended || (png.type==3 && !png.colors)) return BAD;
            have_data = true;
            for (size_t j=0; j<n; ++j) stream[used++] = p[j];
            continue;
        }
        if (have_data) ended = true;
        if (tag == 0x504c5445) { // PLTE
            if (png.colors || png.key || have_data || !n || n%3 || n>768 ||
                png.type==0 || png.type==4 || (png.type==3 && n/3 > (1u<<png.bits))) return BAD;
            png.colors = n/3;
            for (u32 j=0; j<png.colors; ++j)
                png.palette[j] = argb(255,p[3*j],p[3*j+1],p[3*j+2]);
        } else if (tag == 0x74524e53) { // tRNS
            if (png.key || have_data) return BAD;
            if (png.type == 3) {
                if (!n || n > png.colors) return BAD;
                for (size_t j=0; j<n; ++j)
                    png.palette[j] = (png.palette[j] & 0xffffffu) | (u32(p[j])<<24);
            } else {
                if ((png.type != 0 && png.type != 2) || n != png.channels * 2) return BAD;
                for (u32 j=0; j<png.channels; ++j) {
                    png.transparent[j] = be16(p+2*j);
                    if (png.transparent[j] >= (1u << png.bits)) return BAD;
                }
            }
            png.key = true;
        } else if (tag == 0x49454e44) { // IEND
            if (n || !used || pos != length) return BAD;
            closed = true;
            break;
        } else if (!(p[-4]&32)) return UNAVAILABLE;
    }
    if (!closed) return BAD;
    const size_t bytes = png.unpack(nullptr,nullptr);
    if (!bytes || bytes > 384u*1024*1024) return LIMIT;
    Temp raw(bytes);
    if (!raw.p) return NOMEM;
    auto *rows = static_cast<u8 *>(raw.p);
    if (!inflate(stream,used,rows,bytes)) return BAD;
    const int status = im.allocate(png.w,png.h);
    if (status) return status;
    im.depth = png.type == 3 ? 8 : png.bits;
    im.alpha = png.key || png.type==4 || png.type==6;
    return png.unpack(rows,im.pixels)==bytes ? OK : BAD;
}
} // namespace
