// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "streamout.hpp"
namespace embedded {
#include "png_write.hpp"
}

// Image v1 supplies a surface. Store that image at its original resolution in
// a standard SVG image element. An unchanged vector file is copied by the host.
struct SvgOutput : Output {
    using Output::Output;
    u32 triple=0, count=0;
    void number(size_t v) {
        if (v>=10) number(v/10);
        put('0'+v%10);
    }
    void group() {
        constexpr char abc[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        triple<<=(3-count)*8;
        put(abc[triple>>18]); put(abc[(triple>>12)&63]);
        put(count>=2?abc[(triple>>6)&63]:'='); put(count==3?abc[triple&63]:'=');
        triple=count=0;
    }
    static int32_t write(void *ctx,u64,const void *data,size_t length) {
        auto &out=*static_cast<SvgOutput *>(ctx);
        auto *p=static_cast<const u8 *>(data);
        for (size_t i=0;i<length && !out.status;++i) {
            out.triple=out.triple*256+p[i];
            if (++out.count==3) out.group();
        }
        return out.status;
    }
    static int32_t report(void *ctx,u64 done,u64 total) {
        auto &out=*static_cast<SvgOutput *>(ctx);
        return out.dest.progress?out.dest.progress(out.dest.context,done,total):0;
    }
};
int32_t encode(const InfiltratrSurface *s,const InfiltratrFileSinkV1 *dest) {
    if (!valid(s) || !dest || !dest->write_at) return INVALID;
    if (s->width>16384 || s->height>16384) return LIMIT;
    SvgOutput out(*dest);
    out.text(R"(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width=")");
    out.number(s->width); out.text(R"(" height=")"); out.number(s->height);
    out.text(R"(" viewBox="0 0 )"); out.number(s->width); out.put(' '); out.number(s->height);
    out.text(R"("><image width=")"); out.number(s->width); out.text(R"(" height=")"); out.number(s->height);
    out.text(R"(" xlink:href="data:image/png;base64,)");
    InfiltratrFileSinkV1 sink{&out,SvgOutput::write,SvgOutput::report};
    int rc=embedded::encode(s,&sink);
    if (rc) return rc;
    if (out.count) out.group();
    out.text(R"("/></svg>)");
    return out.flush();
}
