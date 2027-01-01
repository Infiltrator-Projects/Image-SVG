// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The embedded PNG is handled entirely inside this module. No URI is fetched.
namespace { namespace embedded {
#include "png_read.hpp"

static int unpack(Text link,Picture &pic,i64 &budget) {
    constexpr char prefix[]="data:image/png;base64,";
    if (!link.starts(prefix)) return UNAVAILABLE;
    link.drop(sizeof prefix-1);
    budget-=i64(link.n);
    if (budget<0) return LIMIT;
    Temp scratch(link.n/4*3+3);
    if (!scratch.p) return NOMEM;
    auto *raw=static_cast<u8 *>(scratch.p);
    size_t n=0;
    unsigned accum=0,bits=0,pad=0;
    for (size_t i=0;i<link.n;++i) {
        const char c=link[i];
        if (space(c)) continue;
        if (c=='=') { if (++pad>2) return BAD; continue; }
        if (pad) return BAD;
        int value=(c>='A' && c<='Z')?c-'A':(c>='a' && c<='z')?26+c-'a':
                  digit(c)?52+c-'0':c=='+'?62:c=='/'?63:-1;
        if (value<0) return BAD;
        accum=accum*64+unsigned(value);
        bits+=6;
        if (bits>=8) { bits-=8; raw[n++]=u8(accum>>bits); }
    }
    if (n<24 || bits!=2*pad) return BAD;
    u64 count=u64(be32(raw+16))*be32(raw+20);
    if (count>max_pixels || count>u64(budget)) return LIMIT;
    budget-=i64(count);
    return decode(raw,n,pic);
}
static int paint(const Tag &tag,Matrix matrix,const View &view,double alpha,Raster &dst) {
    auto url=tag.get("href");
    if (!url.n) url=tag.get("xlink:href");
    Matrix inv;
    if (!matrix.inverse(inv)) return OK;
    Picture pic{};
    const int rc=unpack(url.trimmed(),pic,dst.budget);
    if (rc==OK) {
        const double x=length_of(tag.get("x"),view.w),y=length_of(tag.get("y"),view.h);
        const double w=length_of(tag.get("width"),view.w,pic.w),h=length_of(tag.get("height"),view.h,pic.h);
        const View inner{0,0,double(pic.w),double(pic.h),double(pic.w),double(pic.h)};
        Matrix sample;
        if (w>0 && h>0 && inner.fit(w,h,tag.get("preserveAspectRatio")).inverse(sample)) {
            dst.budget-=i64(dst.w)*dst.h;
            if (dst.budget>=0) for (int j=0;j<dst.h;++j) for (int i=0;i<dst.w;++i) {
                Point p=inv.map({i+.5,j+.5})-Point{x,y};
                if (p.x<0 || p.y<0 || p.x>=w || p.y>=h) continue;
                p=sample.map(p);
                if (!(p.x>=0 && p.y>=0 && p.x<pic.w && p.y<pic.h)) continue;
                u32 color=pic.pixels[size_t(p.y)*pic.w+size_t(p.x)];
                auto &pixel=dst.pixels[j*dst.w+i];
                pixel=(!pixel && alpha==1)?color:over(pixel,opacity(color,alpha),16);
            }
        }
    }
    release(pic.pixels,size_t(pic.w)*pic.h*4);
    return dst.budget<0?LIMIT:rc;
}
}}
