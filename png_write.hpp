// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A bounded IDAT stream. DEFLATE matches can refer to earlier bytes in this
// scanline, so the writer only needs one row and a small hash table.
struct PngOutput {
    const InfiltratrFileSinkV1 &out;
    CRC crc;
    u8 buffer[32768+12]{};
    size_t used = 0, offset = 0;
    u32 pending = 0, bits = 0, a = 1, b = 0;
    int status = OK;

    explicit PngOutput(const InfiltratrFileSinkV1 &sink) : out(sink) {}
    static void big(u8 *dst, u32 n) {
        for (int k=0; k<4; ++k) dst[k] = u8(n >> (24-8*k));
    }
    void emit(const u8 *p, size_t n) {
        if (status) return;
        if (n > format_limit-offset) { status=LIMIT; return; }
        status = out.write_at(out.context, offset, p, n);
        offset += n;
    }
    void chunk(const char *id) {
        big(buffer, used);
        for (int i=0; i<4; ++i) buffer[4+i] = u8(id[i]);
        big(buffer+8+used, crc.sum(buffer+4, 4+used));
        emit(buffer, used+12);
        used=0;
    }
    void byte(u8 n) {
        buffer[8+used++] = n;
        if (used==32768) chunk("IDAT");
    }
    void put(u32 x, unsigned n) {
        pending |= x << bits;
        bits += n;
        while (bits >= 8) { byte(u8(pending)); pending >>= 8; bits -= 8; }
    }
    void code(unsigned value, unsigned n) {
        unsigned v = 0;
        for (unsigned j=0; j<n; ++j) { v = v*2 + (value&1); value >>= 1; }
        put(v,n);
    }
    void symbol(unsigned x) {
        if (x<144) code(48+x,8);
        else if (x<256) code(400+x-144,9);
        else if (x<280) code(x-256,7);
        else code(x-280+192,8);
    }
    void match(unsigned len, unsigned dist) {
        constexpr u16 bases[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
            35,43,51,59,67,83,99,115,131,163,195,227,258};
        unsigned i=0;
        while (i<28 && len>=bases[i+1]) ++i;
        symbol(257+i);
        if (i>=8 && i!=28) put(len-bases[i],i/4-1);
        if (dist<=4) { code(dist-1,5); return; }
        unsigned extra=1;
        while (dist > (4u<<extra)) ++extra;
        unsigned high = (dist-1)>>extra;
        code(2*extra+high,5);
        put(dist-1-(high<<extra),extra);
    }
    void scan(const u8 *row, size_t len, u32 *last, u32 base) {
        for (size_t i=0; i<len; ++i) {
            a += row[i]; if (a >= 65521) a -= 65521;
            b += a; if (b >= 65521) b -= 65521;
        }
        for (size_t i=0; i<len; ) {
            size_t count=0;
            if (i+2<len) {
                const unsigned hash=((row[i]*263u+row[i+1])*263u+row[i+2]) & 16383u;
                const u32 prev=last[hash];
                last[hash]=base+i;
                if (prev>=base && base+i-prev<=32768) {
                    const size_t before=prev-base;
                    while (count<258 && count<len-i && row[before+count]==row[i+count]) ++count;
                    if (count>=3) { match(count,i-before); i+=count; continue; }
                }
            }
            symbol(row[i++]);
        }
    }
};

int32_t encode(const InfiltratrSurface *s, const InfiltratrFileSinkV1 *out) {
    if (!valid(s) || !out || !out->write_at) return INVALID;
    if (s->width>65535 || s->height>65535) return LIMIT;
    const size_t stride = 1+s->width*4;
    Temp scanline(stride), table(16384*sizeof(u32));
    if (!scanline.p || !table.p) return NOMEM;
    auto *row=static_cast<u8 *>(scanline.p);
    auto *last=static_cast<u32 *>(table.p);
    PngOutput png(*out);
    constexpr u8 sig[]={137,80,78,71,13,10,26,10};
    png.emit(sig,sizeof sig);
    png.big(png.buffer+8,s->width);
    png.big(png.buffer+12,s->height);
    png.buffer[16]=8; png.buffer[17]=6; png.used=13;
    png.chunk("IHDR");
    png.byte(0x78); png.byte(0x01);
    png.put(3,3); // Last block, fixed Huffman codes
    for (size_t y=0; y<s->height && png.status==OK; ++y) {
        const auto *line=s->pixels+y*s->width;
        row[0]=4;
        for (size_t x=0; x<s->width; ++x) {
            const u32 left=x?line[x-1]:0;
            const u32 top=y?s->pixels[(y-1)*s->width+x]:0;
            const u32 corner=y&&x?s->pixels[(y-1)*s->width+x-1]:0;
            for (unsigned c=0; c<4; ++c) {
                unsigned shift=(2u-c)*8u & 31u;
                row[1+x*4+c]=u8((line[x]>>shift)-paeth(u8(left>>shift),u8(top>>shift),u8(corner>>shift)));
            }
        }
        png.scan(row,stride,last,1+y*stride);
        if (!png.status && out->progress && out->progress(out->context,y+1,s->height))
            return INFILTRATR_FILE_CANCELLED;
    }
    png.symbol(256);
    if (png.bits) png.byte(u8(png.pending));
    png.byte(png.b>>8); png.byte(png.b); png.byte(png.a>>8); png.byte(png.a);
    if (png.used) png.chunk("IDAT");
    png.chunk("IEND");
    return png.status;
}
